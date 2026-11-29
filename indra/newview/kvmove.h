/**
 * @file kvmove.h
 * @brief S24 Walk / Run / Fly: a large, stretchable movement window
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

#ifndef LL_KVMOVE_H
#define LL_KVMOVE_H

#include "llview.h"

// The body of the Walk / Run / Fly floater (LLFloaterMove): direction buttons, the three modes, Stand / Stop Flying / Stop,
// and the choice of momentary or toggle buttons. A button shows its icon alone when small; the word and then the key
// appear as there is room. The classic buttons stay as hidden state: the mode buttons are pressed from here.
class KVMoveView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    enum Dir { D_TURN_LEFT, D_FORWARD, D_TURN_RIGHT, D_UP, D_STEP_LEFT, D_BACK, D_STEP_RIGHT, D_DOWN, D_COUNT };

    ~KVMoveView() override;

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseCaptureLost() override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // a momentary button was let go, wherever the release happened
    void releaseHeld();
    // every direction stops: closing, minimising, teleporting, sitting
    void stopAll();

protected:
    friend class LLUICtrlFactory;
    KVMoveView(const Params& p);

private:
    enum Action { A_NONE, A_DIR, A_WALK, A_RUN, A_FLY, A_STAND, A_STOP_FLY, A_STOP, A_MOMENTARY, A_TOGGLE, A_CAMERA, A_SIZE, A_DISP };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; std::string tip; };

    static void onIdle(void* data);
    void drive();
    void setDir(S32 dir, bool on);
    bool anyActive() const;

    bool mActive[D_COUNT] = {};
    F64 mSince[D_COUNT] = {};
    S32 mHeld = -1;      // the momentary direction under the pressed mouse
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif  // LL_KVMOVE_H
