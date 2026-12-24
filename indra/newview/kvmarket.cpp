/**
 * @file kvmarket.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvmarket.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llbutton.h"
#include "DXFont.h"
#include "llfolderview.h"
#include "llinventorymodel.h"
#include "llinventorypanel.h"
#include "llmarketplacefunctions.h"
#include "lltimer.h"
#include "lltabcontainer.h"
#include "llviewercontrol.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVMarketGround> r("kv_market_ground");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);

}

KVMarketGround::KVMarketGround(const Params& p)
    : LLView(p)
{
}

// [S24] one search per name, misses included: these floaters build every named control from XUI before the first draw
LLView* KVMarketGround::find(const char* name)
{
    auto it = mFound.find(name);
    if (it != mFound.end()) { return it->second.get(); }
    if (!getParent()) { return nullptr; }
    LLView* v = getParent()->findChild<LLView>(name);
    mFound[name] = v ? v->getHandle() : LLHandle<LLView>();
    return v;
}

void KVMarketGround::draw()
{
    LLView* floater = getParent();
    if (!floater) { return; }
    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    TextList text;

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(getLocalRect(), kBg, accent, accent2);

    auto place = [&](const LLView* v)
    {
        LLRect rc;
        v->localRectToOtherView(v->getLocalRect(), &rc, this);
        return rc;
    };
    S32 mx = 0, my = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);

    // the real button keeps its label, icon and clicks; its skin picture is cleared and the shape is drawn behind it
    auto shape = [&](LLButton* b)
    {
        b->setImageColor(LLColor4::transparent);
        b->setDisabledImageColor(LLColor4::transparent);
        b->setHoverGlowStrength(0.f);
        b->setFlashColor(LLColor4::transparent);
        const LLRect rc = place(b);
        const bool enabled = b->getEnabled();
        const bool lit = enabled && (rc.pointInRect(mx, my) || b->getToggleState());
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, accent, enabled, lit, false, false, false))
        {
            fillChamfer(rc, 5, mix(kGlass, accent, lit ? 0.34f : (enabled ? 0.16f : 0.05f)), mix(kGlass, accent, lit ? 0.22f : (enabled ? 0.08f : 0.02f)));
            outlineChamfer(rc, 5, withAlpha(accent, enabled ? (lit ? 1.f : 0.55f) : 0.2f));
        }
    };

    // the header of the listings window
    mThemeChip = LLRect();
    if (find("marketplace_listings_panel"))
    {
        const S32 top = getRect().getHeight() - 5;
        const S32 h = 26;
        addText(text, kvui::headTitle("S24 " + kvtr("MARKETPLACE")), bold, 12, top - h / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const S32 w = sm->getWidth(disp) + 18;
        mThemeChip = LLRect(getRect().getWidth() - 10 - w, top - 2, getRect().getWidth() - 10, top - h + 2);
        const bool hov = mThemeChip.pointInRect(mx, my);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(mThemeChip, accent, true, hov, false, false, false))
        {
            dx_rect_2d(mThemeChip, hov ? withAlpha(accent, 0.20f) : LLColor4(0.f, 0.f, 0.f, 0.35f), true);
            dx_rect_2d(mThemeChip, hov ? withAlpha(accent, 0.85f) : kvpalette::veil(0.16f), false);
        }
        addText(text, disp, sm, (mThemeChip.mLeft + mThemeChip.mRight) / 2, (mThemeChip.mTop + mThemeChip.mBottom) / 2, kText, DXFont::HCENTER, DXFont::VCENTER);
    }

    for (const char* name : { "sort_btn", "add_btn", "audit_btn", "OK", "Cancel" })
    {
        LLButton* b = dynamic_cast<LLButton*>(find(name));
        if (b && b->isInVisibleChain()) { shape(b); }
    }

    if (LLTabContainer* tabs = dynamic_cast<LLTabContainer*>(find("marketplace_filter_tabs")))
    {
        // S24 rows in all four lists (this only does work when something changes)
        for (const char* name : { "All Items", "Active Items", "Inactive Items", "Unassociated Items" })
        {
            LLInventoryPanel* panel = dynamic_cast<LLInventoryPanel*>(tabs->getPanelByName(name));
            if (panel && panel->getRootFolder()) { panel->getRootFolder()->setKVStyle(true, 22, accent); }
        }
        if (tabs->isInVisibleChain())
        {
            // the four tab buttons share the whole width
            std::vector<LLButton*> buttons;
            for (const char* name : { "All Items", "Active Items", "Inactive Items", "Unassociated Items" })
            {
                const LLPanel* panel = tabs->getPanelByName(name);
                if (!panel) { continue; }
                for (LLView* child : *tabs->getChildList())
                {
                    LLButton* b = dynamic_cast<LLButton*>(child);
                    if (b && b->getLabelUnselected() == panel->getLabel()) { buttons.push_back(b); break; }
                }
            }
            if (buttons.size() == 4)
            {
                const S32 gap = 4;
                const S32 w = (tabs->getRect().getWidth() - gap * 3) / 4;
                S32 x = 0;
                for (LLButton* b : buttons)
                {
                    LLRect r = b->getRect();
                    r.mLeft = x;
                    r.mRight = x + w;
                    if (!(b->getRect() == r)) { b->setShape(r); }
                    x += w + gap;
                }
            }
            for (LLView* child : *tabs->getChildList())
            {
                LLButton* b = dynamic_cast<LLButton*>(child);
                if (b && b->getVisible()) { shape(b); }
            }
            // the border round the list
            if (const LLView* list = tabs->getCurrentPanel())
            {
                LLRect rc = place(list);
                rc.stretch(1);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(rc, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 0.85f)), true);
                dx_rect_2d(rc, kvpalette::veil(0.16f), false);
            }
        }
    }

    // the footer of the listings window: a rule, and a count while the status line has nothing to say
    if (find("marketplace_listings_panel"))
    {
        const F64 now = LLTimer::getElapsedSeconds().value();
        if (now - mCountTime > 1.0)
        {
            mCountTime = now;
            mCount.clear();
            const LLUUID root = gInventory.getMarketplaceListingsUUID();
            if (root.notNull() && LLMarketplaceData::instance().isSLMDataFetched())
            {
                LLInventoryModel::cat_array_t* cats = nullptr;
                LLInventoryModel::item_array_t* items = nullptr;
                gInventory.getDirectDescendentsOf(root, cats, items);
                S32 total = 0, listed = 0;
                if (cats)
                {
                    for (const auto& cat : *cats)
                    {
                        if (!LLMarketplaceData::instance().isListed(cat->getUUID())) { continue; }
                        ++total;
                        listed += LLMarketplaceData::instance().getActivationState(cat->getUUID()) ? 1 : 0;
                    }
                }
                const std::string count = llformat("%d", total), live = llformat("%d", listed);
                mCount = total == 1 ? kvtrf("[COUNT] listing, [LISTED] listed", { { "[COUNT]", count }, { "[LISTED]", live } })
                                    : kvtrf("[COUNT] listings, [LISTED] listed", { { "[COUNT]", count }, { "[LISTED]", live } });
            }
        }
        const LLView* status = find("marketplace_panel_status");
        const LLView* said = find("marketplace_status");
        if (status)
        {
            const LLRect rc = place(status);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_line_2d(0, rc.mTop + 2, getRect().getWidth(), rc.mTop + 2, kvpalette::veil(0.10f));
            const LLUICtrl* line = dynamic_cast<const LLUICtrl*>(said);
            if (!line || line->getValue().asString().empty())
            {
                addText(text, mCount, sm, rc.mLeft + 5, (rc.mTop + rc.mBottom) / 2, kvpalette::tone(kvpalette::T_DIM), DXFont::LEFT, DXFont::VCENTER);
            }
        }
    }

    for (const char* name : { "filter_editor", "listing_id", "validation_text" })
    {
        const LLView* v = find(name);
        if (v && v->isInVisibleChain())
        {
            LLRect rc = place(v);
            rc.stretch(1);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, kvpalette::veil(0.18f), false);
        }
    }

    const LLView* drop = find("marketplace_drop_zone");
    if (drop && drop->isInVisibleChain())
    {
        const LLRect rc = place(drop);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, withAlpha(accent, 0.09f), true);
        // a dashed edge: a place to drop things
        const LLColor4 edge = withAlpha(accent, 0.8f);
        for (S32 x = rc.mLeft; x < rc.mRight; x += 10)
        {
            dx_line_2d(x, rc.mTop, std::min(x + 5, rc.mRight), rc.mTop, edge);
            dx_line_2d(x, rc.mBottom, std::min(x + 5, rc.mRight), rc.mBottom, edge);
        }
        for (S32 y = rc.mBottom; y < rc.mTop; y += 10)
        {
            dx_line_2d(rc.mLeft, y, rc.mLeft, std::min(y + 5, rc.mTop), edge);
            dx_line_2d(rc.mRight, y, rc.mRight, std::min(y + 5, rc.mTop), edge);
        }
    }

    flushText(text);
}

bool KVMarketGround::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mThemeChip.notEmpty() && mThemeChip.pointInRect(x, y))
    {
        kvui::nextWindowTheme(this);
        return true;
    }
    return false;
}
