/**
 * @file kvitemprops.h
 * @brief S24 Item Properties: the body of the inventory item details window, one custom-drawn view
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

#ifndef LL_KVITEMPROPS_H
#define LL_KVITEMPROPS_H

#include "llview.h"

// The whole body of the Item Properties panel (LLSidepanelItemInfo): the name, picture and description, the permissions as a
// matrix of switches and the sale settings. The panel keeps all the logic behind its classic controls, which stay as hidden
// state; this view reads them, draws them, and presses them when a switch or a chip is clicked. The text boxes (name,
// description, owner, creator, experience, price) are real ones placed by the view.
class KVItemView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // the size the window should have
    S32 desiredWidth();
    S32 desiredHeight();

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVItemView(const Params& p);

private:
    struct Hit;
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVItemView() override;
};

#endif  // LL_KVITEMPROPS_H
