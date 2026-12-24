/**
 * @file dxbc7uploadmanager.cpp
 * @brief Queue for BC7 compression and upload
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

#include "dxbc7uploadmanager.h"
#include "dxbc7compressor.h"
#include "dxbc7jobqueue.h"
#include "kvj2kgpu.h"
#include "DXImage.h"
#include "llimage.h"
#include "DXTexture.h"
#include "llapp.h"
#include "threadpool.h"
#include "llviewercontrol.h"
#include "llerror.h"
#include "llthread.h"

#include <algorithm>
#include <memory>
#include <unordered_map>

namespace
{
    // Small, dedicated pool - this is a background VRAM-optimization task,
    // not latency-critical, so it should never meaningfully compete with
    // LLImageDecodeThread's own much larger pool for CPU time.
    LL::ThreadPool& getPool()
    {
        static LL::ThreadPool sPool("BC7Compress", 2);
        static bool sStarted = false;
        if (!sStarted)
        {
            sPool.start();
            sStarted = true;
        }
        return sPool;
    }

    // [S24] source pixels allowed to wait for a worker; past this the smallest textures are left uncompressed
    constexpr size_t kMaxWaitingBytes = 512 * 1024 * 1024;

    // Leaked on purpose: workers may still be running during static destruction
    DXBC7JobQueue& getQueue()
    {
        static auto* sQueue = new DXBC7JobQueue(kMaxWaitingBytes);
        return *sQueue;
    }

    // S24 : MAIN THREAD ONLY. Maps a job id to the texture it was posted for, so the BC7Compress
    // workers only ever see plain data: an LLPointer copied or destroyed on a worker races the main
    // thread's ref()/unref(). Leaked on purpose so it is never torn down in static-destruction order.
    struct Pending
    {
        LLPointer<DXImage> tex;
        DXBC7JobQueue::JobPtr job; // only id, generation, size and the dead flag are read here
        U32 generation = 0;
        S32 width = 0;
        S32 height = 0;
    };

    std::unordered_map<U64, Pending>& getPending()
    {
        static auto* sPending = new std::unordered_map<U64, Pending>();
        return *sPending;
    }
    U64 sNextJobId = 0;

    // [S24] one job per image: a newer post replaces the older one
    std::unordered_map<const DXImage*, U64>& getLatest()
    {
        static auto* sLatest = new std::unordered_map<const DXImage*, U64>();
        return *sLatest;
    }

    void dropPending(U64 id)
    {
        auto& pending = getPending();
        auto it = pending.find(id);
        if (it != pending.end())
        {
            it->second.job->dead = true;
            getQueue().cancel(id); // frees the pixels if no worker has them yet
            getLatest().erase(it->second.tex.get()); // before the erase, which may release the image
            pending.erase(it);
        }
    }

    // [S24] drops jobs whose texture nothing else owns, or whose pixels are no longer the texture's
    void prunePending()
    {
        auto& pending = getPending();
        std::vector<U64> drop;
        for (const auto& kv : pending)
        {
            const Pending& p = kv.second;
            if (p.tex->getNumRefs() <= 1 // only this entry holds it
                || !p.tex->isUpgradeCurrent(p.generation, p.width, p.height))
            {
                drop.push_back(kv.first);
            }
        }
        for (U64 id : drop)
        {
            dropPending(id);
        }
    }

    void encodeJob(DXBC7JobQueue::Job& job, DXBC7JobQueue::Result& result);

    // [S24] worker: runs one waiting job, if there still is one
    void runNextJob()
    {
        if (!LLApp::isRunning()) // the condition on which the pool closes, then drains its queue before joining
        {
            getQueue().clear();
            return;
        }

        DXBC7JobQueue::JobPtr job = getQueue().take();
        if (!job)
        {
            return;
        }

        DXBC7JobQueue::Result result;
        result.jobId = job->id;
        result.generation = job->generation;

        try
        {
            encodeJob(*job, result);
        }
        catch (const std::exception&)
        {
            job->source = std::vector<uint8_t>();
            result.mipBytes.clear(); // an empty result lets update() release the pending entry
        }

        if (!job->dead && LLApp::isRunning())
        {
            getQueue().pushResult(std::move(result));
        }
    }

    // [S24] worker: fills result.mipBytes, or leaves it empty if the job cannot be done or was cancelled
    void encodeJob(DXBC7JobQueue::Job& job_ref, DXBC7JobQueue::Result& result)
    {
        DXBC7JobQueue::Job* job = &job_ref;
        const int width = job->width, height = job->height, components = job->components;

        // S24 : RGBA8 pixels for the compressor; anything else is repacked here on the worker
        std::vector<uint8_t> pixels;
        int w = width, h = height;
        if (job->gpu)
        {
            // S24 : the pixels are still in GPU memory. Every mip the decoder made but the last is compressed from
            // there with no CPU copy; the last one (small) is read back and the chain below continues from it.
            const KVJ2KGpuHold* hold = kvJ2KGpuHoldOf(job->gpu);
            const KVJ2KGpu::Result& gr = hold->result;
            for (uint32_t m = 0; m + 1 < gr.numMips; ++m)
            {
                if (job->dead || !LLApp::isRunning())
                {
                    result.mipBytes.clear();
                    return;
                }
                DXBC7Compressor::CompressedMip cm = DXBC7Compressor::encodeMipFromBuffer(gr.buffer, gr.offset[m], (int)gr.width[m], (int)gr.height[m]);
                if (cm.bytes.empty())
                {
                    // no mip made yet means a plain failure; otherwise compress the whole chain from the CPU copy below
                    result.mipBytes.clear();
                    result.mipWidths.clear();
                    result.mipHeights.clear();
                    break;
                }
                result.mipBytes.push_back(std::move(cm.bytes));
                result.mipWidths.push_back((int)gr.width[m]);
                result.mipHeights.push_back((int)gr.height[m]);
            }
            const uint32_t last = result.mipBytes.empty() ? 0 : (uint32_t)result.mipBytes.size();
            if (gr.numMips == 0 || last >= gr.numMips || !gKVJ2KGpu.readMip(gr, last, pixels))
            {
                result.mipBytes.clear();
                result.mipWidths.clear();
                result.mipHeights.clear();
                job->gpu.reset();
                return; // texture stays uncompressed
            }
            w = (int)gr.width[last];
            h = (int)gr.height[last];
            job->gpu.reset(); // the GPU copy is no longer needed
        }
        else if (components == 4)
        {
            pixels = std::move(job->source);
        }
        else if (!DXTexture::repackToRGBA8(job->source.data(), width, height, components, pixels))
        {
            return; // nothing to compress
        }
        job->source = std::vector<uint8_t>();

        const uint8_t* curPtr = pixels.data();
        std::vector<uint8_t> curBuf; // owns curPtr's data once past mip 0

        for (int mipIndex = 0; mipIndex < 17; ++mipIndex)
        {
            if (job->dead || !LLApp::isRunning())
            {
                result.mipBytes.clear();
                return; // cancelled: the pending entry is already gone
            }

            DXBC7Compressor::CompressedMip cm = DXBC7Compressor::encodeMip(curPtr, w, h);
            if (cm.bytes.empty())
            {
                // no usable OpenCL device, kernel build failure and the like: keep the texture as it is
                result.mipBytes.clear();
                result.mipWidths.clear();
                result.mipHeights.clear();
                return;
            }
            result.mipBytes.push_back(std::move(cm.bytes));
            result.mipWidths.push_back(w);
            result.mipHeights.push_back(h);

            // Matches LLImageDXT's own block-compressed mip floor
            // (checkMinWidthHeight(), llimagedxt.cpp) - stop at a 4x4
            // mip, the smallest a BC format can represent natively.
            if (w <= 4 && h <= 4)
            {
                break;
            }

            const int nw = std::max(4, w / 2);
            const int nh = std::max(4, h / 2);
            std::vector<uint8_t> nextBuf((size_t)nw * nh * 4);

            if (w == nw * 2 && h == nh * 2)
            {
                // Exact 2x relationship - LLImageBase::generateMip()'s
                // real operating range (same box filter
                // LLImageDXT::encodeDXT() already uses for this exact
                // purpose, llimage/llimage.cpp).
                LLImageBase::generateMip(curPtr, nextBuf.data(), nw, nh, 4);
            }
            else
            {
                // Non power-of-two source (uncommon for world/avatar
                // assets, possible for UI art) - generateMip() isn't
                // safe here (it assumes an exact 2x source and reads
                // past the buffer otherwise). Plain nearest-neighbor
                // resize instead - lower quality than a real box
                // filter, but this is already a rare path and a mip
                // level's quality matters far less than level 0's.
                for (int y = 0; y < nh; ++y)
                {
                    int sy = std::min(h - 1, y * h / nh);
                    for (int x = 0; x < nw; ++x)
                    {
                        int sx = std::min(w - 1, x * w / nw);
                        const uint8_t* s = curPtr + ((size_t)sy * w + sx) * 4;
                        uint8_t* d = nextBuf.data() + ((size_t)y * nw + x) * 4;
                        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                    }
                }
            }

            curBuf = std::move(nextBuf);
            curPtr = curBuf.data();
            w = nw; h = nh;
        }
    }
}

bool DXBC7UploadManager::wouldAccept(const LLPointer<DXImage>& tex, int width, int height)
{
    if (!tex || width <= 0 || height <= 0)
    {
        return false;
    }

    // S24: reuses the legacy GL-era "Enable Texture Compression" settings
    // key (RenderCompressTextures); that old system is dead under
    // DX_RENDER, this is its replacement. Read directly rather than via
    // LLCachedControl - fires at most once per texture upload.
    if (!gSavedSettings.getBOOL("RenderCompressTextures"))
    {
        return false;
    }

    if (!tex->getAllowCompression())
    {
        return false;
    }

    // Padding a texture smaller than this up to a whole 4x4 BC7 block grid
    // can cost as much or more memory than it saves (worst case: a 1x1
    // texture pads to a single 16-byte block vs. 4 bytes uncompressed) -
    // not worth the background-thread/GPU-compute overhead either.
    static const int kMinCompressDim = 8;
    if (width < kMinCompressDim || height < kMinCompressDim)
    {
        return false;
    }

    return true;
}

void DXBC7UploadManager::requestUpgrade(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& rgba8, int width, int height)
{
    if (rgba8.size() != (size_t)width * height * 4 || !wouldAccept(tex, width, height))
    {
        return;
    }

    startUpgradeJob(tex, std::move(rgba8), 4, width, height);
}

void DXBC7UploadManager::requestUpgradeFromRaw(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& raw, int components, int width, int height)
{
    if (components < 1 || components > 4 || raw.size() != (size_t)width * height * components || !wouldAccept(tex, width, height))
    {
        return;
    }

    startUpgradeJob(tex, std::move(raw), components, width, height);
}

bool DXBC7UploadManager::wouldAcceptGpu(const std::shared_ptr<void>& gpuSource, int width, int height)
{
    const KVJ2KGpuHold* hold = gpuSource ? kvJ2KGpuHoldOf(gpuSource) : nullptr;
    if (!hold || hold->result.numMips == 0 || (int)hold->result.width[0] != width || (int)hold->result.height[0] != height)
    {
        return false; // not these pixels
    }
    // the decoder's mips (ceil(w / 2^k)) match the compressor's own chain only for power-of-two sizes
    const bool pow2 = width > 0 && height > 0 && (width & (width - 1)) == 0 && (height & (height - 1)) == 0;
    return pow2 && width >= 8 && height >= 8;
}

void DXBC7UploadManager::requestUpgradeFromGpu(const LLPointer<DXImage>& tex, const std::shared_ptr<void>& gpuSource, int width, int height)
{
    if (!wouldAcceptGpu(gpuSource, width, height) || !wouldAccept(tex, width, height))
    {
        return;
    }
    startUpgradeJob(tex, std::vector<uint8_t>(), 4, width, height, gpuSource);
}

void DXBC7UploadManager::startUpgradeJob(const LLPointer<DXImage>& tex, std::vector<uint8_t>&& source, int components, int width, int height,
                                         const std::shared_ptr<void>& gpuSource)
{
    llassert(on_main_thread());

    auto older = getLatest().find(tex.get());
    if (older != getLatest().end())
    {
        dropPending(older->second);
    }

    DXBC7JobQueue::JobPtr job = std::make_shared<DXBC7JobQueue::Job>();
    job->id = ++sNextJobId;
    job->generation = tex->getDXUploadGeneration();
    job->components = components;
    job->width = width;
    job->height = height;
    job->source = std::move(source);
    if (gpuSource)
    {
        job->gpu = gpuSource;
        job->gpuBytes = kvJ2KGpuHoldOf(gpuSource)->bytes;
    }

    Pending& p = getPending()[job->id];
    p.tex = tex;
    p.job = job;
    p.generation = job->generation;
    p.width = width;
    p.height = height;

    const U64 id = job->id;
    getLatest()[tex.get()] = id;
    bool kept = true;
    for (U64 dropped : getQueue().push(job))
    {
        kept = kept && dropped != id;
        dropPending(dropped);
    }

    // one token per waiting job: a token that finds nothing left to do returns at once
    if (kept && !getPool().getQueue().post([]() { runNextJob(); }))
    {
        dropPending(id);
        LL_DEBUGS("Texture") << "DXBC7UploadManager: BC7 compression pool closed, skipping" << LL_ENDL;
    }
}

void DXBC7UploadManager::update()
{
    llassert(on_main_thread());

    // [S24] each apply creates a texture on this thread: stop by size as well as by count
    static constexpr size_t kMaxApplyBytes = 8 * 1024 * 1024;
    size_t applied_bytes = 0;

    DXBC7JobQueue::Result result;
    for (int i = 0; i < 8 && applied_bytes < kMaxApplyBytes; ++i)
    {
        if (!getQueue().popResult(result))
        {
            break;
        }

        auto pending = getPending().find(result.jobId);
        if (pending == getPending().end())
        {
            continue; // cancelled after the worker finished
        }
        LLPointer<DXImage> tex = std::move(pending->second.tex);
        getPending().erase(pending);
        getLatest().erase(tex.get());

        if (result.mipBytes.empty())
        {
            continue; // abandoned on the worker
        }

        std::vector<DXCompressedMipData> mips(result.mipBytes.size());
        for (size_t m = 0; m < mips.size(); ++m)
        {
            mips[m].data = result.mipBytes[m].data();
            mips[m].width = result.mipWidths[m];
            mips[m].height = result.mipHeights[m];
            applied_bytes += result.mipBytes[m].size();
        }

        // upgradeToCompressedMips() checks isUpgradeCurrent() again, so a stale result is a no-op
        tex->upgradeToCompressedMips(mips, DXGI_FORMAT_BC7_UNORM, result.generation);
    }

    // Every 30 frames, drop jobs that no longer matter.
    static U32 sFrame = 0;
    if ((++sFrame % 30) == 0)
    {
        prunePending();
    }
}
