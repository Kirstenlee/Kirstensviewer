/**
 * @file kvinboxhead.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvinboxhead.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llbutton.h"
#include "llfolderview.h"
#include "DXFont.h"
#include "lltextbox.h"
#include "llinventorypanel.h"
#include "lllocalcliprect.h"
#include "llpanelmarketplaceinbox.h"
#include "llpanelmarketplaceinboxinventory.h"
#include "llsidepanelinventory.h"
#include "llviewercontrol.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Received Items header                                                |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVInboxHead> r("kv_inbox_head");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);

    // every fresh item and folder of the inbox is marked as seen
    void markAllSeen(LLPanel* panel)
    {
        LLInventoryPanel* inv = panel ? panel->findChild<LLInventoryPanel>("inventory_inbox", true) : nullptr;
        LLFolderViewFolder* root = inv ? inv->getRootFolder() : nullptr;
        if (!root) { return; }
        for (auto it = root->getFoldersBegin(); it != root->getFoldersEnd(); ++it)
        {
            if (LLInboxFolderViewFolder* f = dynamic_cast<LLInboxFolderViewFolder*>(*it)) { f->deFreshify(); }
        }
        for (auto it = root->getItemsBegin(); it != root->getItemsEnd(); ++it)
        {
            if (LLInboxFolderViewItem* i = dynamic_cast<LLInboxFolderViewItem*>(*it)) { i->deFreshify(); }
        }
    }
}

KVInboxHead::KVInboxHead(const Params& p)
    : LLView(p)
{
}

void KVInboxHead::draw()
{
    LLPanelMarketplaceInbox* panel = getParentByType<LLPanelMarketplaceInbox>();
    LLButton* button = static_cast<LLButton*>(mButton.get());
    if (panel && !button)
    {
        button = panel->findChild<LLButton>("inbox_btn");
        if (button) { mButton = static_cast<LLView*>(button)->getHandle(); }
    }
    if (!panel || !button) { return; }

    // the classic toggle button and its "N new" text stay as state and draw nothing: the ground below is glass now
    button->setVisible(false);
    LLTextBox* fresh_text = static_cast<LLTextBox*>(mFreshText.get());
    if (!fresh_text)
    {
        fresh_text = panel->findChild<LLTextBox>("inbox_fresh_new_count");
        if (fresh_text) { mFreshText = static_cast<LLView*>(fresh_text)->getHandle(); }
    }
    if (fresh_text)
    {
        fresh_text->setColor(LLColor4::transparent);
        fresh_text->setReadOnlyColor(LLColor4::transparent);
    }

    const S32 theme = kvui::windowTheme(this);
    LLColor4 a, b;
    themeColors(theme, a, b);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLRect rect = getLocalRect();
    const bool open = button->getToggleState();
    const bool hov = inside && rect.pointInRect(mouseX, mouseY);
    const U32 total = panel->getTotalItemCount();
    const U32 fresh = panel->getFreshItemCount();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);
    LLLocalClipRect clip(rect);
    dx_rect_2d(rect, withAlpha(a, hov ? 0.18f : 0.09f), true);
    dx_rect_2d(rect, withAlpha(a, hov ? 0.9f : 0.5f), false);

    const S32 mid = (rect.mTop + rect.mBottom) / 2;
    TextList text;
    addText(text, open ? "v" : ">", bold, rect.mLeft + 12, mid, a, DXFont::LEFT, DXFont::VCENTER);
    std::string title = kvtr("RECEIVED ITEMS");
    if (total > 0) { title += llformat("  (%u)", total); }
    addText(text, title, bold, rect.mLeft + 28, mid, a, DXFont::LEFT, DXFont::VCENTER);

    S32 right = rect.mRight - 10;
    mSeenRect = LLRect();
    if (open && fresh > 0)
    {
        const std::string label = kvtr("MARK ALL SEEN");
        const S32 w = sm->getWidth(label) + 14;
        mSeenRect = LLRect(right - w, mid + sm->getLineHeight() / 2 + 3, right, mid - sm->getLineHeight() / 2 - 3);
        const bool h2 = inside && mSeenRect.pointInRect(mouseX, mouseY);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(mSeenRect, a, true, h2, false, false, false))
        {
            dx_rect_2d(mSeenRect, h2 ? withAlpha(a, 0.22f) : kvpalette::veil(0.05f), true);
            dx_rect_2d(mSeenRect, h2 ? withAlpha(a, 0.85f) : kvpalette::veil(0.16f), false);
        }
        addText(text, label, sm, (mSeenRect.mLeft + mSeenRect.mRight) / 2, mid, h2 ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
        right = mSeenRect.mLeft - 6;
    }
    if (fresh > 0)
    {
        const std::string label = kvtrf("[COUNT] NEW", { { "[COUNT]", llformat("%u", fresh) } });
        const S32 w = sm->getWidth(label) + 14;
        const LLRect nr(right - w, mid + sm->getLineHeight() / 2 + 3, right, mid - sm->getLineHeight() / 2 - 3);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(nr, withAlpha(kWarn, 0.14f), true);
        dx_rect_2d(nr, withAlpha(kWarn, 0.55f), false);
        addText(text, label, sm, (nr.mLeft + nr.mRight) / 2, mid, kWarn, DXFont::HCENTER, DXFont::VCENTER);
    }
    flushText(text);
}

bool KVInboxHead::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLPanelMarketplaceInbox* panel = getParentByType<LLPanelMarketplaceInbox>();
    LLButton* button = panel ? panel->findChild<LLButton>("inbox_btn") : nullptr;
    if (!panel || !button) { return LLView::handleMouseDown(x, y, mask); }
    if (mSeenRect.pointInRect(x, y))
    {
        markAllSeen(panel);
        return true;
    }
    button->toggleState();
    if (LLSidepanelInventory* side = panel->getParentByType<LLSidepanelInventory>()) { side->onToggleInboxBtn(); }
    else { button->onCommit(); }
    return true;
}

bool KVInboxHead::handleHover(S32 x, S32 y, MASK mask)
{
    mouseX = x;
    mouseY = y;
    inside = true;
    return true;
}

void KVInboxHead::onMouseLeave(S32 x, S32 y, MASK mask)
{
    inside = false;
    LLView::onMouseLeave(x, y, mask);
}
