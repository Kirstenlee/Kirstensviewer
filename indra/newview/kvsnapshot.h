/**
 * @file kvsnapshot.h
 * @brief S24 Snapshot Studio: the body of the Snapshot window, one custom-drawn view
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

#ifndef LL_KVSNAPSHOT_H
#define LL_KVSNAPSHOT_H

#include "llview.h"

// The body of the Snapshot floater (LLFloaterSnapshot): the exact preview with its pro read-outs (histogram, clipping marks,
// pixel loupe, guides), the capture cards, the destination and the capture bar. The floater keeps all the logic and draws the
// preview picture itself inside its thumbnail placeholder, which this view places. Its classic controls stay as hidden state that
// this view reads and presses; the destination panels (profile, e-mail) keep their real editors, which this view places.
class KVSnapshotView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    // drawn by the floater after the preview picture, in the floater's own coordinates: clipping marks and the loupe
    void drawOverlay();
    // [S24] sizes the window to suit the room on screen; reseat also brings it wholly on screen when its size is already right
    void fitFloater(bool reseat = false);

    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVSnapshotView(const Params& p);

private:
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVSnapshotView() override;
};

#endif  // LL_KVSNAPSHOT_H
