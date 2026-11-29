/**
 * @file llfloaterkvblackbox.h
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

#pragma once

#include "llfloater.h"
#include "kvblackbox.h"

#include <vector>

class LLPanel;
class LLScrollListCtrl;
class LLTextBox;

// +--------------------------------------------------------------------------+
// | LLFloaterKVBlackbox - the recorder's graphical front end                 |
// |                                                                          |
// | Reads KVBlackbox only while it is open and visible, so a closed floater  |
// | costs nothing. Recording itself is the KVBlackboxEnabled setting (the    |
// | Record checkbox is bound to it); this floater never owns recorder state. |
// +--------------------------------------------------------------------------+
class LLFloaterKVBlackbox : public LLFloater
{
public:
    LLFloaterKVBlackbox(const LLSD& key);
    ~LLFloaterKVBlackbox() override = default;

    bool postBuild() override;
    void draw() override;

private:
    void refreshSummary();
    void refreshHitches();
    void drawGraph();
    void onClear();
    void onDump();

    LLPanel* mGraphArea = nullptr;
    LLTextBox* mSummaryText = nullptr;
    LLTextBox* mCountersText = nullptr;
    LLTextBox* mEventText = nullptr;
    LLTextBox* mStatusText = nullptr;
    LLScrollListCtrl* mHitchList = nullptr;

    std::vector<KVBlackboxSample> mSamples;
    U32 mShownRevision = 0;
    F32 mSummaryTimer = 0.f;
    F32 mHitchTimer = 0.f;
};
