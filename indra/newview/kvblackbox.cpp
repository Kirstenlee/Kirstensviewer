/**
 * @file kvblackbox.cpp
 * @brief KVblackbox - frame flight recorder with automatic hitch capture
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

#include "kvblackbox.h"

#include "DXGpuTimer.h"
#include "DXShader.h"
#include "llappviewer.h"
#include "llfasttimer.h"
#include "llfile.h"
#include "llfloaterreg.h"
#include "llimageworker.h"
#include "llnotificationsutil.h"
#include "lldir.h"
#include "lltexturefetch.h"
#include "lltimer.h"
#include "lltrace.h"
#include "lltracerecording.h"
#include "llviewercontrol.h"
#include "llviewerobjectlist.h"
#include "llviewerstats.h"
#include "workqueue.h"

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <memory>
#include <vector>

// +--------------------------------------------------------------------------+
// | KVblackbox - frame flight recorder                                       |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | RECORDING | GPU RESULTS | HITCHES | SETTLE CLOCK   |
// |               CONSOLE REPORTS | FLOATER FEEDS | CSV DUMP                 |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE - ring, rolling window and snapshots                               |
// +--------------------------------------------------------------------------+

bool KVBlackbox::sActive = false;

namespace
{
    constexpr U32 kRingFrames = 4096;          // about 70 s at 60 fps
    constexpr U32 kMaxPhases = 21;             // FTM_FRAME children tracked per frame
    constexpr U32 kGpuPasses = 5;              // shadows, geometry, lighting, post, UI/HUD
    constexpr U32 kCounters = 8;               // per-frame work counters, see kCounterDefs
    constexpr U32 kWindowFrames = 120;         // rolling median window and snapshot lead-in
    constexpr U32 kMinFramesForDetect = 60;    // no hitch calls before the median means something
    constexpr U32 kMinGpuSamples = 20;         // GPU medians need this many frames with a GPU time
    constexpr U32 kResolveEveryFrames = 120;   // the timer tree needs processTimes() running to build
    constexpr U32 kMaxHitches = 16;            // snapshots kept in memory
    constexpr U32 kGpuWaitFrames = 20;         // a hitch waits this long for its GPU result
    constexpr U32 kGpuPollsPerFrame = 4;       // completed GPU frames drained per CPU frame
    constexpr F64 kHitchMinGapSeconds = 2.0;   // one snapshot per burst
    constexpr F64 kToastMinGapSeconds = 10.0;  // and at most one toast per this many seconds
    constexpr U32 kMaxEvents = 16;             // marked events kept
    constexpr F64 kSettleHoldSeconds = 3.0;    // the queues must stay quiet this long to count as settled
    constexpr F64 kSettleTimeoutSeconds = 120.0; // give up watching an event after this long
    constexpr F32 kSettleDecodeQueue = 2.f;    // quiet: texture decode backlog at or below this
    constexpr F32 kSettleFetchQueue = 10.f;    // quiet: texture fetch requests at or below this

    const char* const kGpuPassNames[kGpuPasses] = { "shadows", "geometry", "lighting", "post", "UI/HUD" };

    // [S24] the per-frame work counters. Event counters are what happened during the frame; queue counters are the
    // backlog at the end of it. A counter takes part in a verdict when the hitch frame exceeds the window median by
    // at least min_excess (queues must also be at least 1.5x the median); report=false keeps it CSV-only context.
    enum Counter : U32
    {
        C_KTRIS,            // thousand triangles drawn
        C_NEW_OBJECTS,      // objects created
        C_OBJECT_KB,        // object update data received
        C_SHADERS,          // shader compiles that ran
        C_SHADER_MS,        // milliseconds spent compiling
        C_DECODE_Q,         // texture decode backlog
        C_FETCH_Q,          // texture fetch requests in flight
        C_OBJECTS           // objects in the world (context only)
    };

    struct CounterDef
    {
        const char* csv;
        const char* label;
        F32 min_excess;
        bool queue;
        bool report;
    };

    const CounterDef kCounterDefs[kCounters] =
    {
        { "ktris",          "triangles (k)",            300.f, false, true  },
        { "new_objects",    "new objects",              25.f,  false, true  },
        { "object_kb",      "object update data (KB)",  100.f, false, true  },
        { "shader_compiles","shader compiles",          1.f,   false, true  },
        { "shader_ms",      "shader compile ms",        4.f,   false, true  },
        { "decode_queue",   "texture decode backlog",   30.f,  true,  true  },
        { "fetch_queue",    "texture fetch backlog",    50.f,  true,  true  },
        { "objects",        "objects in world",         0.f,   false, false },
    };

    // [S24] one frame, fixed 160 bytes. gpu_ms stays -1 until the (2-3 frames late) GPU result is paired in.
    struct FrameRecord
    {
        U32 frame = 0;
        U32 gpu_index = 0;      // DXGpuTimer frame index, 0 when the frame had no GPU timing
        F32 wall_ms = 0.f;      // interval since the previous frame, including sleep and vsync
        F32 cpu_ms = 0.f;       // FTM_FRAME total
        F32 self_ms = 0.f;      // FTM_FRAME self time, i.e. not inside any child timer
        F32 gpu_ms = -1.f;      // whole-frame GPU time
        F32 gpu_pass_ms[kGpuPasses] = {};
        F32 phase_ms[kMaxPhases] = {};
        F32 ctr[kCounters] = {};
    };
    static_assert(sizeof(FrameRecord) == 160, "FrameRecord must stay 160 bytes");

    // [S24] a frozen hitch: the frames leading up to it, the hitch frame last, and the verdict
    struct Hitch
    {
        U32 frame = 0;
        U32 gpu_index = 0;
        U32 age_frames = 0;
        bool gpu_pending = false;   // verdict is provisional until the GPU result arrives or the wait expires
        F64 time = 0.0;
        F32 wall_ms = 0.f;
        F32 median_ms = 0.f;
        std::string verdict;
        std::vector<FrameRecord> window;
    };

    // [S24] one marked event and its settle watch
    struct EventRec
    {
        std::string name;
        U32 frame = 0;
        F64 start = 0.0;
        F64 quiet_since = -1.0;     // when the queues last went quiet, -1 while busy
        bool done = false;
        bool settled = false;
        bool timed_out = false;
        F32 settle_s = 0.f;
        F32 peak_decode = 0.f;
        F32 peak_fetch = 0.f;
        U32 shader_compiles = 0;
    };

    // [S24] everything the recorder owns; exists only while recording
    struct State
    {
        std::vector<FrameRecord> ring;
        U32 head = 0;                                   // next slot to write
        U32 count = 0;                                  // valid records, up to kRingFrames
        F64 last_time = 0.0;
        F64 last_hitch_time = -1000.0;
        F64 last_toast_time = -1000.0;
        U32 prev_compiles = 0;                          // DXShader compile totals at the previous frame
        U64 prev_compile_us = 0;
        bool prev_hitch = false;
        U32 frames_since_enable = 0;
        std::vector<LLTrace::BlockTimerStatHandle*> phases;
        std::vector<std::string> phase_names;
        std::vector<Hitch> hitches;
        std::vector<EventRec> events;                   // oldest first
        U32 total_hitches = 0;
        U32 hitch_revision = 0;                         // bumped when the hitch list or a verdict changes
    };

    std::unique_ptr<State> sState;

    // [S24] i-th most recent record, 0 = newest
    const FrameRecord& recent(const State& s, U32 i)
    {
        return s.ring[(s.head + kRingFrames - 1 - i) % kRingFrames];
    }

    FrameRecord& recentMut(State& s, U32 i)
    {
        return s.ring[(s.head + kRingFrames - 1 - i) % kRingFrames];
    }

    // [S24] median of the selected field over the first `count` records (a copy is partially sorted);
    // records for which `use` is false are skipped
    template <typename Field, typename Use>
    F32 medianOf(const std::vector<FrameRecord>& recs, size_t count, Field field, Use use, U32* used = nullptr)
    {
        std::vector<F32> v;
        v.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            if (use(recs[i]))
            {
                v.push_back(field(recs[i]));
            }
        }
        if (used)
        {
            *used = (U32)v.size();
        }
        if (v.empty())
        {
            return 0.f;
        }
        std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
        return v[v.size() / 2];
    }

    template <typename Field>
    F32 medianOf(const std::vector<FrameRecord>& recs, size_t count, Field field)
    {
        return medianOf(recs, count, field, [](const FrameRecord&) { return true; });
    }
}

// +--------------------------------------------------------------------------+
// | RECORDING - enable/disable, per-frame capture                            |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] binds the phase list to FTM_FRAME's children; the tree only exists once processTimes() has run for a while
    void resolvePhases(State& s)
    {
        std::vector<LLTrace::BlockTimerStatHandle*>& children = FTM_FRAME.getChildren();
        s.phases.clear();
        s.phase_names.clear();
        for (LLTrace::BlockTimerStatHandle* child : children)
        {
            if (s.phases.size() >= kMaxPhases)
            {
                break;
            }
            s.phases.push_back(child);
            s.phase_names.push_back(child->getName());
        }
    }

    std::string buildVerdict(const State& s, const std::vector<FrameRecord>& window, bool provisional);
    void applyGpu(State& s, const DXGpuFrame& g);
    void detectHitch(State& s);
    void announceHitch(State& s, const Hitch& h);
    void updateSettle(State& s, const FrameRecord& r, F64 now);
}

// [S24] allocates the ring and starts GPU timing on enable; frees everything on disable
void KVBlackbox::setEnabled(bool enabled)
{
    if (enabled == sActive)
    {
        return;
    }
    if (enabled)
    {
        sState = std::make_unique<State>();
        sState->ring.assign(kRingFrames, FrameRecord());
        sState->prev_compiles = DXShader::sCompileCount.load(std::memory_order_relaxed);
        sState->prev_compile_us = DXShader::sCompileMicros.load(std::memory_order_relaxed);
    }
    else
    {
        sState.reset();
    }
    DXGpuTimer::setActive(enabled);
    sActive = enabled;
}

// [S24] captures the frame that just completed: wall interval, FTM_FRAME total and self time, one value per phase,
// the tag that pairs it with its GPU frame; then drains finished GPU frames and checks for a hitch
void KVBlackbox::onFrame()
{
    State* s = sState.get();
    if (!s)
    {
        return;
    }

    const F64 now = LLTimer::getElapsedSeconds();
    if (s->last_time == 0.0)
    {
        s->last_time = now; // first frame has no interval yet
        return;
    }
    const F32 wall_ms = (F32)((now - s->last_time) * 1000.0);
    s->last_time = now;

    // the timer tree is only built while something calls processTimes(); the fast timer view does when it is open
    if (!LLFloaterReg::instanceVisible("block_timers"))
    {
        LLTrace::BlockTimer::processTimes();
    }
    ++s->frames_since_enable;
    if (s->phases.empty() && s->frames_since_enable % kResolveEveryFrames == 0)
    {
        resolvePhases(*s);
    }

    LLTrace::Recording& last = LLTrace::get_frame_recording().getLastRecording();
    FrameRecord& r = s->ring[s->head];
    r = FrameRecord();
    r.frame = LLFrameTimer::getFrameCount();
    r.gpu_index = DXGpuTimer::takeFrameTag();
    r.wall_ms = wall_ms;
    r.cpu_ms = (F32)(last.getSum(FTM_FRAME).value() * 1000.0);
    r.self_ms = (F32)(last.getSum(FTM_FRAME.selfTime()).value() * 1000.0);
    for (size_t i = 0; i < s->phases.size(); ++i)
    {
        r.phase_ms[i] = (F32)(last.getSum(*s->phases[i]).value() * 1000.0);
    }

    // work counters: stats the viewer already collects, the shader compile totals, and two queue lengths
    r.ctr[C_KTRIS] = (F32)last.getSum(LLStatViewer::TRIANGLES_DRAWN).value();
    r.ctr[C_NEW_OBJECTS] = (F32)last.getSum(LLStatViewer::NUM_NEW_OBJECTS);
    r.ctr[C_OBJECT_KB] = (F32)last.getSum(LLStatViewer::OBJECT_NETWORK_DATA_RECEIVED).value();
    const U32 compiles = DXShader::sCompileCount.load(std::memory_order_relaxed);
    const U64 compile_us = DXShader::sCompileMicros.load(std::memory_order_relaxed);
    r.ctr[C_SHADERS] = (F32)(compiles - s->prev_compiles);
    r.ctr[C_SHADER_MS] = (F32)((F64)(compile_us - s->prev_compile_us) / 1000.0);
    s->prev_compiles = compiles;
    s->prev_compile_us = compile_us;
    if (LLImageDecodeThread* decode = LLAppViewer::getImageDecodeThread())
    {
        r.ctr[C_DECODE_Q] = (F32)decode->getPending();
    }
    if (LLTextureFetch* fetch = LLAppViewer::getTextureFetch())
    {
        r.ctr[C_FETCH_Q] = (F32)fetch->getNumRequests();
    }
    r.ctr[C_OBJECTS] = (F32)gObjectList.getNumObjects();
    updateSettle(*s, r, now);

    s->head = (s->head + 1) % kRingFrames;
    if (s->count < kRingFrames)
    {
        ++s->count;
    }

    DXGpuFrame g;
    for (U32 n = 0; n < kGpuPollsPerFrame && DXGpuTimer::poll(g); ++n)
    {
        applyGpu(*s, g);
    }

    detectHitch(*s);

    // a hitch that never gets a GPU result is finalized from the CPU side
    for (Hitch& h : s->hitches)
    {
        if (h.gpu_pending && ++h.age_frames > kGpuWaitFrames)
        {
            h.gpu_pending = false;
            h.verdict = buildVerdict(*s, h.window, false);
            ++s->hitch_revision;
            announceHitch(*s, h);
        }
    }
}

// [S24] drops recorded frames and hitches, keeps recording
void KVBlackbox::clear()
{
    State* s = sState.get();
    if (!s)
    {
        return;
    }
    s->head = 0;
    s->count = 0;
    s->prev_hitch = false;
    s->hitches.clear();
    s->events.clear();
    s->total_hitches = 0;
    ++s->hitch_revision;
}

// +--------------------------------------------------------------------------+
// | GPU RESULTS - pairing late GPU frames with their CPU records             |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] copies a GPU frame's timings into a record
    void fillGpu(FrameRecord& r, const DXGpuFrame& g)
    {
        if (!g.valid)
        {
            return;
        }
        r.gpu_ms = g.total_ms;
        for (U32 p = 0; p < kGpuPasses; ++p)
        {
            r.gpu_pass_ms[p] = g.pass_ms[p + 1];
        }
    }

    // [S24] pairs a finished GPU frame with the ring record and any pending hitch that carry its tag
    void applyGpu(State& s, const DXGpuFrame& g)
    {
        const U32 scan = std::min<U32>(s.count, 16);
        for (U32 i = 0; i < scan; ++i)
        {
            FrameRecord& r = recentMut(s, i);
            if (r.gpu_index == g.index)
            {
                fillGpu(r, g);
                break;
            }
        }
        for (Hitch& h : s.hitches)
        {
            if (h.gpu_pending && h.gpu_index == g.index)
            {
                fillGpu(h.window.back(), g);
                h.gpu_pending = false;
                h.verdict = buildVerdict(s, h.window, false);
                ++s.hitch_revision;
                announceHitch(s, h);
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | HITCHES - detection, snapshot and verdict                                |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] appends the work counters that jumped on the hitch frame, strongest first (at most three)
    void appendAttribution(std::string& out, const std::vector<FrameRecord>& window)
    {
        const FrameRecord& h = window.back();
        const size_t lead = window.size() - 1;

        struct Hit { F32 score; U32 idx; F32 excess; };
        std::vector<Hit> hits;
        for (U32 c = 0; c < kCounters; ++c)
        {
            const CounterDef& def = kCounterDefs[c];
            if (!def.report)
            {
                continue;
            }
            const F32 med = medianOf(window, lead, [c](const FrameRecord& r) { return r.ctr[c]; });
            const F32 excess = h.ctr[c] - med;
            if (excess >= def.min_excess && (!def.queue || h.ctr[c] >= 1.5f * med))
            {
                hits.push_back({ excess / def.min_excess, c, excess });
            }
        }
        if (hits.empty())
        {
            return;
        }
        std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });

        out += " | with:";
        char buf[96];
        for (size_t k = 0; k < hits.size() && k < 3; ++k)
        {
            snprintf(buf, sizeof(buf), "%s %s +%.0f", k ? "," : "", kCounterDefs[hits[k].idx].label, hits[k].excess);
            out += buf;
        }
    }

    // [S24] one-line cause: the GPU passes or CPU phases that grew, or that the time went outside both
    std::string buildVerdict(const State& s, const std::vector<FrameRecord>& window, bool provisional)
    {
        const FrameRecord& h = window.back();
        const size_t lead = window.size() - 1;

        const F32 med_wall = medianOf(window, lead, [](const FrameRecord& r) { return r.wall_ms; });
        const F32 med_cpu = medianOf(window, lead, [](const FrameRecord& r) { return r.cpu_ms; });
        const F32 med_self = medianOf(window, lead, [](const FrameRecord& r) { return r.self_ms; });
        const F32 wall_x = h.wall_ms - med_wall;
        const F32 cpu_x = h.cpu_ms - med_cpu;

        U32 gpu_samples = 0;
        const F32 med_gpu = medianOf(window, lead, [](const FrameRecord& r) { return r.gpu_ms; },
            [](const FrameRecord& r) { return r.gpu_ms >= 0.f; }, &gpu_samples);
        const bool have_gpu = h.gpu_ms >= 0.f && gpu_samples >= kMinGpuSamples;
        const F32 gpu_x = have_gpu ? h.gpu_ms - med_gpu : 0.f;

        char buf[200];
        std::string out;

        if (have_gpu && gpu_x >= 0.5f * wall_x && gpu_x >= cpu_x)
        {
            struct Excess { F32 ms; size_t idx; };
            std::vector<Excess> ex;
            for (U32 p = 0; p < kGpuPasses; ++p)
            {
                const F32 med = medianOf(window, lead, [p](const FrameRecord& r) { return r.gpu_pass_ms[p]; },
                    [](const FrameRecord& r) { return r.gpu_ms >= 0.f; });
                const F32 x = h.gpu_pass_ms[p] - med;
                if (x >= 0.5f)
                {
                    ex.push_back({ x, p });
                }
            }
            std::sort(ex.begin(), ex.end(), [](const Excess& a, const Excess& b) { return a.ms > b.ms; });

            snprintf(buf, sizeof(buf), "GPU +%.0f ms of +%.0f ms wall:", gpu_x, wall_x);
            out = buf;
            for (size_t k = 0; k < ex.size() && k < 3; ++k)
            {
                snprintf(buf, sizeof(buf), "%s %s +%.1f", k ? "," : "", kGpuPassNames[ex[k].idx], ex[k].ms);
                out += buf;
            }
            if (ex.empty())
            {
                out += " spread across passes";
            }
        }
        else if (cpu_x >= 0.5f * wall_x)
        {
            struct Excess { F32 ms; size_t idx; };
            std::vector<Excess> ex;
            for (size_t i = 0; i < s.phases.size(); ++i)
            {
                const F32 med = medianOf(window, lead, [i](const FrameRecord& r) { return r.phase_ms[i]; });
                const F32 x = h.phase_ms[i] - med;
                if (x >= 1.0f)
                {
                    ex.push_back({ x, i });
                }
            }
            std::sort(ex.begin(), ex.end(), [](const Excess& a, const Excess& b) { return a.ms > b.ms; });

            snprintf(buf, sizeof(buf), "CPU +%.0f ms of +%.0f ms wall:", cpu_x, wall_x);
            out = buf;
            for (size_t k = 0; k < ex.size() && k < 3; ++k)
            {
                snprintf(buf, sizeof(buf), "%s %s +%.0f", k ? "," : "", s.phase_names[ex[k].idx].c_str(), ex[k].ms);
                out += buf;
            }
            if (ex.empty())
            {
                snprintf(buf, sizeof(buf), " no child phase grew (frame self time +%.0f ms)", h.self_ms - med_self);
                out += buf;
            }
        }
        else if (have_gpu)
        {
            snprintf(buf, sizeof(buf),
                "wall +%.0f ms but CPU only +%.0f and GPU only +%.0f: waiting outside both (present/vsync, frame limiter or a stall)",
                wall_x, cpu_x, gpu_x);
            out = buf;
        }
        else
        {
            snprintf(buf, sizeof(buf),
                "wall +%.0f ms but CPU only +%.0f ms: blocked outside the timed CPU phases (present/vsync, GPU wait or a stall)",
                wall_x, cpu_x);
            out = buf;
        }

        appendAttribution(out, window);

        if (provisional)
        {
            out += " [GPU pending]";
        }
        return out;
    }

    // [S24] one toast per hitch when KVBlackboxHitchToast is on, at most one every kToastMinGapSeconds
    void announceHitch(State& s, const Hitch& h)
    {
        if (!gSavedSettings.getBOOL("KVBlackboxHitchToast"))
        {
            return;
        }
        const F64 now = LLTimer::getElapsedSeconds();
        if (now - s.last_toast_time < kToastMinGapSeconds)
        {
            return;
        }
        s.last_toast_time = now;

        LLSD args;
        args["FRAME"] = std::to_string(h.frame);
        args["MS"] = llformat("%.0f", h.wall_ms);
        args["VERDICT"] = h.verdict;
        LLNotificationsUtil::add("KVBlackboxHitch", args);
    }

    // [S24] flags the newest frame when it is far above the rolling median and freezes a snapshot (rate limited)
    void detectHitch(State& s)
    {
        if (s.count < kMinFramesForDetect)
        {
            return;
        }

        // median wall time of the frames before the newest, on the stack: this runs every frame
        const U32 lead = std::min(s.count - 1, kWindowFrames);
        F32 w[kWindowFrames];
        for (U32 i = 0; i < lead; ++i)
        {
            w[i] = recent(s, i + 1).wall_ms;
        }
        std::nth_element(w, w + lead / 2, w + lead);
        const F32 median = w[lead / 2];

        const FrameRecord& cur = recent(s, 0);
        const F32 floor_ms = gSavedSettings.getF32("KVBlackboxHitchFloorMs");
        const F32 mult = gSavedSettings.getF32("KVBlackboxHitchMultiplier");
        const bool hitch = cur.wall_ms > std::max(floor_ms, mult * median);

        if (hitch && !s.prev_hitch && s.last_time - s.last_hitch_time >= kHitchMinGapSeconds)
        {
            // only now is the full window (oldest first, the hitch frame last) built
            std::vector<FrameRecord> window;
            window.reserve(lead + 1);
            for (U32 i = lead; i >= 1; --i)
            {
                window.push_back(recent(s, i));
            }
            window.push_back(cur);

            Hitch h;
            h.frame = cur.frame;
            h.gpu_index = cur.gpu_index;
            h.gpu_pending = cur.gpu_index != 0;
            h.time = s.last_time;
            h.wall_ms = cur.wall_ms;
            h.median_ms = median;
            h.verdict = buildVerdict(s, window, h.gpu_pending);
            h.window = std::move(window);
            if (s.hitches.size() >= kMaxHitches)
            {
                s.hitches.erase(s.hitches.begin());
            }
            s.hitches.push_back(std::move(h));
            ++s.total_hitches;
            ++s.hitch_revision;
            s.last_hitch_time = s.last_time;
            if (!s.hitches.back().gpu_pending)
            {
                announceHitch(s, s.hitches.back()); // no GPU result to wait for: the verdict is already final
            }
        }
        s.prev_hitch = hitch;
    }
}

// +--------------------------------------------------------------------------+
// | SETTLE CLOCK - how long the scene takes to go quiet after an event       |
// +--------------------------------------------------------------------------+

// [S24] starts watching: an event that arrives while the previous one is still settling is folded into it
void KVBlackbox::markEventImpl(const char* name)
{
    State* s = sState.get();
    if (!s)
    {
        return;
    }
    if (!s->events.empty() && !s->events.back().done)
    {
        EventRec& e = s->events.back();
        if (e.name.find(name) == std::string::npos)
        {
            e.name += " + ";
            e.name += name;
        }
        e.quiet_since = -1.0;
        return;
    }
    if (s->events.size() >= kMaxEvents)
    {
        s->events.erase(s->events.begin());
    }
    EventRec e;
    e.name = name;
    e.frame = LLFrameTimer::getFrameCount();
    e.start = LLTimer::getElapsedSeconds();
    s->events.push_back(std::move(e));
}

namespace
{
    // [S24] per frame while an event is open: peaks, compile count, and the quiet test (queues low, no compile running)
    void updateSettle(State& s, const FrameRecord& r, F64 now)
    {
        if (s.events.empty())
        {
            return;
        }
        EventRec& e = s.events.back();
        if (e.done)
        {
            return;
        }

        e.peak_decode = std::max(e.peak_decode, r.ctr[C_DECODE_Q]);
        e.peak_fetch = std::max(e.peak_fetch, r.ctr[C_FETCH_Q]);
        e.shader_compiles += (U32)r.ctr[C_SHADERS];

        const bool quiet = r.ctr[C_DECODE_Q] <= kSettleDecodeQueue && r.ctr[C_FETCH_Q] <= kSettleFetchQueue
            && r.ctr[C_SHADERS] == 0.f;
        if (!quiet)
        {
            e.quiet_since = -1.0;
        }
        else
        {
            if (e.quiet_since < 0.0)
            {
                e.quiet_since = now;
            }
            if (now - e.quiet_since >= kSettleHoldSeconds)
            {
                e.done = true;
                e.settled = true;
                e.settle_s = (F32)(e.quiet_since - e.start);
            }
        }
        if (!e.done && now - e.start >= kSettleTimeoutSeconds)
        {
            e.done = true;
            e.timed_out = true;
            e.settle_s = (F32)(now - e.start);
        }
    }
}

// [S24] marked events, newest first; an open event reports its elapsed time so far
void KVBlackbox::eventList(std::vector<KVBlackboxEvent>& out)
{
    out.clear();
    const State* s = sState.get();
    if (!s)
    {
        return;
    }
    const F64 now = LLTimer::getElapsedSeconds();
    for (size_t i = s->events.size(); i-- > 0;)
    {
        const EventRec& e = s->events[i];
        KVBlackboxEvent ev;
        ev.name = e.name;
        ev.age_s = (F32)(now - e.start);
        ev.settled = e.settled;
        ev.timed_out = e.timed_out;
        ev.settle_s = e.done ? e.settle_s : ev.age_s;
        ev.peak_decode = e.peak_decode;
        ev.peak_fetch = e.peak_fetch;
        ev.shader_compiles = e.shader_compiles;
        out.push_back(std::move(ev));
    }
}

// [S24] the events as console text
std::string KVBlackbox::events()
{
    if (!sState)
    {
        return "Blackbox is OFF.\n";
    }
    std::vector<KVBlackboxEvent> list;
    eventList(list);
    if (list.empty())
    {
        return "No events marked yet (teleport, region change, outfit change, graphics change, login).\n";
    }
    std::string out = "Events, newest first:\n";
    char buf[256];
    for (const KVBlackboxEvent& e : list)
    {
        if (e.settled)
        {
            snprintf(buf, sizeof(buf), "  %s (%.0f s ago): settled in %.1f s, peak decode %.0f, fetch %.0f, %u shader compiles\n",
                e.name.c_str(), e.age_s, e.settle_s, e.peak_decode, e.peak_fetch, e.shader_compiles);
        }
        else if (e.timed_out)
        {
            snprintf(buf, sizeof(buf), "  %s (%.0f s ago): still busy after %.0f s, peak decode %.0f, fetch %.0f, %u shader compiles\n",
                e.name.c_str(), e.age_s, e.settle_s, e.peak_decode, e.peak_fetch, e.shader_compiles);
        }
        else
        {
            snprintf(buf, sizeof(buf), "  %s (%.0f s ago): settling... peak decode %.0f, fetch %.0f, %u shader compiles so far\n",
                e.name.c_str(), e.age_s, e.peak_decode, e.peak_fetch, e.shader_compiles);
        }
        out += buf;
    }
    return out;
}

// +--------------------------------------------------------------------------+
// | CONSOLE REPORTS                                                          |
// +--------------------------------------------------------------------------+

// [S24] state, rolling median frame times and the latest hitches
std::string KVBlackbox::status()
{
    const State* s = sState.get();
    if (!s)
    {
        return "Blackbox is OFF. Use: blackbox on\n";
    }

    std::string out = "Blackbox is ON.\n";
    char buf[256];
    snprintf(buf, sizeof(buf), "  frames recorded: %u of %u, phases resolved: %u, hitches: %u\n",
        s->count, kRingFrames, (U32)s->phases.size(), s->total_hitches);
    out += buf;
    if (s->count > 0)
    {
        const U32 n = std::min(s->count, kWindowFrames);
        std::vector<FrameRecord> recs;
        for (U32 i = 0; i < n; ++i)
        {
            recs.push_back(recent(*s, i));
        }
        U32 gpu_n = 0;
        const F32 gpu = medianOf(recs, n, [](const FrameRecord& r) { return r.gpu_ms; },
            [](const FrameRecord& r) { return r.gpu_ms >= 0.f; }, &gpu_n);
        snprintf(buf, sizeof(buf), "  median frame (last %u): wall %.1f ms, CPU %.1f ms, ", n,
            medianOf(recs, n, [](const FrameRecord& r) { return r.wall_ms; }),
            medianOf(recs, n, [](const FrameRecord& r) { return r.cpu_ms; }));
        out += buf;
        if (gpu_n > 0)
        {
            snprintf(buf, sizeof(buf), "GPU %.1f ms (%u frames timed)\n", gpu, gpu_n);
        }
        else
        {
            snprintf(buf, sizeof(buf), "GPU n/a (no results yet)\n");
        }
        out += buf;
    }
    if (s->count > 0)
    {
        const FrameRecord& now = recent(*s, 0);
        snprintf(buf, sizeof(buf), "  now: texture decode backlog %.0f, fetch requests %.0f, objects %.0f, triangles %.0fk\n",
            now.ctr[C_DECODE_Q], now.ctr[C_FETCH_Q], now.ctr[C_OBJECTS], now.ctr[C_KTRIS]);
        out += buf;
    }
    if (!s->events.empty())
    {
        const EventRec& e = s->events.back();
        if (e.settled)
        {
            snprintf(buf, sizeof(buf), "  last event: %s - settled in %.1f s\n", e.name.c_str(), e.settle_s);
        }
        else if (e.timed_out)
        {
            snprintf(buf, sizeof(buf), "  last event: %s - still busy after %.0f s\n", e.name.c_str(), e.settle_s);
        }
        else
        {
            snprintf(buf, sizeof(buf), "  last event: %s - settling...\n", e.name.c_str());
        }
        out += buf;
    }
    for (size_t i = s->hitches.size(); i-- > 0 && i + 8 >= s->hitches.size();)
    {
        const Hitch& h = s->hitches[i];
        snprintf(buf, sizeof(buf), "  hitch frame %u: %.0f ms (median %.0f) - ", h.frame, h.wall_ms, h.median_ms);
        out += buf;
        out += h.verdict;
        out += "\n";
    }
    return out;
}

// [S24] the resolved phase timers, or why none are resolved yet
std::string KVBlackbox::phaseList()
{
    const State* s = sState.get();
    if (!s)
    {
        return "Blackbox is OFF.\n";
    }
    if (s->phase_names.empty())
    {
        return "No phases resolved yet - the timer tree builds after about two seconds of recording.\n";
    }
    std::string out = "CPU phases (children of the Frame timer):\n";
    for (const std::string& n : s->phase_names)
    {
        out += "  " + n + "\n";
    }
    out += "GPU passes: shadows, geometry, lighting, post, UI/HUD\n";
    return out;
}

// +--------------------------------------------------------------------------+
// | FLOATER FEEDS - copies for the graphical front end                       |
// +--------------------------------------------------------------------------+

// [S24] the newest max_frames frames, oldest first, with hitch frames flagged
U32 KVBlackbox::graph(std::vector<KVBlackboxSample>& out, U32 max_frames)
{
    out.clear();
    const State* s = sState.get();
    if (!s || s->count == 0)
    {
        return 0;
    }
    const U32 n = std::min(s->count, max_frames);
    out.reserve(n);
    std::vector<bool> event_marked(s->events.size(), false);
    for (U32 i = n; i-- > 0;)
    {
        const FrameRecord& r = recent(*s, i);
        KVBlackboxSample smp;
        for (size_t e = 0; e < s->events.size(); ++e)
        {
            if (!event_marked[e] && r.frame >= s->events[e].frame)
            {
                event_marked[e] = true;
                smp.event = true;
            }
        }
        smp.wall_ms = r.wall_ms;
        smp.cpu_ms = r.cpu_ms;
        smp.gpu_ms = r.gpu_ms;
        for (const Hitch& h : s->hitches)
        {
            if (h.frame == r.frame)
            {
                smp.hitch = true;
                break;
            }
        }
        out.push_back(smp);
    }
    return n;
}

// [S24] frozen hitches, newest first
void KVBlackbox::hitchList(std::vector<KVBlackboxHitchInfo>& out)
{
    out.clear();
    const State* s = sState.get();
    if (!s)
    {
        return;
    }
    const F64 now = LLTimer::getElapsedSeconds();
    for (size_t i = s->hitches.size(); i-- > 0;)
    {
        const Hitch& h = s->hitches[i];
        KVBlackboxHitchInfo info;
        info.frame = h.frame;
        info.age_s = (F32)(now - h.time);
        info.wall_ms = h.wall_ms;
        info.median_ms = h.median_ms;
        info.verdict = h.verdict;
        out.push_back(std::move(info));
    }
}

// [S24] list version, 0 while recording is off
U32 KVBlackbox::hitchRevision()
{
    const State* s = sState.get();
    return s ? s->hitch_revision : 0;
}

// [S24] short average so a single odd frame does not jump the graph; GPU lags the CPU by a few frames
bool KVBlackbox::latestFrame(F32& wall_ms, F32& cpu_ms, F32& gpu_ms)
{
    const State* s = sState.get();
    if (!s || s->count == 0)
    {
        return false;
    }
    const U32 n = std::min<U32>(s->count, 6);
    F32 wall = 0.f;
    F32 cpu = 0.f;
    for (U32 i = 0; i < n; ++i)
    {
        wall += recent(*s, i).wall_ms;
        cpu += recent(*s, i).cpu_ms;
    }
    wall_ms = wall / (F32)n;
    cpu_ms = cpu / (F32)n;

    gpu_ms = -1.f;
    F32 gpu = 0.f;
    U32 gpu_n = 0;
    const U32 scan = std::min<U32>(s->count, 16);
    for (U32 i = 0; i < scan && gpu_n < 6; ++i)
    {
        if (recent(*s, i).gpu_ms >= 0.f)
        {
            gpu += recent(*s, i).gpu_ms;
            ++gpu_n;
        }
    }
    if (gpu_n > 0)
    {
        gpu_ms = gpu / (F32)gpu_n;
    }
    return true;
}

// [S24] medians over the newest frames, the same window the console status uses
KVBlackboxSummary KVBlackbox::summary()
{
    KVBlackboxSummary out;
    const State* s = sState.get();
    if (!s)
    {
        return out;
    }
    out.active = true;
    out.frames = s->count;
    out.hitches = s->total_hitches;
    if (s->count == 0)
    {
        return out;
    }
    const U32 n = std::min(s->count, kWindowFrames);
    std::vector<FrameRecord> recs;
    recs.reserve(n);
    for (U32 i = 0; i < n; ++i)
    {
        recs.push_back(recent(*s, i));
    }
    out.wall_ms = medianOf(recs, n, [](const FrameRecord& r) { return r.wall_ms; });
    out.cpu_ms = medianOf(recs, n, [](const FrameRecord& r) { return r.cpu_ms; });
    U32 gpu_n = 0;
    const F32 gpu = medianOf(recs, n, [](const FrameRecord& r) { return r.gpu_ms; },
        [](const FrameRecord& r) { return r.gpu_ms >= 0.f; }, &gpu_n);
    out.gpu_ms = gpu_n > 0 ? gpu : -1.f;

    const FrameRecord& now = recs[0];
    out.decode_queue = now.ctr[C_DECODE_Q];
    out.fetch_queue = now.ctr[C_FETCH_Q];
    out.objects = now.ctr[C_OBJECTS];
    for (const FrameRecord& r : recs)
    {
        out.shader_compiles += (U32)r.ctr[C_SHADERS];
    }
    return out;
}

// +--------------------------------------------------------------------------+
// | CSV DUMP - copied on the main thread, written on a worker                |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] one hitch summary row
    struct HitchRow
    {
        U32 frame;
        F64 time;
        F32 wall_ms;
        F32 median_ms;
        std::string verdict;
    };

    // [S24] what the worker needs, copied so it never touches live recorder state
    struct DumpData
    {
        std::vector<FrameRecord> frames;
        std::vector<std::string> names;
        std::vector<HitchRow> hitches;
        std::string ring_path;
        std::string hitch_path;
    };

    // [S24] CSV-safe cell text
    std::string csvCell(std::string text)
    {
        std::replace(text.begin(), text.end(), ',', ';');
        std::replace(text.begin(), text.end(), '"', '\'');
        std::replace(text.begin(), text.end(), '\n', ' ');
        return text;
    }

    // [S24] worker body: the frame ring, then the hitch summaries
    void writeDump(const DumpData& d)
    {
        {
            llofstream out(d.ring_path);
            if (out)
            {
                out << "frame,wall_ms,cpu_ms,self_ms,gpu_ms";
                for (U32 p = 0; p < kGpuPasses; ++p)
                {
                    out << ",gpu_" << csvCell(kGpuPassNames[p]);
                }
                for (const std::string& n : d.names)
                {
                    out << "," << csvCell(n);
                }
                for (U32 c = 0; c < kCounters; ++c)
                {
                    out << "," << kCounterDefs[c].csv;
                }
                out << "\n" << std::fixed << std::setprecision(3);
                for (const FrameRecord& r : d.frames)
                {
                    out << r.frame << "," << r.wall_ms << "," << r.cpu_ms << "," << r.self_ms << "," << r.gpu_ms;
                    for (U32 p = 0; p < kGpuPasses; ++p)
                    {
                        out << "," << r.gpu_pass_ms[p];
                    }
                    for (size_t i = 0; i < d.names.size(); ++i)
                    {
                        out << "," << r.phase_ms[i];
                    }
                    for (U32 c = 0; c < kCounters; ++c)
                    {
                        out << "," << r.ctr[c];
                    }
                    out << "\n";
                }
            }
        }
        llofstream out(d.hitch_path);
        if (out)
        {
            out << "frame,time_s,wall_ms,median_ms,verdict\n" << std::fixed << std::setprecision(3);
            for (const HitchRow& h : d.hitches)
            {
                out << h.frame << "," << h.time << "," << h.wall_ms << "," << h.median_ms << "," << csvCell(h.verdict) << "\n";
            }
        }
    }
}

// [S24] copies the ring (oldest first) and the hitch summaries, then hands the file writing to the General work queue
std::string KVBlackbox::dump()
{
    const State* s = sState.get();
    if (!s)
    {
        return "Blackbox is OFF - nothing to dump.\n";
    }
    if (s->count == 0)
    {
        return "Nothing recorded yet.\n";
    }
    LL::WorkQueue::ptr_t queue = LL::WorkQueue::getInstance("General");
    if (!queue)
    {
        return "No worker queue available - dump skipped.\n";
    }

    auto data = std::make_shared<DumpData>();
    data->frames.reserve(s->count);
    for (U32 i = s->count; i-- > 0;)
    {
        data->frames.push_back(recent(*s, i));
    }
    data->names = s->phase_names;
    for (const Hitch& h : s->hitches)
    {
        data->hitches.push_back({ h.frame, h.time, h.wall_ms, h.median_ms, h.verdict });
    }

    char stamp[32];
    const std::time_t t = std::time(nullptr);
    std::tm tm_local;
    localtime_s(&tm_local, &t);
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &tm_local);
    data->ring_path = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, std::string("blackbox_") + stamp + ".csv");
    data->hitch_path = gDirUtilp->getExpandedFilename(LL_PATH_LOGS, std::string("blackbox_") + stamp + "_hitches.csv");

    queue->post([data]() { writeDump(*data); });

    return "Writing " + data->ring_path + " and " + data->hitch_path + "\n";
}
