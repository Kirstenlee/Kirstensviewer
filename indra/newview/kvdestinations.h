/**
 * @file kvdestinations.h
 * @brief S24 Destinations: the frame round the Destination Guide web page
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

#ifndef LL_KVDESTINATIONS_H
#define LL_KVDESTINATIONS_H

#include "llview.h"

#include <string>
#include <vector>

// The body of the Destinations floater (LLFloaterDestinations): navigation, category shortcuts, the list of more
// categories, the frame the web page sits in, its loading and failed states, and the start page choice.
// The floater owns the web control and does the navigating.
class KVDestinationsView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // drawn by the floater after its children, in the floater's coordinates: the list over the web page
    void drawOverlay();
    // the floater asks first, because the web page covers the list and would take the click
    bool overlayMouseDown(S32 x, S32 y);
    void overlayHover(S32 x, S32 y);
    void closeList() { mListOpen = false; }

protected:
    friend class LLUICtrlFactory;
    KVDestinationsView(const Params& p) : LLView(p) {}

private:
    enum Action { A_NONE, A_DISP, A_BACK, A_FORWARD, A_HOME, A_RELOAD, A_COPY, A_BROWSER, A_GO, A_MORE, A_PIN };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; std::string tip; };

    std::vector<Hit> mHits;
    std::vector<Hit> mListHits;
    bool mListOpen = false;
    LLRect mMoreButton;      // in this view
    LLHandle<LLView> mWebCtrl;   // [S24] the floater's web control, kept once found
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    S32 mOverX = -1;         // pointer in floater coordinates
    S32 mOverY = -1;
};

#endif  // LL_KVDESTINATIONS_H
