/**
 * @file kvblackbox.h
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

#pragma once

#include "stdtypes.h"

#include <string>
#include <vector>

// +--------------------------------------------------------------------------+
// | KVblackbox - answers "why did it just stutter?" after the fact           |
// |                                                                          |
// | While on, every frame writes one fixed record (wall time, CPU time and   |
// | the per-phase CPU split of FTM_FRAME's child timers, the GPU pass times  |
// | and a few work counters) into a ring. A frame far above the rolling      |
// | median freezes a snapshot of the frames before it and a one-line         |
// | verdict that names the phase and the counters that jumped. Off by        |
// | default; when off the only cost is one static bool test per frame.       |
// |                                                                          |
// | Main thread only, except the CSV write (worker, from a copied buffer).   |
// | Console: blackbox on|off|status|list|events|dump|clear                   |
// +--------------------------------------------------------------------------+
// [S24] one frame as the floater's graph draws it; gpu_ms is -1 until the GPU result has been paired in
struct KVBlackboxSample
{
    F32 wall_ms = 0.f;
    F32 cpu_ms = 0.f;
    F32 gpu_ms = -1.f;
    bool hitch = false;     // this frame froze a hitch snapshot
    bool event = false;     // first frame after a marked event (teleport, outfit change ...)
};

// [S24] one marked event and how long the scene took to settle after it
struct KVBlackboxEvent
{
    std::string name;
    F32 age_s = 0.f;            // seconds since the event
    bool settled = false;       // the work queues went quiet and stayed quiet
    bool timed_out = false;     // still busy when the watch gave up
    F32 settle_s = 0.f;         // seconds from the event to quiet (elapsed time so far when still settling)
    F32 peak_decode = 0.f;      // highest texture decode backlog seen
    F32 peak_fetch = 0.f;       // highest texture fetch request count seen
    U32 shader_compiles = 0;    // shaders compiled while settling
};

// [S24] one frozen hitch for the floater's list
struct KVBlackboxHitchInfo
{
    U32 frame = 0;
    F32 age_s = 0.f;        // seconds since it happened
    F32 wall_ms = 0.f;
    F32 median_ms = 0.f;
    std::string verdict;
};

// [S24] rolling medians over the newest frames, for the floater's header line
struct KVBlackboxSummary
{
    bool active = false;
    U32 frames = 0;
    U32 hitches = 0;
    F32 wall_ms = 0.f;
    F32 cpu_ms = 0.f;
    F32 gpu_ms = -1.f;      // -1 when no GPU time has been paired in yet
    F32 decode_queue = 0.f; // texture decode backlog now
    F32 fetch_queue = 0.f;  // texture fetch requests in flight now
    F32 objects = 0.f;      // objects in the world now
    U32 shader_compiles = 0; // shader compiles in the summary window
};

class KVBlackbox
{
public:
    // [S24] true while recording; the per-frame hook's whole cost when off
    static bool active() { return sActive; }

    // [S24] starts (allocates the ring) or stops (frees it) recording; driven by the KVBlackboxEnabled setting
    static void setEnabled(bool enabled);

    // [S24] once per frame from LLAppViewer::frame(), right after the frame recording rolls over
    static void onFrame();

    // [S24] drops recorded frames, hitches and events, keeps recording
    static void clear();

    // [S24] settle clock: call where something big just happened (login, teleport arrival, region change, outfit or
    // graphics change). While recording, the recorder then watches the texture and shader work until it goes quiet.
    // Rare events only; when not recording the whole cost is this inline test.
    static void markEvent(const char* name) { if (sActive) markEventImpl(name); }

    // [S24] marked events, newest first
    static void eventList(std::vector<KVBlackboxEvent>& out);

    // [S24] the events as console text
    static std::string events();

    // [S24] human-readable state and the latest hitches, for the console
    static std::string status();

    // [S24] the CPU phase timers the recorder resolved (FTM_FRAME's children)
    static std::string phaseList();

    // [S24] writes the ring and the hitch list to CSV files in the logs folder on a worker thread;
    // returns what happened (the ring file path, or why nothing was written)
    static std::string dump();

    // [S24] floater feeds, all copies for the main thread: the newest max_frames frames oldest first (returns how many)
    static U32 graph(std::vector<KVBlackboxSample>& out, U32 max_frames);

    // [S24] frozen hitches, newest first
    static void hitchList(std::vector<KVBlackboxHitchInfo>& out);

    // [S24] changes whenever the hitch list or any verdict in it changes, so the floater rebuilds its list only then
    static U32 hitchRevision();

    // [S24] medians of the newest frames
    static KVBlackboxSummary summary();

    // [S24] the average of the newest few frames' wall and CPU time and the newest GPU time already paired in (-1 when
    // there is none yet); false while not recording. For the statistics floater's Basic section.
    static bool latestFrame(F32& wall_ms, F32& cpu_ms, F32& gpu_ms);

private:
    static void markEventImpl(const char* name);

    static bool sActive;
};
