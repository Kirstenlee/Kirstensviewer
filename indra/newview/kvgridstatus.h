/**
 * @file kvgridstatus.h
 * @brief S24 Grid Status: the status data drawn natively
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

#ifndef LL_KVGRIDSTATUS_H
#define LL_KVGRIDSTATUS_H

#include "llview.h"

#include <set>
#include <string>
#include <vector>

// The body of the Grid Status floater: the verdict, the services in their groups with anything planned or open above
// them, the recent notices with their timelines, and a button for the full page in the web browser.
class KVGridStatusView : public LLView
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
    KVGridStatusView(const Params& p) : LLView(p) {}

private:
    enum Action { A_NONE, A_DISP, A_TAB, A_REFRESH, A_PAGE, A_OPEN };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; std::string key; };

    S32 mTab = 0;
    S32 mScroll = 0;
    S32 mContent = 0;                   // height of what was drawn last, to limit the scroll
    S32 mPage = 0;
    std::set<std::string> mToggled;      // groups and notices flipped from how they open by themselves
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif  // LL_KVGRIDSTATUS_H
