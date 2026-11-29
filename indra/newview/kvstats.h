/**
 * @file kvstats.h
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

#pragma once

#include "stdtypes.h"

#include <string>
#include <vector>

// +--------------------------------------------------------------------------+
// | KVStats - ten samples a second of every statistic the floater shows      |
// |                                                                          |
// | Sources: the LLTrace stats the old statistics floater read (resolved by  |
// | the same names), per-frame timing counted here, and a few direct reads   |
// | (process memory, VRAM from DXGI, the KVRAM cache, the texture queues).   |
// | Samples go into a ring of ten minutes. Everything is allocated by        |
// | activate() and freed by deactivate(), which the floater calls on open    |
// | and close, so with the floater closed this costs nothing.                |
// | Main thread only.                                                        |
// +--------------------------------------------------------------------------+

// [S24] the floater's sections, in display order
enum class KVStatSection : U8
{
    Basic,
    Render,
    Texture,
    Network,
    Simulator,
    Memory,
    Count
};

// [S24] one statistic's description; the numbers live in the history ring
struct KVStatSeries
{
    std::string id;
    std::string label;
    std::string unit;
    std::string source;         // short tag shown on the tile: where the number comes from
    KVStatSection section = KVStatSection::Basic;
    int decimals = 1;
    bool hasThresholds = false; // warn/crit colour the value
    bool higherIsBetter = false;
    F32 warn = 0.f;
    F32 crit = 0.f;
    bool hasFixedRange = false; // the graph axis is fixed (percentages and the like)
    F32 fixedLo = 0.f;
    F32 fixedHi = 1.f;
    F32 budget = 0.f;           // > 0: a ceiling drawn on the graph (VRAM budget, cache budget), refreshed live
};

class KVStats
{
public:
    static constexpr F64 kHz = 10.0;          // samples per second
    static constexpr U32 kCapacity = 6000;    // ten minutes

    // [S24] allocates the history and starts sampling; safe to call when already active
    static void activate();

    // [S24] stops sampling and frees the history
    static void deactivate();

    static bool active();

    // [S24] once per frame while the floater is drawing: counts the frame and takes a sample when one is due
    static void onFrame();

    // [S24] the series, fixed for the life of one activation
    static U32 seriesCount();
    static const KVStatSeries& series(U32 index);

    // [S24] samples held, oldest first; value() is NaN where a series had no reading
    static U32 sampleCount();
    static F32 value(U32 seriesIndex, U32 sampleIndex);
    static F64 time(U32 sampleIndex);

    // [S24] the newest reading of a series, NaN if it has none
    static F32 latest(U32 seriesIndex);

    // [S24] seconds since the newest sample
    static F64 sinceLastSample();

    // [S24] frames that took far longer than the typical frame, for the graph ticks
    struct Event
    {
        F64 time = 0.0;
    };
    static const std::vector<Event>& hitches();

    // [S24] id of a series to its index, -1 when it is not present (a stat that is not registered is left out)
    static int indexOf(const std::string& id);
};
