/**
 * @file kvnotepreview.h
 * @brief S24 Notecard Preview: the frame of the notecard item window, one custom-drawn view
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

#ifndef LL_KVNOTEPREVIEW_H
#define LL_KVNOTEPREVIEW_H

#include "llview.h"

// The frame of the Notecard Preview floater (LLPreviewNotecard): the name, the description box, a strip above and below the
// text, the three buttons and the state line. The text itself is the real viewer text editor of the floater, placed by the
// view inside a card; so are the description box and the buttons' logic, which stay in the floater (its three buttons stay as
// hidden controls that the view presses).
class KVNoteView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // the smallest height the window can be
    S32 minimumHeight();

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVNoteView(const Params& p);

private:
    struct Hit;
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVNoteView() override;
};

#endif  // LL_KVNOTEPREVIEW_H
