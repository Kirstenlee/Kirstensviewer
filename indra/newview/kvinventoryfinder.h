/**
 * @file kvinventoryfinder.h
 * @brief S24 Inventory Filters: the body of the filters window, one custom-drawn view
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

#ifndef LL_KVINVENTORYFINDER_H
#define LL_KVINVENTORYFINDER_H

#include "llview.h"

// The body of the Inventory Filters floater (LLFloaterInventoryFinder, in llpanelmaininventory.cpp): the item types as icon
// tiles, the show options as switches, the time filter with steppers, and a line that says what the filter does. The floater
// keeps every rule and applies the filter itself each frame, from its classic check boxes and spinners; those stay as hidden
// controls that this view reads and sets.
class KVFinderView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // the height the floater should have
    S32 desiredHeight();
    S32 desiredWidth();

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVFinderView(const Params& p);

private:
    struct Hit;
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVFinderView() override;
};

#endif  // LL_KVINVENTORYFINDER_H
