/**
 * @file kvstats.cpp
 * @brief KV Statistics - sampled history for the statistics floater
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "llviewerprecompiledheaders.h"
#include "kvlang.h"

#include "kvstats.h"

#include "DXDevice.h"
#include "kvblackbox.h"
#include "kvramcache.h"
#include "llappviewer.h"
#include "llimageworker.h"
#include "lltexturefetch.h"
#include "lltimer.h"
#include "lltrace.h"
#include "lltracerecording.h"
#include "llmemory.h"

#include <d3d11.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

// +--------------------------------------------------------------------------+
// | KVStats - sampled history                                                |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | SERIES | SAMPLING                                  |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr F32 kNaN = std::numeric_limits<F32>::quiet_NaN();
    constexpr F64 kHitchFloorSeconds = 0.050;     // a frame is only a hitch above this
    constexpr F64 kHitchMinGapSeconds = 1.0;      // at most one hitch tick a second
    constexpr size_t kMaxHitches = 128;

    using Sampler = std::function<bool(F32&)>;

    struct Def
    {
        KVStatSeries meta;
        Sampler sample;
    };

    bool sActive = false;
    std::vector<Def> sDefs;
    std::vector<std::vector<F32>> sData;   // [series][ring slot]
    std::vector<F64> sTime;                // ring slot -> time
    std::vector<F32> sLast;                // newest reading per series
    U32 sHead = 0;                         // next slot to write
    U32 sCount = 0;                        // samples held
    F64 sLastSample = 0.0;                 // when the newest sample was taken
    F64 sLastFrame = 0.0;
    std::vector<KVStats::Event> sHitches;
    F64 sLastHitch = -1000.0;

    // per-frame accumulation for the current sample interval
    F64 sSumDt = 0.0;
    F64 sMaxDt = 0.0;
    U32 sFrames = 0;
    F64 sIntervalFps = 0.0;                // frames per second over the interval just closed
    F64 sIntervalMeanMs = 0.0;
    F64 sIntervalMaxMs = 0.0;
    S32 sFramesForTrace = 1;               // frames since the previous sample, for the LLTrace period reads
    F64 sMedianMs = 16.7;                  // slow running estimate of the typical frame, for hitch detection
}

// +--------------------------------------------------------------------------+
// | SERIES - what is sampled and from where                                  |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] adds a series with a sampler
    Def& add(KVStatSection section, const char* id, const char* label, const char* unit, const char* source, int decimals, Sampler sampler)
    {
        sDefs.emplace_back();
        Def& d = sDefs.back();
        d.meta.section = section;
        d.meta.id = id;
        d.meta.label = kvtr(label);
        d.meta.unit = unit;
        d.meta.source = source;
        d.meta.decimals = decimals;
        d.sample = std::move(sampler);
        return d;
    }

    void thresholds(Def& d, F32 warn, F32 crit, bool higher_is_better)
    {
        d.meta.hasThresholds = true;
        d.meta.warn = warn;
        d.meta.crit = crit;
        d.meta.higherIsBetter = higher_is_better;
    }

    void fixedRange(Def& d, F32 lo, F32 hi)
    {
        d.meta.hasFixedRange = true;
        d.meta.fixedLo = lo;
        d.meta.fixedHi = hi;
    }

    // [S24] a series that reads an LLTrace stat by the name the old statistics floater used; false when no such stat
    // is registered (the series is then left out rather than shown dead)
    bool addTrace(KVStatSection section, const char* id, const char* label, const char* stat_name, const char* unit_override,
        int decimals, Def** out = nullptr)
    {
        using namespace LLTrace;
        const std::string name(stat_name);

        if (auto count_stat = StatType<CountAccumulator>::getInstance(name))
        {
            const StatType<CountAccumulator>* st = count_stat.get();
            const std::string unit = unit_override && *unit_override ? std::string(unit_override) : std::string(st->getUnitLabel()) + "/s";
            Def& d = add(section, id, label, unit.c_str(), "LLTRACE", decimals, [st](F32& out)
            {
                out = (F32)get_frame_recording().getPeriodMeanPerSec(*st, std::max(1, sFramesForTrace));
                return true;
            });
            if (out) { *out = &d; }
            return true;
        }
        if (auto event_stat = StatType<EventAccumulator>::getInstance(name))
        {
            const StatType<EventAccumulator>* st = event_stat.get();
            const std::string unit = unit_override && *unit_override ? std::string(unit_override) : std::string(st->getUnitLabel());
            Def& d = add(section, id, label, unit.c_str(), "LLTRACE", decimals, [st, held = kNaN](F32& out) mutable
            {
                const F32 v = (F32)get_frame_recording().getPeriodMean(*st, std::max(1, sFramesForTrace));
                if (std::isfinite(v)) { held = v; }
                out = held;
                return std::isfinite(held);
            });
            if (out) { *out = &d; }
            return true;
        }
        if (auto sample_stat = StatType<SampleAccumulator>::getInstance(name))
        {
            const StatType<SampleAccumulator>* st = sample_stat.get();
            const std::string unit = unit_override && *unit_override ? std::string(unit_override) : std::string(st->getUnitLabel());
            Def& d = add(section, id, label, unit.c_str(), "LLTRACE", decimals, [st](F32& out)
            {
                out = (F32)get_frame_recording().getPeriodMean(*st, std::max(1, sFramesForTrace));
                return true;
            });
            if (out) { *out = &d; }
            return true;
        }
        return false;
    }

    // [S24] DXGI's live VRAM figures for the adapter the device runs on; false when unavailable
    bool queryVram(F64& used_gb, F64& budget_gb)
    {
        ID3D11Device* device = gDXDevice.getDevice();
        if (!device)
        {
            return false;
        }
        IDXGIDevice* dxgi_device = nullptr;
        if (FAILED(device->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi_device)) || !dxgi_device)
        {
            return false;
        }
        IDXGIAdapter* adapter = nullptr;
        bool ok = false;
        if (SUCCEEDED(dxgi_device->GetAdapter(&adapter)) && adapter)
        {
            IDXGIAdapter3* adapter3 = nullptr;
            if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&adapter3)) && adapter3)
            {
                DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
                if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
                {
                    used_gb = (F64)info.CurrentUsage / (1024.0 * 1024.0 * 1024.0);
                    budget_gb = (F64)info.Budget / (1024.0 * 1024.0 * 1024.0);
                    ok = true;
                }
                adapter3->Release();
            }
            adapter->Release();
        }
        dxgi_device->Release();
        return ok;
    }

    // [S24] builds the whole list; order here is the order on screen within a section
    void buildSeries()
    {
        sDefs.clear();
        Def* d = nullptr;

        // ---- Basic: frame timing is counted here, the rest comes from LLTrace and the recorder
        d = &add(KVStatSection::Basic, "fps", KVTR_NOOP("FPS"), "fps", "FRAME", 0, [](F32& out) { out = (F32)sIntervalFps; return sFrames > 0 || sIntervalFps > 0.0; });
        thresholds(*d, 45.f, 30.f, true);
        d = &add(KVStatSection::Basic, "frame", KVTR_NOOP("Frame time"), "ms", "FRAME", 1, [](F32& out) { out = (F32)sIntervalMeanMs; return sIntervalMeanMs > 0.0; });
        thresholds(*d, 22.f, 33.f, false);
        d = &add(KVStatSection::Basic, "worst", KVTR_NOOP("Worst frame"), "ms", "FRAME", 1, [](F32& out) { out = (F32)sIntervalMaxMs; return sIntervalMaxMs > 0.0; });
        thresholds(*d, 40.f, 80.f, false);
        d = &add(KVStatSection::Basic, "cpu", KVTR_NOOP("CPU time"), "ms", "KVBLACKBOX", 1, [](F32& out)
        {
            F32 wall, cpu, gpu;
            if (!KVBlackbox::latestFrame(wall, cpu, gpu)) { return false; }
            out = cpu;
            return true;
        });
        d = &add(KVStatSection::Basic, "gpu", KVTR_NOOP("GPU time"), "ms", "KVBLACKBOX", 1, [](F32& out)
        {
            F32 wall, cpu, gpu;
            if (!KVBlackbox::latestFrame(wall, cpu, gpu) || gpu < 0.f) { return false; }
            out = gpu;
            return true;
        });
        addTrace(KVStatSection::Basic, "udp_in", KVTR_NOOP("UDP data in"), "activemessagedatareceived", "", 0);
        if (addTrace(KVStatSection::Basic, "loss", KVTR_NOOP("Packet loss"), "packetslostpercentstat", "%", 1, &d)) { thresholds(*d, 1.f, 3.f, false); }
        if (addTrace(KVStatSection::Basic, "ping", KVTR_NOOP("Ping (sim)"), "simpingstat", "ms", 0, &d)) { thresholds(*d, 150.f, 250.f, false); }

        // ---- Render
        addTrace(KVStatSection::Render, "ktris", KVTR_NOOP("Triangles"), "trianglesdrawnperframestat", "k/frame", 0);
        addTrace(KVStatSection::Render, "objs", KVTR_NOOP("Objects"), "numobjectsstat", "", 0);
        addTrace(KVStatSection::Render, "cached", KVTR_NOOP("Cached objects"), "numactivecachedobjects", "", 0);
        addTrace(KVStatSection::Render, "newobj", KVTR_NOOP("New objects"), "numnewobjectsstat", "", 0);
        if (addTrace(KVStatSection::Render, "objhit", KVTR_NOOP("Object cache hits"), "object_cache_hits", "%", 0, &d)) { fixedRange(*d, 0.f, 100.f); }
        addTrace(KVStatSection::Render, "occq", KVTR_NOOP("Occlusion queries"), "occlusion_queries", "", 0);
        addTrace(KVStatSection::Render, "occd", KVTR_NOOP("Occluded objects"), "occluded_objects", "", 0);

        // ---- Texture
        if (addTrace(KVStatSection::Texture, "texhit", KVTR_NOOP("Cache hits"), "texture_cache_hits", "%", 0, &d)) { fixedRange(*d, 0.f, 100.f); thresholds(*d, 80.f, 60.f, true); }
        addTrace(KVStatSection::Texture, "texlat", KVTR_NOOP("Cache read latency"), "texture_cache_read_latency", "ms", 1);
        addTrace(KVStatSection::Texture, "teximg", KVTR_NOOP("Images"), "numimagesstat", "", 0);
        addTrace(KVStatSection::Texture, "texgl", KVTR_NOOP("Texture memory"), "gltexmemstat", "MB", 0);
        addTrace(KVStatSection::Texture, "texbound", KVTR_NOOP("Bound memory"), "glboundmemstat", "MB", 0);
        add(KVStatSection::Texture, "decq", KVTR_NOOP("Decode backlog"), "", "IMAGE WORKER", 0, [](F32& out)
        {
            LLImageDecodeThread* decode = LLAppViewer::getImageDecodeThread();
            if (!decode) { return false; }
            out = (F32)decode->getPending();
            return true;
        });
        add(KVStatSection::Texture, "fetq", KVTR_NOOP("Fetch requests"), "", "TEXTURE FETCH", 0, [](F32& out)
        {
            LLTextureFetch* fetch = LLAppViewer::getTextureFetch();
            if (!fetch) { return false; }
            out = (F32)fetch->getNumRequests();
            return true;
        });

        // ---- Network
        addTrace(KVStatSection::Network, "pktin", KVTR_NOOP("Packets in"), "Packets In", "", 0);
        addTrace(KVStatSection::Network, "pktout", KVTR_NOOP("Packets out"), "packetsoutstat", "", 0);
        addTrace(KVStatSection::Network, "netobj", KVTR_NOOP("Objects"), "objectdatareceived", "", 0);
        addTrace(KVStatSection::Network, "nettex", KVTR_NOOP("Texture"), "texturedatareceived", "", 0);
        addTrace(KVStatSection::Network, "netasset", KVTR_NOOP("Asset"), "assetudpdatareceived", "", 0);
        addTrace(KVStatSection::Network, "netlayer", KVTR_NOOP("Layers"), "layersdatareceived", "", 0);
        addTrace(KVStatSection::Network, "netin", KVTR_NOOP("Actual in"), "messagedatain", "", 0);
        addTrace(KVStatSection::Network, "netout", KVTR_NOOP("Actual out"), "messagedataout", "", 0);

        // ---- Simulator
        if (addTrace(KVStatSection::Simulator, "dil", KVTR_NOOP("Time dilation"), "simtimedilation", "", 2, &d)) { fixedRange(*d, 0.f, 1.05f); thresholds(*d, 0.9f, 0.7f, true); }
        if (addTrace(KVStatSection::Simulator, "simfps", KVTR_NOOP("Sim FPS"), "simfps", "", 1, &d)) { fixedRange(*d, 0.f, 50.f); thresholds(*d, 40.f, 30.f, true); }
        if (addTrace(KVStatSection::Simulator, "physfps", KVTR_NOOP("Physics FPS"), "simphysicsfps", "", 1, &d)) { fixedRange(*d, 0.f, 50.f); thresholds(*d, 40.f, 30.f, true); }
        addTrace(KVStatSection::Simulator, "agents", KVTR_NOOP("Main agents"), "simmainagents", "", 0);
        addTrace(KVStatSection::Simulator, "simobjs", KVTR_NOOP("Objects"), "simobjects", "", 0);
        addTrace(KVStatSection::Simulator, "activeobjs", KVTR_NOOP("Active objects"), "simactiveobjects", "", 0);
        addTrace(KVStatSection::Simulator, "scripts", KVTR_NOOP("Active scripts"), "simactivescripts", "", 0);
        if (addTrace(KVStatSection::Simulator, "scrrun", KVTR_NOOP("Scripts run"), "simpctscriptsrun", "%", 0, &d)) { thresholds(*d, 60.f, 85.f, false); }
        addTrace(KVStatSection::Simulator, "eps", KVTR_NOOP("Script events"), "simscripteps", "eps", 0);
        addTrace(KVStatSection::Simulator, "simframe", KVTR_NOOP("Sim frame time"), "simframemsec", "ms", 1);
        addTrace(KVStatSection::Simulator, "simphys", KVTR_NOOP("Physics time"), "simsimphysicsmsec", "ms", 1);
        addTrace(KVStatSection::Simulator, "simscript", KVTR_NOOP("Script time"), "simscriptmsec", "ms", 1);
        addTrace(KVStatSection::Simulator, "simpend", KVTR_NOOP("Pending downloads"), "simpendingdownloads", "", 0);

        // ---- Memory: direct reads, so the section that used to be empty has real figures
        add(KVStatSection::Memory, "ram", KVTR_NOOP("Process memory"), "GB", "WINDOWS", 2, [](F32& out)
        {
            out = (F32)((F64)LLMemory::getCurrentRSS() / (1024.0 * 1024.0 * 1024.0));
            return true;
        });
        add(KVStatSection::Memory, "vram", KVTR_NOOP("VRAM"), "GB", "DXGI", 2, [](F32& out)
        {
            F64 used, budget;
            if (!queryVram(used, budget)) { return false; }
            out = (F32)used;
            return true;
        });
        add(KVStatSection::Memory, "kvram", KVTR_NOOP("KVRAM cache"), "MB", "KVRAM", 0, [](F32& out)
        {
            if (!KVRAMCache::instanceExists()) { return false; }
            out = (F32)((F64)KVRAMCache::getInstance()->getStats().ram_used_bytes / (1024.0 * 1024.0));
            return true;
        });
        add(KVStatSection::Memory, "vramfree", KVTR_NOOP("VRAM headroom"), "GB", "DXGI", 2, [](F32& out)
        {
            F64 used, budget;
            if (!queryVram(used, budget)) { return false; }
            out = (F32)std::max(0.0, budget - used);
            return true;
        });
    }

    // [S24] refreshes the ceilings drawn on memory graphs; called with each sample
    void refreshBudgets()
    {
        for (Def& d : sDefs)
        {
            if (d.meta.id == "vram")
            {
                F64 used, budget;
                d.meta.budget = queryVram(used, budget) ? (F32)budget : 0.f;
            }
            else if (d.meta.id == "kvram" && KVRAMCache::instanceExists())
            {
                d.meta.budget = (F32)((F64)KVRAMCache::getInstance()->getConfig().ram_budget_bytes / (1024.0 * 1024.0));
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | SAMPLING                                                                 |
// +--------------------------------------------------------------------------+

// [S24] allocates the ring and resolves the series
void KVStats::activate()
{
    if (sActive)
    {
        return;
    }
    buildSeries();
    sData.assign(sDefs.size(), std::vector<F32>(kCapacity, kNaN));
    sTime.assign(kCapacity, 0.0);
    sLast.assign(sDefs.size(), kNaN);
    sHead = sCount = 0;
    sHitches.clear();
    sSumDt = sMaxDt = 0.0;
    sFrames = 0;
    sIntervalFps = sIntervalMeanMs = sIntervalMaxMs = 0.0;
    sFramesForTrace = 1;
    sMedianMs = 16.7;
    sLastSample = sLastFrame = LLTimer::getElapsedSeconds();
    sActive = true;
}

// [S24] frees everything
void KVStats::deactivate()
{
    sActive = false;
    sDefs.clear();
    sData.clear();
    sData.shrink_to_fit();
    sTime.clear();
    sTime.shrink_to_fit();
    sLast.clear();
    sHitches.clear();
    sHead = sCount = 0;
}

bool KVStats::active()
{
    return sActive;
}

// [S24] counts this frame, and closes the sample interval when a tenth of a second has passed
void KVStats::onFrame()
{
    if (!sActive)
    {
        return;
    }

    const F64 now = LLTimer::getElapsedSeconds();
    const F64 dt = now - sLastFrame;
    sLastFrame = now;
    if (dt > 0.0 && dt < 5.0)
    {
        sSumDt += dt;
        sMaxDt = std::max(sMaxDt, dt);
        ++sFrames;

        // slow running estimate of a typical frame, so a hitch is judged against the scene's own pace
        sMedianMs += ((dt * 1000.0) - sMedianMs) * 0.01;
        if (dt > kHitchFloorSeconds && dt * 1000.0 > sMedianMs * 3.0 && now - sLastHitch >= kHitchMinGapSeconds)
        {
            sLastHitch = now;
            if (sHitches.size() >= kMaxHitches) { sHitches.erase(sHitches.begin()); }
            KVStats::Event e;
            e.time = now;
            sHitches.push_back(e);
        }
    }

    if (now - sLastSample < 1.0 / kHz)
    {
        return;
    }

    // close the interval
    sIntervalFps = sSumDt > 0.0 ? (F64)sFrames / sSumDt : 0.0;
    sIntervalMeanMs = sFrames > 0 ? (sSumDt / (F64)sFrames) * 1000.0 : 0.0;
    sIntervalMaxMs = sMaxDt * 1000.0;
    sFramesForTrace = std::clamp((S32)sFrames, 1, 100);

    refreshBudgets();

    const U32 slot = sHead;
    sTime[slot] = now;
    for (size_t i = 0; i < sDefs.size(); ++i)
    {
        F32 v = kNaN;
        const bool ok = sDefs[i].sample && sDefs[i].sample(v) && std::isfinite(v);
        sData[i][slot] = ok ? v : kNaN;
        sLast[i] = ok ? v : kNaN;
    }
    sHead = (sHead + 1) % kCapacity;
    sCount = std::min(sCount + 1, kCapacity);

    sLastSample = now;
    sSumDt = 0.0;
    sMaxDt = 0.0;
    sFrames = 0;
}

U32 KVStats::seriesCount()
{
    return (U32)sDefs.size();
}

const KVStatSeries& KVStats::series(U32 index)
{
    return sDefs[index].meta;
}

U32 KVStats::sampleCount()
{
    return sCount;
}

F32 KVStats::value(U32 seriesIndex, U32 sampleIndex)
{
    if (seriesIndex >= sData.size() || sampleIndex >= sCount)
    {
        return kNaN;
    }
    const U32 slot = (sHead + kCapacity - sCount + sampleIndex) % kCapacity;
    return sData[seriesIndex][slot];
}

F64 KVStats::time(U32 sampleIndex)
{
    if (sampleIndex >= sCount)
    {
        return 0.0;
    }
    return sTime[(sHead + kCapacity - sCount + sampleIndex) % kCapacity];
}

F32 KVStats::latest(U32 seriesIndex)
{
    return seriesIndex < sLast.size() ? sLast[seriesIndex] : kNaN;
}

F64 KVStats::sinceLastSample()
{
    return sActive ? (F64)LLTimer::getElapsedSeconds() - sLastSample : 0.0;
}

const std::vector<KVStats::Event>& KVStats::hitches()
{
    return sHitches;
}

int KVStats::indexOf(const std::string& id)
{
    for (size_t i = 0; i < sDefs.size(); ++i)
    {
        if (sDefs[i].meta.id == id) { return (int)i; }
    }
    return -1;
}
