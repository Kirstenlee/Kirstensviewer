/**
 * @file kvgestures.h
 * @brief S24 Gestures: the body of the Gestures window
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

#ifndef LL_KVGESTURES_H
#define LL_KVGESTURES_H

#include "llview.h"
#include "lluuid.h"

#include <string>
#include <vector>

// The body of the Gestures floater (LLFloaterGesture): search and filters, the list, Play / Edit / Copy trigger, the tool
// row and the status line. The floater keeps all the logic: its list and buttons stay as hidden state that this view reads
// and presses; the search box and the More menu button are real controls placed by the view.
class KVGesturesView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // up and down in the list as shown, return plays; false when the key is not one of these
    bool listKey(KEY key, MASK mask);

protected:
    friend class LLUICtrlFactory;
    KVGesturesView(const Params& p) : LLView(p) {}

private:
    enum Action { A_NONE, A_DISP, A_FILTER, A_SORT, A_BOX, A_ROW, A_PLAY, A_EDIT, A_COPY, A_NEW, A_ACTIVATE, A_DELETE, A_STOPALL };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; std::string tip; };
    struct Row
    {
        LLUUID id;
        std::string name, trigger, key, sortKey;
        bool active = false, playing = false, selected = false, triggerClash = false, keyClash = false;
    };

    template <class T> T* find(const char* name);
    void gather();
    void select(S32 row, MASK mask);
    void press(const char* name);

    std::vector<Row> mRows;     // as filtered and sorted for showing
    S32 mTotal = 0;
    S32 mActiveCount = 0;
    S32 mClashCount = 0;
    S32 mPlayingCount = 0;
    S32 mFilter = 0;            // all, active, with a key
    S32 mSort = 0;              // name, chat, key
    S32 mScroll = 0;
    S32 mPage = 1;
    S32 mAnchor = -1;
    LLUUID mShow;               // a row to be scrolled into view
    std::string mSearch;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    LLRect mListRect;
};

#endif  // LL_KVGESTURES_H
