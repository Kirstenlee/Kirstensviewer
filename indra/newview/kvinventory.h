/**
 * @file kvinventory.h
 * @brief S24 Inventory chrome: the custom-drawn header of the Inventory window (tabs, search mode, type chips, DISP)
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

#ifndef LL_KVINVENTORY_H
#define LL_KVINVENTORY_H

#include "llview.h"
#include "kvuidraw.h"

#include <string>
#include <vector>

class LLPanelMainInventory;

// The header of the S24 Inventory window. It sits first in panel_main_inventory_kv.xml, draws the tab strip, the search mode
// and the type chips, and lays the real controls (search row, the tree and gallery panels, the item count) out around itself.
// All state is read from, and written to, its own LLPanelMainInventory, so every Inventory window has its own.
class KVInventoryChrome : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVInventoryChrome(const Params& p) : LLView(p) {}

private:
    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
    };

    LLPanelMainInventory* panel() const;
    void layoutSiblings(LLPanelMainInventory* inv, S32 header_h);
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const;
    void addHit(const LLRect& r, S32 kind, S32 a = 0);
    void chip(const LLRect& r, const std::string& label, bool on, const LLColor4* swatch);
    void tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow);
    void activate(const Hit& h, LLPanelMainInventory* inv);
    void drawRow(LLPanelMainInventory* inv);
    void rowButton(LLPanelMainInventory* inv, const char* name, S32 icon);

    kvui::TextList mText;
    std::vector<Hit> mHits;
    LLColor4 mA;
    LLColor4 mB;
    S32 mMouseX = 0;
    S32 mMouseY = 0;
    bool mInside = false;
    bool mPressed = false;
    F64 mPressAt = 0.0;
    S32 mW = 0;
    S32 mH = 0;
    S32 mLastHeader = 0;
};

// The foot of the S24 Inventory window: the item count line, drawn from the classic count text, which stays as the state.
class KVInventoryFoot : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVInventoryFoot(const Params& p) : LLView(p) {}
};

#endif  // LL_KVINVENTORY_H
