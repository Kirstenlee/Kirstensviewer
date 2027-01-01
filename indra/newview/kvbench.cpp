/**
 * @file kvbench.cpp
 * @brief KV Bench - standalone performance-test floater implementation. See
 * kvbench.h for the overall design.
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
#include "kvpalette.h"
#include "kvlang.h"

#include "kvbench.h"

#include "DXDeviceInfo.h"
#include "kvuidraw.h"
#include "llsdserialize.h"
#include "lllocalcliprect.h"
#include "llui.h"
#include "llversioninfo.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include "dxpipeline.h"
#include "llbutton.h"
#include "lldir.h"
#include "llpanel.h"
#include "DXDraw2D.h" // dx_rect_2d
#include "lltextbox.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <intrin.h>
#include <fstream>
#include <malloc.h>
#include <vector>

#include "llwin32headers.h"

namespace
{
    // S24: target durations per sub-test - long enough for a stable reading,
    // short enough that the whole benchmark finishes in well under 10s.
    constexpr F64 MATH_TEST_SECONDS = 2.0;
    constexpr F64 RAM_TEST_SECONDS = 2.0;
    constexpr F64 DISK_TEST_SECONDS = 1.5; // per phase (write, then read)
    constexpr F64 GFX_TEST_SECONDS = 3.0;

    constexpr size_t RAM_BUFFER_BYTES = 64 * 1024 * 1024;
    constexpr size_t DISK_BUFFER_BYTES = 64 * 1024 * 1024;

    // S24: CALIBRATED against Kirstenlee's own reference rig (AMD 9900X3D /
    // RTX 5080) - average of 3 real runs on that machine (not estimates):
    //   Math:  73.09M / 72.93M / 72.94M ops/s -> 72.99M
    //   RAM:   29.9 / 29.9 / 29.9 GB/s         -> 29.9
    //   Disk:  4860 / 4246 / 4186 MB/s         -> 4431  (unbuffered write-through I/O)
    //   Gfx:   571 / 568 / 571 fps             -> 570
    // A sub-score of 250 means "exactly matches the reference rig" for that
    // one test; the 4 sub-scores sum to 1000 Kmarks at parity.
    constexpr F64 REF_MATH_OPS_PER_SEC = 72990000.0;
    constexpr F64 REF_RAM_GB_PER_SEC = 29.9;
    constexpr F64 REF_DISK_MB_PER_SEC = 4431.0;
    constexpr F64 REF_GFX_FPS = 570.0;

    constexpr S32 GFX_QUADS_PER_FRAME = 400;

    std::string benchTempFilePath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "kvbench_tmp.dat");
    }

    // S24: keeps the detail line short regardless of magnitude - the Math
    // sub-test's raw ops/sec is routinely 8-9 digits on its own, which blew
    // the single-line detail_text off the edge of its panel before this.
    std::string formatRate(F64 value)
    {
        if (value >= 1.0e9) return llformat("%.2fB", value / 1.0e9);
        if (value >= 1.0e6) return llformat("%.2fM", value / 1.0e6);
        if (value >= 1.0e3) return llformat("%.2fK", value / 1.0e3);
        return llformat("%.1f", value);
    }
}

// ---------------------------------------------------------------------------
// KVBenchThread
// ---------------------------------------------------------------------------

KVBenchThread::KVBenchThread()
    : LLThread("KVBenchThread"),
      mFinished(false),
      mStage(0),
      mMathOpsPerSec(0.0),
      mRamGBPerSec(0.0),
      mDiskWriteMBPerSec(0.0),
      mDiskReadMBPerSec(0.0)
{
}

KVBenchThread::~KVBenchThread()
{
}

void KVBenchThread::setStage(S32 stage)
{
    mMutex.lock();
    mStage = stage;
    mMutex.unlock();
}

S32 KVBenchThread::getStage()
{
    mMutex.lock();
    S32 s = mStage;
    mMutex.unlock();
    return s;
}

bool KVBenchThread::isFinished()
{
    mMutex.lock();
    bool f = mFinished;
    mMutex.unlock();
    return f;
}

F64 KVBenchThread::getMathOpsPerSec()
{
    mMutex.lock();
    F64 v = mMathOpsPerSec;
    mMutex.unlock();
    return v;
}

F64 KVBenchThread::getRamGBPerSec()
{
    mMutex.lock();
    F64 v = mRamGBPerSec;
    mMutex.unlock();
    return v;
}

F64 KVBenchThread::getDiskWriteMBPerSec()
{
    mMutex.lock();
    F64 v = mDiskWriteMBPerSec;
    mMutex.unlock();
    return v;
}

F64 KVBenchThread::getDiskReadMBPerSec()
{
    mMutex.lock();
    F64 v = mDiskReadMBPerSec;
    mMutex.unlock();
    return v;
}

F64 KVBenchThread::getDiskMBPerSec()
{
    return (getDiskWriteMBPerSec() + getDiskReadMBPerSec()) / 2.0;
}

void KVBenchThread::run()
{
    // S24 : each stage is skipped, and each loop below ends early, once the thread is asked to quit
    setStage(0);
    runMath();
    setStage(1);
    if (!isQuitting()) runRam();
    setStage(2);
    if (!isQuitting()) runDisk();
    setStage(3);

    mMutex.lock();
    mFinished = true;
    mMutex.unlock();
}

// S24: a real dependency chain (each iteration's input is the previous
// iteration's output) so the compiler can't vectorize/reorder it away, and
// the final accumulator is stored into a member so the whole loop can't be
// dead-code-eliminated either. Reports iterations/sec, not a more abstract
// "FLOPS" figure - simpler, and just as valid as a relative comparison
// since every machine runs the exact same loop body.
void KVBenchThread::runMath()
{
    LLTimer timer;
    F64 acc = 1.0;
    U64 iterations = 0;

    while (!isQuitting() && timer.getElapsedTimeF64() < MATH_TEST_SECONDS)
    {
        for (S32 i = 0; i < 10000; ++i)
        {
            acc = std::sin(acc) + std::cos(acc * 1.0000001) + std::sqrt(std::fabs(acc) + 1.0);
        }
        iterations += 10000;
    }

    F64 elapsed = timer.getElapsedTimeF64();
    mMutex.lock();
    mMathOpsPerSec = elapsed > 0.0 ? (F64)iterations / elapsed : 0.0;
    // Fold the accumulator into the result in a way that can never change
    // the reported number in practice (it's finite, bounded, and this adds
    // a vanishingly small amount) - purely to give the optimizer a reason
    // it can't prove the loop had no effect.
    mMathOpsPerSec += (acc - acc);
    mMutex.unlock();
}

void KVBenchThread::runRam()
{
    std::vector<U8> src(RAM_BUFFER_BYTES);
    std::vector<U8> dst(RAM_BUFFER_BYTES);
    for (size_t i = 0; i < RAM_BUFFER_BYTES; ++i)
    {
        src[i] = (U8)(i & 0xFF);
    }

    LLTimer timer;
    U64 totalBytes = 0;
    while (!isQuitting() && timer.getElapsedTimeF64() < RAM_TEST_SECONDS)
    {
        memcpy(dst.data(), src.data(), RAM_BUFFER_BYTES);
        totalBytes += RAM_BUFFER_BYTES;
        // Touch dst so the copy can't be proven dead and elided - swap
        // roles each pass instead of a separate "use" step.
        std::swap(src, dst);
    }

    F64 elapsed = timer.getElapsedTimeF64();
    F64 gbPerSec = elapsed > 0.0 ? ((F64)totalBytes / 1.0e9) / elapsed : 0.0;
    mMutex.lock();
    mRamGBPerSec = gbPerSec;
    mMutex.unlock();
}

void KVBenchThread::runDisk()
{
    // S24 : write-through, unbuffered I/O with sector-aligned buffers, so the figures
    // measure the drive and not the OS page cache that re-reading one file would hit.
    // 64 MiB is a multiple of any sector size.
    void* buffer = _aligned_malloc(DISK_BUFFER_BYTES, 4096);
    void* readBuf = _aligned_malloc(DISK_BUFFER_BYTES, 4096);
    if (!buffer || !readBuf)
    {
        _aligned_free(buffer);
        _aligned_free(readBuf);
        return;
    }
    U8* fill = static_cast<U8*>(buffer);
    for (size_t i = 0; i < DISK_BUFFER_BYTES; ++i)
    {
        fill[i] = (U8)((i * 2654435761u) & 0xFF);
    }

    const std::wstring path = utf8str_to_utf16str(benchTempFilePath());

    // Write phase: repeatedly (re)write the file for a fixed duration,
    // same "loop until elapsed" shape as the RAM test for a stable reading
    // rather than trusting a single write.
    {
        LLTimer timer;
        U64 totalBytes = 0;
        while (!isQuitting() && timer.getElapsedTimeF64() < DISK_TEST_SECONDS)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_NO_BUFFERING, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                break;
            }
            DWORD written = 0;
            const BOOL ok = WriteFile(file, buffer, (DWORD)DISK_BUFFER_BYTES, &written, nullptr);
            FlushFileBuffers(file);
            CloseHandle(file);
            if (!ok)
            {
                break;
            }
            totalBytes += written;
        }
        F64 elapsed = timer.getElapsedTimeF64();
        F64 mbPerSec = elapsed > 0.0 ? ((F64)totalBytes / 1.0e6) / elapsed : 0.0;
        mMutex.lock();
        mDiskWriteMBPerSec = mbPerSec;
        mMutex.unlock();
    }

    // Read phase: repeatedly read the same file back for a fixed duration.
    {
        LLTimer timer;
        U64 totalBytes = 0;
        while (!isQuitting() && timer.getElapsedTimeF64() < DISK_TEST_SECONDS)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                break;
            }
            DWORD bytesRead = 0;
            const BOOL ok = ReadFile(file, readBuf, (DWORD)DISK_BUFFER_BYTES, &bytesRead, nullptr);
            CloseHandle(file);
            if (!ok)
            {
                break;
            }
            totalBytes += bytesRead;
        }
        F64 elapsed = timer.getElapsedTimeF64();
        F64 mbPerSec = elapsed > 0.0 ? ((F64)totalBytes / 1.0e6) / elapsed : 0.0;
        mMutex.lock();
        mDiskReadMBPerSec = mbPerSec;
        mMutex.unlock();
    }

    DeleteFileW(path.c_str());
    _aligned_free(buffer);
    _aligned_free(readBuf);
}

// ---------------------------------------------------------------------------
// KVFloaterBench
// ---------------------------------------------------------------------------

namespace
{
    constexpr size_t kHistoryLimit = 50;
    constexpr S32 kLayoutWidth = 470;
    constexpr S32 kLayoutHeight = 760;

    const char* const kTestNames[] = { KVTR_NOOP("Math"), KVTR_NOOP("RAM"), KVTR_NOOP("Disk"), KVTR_NOOP("Graphics") };
    const char* const kTestUnits[] = { "ops/s", "GB/s", "MB/s", "fps" };

    std::string benchHistoryPath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "kvbench_history.xml");
    }

    // the processor's own name from CPUID, empty when the brand string is not available
    std::string cpuBrand()
    {
        int regs[4] = { 0, 0, 0, 0 };
        __cpuid(regs, (int)0x80000000);
        if ((unsigned)regs[0] < 0x80000004u)
        {
            return std::string();
        }
        char brand[49] = {};
        for (int i = 0; i < 3; ++i)
        {
            __cpuid(regs, (int)(0x80000002u + (unsigned)i));
            memcpy(brand + i * 16, regs, 16);
        }
        std::string s(brand);
        LLStringUtil::trim(s);
        return s;
    }

    S32 physicalCoreCount()
    {
        DWORD len = 0;
        GetLogicalProcessorInformation(nullptr, &len);
        if (len == 0)
        {
            return 0;
        }
        std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(len / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
        if (!GetLogicalProcessorInformation(info.data(), &len))
        {
            return 0;
        }
        S32 cores = 0;
        for (const SYSTEM_LOGICAL_PROCESSOR_INFORMATION& i : info)
        {
            if (i.Relationship == RelationProcessorCore) { ++cores; }
        }
        return cores;
    }
}

KVFloaterBench::KVFloaterBench(const LLSD& key)
    : LLFloater(key)
{
}

KVFloaterBench::~KVFloaterBench()
{
}

bool KVFloaterBench::postBuild()
{
    collectSystemInfo();
    loadHistory();
    return LLFloater::postBuild();
}

void KVFloaterBench::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // The old window was a fixed size and its saved rect still says so; once, open at the new default size.
    if (!gSavedSettings.getBOOL("KVBenchLayoutV2"))
    {
        gSavedSettings.setBOOL("KVBenchLayoutV2", true);
        const LLRect r = getRect();
        setShape(LLRect(r.mLeft, r.mTop, r.mLeft + kLayoutWidth, r.mTop - kLayoutHeight), true);
    }
}

void KVFloaterBench::onClose(bool app_quitting)
{
    if (mWorkerThread)
    {
        mWorkerThread->shutdown();
        mWorkerThread.reset();
    }
    // S24: never leave the world hidden if the floater is closed mid-test -
    // the pushRenderTypeMask() in startGraphicsTest() must always be
    // balanced by exactly one pop, whichever path gets there first.
    if (mGraphicsBenchActive)
    {
        mGraphicsBenchActive = false;
        DXPipeline::popRenderTypeMask(gPipeline);
    }
    if (mRunning)
    {
        mRunning = false;
        mStage = -1;
    }
}

void KVFloaterBench::resizeBy(S32 dh)
{
    const LLRect r = getRect();
    const S32 height = std::max(r.getHeight() + dh, 360);
    setShape(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - height), true);
}

// ---- what the view reads ----------------------------------------------------

const char* KVFloaterBench::testName(S32 test) { return kTestNames[llclamp(test, 0, (S32)TEST_COUNT - 1)]; }
const char* KVFloaterBench::testUnit(S32 test) { return kTestUnits[llclamp(test, 0, (S32)TEST_COUNT - 1)]; }

F64 KVFloaterBench::reference(S32 test)
{
    switch (test)
    {
    case TEST_MATH: return REF_MATH_OPS_PER_SEC;
    case TEST_RAM:  return REF_RAM_GB_PER_SEC;
    case TEST_DISK: return REF_DISK_MB_PER_SEC;
    default:        return REF_GFX_FPS;
    }
}

F64 KVFloaterBench::subScore(S32 test, F64 value)
{
    return (value / reference(test)) * 250.0;
}

F32 KVFloaterBench::stageProgress() const
{
    if (mStage >= 4) { return 1.f; }
    if (mStage < 0) { return 0.f; }
    static const F32 kSeconds[] = { (F32)MATH_TEST_SECONDS, (F32)RAM_TEST_SECONDS, (F32)(2.0 * DISK_TEST_SECONDS), (F32)GFX_TEST_SECONDS };
    const F32 elapsed = mStage == 3 ? (F32)mGraphicsBenchTimer.getElapsedTimeF64() : (F32)mStageTimer.getElapsedTimeF64();
    return llclamp(elapsed / kSeconds[mStage], 0.f, 1.f);
}

bool KVFloaterBench::haveResult(S32 test) const
{
    return test >= 0 && test < TEST_COUNT && mHave[test];
}

F64 KVFloaterBench::currentKmarks() const
{
    F64 total = 0.0;
    for (S32 t = 0; t < TEST_COUNT; ++t)
    {
        if (mHave[t]) { total += subScore(t, mCurrent.value[t]); }
    }
    return total;
}

std::string KVFloaterBench::statusText() const
{
    if (mRunning && mStage >= 0 && mStage < 4)
    {
        return kvtrf("Running: [TEST]...", { { "[TEST]", kvtr(kTestNames[mStage]) } });
    }
    return mStage == 4 ? kvtr("Done") : kvtr("Ready");
}

// ---- running ------------------------------------------------------------------

void KVFloaterBench::startRun()
{
    if (mRunning)
    {
        return;
    }
    mRunning = true;
    mStage = 0;
    mStageTimer.reset();
    for (bool& h : mHave) { h = false; }
    mCurrent = Run();
    mCurrent.when = (S64)time(nullptr);
    mCurrent.system = mSystemShort;
    mCurrent.vsync = gSavedSettings.getBOOL("RenderVSyncEnable");

    mWorkerThread = std::make_unique<KVBenchThread>();
    mWorkerThread->start();
}

// [S24] ends a run in progress without saving anything
void KVFloaterBench::stopRun()
{
    if (!mRunning)
    {
        return;
    }
    if (mWorkerThread)
    {
        mWorkerThread->shutdown();
        mWorkerThread.reset();
    }
    if (mGraphicsBenchActive)
    {
        mGraphicsBenchActive = false;
        DXPipeline::popRenderTypeMask(gPipeline);
    }
    mRunning = false;
    mStage = -1;
    for (bool& h : mHave) { h = false; }
}

void KVFloaterBench::startGraphicsTest()
{
    mStage = 3;
    mGraphicsBenchActive = true;
    mGraphicsBenchFrames = 0;
    mGraphicsBenchTimer.reset();

    // S24: hides the whole 3D world (sky/terrain/avatars/everything) for
    // the few seconds this sub-test runs, so the result reflects this
    // floater's own draw work rather than whatever happens to be in view -
    // same push/clear-all/pop shape llsphereprobes.cpp uses around its own
    // render-type-sensitive work. The floater's own UI is untouched (XUI/
    // LLView draws through a separate path from gPipeline's draw pools).
    DXPipeline::pushRenderTypeMask(gPipeline);
    DXPipeline::clearAllRenderTypes(gPipeline);
}

// [S24] the worker's own results come in test by test; each is taken as soon as that test has finished
void KVFloaterBench::updateStage()
{
    if (!mWorkerThread || mGraphicsBenchActive)
    {
        return;
    }

    if (mWorkerThread->isFinished())
    {
        mCurrent.value[TEST_MATH] = mWorkerThread->getMathOpsPerSec();
        mCurrent.value[TEST_RAM] = mWorkerThread->getRamGBPerSec();
        mCurrent.value[TEST_DISK] = mWorkerThread->getDiskMBPerSec();
        mCurrent.diskWrite = mWorkerThread->getDiskWriteMBPerSec();
        mCurrent.diskRead = mWorkerThread->getDiskReadMBPerSec();
        mHave[TEST_MATH] = mHave[TEST_RAM] = mHave[TEST_DISK] = true;
        startGraphicsTest();
        return;
    }

    const S32 s = llclamp(mWorkerThread->getStage(), 0, 2);
    if (s != mStage)
    {
        mStage = s;
        mStageTimer.reset();
    }
    if (s >= 1 && !mHave[TEST_MATH])
    {
        mCurrent.value[TEST_MATH] = mWorkerThread->getMathOpsPerSec();
        mHave[TEST_MATH] = true;
    }
    if (s >= 2 && !mHave[TEST_RAM])
    {
        mCurrent.value[TEST_RAM] = mWorkerThread->getRamGBPerSec();
        mHave[TEST_RAM] = true;
    }
}

void KVFloaterBench::finishRun()
{
    mCurrent.value[TEST_GFX] = mGfxFps;
    mHave[TEST_GFX] = true;
    mCurrent.kmarks = (S32)ll_round((F32)currentKmarks());

    mHistory.push_back(mCurrent);
    if (mHistory.size() > kHistoryLimit)
    {
        mHistory.erase(mHistory.begin());
    }
    saveHistory();

    mStage = 4;
    mRunning = false;
    mWorkerThread.reset();
}

void KVFloaterBench::draw()
{
    LLFloater::draw();

    updateStage();

    if (mGraphicsBenchActive && mStressRect.getWidth() > 0)
    {
        // S24: a fixed-size heavy quad batch every frame - the simplest
        // meaningful fill-rate + draw-call-overhead stress achievable with
        // this floater's own raw-draw tools. Positions/colors vary per
        // frame (based on the frame counter) purely so the GPU can't coast
        // on an identical, cacheable draw - the actual work is real.
        LLLocalClipRect stress_clip(mStressRect);
        S32 w = llmax(mStressRect.getWidth(), 1);
        S32 h = llmax(mStressRect.getHeight(), 1);
        for (S32 i = 0; i < GFX_QUADS_PER_FRAME; ++i)
        {
            S32 seed = mGraphicsBenchFrames * GFX_QUADS_PER_FRAME + i;
            S32 qx = mStressRect.mLeft + (seed * 37) % w;
            S32 qy = mStressRect.mBottom + (seed * 53) % h;
            S32 qw = 20 + (seed % 20);
            S32 qh = 20 + ((seed * 7) % 20);
            F32 r = (F32)((seed * 3) & 0xFF) / 255.f;
            F32 g = (F32)((seed * 5) & 0xFF) / 255.f;
            F32 b = (F32)((seed * 11) & 0xFF) / 255.f;
            dx_rect_2d(LLRect(qx, qy + qh, qx + qw, qy), LLColor4(r, g, b, 0.6f));
        }

        ++mGraphicsBenchFrames;
        F64 elapsed = mGraphicsBenchTimer.getElapsedTimeF64();
        if (elapsed >= GFX_TEST_SECONDS)
        {
            mGfxFps = elapsed > 0.0 ? (F64)mGraphicsBenchFrames / elapsed : 0.0;
            mGraphicsBenchActive = false;
            DXPipeline::popRenderTypeMask(gPipeline);
            finishRun();
        }
    }
}

// ---- this computer ------------------------------------------------------------

void KVFloaterBench::collectSystemInfo()
{
    mSystem.clear();

    std::string cpu = cpuBrand();
    if (cpu.empty()) { cpu = "Unknown processor"; }
    SYSTEM_INFO si = {};
    GetSystemInfo(&si);
    const S32 cores = physicalCoreCount();
    mSystem.push_back({ "CPU", cpu });
    const std::string threads = llformat("%d", (S32)si.dwNumberOfProcessors);
    mSystem.push_back({ KVTR_NOOP("Cores"), cores > 0 ? kvtrf("[CORES] cores, [THREADS] threads", { { "[CORES]", llformat("%d", cores) }, { "[THREADS]", threads } })
        : kvtrf("[THREADS] threads", { { "[THREADS]", threads } }) });

    MEMORYSTATUSEX ms = {};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms))
    {
        mSystem.push_back({ KVTR_NOOP("Memory"), llformat("%.0f GB", (F64)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0)) });
    }

    std::string gpu = gDXDeviceInfo.mGLRenderer;
    if (gpu.empty()) { gpu = "Unknown graphics card"; }
    mSystem.push_back({ KVTR_NOOP("Graphics"), gDXDeviceInfo.mVRAM > 0 ? llformat("%s, %.0f GB", gpu.c_str(), (F64)gDXDeviceInfo.mVRAM / 1024.0) : gpu });
    if (!gDXDeviceInfo.mDriverVersionVendorString.empty())
    {
        mSystem.push_back({ KVTR_NOOP("Driver"), gDXDeviceInfo.mDriverVersionVendorString });
    }

    const std::string cache = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "");
    if (cache.size() >= 2 && cache[1] == ':')
    {
        const std::string root = cache.substr(0, 2) + "\\";
        ULARGE_INTEGER free_bytes = {}, total_bytes = {};
        if (GetDiskFreeSpaceExA(root.c_str(), &free_bytes, &total_bytes, nullptr))
        {
            mSystem.push_back({ KVTR_NOOP("Cache drive"), kvtrf("[DRIVE] [FREE] GB free of [TOTAL] GB", { { "[DRIVE]", cache.substr(0, 2) },
                { "[FREE]", llformat("%.0f", (F64)free_bytes.QuadPart / 1.0e9) }, { "[TOTAL]", llformat("%.0f", (F64)total_bytes.QuadPart / 1.0e9) } }) });
        }
    }
    mSystem.push_back({ KVTR_NOOP("Viewer"), LLVersionInfo::instance().getChannelAndVersion() });

    mSystemShort = cpu + " | " + gpu;
}

// ---- history ------------------------------------------------------------------

void KVFloaterBench::saveHistory()
{
    LLSD root = LLSD::emptyArray();
    for (const Run& run : mHistory)
    {
        LLSD entry;
        entry["when"] = (LLSD::Real)run.when;
        entry["kmarks"] = run.kmarks;
        entry["math"] = run.value[TEST_MATH];
        entry["ram"] = run.value[TEST_RAM];
        entry["disk"] = run.value[TEST_DISK];
        entry["disk_w"] = run.diskWrite;
        entry["disk_r"] = run.diskRead;
        entry["gfx"] = run.value[TEST_GFX];
        entry["vsync"] = run.vsync;
        entry["system"] = run.system;
        root.append(entry);
    }

    const std::string path = benchHistoryPath();
    llofstream out(path.c_str());
    if (!out.good())
    {
        LL_WARNS() << "KV Bench: could not save the run history to " << path << LL_ENDL;
        return;
    }
    LLSDSerialize::toXML(root, out);
}

void KVFloaterBench::loadHistory()
{
    mHistory.clear();
    llifstream in(benchHistoryPath().c_str());
    if (!in.is_open())
    {
        return;
    }
    LLSD root;
    LLSDSerialize::fromXML(root, in);
    if (!root.isArray())
    {
        return;
    }
    for (LLSD::array_const_iterator it = root.beginArray(); it != root.endArray(); ++it)
    {
        const LLSD& entry = *it;
        Run run;
        run.when = (S64)entry["when"].asReal();
        run.kmarks = entry["kmarks"].asInteger();
        run.value[TEST_MATH] = entry["math"].asReal();
        run.value[TEST_RAM] = entry["ram"].asReal();
        run.value[TEST_DISK] = entry["disk"].asReal();
        run.diskWrite = entry["disk_w"].asReal();
        run.diskRead = entry["disk_r"].asReal();
        run.value[TEST_GFX] = entry["gfx"].asReal();
        run.vsync = entry["vsync"].asBoolean();
        run.system = entry["system"].asString();
        if (run.kmarks > 0)
        {
            mHistory.push_back(run);
        }
    }
    if (mHistory.size() > kHistoryLimit)
    {
        mHistory.erase(mHistory.begin(), mHistory.end() - kHistoryLimit);
    }
}

void KVFloaterBench::clearHistory()
{
    mHistory.clear();
    saveHistory();
}

// one line with the score, the four results and the machine, for a bug report
std::string KVFloaterBench::resultLine(const Run& run) const
{
    std::string line = llformat("S24 Bench %d Kmarks | Math %s ops/s | RAM %.1f GB/s | Disk %.0f MB/s | Gfx %.0f fps",
        run.kmarks, formatRate(run.value[TEST_MATH]).c_str(), run.value[TEST_RAM], run.value[TEST_DISK], run.value[TEST_GFX]);
    std::string memory;
    for (const SystemRow& row : mSystem)
    {
        if (row.label == "Memory") { memory = row.value; }
    }
    line += " | " + (run.system.empty() ? mSystemShort : run.system);
    if (!memory.empty()) { line += " | " + memory; }
    if (run.vsync) { line += " | VSync on (graphics capped by the display)"; }
    line += " | " + LLVersionInfo::instance().getChannelAndVersion();
    return line;
}

void KVFloaterBench::copyResult()
{
    const Run* run = nullptr;
    if (mStage == 4) { run = &mCurrent; }
    else if (!mHistory.empty()) { run = &mHistory.back(); }
    if (!run || !gViewerWindow || !gViewerWindow->getWindow())
    {
        return;
    }
    gViewerWindow->getWindow()->copyTextToClipboard(utf8str_to_wstring(resultLine(*run)));
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn benchmark window                                 |
// |                                                                          |
// | Same look as the other KV windows: a score with a gauge against the      |
// | reference rig, four result tiles, the graphics stress strip, the run      |
// | history as a smooth trend, and what the numbers were measured on. History |
// | and the machine are foldable sections, Compact keeps only the score, the  |
// | run button and the tiles, and the window scrolls when it is short.        |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.020f, 0.027f, 0.039f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.060f, 0.085f, 1.f);
    const kvtheme::Themed kGlass(0.043f, 0.071f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kCrit = kvpalette::tone(kvpalette::T_BAD);

    constexpr S32 kPad = 10;
    constexpr S32 kGap = 8;
    constexpr S32 kSectionCount = 2;           // history, this computer

    // each test keeps its own colour so it reads the same wherever it appears
    const LLColor4 kTestColors[KVFloaterBench::TEST_COUNT] =
    {
        LLColor4(0.21f, 0.82f, 1.00f, 1.f),
        LLColor4(0.64f, 0.58f, 1.00f, 1.f),
        LLColor4(1.00f, 0.71f, 0.33f, 1.f),
        LLColor4(0.31f, 0.89f, 0.64f, 1.f),
    };

    std::string formatValue(S32 test, F64 v)
    {
        switch (test)
        {
        case KVFloaterBench::TEST_MATH: return formatRate(v);
        case KVFloaterBench::TEST_RAM:  return llformat("%.1f", v);
        default:                        return llformat("%.0f", v);
        }
    }

    std::string dateText(S64 when)
    {
        const time_t t = (time_t)when;
        struct tm local = {};
        if (localtime_s(&local, &t) != 0) { return "-"; }
        char buf[40];
        strftime(buf, sizeof(buf), "%b %d %H:%M", &local);
        return buf;
    }

    enum HitKind { HIT_RUN, HIT_COPY, HIT_CLEAR, HIT_SECTION, HIT_THEME, HIT_COMPACT };

    struct Hit
    {
        LLRect rect;
        HitKind kind;
        S32 arg = 0;
    };
}

class KVBenchView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVBenchView(const Params& p) : LLView(p) {}

private:
    S32 drawHero(const KVFloaterBench& bench, S32 y, S32 width);
    S32 drawRunRow(const KVFloaterBench& bench, S32 y, S32 width);
    S32 drawTiles(const KVFloaterBench& bench, S32 y, S32 width);
    S32 drawStress(KVFloaterBench& bench, S32 y, S32 width);
    S32 drawHistory(const KVFloaterBench& bench, S32 y, S32 width, bool open);
    S32 drawSystem(const KVFloaterBench& bench, S32 y, S32 width, bool open);
    S32 drawFoot(const KVFloaterBench& bench, S32 y, S32 width);
    void drawSectionHeader(const char* name, const std::string& note, S32 index, bool open, S32 y, S32 width);
    void drawChip(const LLRect& r, const std::string& label, bool on, bool enabled, bool hover);
    S32 sectionTotalH(S32 index, bool open) const;
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    const Hit* hitAt(S32 x, S32 y) const;

    std::vector<Hit> mHits;
    TextList mText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBigH = 17;
    S32 mHugeH = 30;
    S32 mToolbarH = 25;
    S32 mHeadH = 26;
    S32 mViewH = 0;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    F64 mToastUntil = 0.0;
    F64 mClearArmedUntil = 0.0;

    // heights of the foldable sections now and when last open, and of everything Compact hides, for resizing the window
    S32 mCurTotalH[kSectionCount] = { 0, 0 };
    S32 mOpenTotalH[kSectionCount] = { 0, 0 };
    S32 mExtraH = 0;
};

static LLDefaultChildRegistry::Register<KVBenchView> r("kv_bench_view");

const Hit* KVBenchView::hitAt(S32 x, S32 y) const
{
    if (y > mViewH - mToolbarH)
    {
        // the toolbar sits over the scrolled content: only its own buttons count up there
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if ((it->kind == HIT_THEME || it->kind == HIT_COMPACT) && it->rect.pointInRect(x, y)) { return &*it; }
        }
        return nullptr;
    }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y)) { return &*it; }
    }
    return nullptr;
}

void KVBenchView::drawChip(const LLRect& r, const std::string& label, bool on, bool enabled, bool hover)
{
    if (!kvui::plate(r, mA, enabled, hover, false, on, false))
    {
        dx_rect_2d(r, on ? withAlpha(mA, 0.22f) : (hover && enabled ? kvpalette::veil(0.10f) : kvpalette::veil(0.05f)), true);
        dx_rect_2d(r, on ? withAlpha(mA, 0.7f) : kvpalette::veil(0.14f), false);
    }
    addText(mText, label, DXFont::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2,
        !enabled ? kMute : (on ? kText : kDim), DXFont::HCENTER, DXFont::VCENTER);
}

void KVBenchView::drawSectionHeader(const char* name, const std::string& note, S32 index, bool open, S32 y, S32 width)
{
    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLRect head(kPad, y, width - kPad, y - mHeadH);
    const S32 mid = y - mHeadH / 2;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(head.mLeft + 2, mid + 4, head.mLeft + 10, mid - 4), index == 0 ? mB : kWarn, true);
    addText(mText, name, bold, head.mLeft + 18, mid, kText, DXFont::LEFT, DXFont::VCENTER);
    const S32 nx = head.mLeft + 18 + bold->getWidth(name) + 12;
    if (!note.empty() && nx + sm->getWidth(note) < head.mRight - 24)
    {
        addText(mText, note, sm, nx, mid, kMute, DXFont::LEFT, DXFont::VCENTER);
    }
    addText(mText, open ? "-" : "+", bold, head.mRight - 6, mid, kDim, DXFont::RIGHT, DXFont::VCENTER);
    Hit hit;
    hit.rect = head;
    hit.kind = HIT_SECTION;
    hit.arg = index;
    mHits.push_back(hit);
}

// the height a section takes when open (as last measured, else estimated from the line height) or folded
S32 KVBenchView::sectionTotalH(S32 index, bool open) const
{
    if (!open) { return mHeadH + kGap; }
    if (mOpenTotalH[index] > 0) { return mOpenTotalH[index]; }
    if (index == 0) { return mHeadH + 4 + std::max(80, mLh * 7) + 6 + 6 * (mLh + 10) + kGap; }
    return mHeadH + 4 + 8 * (mLh + 4) + 18 + kGap;
}

// +--------------------------------------------------------------------------+
// | SCORE, RUN, TILES                                                        |
// +--------------------------------------------------------------------------+

// [S24] the score, the verdict against the reference rig, and a gauge with the reference marked on it. Idle, it shows
// the last saved run; during a run, the score so far.
S32 KVBenchView::drawHero(const KVFloaterBench& bench, S32 y, S32 width)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* huge = DXFont::getFontSansSerifHuge();
    const S32 lh = mLh;
    const S32 hero_h = 10 + mHugeH + 10 + 12 + 4 + lh + 10;
    const LLRect box(kPad, y, width - kPad, y - hero_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kGlass, true);
    dx_rect_2d(box, withAlpha(mA, 0.30f), false);
    const S32 x0 = box.mLeft + 14;
    const S32 x1 = box.mRight - 14;
    S32 ty = box.mTop - 10;

    const bool live = bench.running() || bench.stage() == 4;
    const KVFloaterBench::Run* last = bench.history().empty() ? nullptr : &bench.history().back();
    F64 kmarks = 0.0;
    bool have = false;
    if (live) { kmarks = bench.currentKmarks(); have = bench.running() ? kmarks > 0.0 : true; }
    else if (last) { kmarks = last->kmarks; have = true; }

    const std::string score = have ? llformat("%d", (S32)std::lround(kmarks)) : std::string("---");
    addText(mText, score, huge, x0, ty, mA);
    const S32 sw = huge->getWidth(score);
    addText(mText, "KMARKS", sm, x0 + sw + 8, ty - mHugeH + lh + 4, kMute);

    // the verdict on the right
    std::string title, sub;
    LLColor4 tc = kText;
    if (bench.running())
    {
        title = kvtr("Running");
        sub = kvtr("please wait");
    }
    else if (have)
    {
        const F64 pct = (kmarks / 1000.0 - 1.0) * 100.0;
        const std::string percent = llformat("%.1f%%", std::fabs(pct));
        title = pct >= 0.0 ? kvtrf("[PERCENT] faster", { { "[PERCENT]", percent } }) : kvtrf("[PERCENT] slower", { { "[PERCENT]", percent } });
        tc = pct >= 5.0 ? kGood : (pct <= -15.0 ? kCrit : (pct < 0.0 ? kWarn : kGood));
        sub = bench.stage() == 4 ? kvtr("than the reference rig") : kvtr("than the reference rig, last run");
    }
    else
    {
        title = kvtr("Not run yet");
        sub = kvtr("1000 Kmarks matches the reference rig");
    }
    const S32 verdict_w = x1 - (x0 + sw + 8 + sm->getWidth("KMARKS") + 16);
    addText(mText, fitText(bold, title, verdict_w), bold, x1, ty + 2, tc, DXFont::RIGHT);
    addText(mText, fitText(sm, sub, verdict_w), sm, x1, ty + 2 - bold->getLineHeight() - 3, kDim, DXFont::RIGHT);
    ty -= mHugeH + 10;

    // gauge, with the reference rig's 1000 marked
    const F64 gauge_max = std::max(1500.0, kmarks * 1.15);
    const LLRect g(x0, ty, x1, ty - 12);
    dx_rect_2d(g, kvpalette::veil(0.07f), true);
    const F32 f = have ? (F32)std::clamp(kmarks / gauge_max, 0.0, 1.0) : 0.f;
    const F32 fx = (F32)g.mLeft + f * (F32)g.getWidth();
    if (have)
    {
        gDX.begin(DXRender::TRIANGLE_STRIP);
        gDX.color4fv(mA.mV); gDX.vertex2f((F32)g.mLeft, (F32)g.mTop); gDX.vertex2f((F32)g.mLeft, (F32)g.mBottom);
        gDX.color4fv(mB.mV); gDX.vertex2f(fx, (F32)g.mTop); gDX.vertex2f(fx, (F32)g.mBottom);
        gDX.end();
    }
    const S32 rx = g.mLeft + (S32)((F64)g.getWidth() * 1000.0 / gauge_max);
    dx_rect_2d(LLRect(rx - 1, g.mTop + 2, rx + 1, g.mBottom - 2), kvpalette::veil(0.9f), true);
    ty -= 12 + 4;
    addText(mText, "0", sm, x0, ty, kMute);
    addText(mText, "1000", sm, std::clamp(rx, x0 + 16, x1 - 40), ty, kMute, DXFont::HCENTER);
    addText(mText, llformat("%.0f", gauge_max), sm, x1, ty, kMute, DXFont::RIGHT);

    return y - hero_h - kGap;
}

// [S24] the run button, with Stop while it runs, the status, and a bar for each of the four tests
S32 KVBenchView::drawRunRow(const KVFloaterBench& bench, S32 y, S32 width)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const S32 x0 = kPad;
    const S32 x1 = width - kPad;
    const S32 row_h = 38;

    const std::string status = bench.statusText();
    const S32 status_w = std::min((x1 - x0) * 38 / 100, sm->getWidth(kvtrf("Running: [TEST]...", { { "[TEST]", kvtr("Graphics") } })) + 4);
    const LLRect btn(x0, y, x1 - status_w - 10, y - row_h);
    const bool hover = over(btn);
    const bool running = bench.running();
    if (running)
    {
        if (!kvui::plate(btn, kCrit, true, hover, false, false, true))
        {
            fillChamfer(btn, 4, withAlpha(kCrit, hover ? 0.36f : 0.28f), withAlpha(kCrit, 0.12f));
            outlineChamfer(btn, 4, withAlpha(kCrit, 0.75f));
        }
    }
    else
    {
        const LLColor4 top = mix(mA, kvpalette::veil(1.f), hover ? 0.28f : 0.18f);
        if (!kvui::plate(btn, mA, true, hover, false, false, false, true))
        {
            fillChamfer(btn, 4, top, mix(mA, LLColor4(0.f, 0.f, 0.f, 1.f), 0.2f));
            outlineChamfer(btn, 4, withAlpha(mix(mA, kvpalette::veil(1.f), 0.4f), 0.9f));
        }
    }
    addText(mText, fitText(bold, running ? kvtr("Stop") : kvtr("Run benchmark"), btn.getWidth() - 8), bold, (btn.mLeft + btn.mRight) / 2, (btn.mTop + btn.mBottom) / 2,
        running ? kText : (kvpalette::light() ? kvpalette::tone(kvpalette::T_INK) : LLColor4(0.016f, 0.078f, 0.110f, 1.f)), DXFont::HCENTER, DXFont::VCENTER);
    Hit hit;
    hit.rect = btn;
    hit.kind = HIT_RUN;
    mHits.push_back(hit);
    addText(mText, fitText(sm, status, status_w), sm, x1, (y + y - row_h) / 2, kDim, DXFont::RIGHT, DXFont::VCENTER);
    y -= row_h + 10;

    // one bar per test
    const S32 seg_w = (x1 - x0 - 3 * 6) / 4;
    for (S32 i = 0; i < 4; ++i)
    {
        const S32 sx = x0 + i * (seg_w + 6);
        dx_rect_2d(LLRect(sx, y, sx + seg_w, y - 4), kvpalette::veil(0.09f), true);
        F32 f = 0.f;
        if (bench.stage() == 4 || bench.stage() > i) { f = 1.f; }
        else if (bench.running() && bench.stage() == i) { f = bench.stageProgress(); }
        if (f > 0.f)
        {
            const S32 fw = std::max(1, (S32)(f * (F32)seg_w));
            gDX.begin(DXRender::TRIANGLE_STRIP);
            gDX.color4fv(mA.mV); gDX.vertex2f((F32)sx, (F32)y); gDX.vertex2f((F32)sx, (F32)y - 4.f);
            gDX.color4fv(mB.mV); gDX.vertex2f((F32)(sx + fw), (F32)y); gDX.vertex2f((F32)(sx + fw), (F32)y - 4.f);
            gDX.end();
        }
    }
    return y - 4 - kGap;
}

// [S24] Math, RAM, Disk and Graphics: the value, its score out of 250, a bar with the reference rig marked in the
// middle and the comparison. The test being run is outlined and pulses.
S32 KVBenchView::drawTiles(const KVFloaterBench& bench, S32 y, S32 width)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* big = DXFont::getFontSansSerifBig();
    const S32 lh = mLh;
    const S32 avail = width - 2 * kPad;
    const S32 cols = avail >= 340 ? 2 : 1;
    const S32 tw = (avail - (cols - 1) * kGap) / cols;
    const S32 th = 8 + (lh + 2) + (mBigH + 2) + 6 + 6 + (lh + 3) + 6;

    // idle shows the last saved run, otherwise the run in progress or just finished
    const bool live = bench.running() || bench.stage() == 4;
    const KVFloaterBench::Run* shown = live ? &bench.current() : (bench.history().empty() ? nullptr : &bench.history().back());
    const F64 now = (F64)LLTimer::getElapsedSeconds();

    for (S32 i = 0; i < KVFloaterBench::TEST_COUNT; ++i)
    {
        const S32 col = i % cols;
        const S32 row = i / cols;
        const S32 x = kPad + col * (tw + kGap);
        const S32 top = y - row * (th + kGap);
        const LLRect box(x, top, x + tw, top - th);
        const LLColor4& c = kTestColors[i];
        const bool active = bench.running() && bench.stage() == i;
        const bool have = shown && (live ? bench.haveResult(i) : true);

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(box, kGlass, true);
        const F32 pulse = active ? 0.55f + 0.35f * (F32)std::sin(now * 5.0) : 0.38f;
        dx_rect_2d(box, withAlpha(c, pulse), false);
        dx_rect_2d(LLRect(box.mLeft, box.mTop, box.mLeft + 3, box.mBottom), c, true);
        if (active) { dx_rect_2d(LLRect(box.mLeft - 1, box.mTop + 1, box.mRight + 1, box.mBottom - 1), withAlpha(c, 0.18f), false); }

        const S32 x0 = box.mLeft + 10;
        const S32 x1 = box.mRight - 8;
        S32 ty = box.mTop - 6;
        addText(mText, kvtr(KVFloaterBench::testName(i)), bold, x0, ty, c);
        addText(mText, have ? llformat("%d / 250", (S32)std::lround(KVFloaterBench::subScore(i, shown->value[i]))) : std::string("-- / 250"), sm, x1, ty, kDim, DXFont::RIGHT);
        ty -= lh + 2;

        const std::string value = have ? formatValue(i, shown->value[i]) : (active ? std::string("...") : std::string("---"));
        addText(mText, value, big, x0, ty, have ? kText : kMute);
        addText(mText, KVFloaterBench::testUnit(i), sm, x0 + big->getWidth(value) + 5, ty + mBigH - lh, kMute);
        ty -= mBigH + 2 + 6;

        const LLRect gauge(x0, ty, x1, ty - 6);
        dx_rect_2d(gauge, kvpalette::veil(0.07f), true);
        if (have)
        {
            const F32 f = (F32)std::clamp(shown->value[i] / KVFloaterBench::reference(i) * 0.5, 0.0, 1.0);
            dx_rect_2d(LLRect(gauge.mLeft, gauge.mTop, gauge.mLeft + std::max(1, (S32)(f * (F32)gauge.getWidth())), gauge.mBottom), c, true);
        }
        const S32 mx = (gauge.mLeft + gauge.mRight) / 2;
        dx_rect_2d(LLRect(mx, gauge.mTop + 2, mx + 1, gauge.mBottom - 2), kvpalette::veil(0.85f), true);
        ty -= 6 + 3;

        std::string note;
        LLColor4 note_color = kMute;
        // VSync holds the graphics test at the display's refresh rate, so its score says nothing about the card
        const bool capped = i == KVFloaterBench::TEST_GFX && (have ? shown->vsync : gSavedSettings.getBOOL("RenderVSyncEnable"));
        if (capped)
        {
            note = have ? kvtr("VSync on: capped by the display") : kvtr("VSync on: this score will be capped");
            note_color = kWarn;
        }
        else if (have)
        {
            const F64 pct = (shown->value[i] / KVFloaterBench::reference(i) - 1.0) * 100.0;
            note = kvtrf("[PERCENT] vs reference", { { "[PERCENT]", llformat("%+.0f%%", pct) } });
            if (i == KVFloaterBench::TEST_DISK && shown->diskWrite > 0.0)
            {
                note += llformat("  w %.0f r %.0f", shown->diskWrite, shown->diskRead);
            }
        }
        else
        {
            note = kvtrf("reference [VALUE] [UNIT]", { { "[VALUE]", formatValue(i, KVFloaterBench::reference(i)) }, { "[UNIT]", KVFloaterBench::testUnit(i) } });
        }
        addText(mText, fitText(sm, note, x1 - x0), sm, x0, ty, note_color);
    }
    const S32 rows = (KVFloaterBench::TEST_COUNT + cols - 1) / cols;
    return y - rows * th - (rows - 1) * kGap - kGap;
}

// [S24] the strip the graphics test draws its quad batch into; the floater draws the quads over it
S32 KVBenchView::drawStress(KVFloaterBench& bench, S32 y, S32 width)
{
    const S32 h = 46;
    const LLRect strip(kPad, y, width - kPad, y - h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(strip, kGlass, true);
    dx_rect_2d(strip, withAlpha(mA, 0.22f), false);
    addText(mText, kvtr("GRAPHICS STRESS VIEW"), DXFont::getFontSansSerifSmall(), strip.mLeft + 10, strip.mTop - 5, kMute);
    LLRect floater_rect = strip;
    floater_rect.translate(getRect().mLeft, getRect().mBottom);
    bench.setStressRect(floater_rect);
    return y - h - kGap;
}

// +--------------------------------------------------------------------------+
// | HISTORY, THIS COMPUTER, FOOT                                             |
// +--------------------------------------------------------------------------+

S32 KVBenchView::drawHistory(const KVFloaterBench& bench, S32 y, S32 width, bool open)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 lh = mLh;
    const std::vector<KVFloaterBench::Run>& hist = bench.history();
    const std::string count = llformat("%d", (S32)hist.size());
    drawSectionHeader(kvtr("HISTORY").c_str(), hist.size() == 1 ? kvtrf("[COUNT] run", { { "[COUNT]", count } }) : kvtrf("[COUNT] runs", { { "[COUNT]", count } }), 0, open, y, width);
    y -= mHeadH;
    if (!open) { return y - kGap; }

    const S32 x0 = kPad;
    const S32 x1 = width - kPad;
    y -= 4;

    // the trend of the Kmarks across runs, with the reference rig's 1000 and the best run marked
    const S32 chart_h = std::max(80, lh * 7);
    const LLRect c(x0, y, x1, y - chart_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(c, kGlass, true);
    dx_rect_2d(c, withAlpha(mA, 0.22f), false);
    if (hist.size() < 2)
    {
        addText(mText, kvtr("Run the benchmark twice to see a trend"), sm, (c.mLeft + c.mRight) / 2, (c.mTop + c.mBottom) / 2, kMute, DXFont::HCENTER, DXFont::VCENTER);
    }
    else
    {
        S32 hi = 1000, lo = 1000;
        for (const KVFloaterBench::Run& r : hist) { hi = std::max(hi, r.kmarks); lo = std::min(lo, r.kmarks); }
        const F32 top_v = (F32)hi * 1.08f;
        const F32 bot_v = (F32)lo * 0.9f;
        const F32 pad = 14.f;
        auto X = [&](size_t i) { return (F32)c.mLeft + pad + (F32)(c.getWidth() - 2 * (S32)pad) * (F32)i / (F32)(hist.size() - 1); };
        auto Y = [&](F32 v) { return (F32)c.mBottom + pad + (v - bot_v) / (top_v - bot_v) * (F32)(c.getHeight() - 2 * (S32)pad); };

        gDX.begin(DXRender::LINES);
        gDX.color4f(1.f, 1.f, 1.f, 0.06f);
        for (S32 i = 1; i < 4; ++i)
        {
            const F32 gy = (F32)c.mBottom + c.getHeight() * i / 4.f;
            gDX.vertex2f((F32)c.mLeft, gy); gDX.vertex2f((F32)c.mRight, gy);
        }
        gDX.color4f(1.f, 1.f, 1.f, 0.40f);
        for (F32 gx = (F32)c.mLeft; gx < (F32)c.mRight - 5.f; gx += 10.f) { gDX.vertex2f(gx, Y(1000.f)); gDX.vertex2f(gx + 5.f, Y(1000.f)); }
        gDX.end();
        addText(mText, kvtr("1000 reference"), sm, c.mLeft + 6, (S32)Y(1000.f) + lh + 2, kMute);

        std::vector<LLVector2> pts, dense;
        S32 best = 0;
        for (size_t i = 0; i < hist.size(); ++i)
        {
            pts.push_back(LLVector2(X(i), Y((F32)hist[i].kmarks)));
            if (hist[i].kmarks > hist[best].kmarks) { best = (S32)i; }
        }
        densify(pts, dense, 4);
        gDX.begin(DXRender::TRIANGLE_STRIP);
        for (const LLVector2& p : dense)
        {
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.34f);
            gDX.vertex2f(p.mV[0], p.mV[1]);
            gDX.color4f(mB.mV[0], mB.mV[1], mB.mV[2], 0.f);
            gDX.vertex2f(p.mV[0], (F32)c.mBottom);
        }
        gDX.end();
        ribbon(dense, 2.8f, withAlpha(mB, 0.22f));
        ribbon(dense, 0.9f, mA);
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const bool is_best = (S32)i == best;
            fillCircle(pts[i].mV[0], pts[i].mV[1], is_best ? 5.f : 3.6f, is_best ? kWarn : kGlass);
            if (!is_best) { fillCircle(pts[i].mV[0], pts[i].mV[1], 2.2f, mA); }
        }
    }
    y -= chart_h + 6;

    // the newest runs, newest first
    const S32 row_h = lh + 10;
    const S32 rows = (S32)std::min<size_t>(hist.size(), 6);
    if (rows > 0)
    {
        const LLRect list(x0, y, x1, y - rows * row_h - 2);
        dx_rect_2d(list, kGlass, true);
        dx_rect_2d(list, withAlpha(mA, 0.22f), false);
        S32 best_k = 0;
        for (const KVFloaterBench::Run& r : hist) { best_k = std::max(best_k, r.kmarks); }
        S32 ry = list.mTop - 1;
        for (S32 n = 0; n < rows; ++n)
        {
            const KVFloaterBench::Run& r = hist[hist.size() - 1 - n];
            const S32 mid = ry - row_h / 2;
            const bool is_best = r.kmarks == best_k;
            addText(mText, llformat("%d", (S32)hist.size() - n), sm, list.mLeft + 28, mid, kMute, DXFont::RIGHT, DXFont::VCENTER);
            addText(mText, dateText(r.when), sm, list.mLeft + 38, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
            const std::string subs = llformat("%d / %d / %d / %d",
                (S32)std::lround(KVFloaterBench::subScore(0, r.value[0])), (S32)std::lround(KVFloaterBench::subScore(1, r.value[1])),
                (S32)std::lround(KVFloaterBench::subScore(2, r.value[2])), (S32)std::lround(KVFloaterBench::subScore(3, r.value[3])));
            const S32 sub_w = sm->getWidth(subs);
            const bool room = list.getWidth() > 250 + sub_w;
            if (room) { addText(mText, subs, sm, list.mRight - 8, mid, kMute, DXFont::RIGHT, DXFont::VCENTER); }
            const std::string kmarks_text = llformat("%d", r.kmarks);
            addText(mText, is_best ? kvtrf("[SCORE]  best", { { "[SCORE]", kmarks_text } }) : kmarks_text, sm, list.mRight - 8 - (room ? sub_w + 18 : 0), mid, is_best ? kWarn : kText, DXFont::RIGHT, DXFont::VCENTER);
            ry -= row_h;
        }
        y -= rows * row_h + 2 + 6;
    }
    return y - 2;
}

S32 KVBenchView::drawSystem(const KVFloaterBench& bench, S32 y, S32 width, bool open)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    drawSectionHeader(kvtr("THIS COMPUTER").c_str(), kvtr("what was measured"), 1, open, y, width);
    y -= mHeadH;
    if (!open) { return y - kGap; }

    const S32 x0 = kPad;
    const S32 x1 = width - kPad;
    y -= 4;
    const std::vector<KVFloaterBench::SystemRow>& rows = bench.system();
    const S32 row_h = mLh + 4;
    const LLRect box(x0, y, x1, y - (S32)rows.size() * row_h - 14);
    dx_rect_2d(box, kGlass, true);
    dx_rect_2d(box, withAlpha(kWarn, 0.22f), false);
    S32 ry = box.mTop - 7;
    S32 label_w = 0;
    for (const KVFloaterBench::SystemRow& r : rows) { label_w = std::max(label_w, sm->getWidth(kvtr(r.label.c_str()))); }
    for (const KVFloaterBench::SystemRow& r : rows)
    {
        addText(mText, kvtr(r.label.c_str()), sm, box.mLeft + 12, ry, kMute);
        addText(mText, fitText(sm, r.value, box.getWidth() - label_w - 36), sm, box.mLeft + 12 + label_w + 14, ry, kText);
        ry -= row_h;
    }
    return box.mBottom - kGap;
}

S32 KVBenchView::drawFoot(const KVFloaterBench& bench, S32 y, S32 width)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 h = mLh + 10;
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    const bool any = !bench.history().empty() || bench.stage() == 4;
    S32 x = kPad;

    const S32 cw = sm->getWidth(kvtr("Copy result")) + 22;
    const LLRect copy(x, y, x + cw, y - h);
    drawChip(copy, kvtr("Copy result"), false, any, over(copy));
    if (any)
    {
        Hit hit;
        hit.rect = copy;
        hit.kind = HIT_COPY;
        mHits.push_back(hit);
    }
    x += cw + 6;

    const bool armed = now < mClearArmedUntil;
    const std::string clear_label = armed ? kvtr("Click again to clear") : kvtr("Clear history");
    const S32 xw = sm->getWidth(clear_label) + 22;
    const LLRect clear(x, y, x + xw, y - h);
    drawChip(clear, clear_label, armed, !bench.history().empty(), over(clear));
    if (!bench.history().empty())
    {
        Hit hit;
        hit.rect = clear;
        hit.kind = HIT_CLEAR;
        mHits.push_back(hit);
    }

    if (now < mToastUntil)
    {
        addText(mText, kvtr("Copied to the clipboard"), sm, width - kPad, y - h / 2, kGood, DXFont::RIGHT, DXFont::VCENTER);
    }
    return y - h - kPad;
}

// +--------------------------------------------------------------------------+
// | FRAME AND INPUT                                                          |
// +--------------------------------------------------------------------------+

void KVBenchView::draw()
{
    KVFloaterBench* bench = getParentByType<KVFloaterBench>();
    if (!bench)
    {
        LLView::draw();
        return;
    }

    static LLCachedControl<bool> compact_pref(gSavedSettings, "KVBenchCompact", false);
    static LLCachedControl<U32> closed_pref(gSavedSettings, "KVBenchClosedMask", 2U);
    const bool compact = compact_pref;
    const U32 closed_mask = closed_pref;
    themeColors(kvui::windowTheme(this), mA, mB);

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBigH = DXFont::getFontSansSerifBig()->getLineHeight();
    mHugeH = DXFont::getFontSansSerifHuge()->getLineHeight();
    mToolbarH = mLh + 12;
    mHeadH = std::max(26, bold->getLineHeight() + 10);

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mViewH = H;
    mHits.clear();

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    S32 y = H - mToolbarH - kPad + mScroll;
    const S32 content_top = y;
    y = drawHero(*bench, y, W);
    y = drawRunRow(*bench, y, W);
    y = drawTiles(*bench, y, W);
    if (!compact)
    {
        const S32 y_extra = y;
        y = drawStress(*bench, y, W);
        const S32 y_hist = y;
        y = drawHistory(*bench, y, W, (closed_mask & 1u) == 0);
        mCurTotalH[0] = y_hist - y;
        if ((closed_mask & 1u) == 0) { mOpenTotalH[0] = mCurTotalH[0]; }
        const S32 y_sys = y;
        y = drawSystem(*bench, y, W, (closed_mask & 2u) == 0);
        mCurTotalH[1] = y_sys - y;
        if ((closed_mask & 2u) == 0) { mOpenTotalH[1] = mCurTotalH[1]; }
        y = drawFoot(*bench, y, W);
        mExtraH = y_extra - y;
    }
    else if (bench->stage() == 3)
    {
        // the graphics test needs its strip even in compact mode, for the few seconds it runs
        y = drawStress(*bench, y, W);
    }
    const S32 content_h = content_top - y + kPad;
    const S32 view_h = H - mToolbarH;
    mScrollMax = std::max(0, content_h - view_h);
    mScroll = std::clamp(mScroll, 0, mScrollMax);
    {
        LLLocalClipRect content_clip(LLRect(0, H - mToolbarH, W, 0));
        flushText(mText);
    }

    // toolbar on top
    {
        const LLRect bar(0, H, W, H - mToolbarH);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(bar, kBar, true);
        dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));

        const std::string theme_label = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const std::string compact_label = kvtr("Compact");
        const S32 tw = sm->getWidth(theme_label) + 16;
        const S32 cw = sm->getWidth(compact_label) + 16;
        const std::string title = kvui::headTitle("S24 " + kvtr("Benchmark"));
        if (bold->getWidth(title) + 2 * kPad + tw + cw + 2 * kPad + 10 <= W)
        {
            addText(mText, title, bold, kPad, H - mToolbarH / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        }
        S32 x = W - kPad;
        auto button = [&](const std::string& label, S32 w, HitKind kind, bool on)
        {
            const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
            drawChip(r, label, on, true, over(r));
            Hit hit;
            hit.rect = r;
            hit.kind = kind;
            mHits.push_back(hit);
            x -= w + 5;
        };
        button(compact_label, cw, HIT_COMPACT, compact);
        button(theme_label, tw, HIT_THEME, false);
        flushText(mText);
    }

    LLView::draw();
}

bool KVBenchView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    KVFloaterBench* bench = getParentByType<KVFloaterBench>();
    const Hit* h = hitAt(x, y);
    if (!bench || !h)
    {
        return LLView::handleMouseDown(x, y, mask);
    }
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    switch (h->kind)
    {
    case HIT_RUN:
        if (bench->running()) { bench->stopRun(); } else { bench->startRun(); }
        break;
    case HIT_COPY:
        bench->copyResult();
        mToastUntil = now + 1.8;
        break;
    case HIT_CLEAR:
        if (now < mClearArmedUntil) { bench->clearHistory(); mClearArmedUntil = 0.0; }
        else { mClearArmedUntil = now + 3.0; }
        break;
    case HIT_THEME:
        kvui::nextWindowTheme(this);
        break;
    case HIT_COMPACT:
    {
        // compact hides the stress strip, history and this computer: the window shrinks by what they take
        const bool on = !gSavedSettings.getBOOL("KVBenchCompact");
        gSavedSettings.setBOOL("KVBenchCompact", on);
        const S32 extra = mExtraH > 0 ? mExtraH : 46 + kGap + sectionTotalH(0, true) + sectionTotalH(1, false) + mLh + 10 + kPad;
        bench->resizeBy(on ? -extra : extra);
        break;
    }
    case HIT_SECTION:
    {
        // folding a section shrinks the window by its body, unfolding grows it back
        const U32 mask_bits = gSavedSettings.getU32("KVBenchClosedMask");
        const bool opening = (mask_bits & (1u << h->arg)) != 0;
        const S32 delta = opening ? sectionTotalH(h->arg, true) - mCurTotalH[h->arg] : mCurTotalH[h->arg] - sectionTotalH(h->arg, false);
        gSavedSettings.setU32("KVBenchClosedMask", mask_bits ^ (1u << h->arg));
        bench->resizeBy(opening ? delta : -delta);
        break;
    }
    }
    return true;
}

bool KVBenchView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    return true;
}

void KVBenchView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVBenchView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::clamp(mScroll + clicks * 48, 0, mScrollMax);
    return true;
}
