/**
 * @file kvwelcomepack.h
 * @brief S24 Welcome Pack: the frame round the avatar picker page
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

#ifndef LL_KVWELCOMEPACK_H
#define LL_KVWELCOMEPACK_H

#include "llview.h"

// The body of the Avatar Welcome Pack floater: header, state, the frame the web page sits in and the buttons under it.
// The floater (LLFloaterAvatarWelcomePack) owns the web control and says what state the page is in.
class KVWelcomeView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    enum State { LOADING, READY, FAILED };

    void setState(State state) { mState = state; }
    State state() const { return mState; }

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // drawn by the floater after its children, in the floater's own coordinates: the cover over the page while it loads
    void drawOverlay();

protected:
    friend class LLUICtrlFactory;
    KVWelcomeView(const Params& p);

private:
    enum Action { A_NONE, A_DISP, A_OUTFITS, A_APPEARANCE, A_RELOAD };
    struct Hit { LLRect rect; Action action = A_NONE; };

    State mState = LOADING;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif  // LL_KVWELCOMEPACK_H
