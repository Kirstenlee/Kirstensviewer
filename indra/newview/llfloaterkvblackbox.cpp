/**
 * @file llfloaterkvblackbox.cpp
 * @brief KVblackbox floater - live frame-time graph, medians and the hitch list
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

#include "llfloaterkvblackbox.h"

#include "DXRender2DUtils.h"
#include "llbutton.h"
#include "llpanel.h"
#include "llscrolllistctrl.h"
#include "lltextbox.h"
#include "llrender.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | LLFloaterKVBlackbox - frame recorder front end                           |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     CONSTRUCTION | REFRESH | GRAPH | ACTIONS                  |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | CONSTRUCTION                                                             |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr U32 kGraphFrames = 240;           // about four seconds at 60 fps
    constexpr F32 kSummaryInterval = 0.25f;     // seconds between medians line updates
    constexpr F32 kHitchInterval = 1.0f;        // seconds between list rebuilds when nothing changed (ages move)
    constexpr F32 kMinGraphMs = 33.4f;          // the graph always shows at least the 30 fps line
    constexpr F32 kMaxGraphMs = 250.f;          // a single huge stall must not flatten everything else
}

// [S24]
LLFloaterKVBlackbox::LLFloaterKVBlackbox(const LLSD& key)
    : LLFloater(key)
{
}

// [S24] binds the child controls and wires the two buttons
bool LLFloaterKVBlackbox::postBuild()
{
    mGraphArea = getChild<LLPanel>("graph_area");
    mSummaryText = getChild<LLTextBox>("summary_text");
    mCountersText = getChild<LLTextBox>("counters_text");
    mEventText = getChild<LLTextBox>("event_text");
    mStatusText = getChild<LLTextBox>("status_text");
    mHitchList = getChild<LLScrollListCtrl>("hitch_list");

    getChild<LLButton>("clear_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onClear(); });
    getChild<LLButton>("dump_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onDump(); });

    refreshSummary();
    refreshHitches();
    return true;
}

// +--------------------------------------------------------------------------+
// | REFRESH - text and list, throttled                                       |
// +--------------------------------------------------------------------------+

// [S24] feeds the recorder's data to the controls, then draws the graph over the graph panel
void LLFloaterKVBlackbox::draw()
{
    const F32 dt = LLFrameTimer::getFrameDeltaTimeF32();
    mSummaryTimer += dt;
    mHitchTimer += dt;
    if (mSummaryTimer >= kSummaryInterval)
    {
        mSummaryTimer = 0.f;
        refreshSummary();
    }
    if (mShownRevision != KVBlackbox::hitchRevision() || mHitchTimer >= kHitchInterval)
    {
        mHitchTimer = 0.f;
        refreshHitches();
    }

    LLFloater::draw();
    drawGraph();
}

// [S24] medians line: rolling wall, CPU and GPU frame time plus the frame and hitch counts
void LLFloaterKVBlackbox::refreshSummary()
{
    const KVBlackboxSummary s = KVBlackbox::summary();
    if (!s.active)
    {
        mSummaryText->setText(std::string("Recording is off. Tick Record to start."));
        mCountersText->setText(std::string());
        mEventText->setText(std::string());
        return;
    }
    if (s.frames == 0)
    {
        mSummaryText->setText(std::string("Recording... waiting for the first frames."));
        mCountersText->setText(std::string());
        mEventText->setText(std::string());
        return;
    }

    char gpu[32];
    if (s.gpu_ms >= 0.f)
    {
        snprintf(gpu, sizeof(gpu), "%.1f ms", s.gpu_ms);
    }
    else
    {
        snprintf(gpu, sizeof(gpu), "n/a");
    }
    char buf[256];
    snprintf(buf, sizeof(buf), "Median: wall %.1f ms | CPU %.1f ms | GPU %s   -   %u frames recorded, %u hitches",
        s.wall_ms, s.cpu_ms, gpu, s.frames, s.hitches);
    mSummaryText->setText(std::string(buf));

    snprintf(buf, sizeof(buf), "Now: texture decode backlog %.0f | fetch requests %.0f | objects %.0f   -   shader compiles in the window: %u",
        s.decode_queue, s.fetch_queue, s.objects, s.shader_compiles);
    mCountersText->setText(std::string(buf));

    // settle clock: the newest marked event
    std::vector<KVBlackboxEvent> events;
    KVBlackbox::eventList(events);
    if (events.empty())
    {
        mEventText->setText(std::string("Events: none yet (teleport, region or outfit change, graphics change)."));
        return;
    }
    const KVBlackboxEvent& e = events.front();
    if (e.settled)
    {
        snprintf(buf, sizeof(buf), "Last event: %s, %.0f s ago - settled in %.1f s (peak decode %.0f, fetch %.0f, %u shader compiles)",
            e.name.c_str(), e.age_s, e.settle_s, e.peak_decode, e.peak_fetch, e.shader_compiles);
    }
    else if (e.timed_out)
    {
        snprintf(buf, sizeof(buf), "Last event: %s - still busy after %.0f s (peak decode %.0f, fetch %.0f)",
            e.name.c_str(), e.settle_s, e.peak_decode, e.peak_fetch);
    }
    else
    {
        snprintf(buf, sizeof(buf), "Last event: %s - settling, %.1f s so far (peak decode %.0f, fetch %.0f)",
            e.name.c_str(), e.settle_s, e.peak_decode, e.peak_fetch);
    }
    mEventText->setText(std::string(buf));
}

// [S24] rebuilds the hitch list (newest first), keeping the scroll position
void LLFloaterKVBlackbox::refreshHitches()
{
    mShownRevision = KVBlackbox::hitchRevision();

    std::vector<KVBlackboxHitchInfo> hitches;
    KVBlackbox::hitchList(hitches);

    const S32 scroll = mHitchList->getScrollPos();
    mHitchList->clearRows();
    for (const KVBlackboxHitchInfo& h : hitches)
    {
        char ago[24];
        char wall[24];
        snprintf(ago, sizeof(ago), "%.0f s", h.age_s);
        snprintf(wall, sizeof(wall), "%.0f", h.wall_ms);

        LLSD row;
        row["columns"][0]["column"] = "frame";
        row["columns"][0]["value"] = std::to_string(h.frame);
        row["columns"][1]["column"] = "ago";
        row["columns"][1]["value"] = std::string(ago);
        row["columns"][2]["column"] = "wall";
        row["columns"][2]["value"] = std::string(wall);
        row["columns"][3]["column"] = "verdict";
        row["columns"][3]["value"] = h.verdict;
        mHitchList->addElement(row);
    }
    mHitchList->setScrollPos(scroll);
}

// +--------------------------------------------------------------------------+
// | GRAPH - wall, CPU and GPU lines with hitch markers                       |
// +--------------------------------------------------------------------------+

// [S24] draws over the graph panel's rectangle (floater-local coordinates, after the children have drawn)
void LLFloaterKVBlackbox::drawGraph()
{
    if (!mGraphArea)
    {
        return;
    }

    const LLRect r = mGraphArea->getRect();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(r, LLColor4(0.f, 0.f, 0.f, 0.65f), true);

    KVBlackbox::graph(mSamples, kGraphFrames);
    const size_t n = mSamples.size();
    if (n >= 2)
    {
        // vertical scale: the 30 fps line at minimum, grown to fit the worst frame shown
        F32 max_ms = kMinGraphMs;
        for (const KVBlackboxSample& s : mSamples)
        {
            max_ms = std::max(max_ms, std::min(kMaxGraphMs, s.wall_ms * 1.1f));
        }

        const S32 inner_h = r.getHeight() - 2;
        const F32 step = (F32)(r.getWidth() - 2) / (F32)(n - 1);
        auto xOf = [&](size_t i) { return r.mLeft + 1 + (S32)(step * (F32)i); };
        auto yOf = [&](F32 ms) { return r.mBottom + 1 + (S32)((F32)inner_h * llclamp(ms / max_ms, 0.f, 1.f)); };

        // 60 and 30 fps guide lines
        const LLColor4 guide(0.5f, 0.5f, 0.5f, 0.45f);
        dx_line_2d(r.mLeft + 1, yOf(16.7f), r.mRight - 1, yOf(16.7f), guide);
        dx_line_2d(r.mLeft + 1, yOf(33.3f), r.mRight - 1, yOf(33.3f), guide);

        // hitch (red) and event (blue) markers behind the lines
        const LLColor4 hitch_color(1.f, 0.25f, 0.25f, 0.8f);
        const LLColor4 event_color(0.4f, 0.6f, 1.f, 0.9f);
        for (size_t i = 0; i < n; ++i)
        {
            if (mSamples[i].event)
            {
                dx_line_2d(xOf(i), r.mBottom + 1, xOf(i), r.mTop - 1, event_color);
            }
            if (mSamples[i].hitch)
            {
                dx_line_2d(xOf(i), r.mBottom + 1, xOf(i), r.mTop - 1, hitch_color);
            }
        }

        const LLColor4 wall_color(0.9f, 0.9f, 0.9f, 0.95f);
        const LLColor4 cpu_color(0.3f, 0.9f, 0.4f, 0.95f);
        const LLColor4 gpu_color(1.f, 0.6f, 0.2f, 0.95f);
        for (size_t i = 1; i < n; ++i)
        {
            const KVBlackboxSample& a = mSamples[i - 1];
            const KVBlackboxSample& b = mSamples[i];
            dx_line_2d(xOf(i - 1), yOf(a.wall_ms), xOf(i), yOf(b.wall_ms), wall_color);
            dx_line_2d(xOf(i - 1), yOf(a.cpu_ms), xOf(i), yOf(b.cpu_ms), cpu_color);
            if (a.gpu_ms >= 0.f && b.gpu_ms >= 0.f) // the newest frames have no GPU time yet
            {
                dx_line_2d(xOf(i - 1), yOf(a.gpu_ms), xOf(i), yOf(b.gpu_ms), gpu_color);
            }
        }
    }

    dx_rect_2d(r, LLColor4(0.4f, 0.4f, 0.4f, 0.9f), false);
}

// +--------------------------------------------------------------------------+
// | ACTIONS                                                                  |
// +--------------------------------------------------------------------------+

// [S24] drops the recorded frames and hitches, recording continues
void LLFloaterKVBlackbox::onClear()
{
    KVBlackbox::clear();
    mStatusText->setText(std::string("Cleared."));
    refreshHitches();
}

// [S24] writes the ring and hitch list to CSV on a worker; the status line shows where
void LLFloaterKVBlackbox::onDump()
{
    std::string result = KVBlackbox::dump();
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r'))
    {
        result.pop_back();
    }
    mStatusText->setText(result);
}
