/**
 * @file kvgestureedit.h
 * @brief S24 Gesture Editor: the body of the gesture window, one custom-drawn view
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

#ifndef LL_KVGESTUREEDIT_H
#define LL_KVGESTUREEDIT_H

#include "llview.h"

// The body of the gesture editor floater (LLPreviewGesture): the trigger fields, the step chips and step list, the options of the
// selected step, Active, Preview and Save. The floater keeps all the logic. Its text boxes and combo boxes stay real controls
// that this view places; its lists, buttons, check boxes and radio group stay as hidden state that this view reads and presses.
class KVGestureView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // [S24] the size the view wants in a room of this size: the full layout when it fits, else the wide low one
    void desiredSize(S32 room_w, S32 room_h, S32& w, S32& h);
    // [S24] in a tab too low for the full layout and too narrow for the wide one: the width to give the tab, once; else 0
    S32 widerTab(S32 room_w);

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVGestureView(const Params& p);

private:
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVGestureView() override;
};

#endif  // LL_KVGESTUREEDIT_H
