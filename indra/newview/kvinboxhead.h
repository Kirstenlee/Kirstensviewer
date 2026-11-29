/**
 * @file kvinboxhead.h
 * @brief S24 Received Items: the drawer header at the foot of the Inventory window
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

#ifndef LL_KVINBOXHEAD_H
#define LL_KVINBOXHEAD_H

#include "llview.h"

// The header of the Received Items drawer, drawn over the classic toggle button (kept as the state): the arrow, the name, the
// item count, the new count and Mark All Seen. Clicking it presses the classic button, so the open state, its saved setting and
// the layout all work as before.
class KVInboxHead : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVInboxHead(const Params& p);

private:
    LLRect mSeenRect;
    LLHandle<LLView> mButton;       // [S24] the panel's controls, found once for draw()
    LLHandle<LLView> mFreshText;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
};

#endif  // LL_KVINBOXHEAD_H
