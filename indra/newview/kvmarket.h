/**
 * @file kvmarket.h
 * @brief S24 Marketplace Listings: the ground drawn behind the classic controls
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

#ifndef LL_KVMARKET_H
#define LL_KVMARKET_H

#include "llview.h"

#include <map>
#include <string>

// A restyle: the first child of the Marketplace Listings, audit and associate floaters, so it draws behind every classic
// control. It draws the window ground and the shapes of whatever of those controls the floater holds; the listings window
// also gets its header row with the theme chip, the only part that takes a click.
class KVMarketGround : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVMarketGround(const Params& p);

private:
    LLView* find(const char* name);

    // the listings hold a large folder view, so each control is searched for once
    std::map<std::string, LLHandle<LLView>> mFound;
    LLRect mThemeChip;
    std::string mCount;     // "N listings, M listed", counted once a second
    F64 mCountTime = 0.0;
};

#endif  // LL_KVMARKET_H
