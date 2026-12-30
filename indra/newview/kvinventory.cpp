/**
 * @file kvinventory.cpp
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

#include "llviewerprecompiledheaders.h"
#include "kvuidraw.h"
#include "llinventorymodelbackgroundfetch.h"

#include "kvinventory.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "llbutton.h"
#include "DXFont.h"
#include "llmenubutton.h"
#include "llmenugl.h"
#include "lltoggleablemenu.h"
#include "lltextbox.h"
#include "llinventorytype.h"
#include "lllocalcliprect.h"
#include "llpanelmaininventory.h"
#include "lltimer.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Inventory chrome                                                     |
// |                                                                          |
// | The header of the Inventory window: the four tabs as icons, the search   |
// | mode, one chip per kind of item, DISP and a button for a new window. It  |
// | owns no data. Every click goes to the LLPanelMainInventory it sits in,   |
// | which keeps the filters, so each window has its own state. The tree, the |
// | gallery, the menus and drag and drop are the classic ones, untouched.    |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);

    enum HitKind { H_TAB, H_MODE, H_TYPE, H_THEME, H_NEWWIN, H_DENSITY };

    const S32 kTabCount = 4;
    const char* const kTabName[kTabCount] = { KVTR_NOOP("All items"), KVTR_NOOP("Recent"), KVTR_NOOP("Worn"), KVTR_NOOP("Favourites") };
    const char* const kTabTip[kTabCount] = { KVTR_NOOP("Everything in your inventory"), KVTR_NOOP("What arrived or changed lately"),
        KVTR_NOOP("What you are wearing"), KVTR_NOOP("Items you marked as favourites") };
    const U32 kTabColors[kTabCount] = { 0x5AD1FF, 0xFF6AC8, 0x3DDC97, 0xFFB454 };
    const char* const kModeName[4] = { KVTR_NOOP("Name"), KVTR_NOOP("Description"), KVTR_NOOP("Creator"), "UUID" };

    constexpr S32 kStripH = 30;
    constexpr S32 kSearchTop = kStripH + 3;
    constexpr S32 kSearchH = 25;
    constexpr S32 kFooterH = 17;

    constexpr U64 bit(LLInventoryType::EType t) { return 1ULL << t; }

    struct ChipDef
    {
        const char* label;
        U32 rgb;
        U64 mask;
    };

    const ChipDef kChips[] = {
        { KVTR_NOOP("Textures"), 0xFF9D6A, bit(LLInventoryType::IT_TEXTURE) },
        { KVTR_NOOP("Sounds"), 0x7AD9FF, bit(LLInventoryType::IT_SOUND) },
        { KVTR_NOOP("Animations"), 0xC79BFF, bit(LLInventoryType::IT_ANIMATION) },
        { KVTR_NOOP("Gestures"), 0xFFD166, bit(LLInventoryType::IT_GESTURE) },
        { KVTR_NOOP("Notecards"), 0xE8EDF7, bit(LLInventoryType::IT_NOTECARD) },
        { KVTR_NOOP("Objects"), 0x5AD1FF, bit(LLInventoryType::IT_OBJECT) | bit(LLInventoryType::IT_ATTACHMENT) },
        { KVTR_NOOP("Scripts"), 0x3DDC97, bit(LLInventoryType::IT_LSL) },
        { KVTR_NOOP("Clothing"), 0xFF6AC8, bit(LLInventoryType::IT_WEARABLE) },
        { KVTR_NOOP("Landmarks"), 0xFF6B81, bit(LLInventoryType::IT_LANDMARK) },
        { KVTR_NOOP("Calling cards"), 0x9DB4D6, bit(LLInventoryType::IT_CALLINGCARD) },
        { KVTR_NOOP("Settings"), 0xB0E57C, bit(LLInventoryType::IT_SETTINGS) },
        { KVTR_NOOP("Materials"), 0xFFB454, bit(LLInventoryType::IT_MATERIAL) },
    };
    constexpr S32 kChipCount = (S32)(sizeof(kChips) / sizeof(kChips[0]));

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    bool tabShown(S32 tab)
    {
        switch (tab)
        {
        case 1: return gSavedSettings.getBOOL("InventoryShowRecentTab");
        case 2: return gSavedSettings.getBOOL("InventoryShowWornTab");
        case 3: return gSavedSettings.getBOOL("InventoryShowFavoritesTab");
        default: return true;
        }
    }

    // the type filter of a tab with nothing narrowed; the Recent tab never lists folders
    U64 allTypes(S32 tab)
    {
        U64 m = 0xffffffffffffffffULL;
        if (tab == 1) { m &= ~bit(LLInventoryType::IT_CATEGORY); }
        return m;
    }

    void setViewRect(LLView* v, const LLRect& r)
    {
        if (v && v->getRect() != r) { v->setShape(r); }
    }
}

static LLDefaultChildRegistry::Register<KVInventoryChrome> r("kv_inventory_chrome");
static LLDefaultChildRegistry::Register<KVInventoryFoot> r_foot("kv_inventory_foot");

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

LLPanelMainInventory* KVInventoryChrome::panel() const
{
    return dynamic_cast<LLPanelMainInventory*>(getParent());
}

bool KVInventoryChrome::lit(const LLRect& r) const
{
    return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18);
}

void KVInventoryChrome::addHit(const LLRect& r, S32 kind, S32 a)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    mHits.push_back(h);
}

// chips take the DISP colour; a type chip also carries the colour of its kind
void KVInventoryChrome::chip(const LLRect& r, const std::string& label, bool on, const LLColor4* swatch)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hover = over(r);
    const bool down = hover && lit(r);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, mA, true, hover, down, on, false))
    {
        dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : kvpalette::veil(0.05f))), true);
        dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (on || hover ? withAlpha(mA, 0.9f) : kvpalette::veil(0.16f)), false);
    }
    S32 tx = (r.mLeft + r.mRight) / 2;
    DXFont::HAlign ha = DXFont::HCENTER;
    S32 room = r.getWidth() - 6;
    if (swatch)
    {
        const S32 cy = (r.mTop + r.mBottom) / 2;
        dx_rect_2d(LLRect(r.mLeft + 6, cy + 4, r.mLeft + 14, cy - 4), on || hover ? *swatch : mix(*swatch, kDim, 0.45f), true);
        tx = r.mLeft + 19;
        ha = DXFont::LEFT;
        room -= 15;
    }
    addText(mText, fitText(sm, label, room), sm, tx, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, ha, DXFont::VCENTER);
}

// the tab icons, drawn from a 16 x 16 box with the origin at the top left
void KVInventoryChrome::tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow)
{
    auto P = [&](F32 x, F32 y) { return LLVector2(cx - 8.f + x, cy + 8.f - y); };
    auto stroke = [&](const std::vector<LLVector2>& pts)
    {
        ribbon(pts, glow ? 2.5f : 1.8f, withAlpha(color, glow ? 0.20f : 0.24f));
        ribbon(pts, 0.95f, color);
    };
    switch (tab)
    {
    case 0:
        stroke({ P(2, 4), P(6, 4), P(7.5f, 6), P(14, 6), P(14, 13), P(2, 13), P(2, 4) });
        break;
    case 1:
    {
        std::vector<LLVector2> ring;
        for (int i = 0; i <= 28; ++i)
        {
            const F32 a = 6.2831853f * (F32)i / 28.f;
            ring.push_back(LLVector2(cx + std::cos(a) * 6.f, cy + std::sin(a) * 6.f));
        }
        stroke(ring);
        stroke({ P(8, 4.5f), P(8, 8), P(10.5f, 9.5f) });
        break;
    }
    case 2:
        stroke({ P(5, 3), P(2, 6), P(4, 8), P(4, 13), P(12, 13), P(12, 8), P(14, 6), P(11, 3), P(9.5f, 4.5f), P(8, 5.2f), P(6.5f, 4.5f), P(5, 3) });
        break;
    default:
    {
        std::vector<LLVector2> star;
        for (int i = 0; i <= 10; ++i)
        {
            const F32 a = 3.14159f / 2.f + (F32)i * 3.14159f / 5.f;
            const F32 rr = (i % 2 == 0) ? 7.f : 3.2f;
            star.push_back(LLVector2(cx + std::cos(a) * rr, cy + 0.5f + std::sin(a) * rr));
        }
        stroke(star);
        break;
    }
    }
}

// +--------------------------------------------------------------------------+
// | LAYOUT AND DRAW                                                          |
// +--------------------------------------------------------------------------+

// the real controls go where the header leaves room: the search row under the tabs, the tree and gallery panels under the
// chips, the item count at the foot
void KVInventoryChrome::layoutSiblings(LLPanelMainInventory* inv, S32 header_h)
{
    const LLRect pr = inv->getLocalRect();
    const S32 W = pr.getWidth();
    const S32 PH = pr.getHeight();
    setViewRect(inv->findChild<LLView>("top_stack", false), LLRect(2, PH - kSearchTop, W - 4, PH - kSearchTop - kSearchH));
    const S32 body_top = PH - header_h;
    if (body_top - kFooterH > 20)
    {
        const LLRect body(3, body_top, W - 3, kFooterH);
        setViewRect(inv->findChild<LLView>("default_inventory_panel", false), body);
        setViewRect(inv->findChild<LLView>("combination_view_inventory", false), body);
    }
    setViewRect(inv->findChild<LLView>("ItemcountText", false), LLRect(8, kFooterH - 2, std::max(9, W - 8), 2));
    setViewRect(inv->findChild<LLView>("kv_inventory_foot", false), LLRect(0, kFooterH, W, 0));
}

void KVInventoryChrome::draw()
{
    LLPanelMainInventory* inv = panel();
    if (!inv) { return; }

    themeColors(kvui::windowTheme(this), mA, mB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 chip_h = std::max(sm->getLineHeight(), 10) + 8;

    const LLRect pr = inv->getLocalRect();
    const S32 W = pr.getWidth();
    const S32 PH = pr.getHeight();

    // the chips wrap to the width; their height is part of the header
    const S32 mode = inv->getKVSearchType();
    const std::string mode_label = kvtrf("Search: [NAME]", { { "[NAME]", kvtr(kModeName[std::clamp(mode, 0, 3)]) } });
    std::vector<LLRect> rects;     // chip rectangles from the top left of the chip area: mode first, then the types
    std::vector<std::string> labels;
    labels.push_back(mode_label);
    for (S32 i = 0; i < kChipCount; ++i) { labels.push_back(kvtr(kChips[i].label)); }
    S32 x = 6;
    S32 row = 0;
    for (size_t i = 0; i < labels.size(); ++i)
    {
        const S32 cw = sm->getWidth(labels[i]) + (i == 0 ? 18 : 33);
        if (x + cw > W - 6 && x > 6) { x = 6; ++row; }
        rects.push_back(LLRect(x, -row * (chip_h + 4), x + cw, -row * (chip_h + 4) - chip_h));
        x += cw + 4;
    }
    const S32 header_h = kSearchTop + kSearchH + 5 + (row + 1) * (chip_h + 4) + 1;

    setViewRect(this, LLRect(0, PH, W, PH - header_h));
    layoutSiblings(inv, header_h);

    mW = W;
    mH = header_h;
    mHits.clear();
    setToolTip(LLStringExplicit(std::string()));

    const LLRect rect(0, mH, mW, 0);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, glassFill(kBar), true);
    dx_line_2d(0, 0, mW, 0, withAlpha(mA, 0.25f));
    LLLocalClipRect clip(rect);

    // the strip: four icon tabs, or the folder you are in when this is a folder window
    const S32 tab = inv->getKVTab();
    S32 tabs_end = 6;
    if (tab < 0)
    {
        const S32 cy = mH - kStripH / 2;
        tabIcon(0, 20.f, (F32)cy, mA, true);
        addText(mText, fitText(DXFont::getFontSansSerifBold(), inv->getLocalizedRootName(), std::max(40, mW - 160)),
            DXFont::getFontSansSerifBold(), 36, cy, kText, DXFont::LEFT, DXFont::VCENTER);
        tabs_end = mW - 150;
    }
    else
    {
        x = 6;
        for (S32 t = 0; t < kTabCount; ++t)
        {
            if (!tabShown(t)) { continue; }
            const LLColor4 col = fromRgb(kTabColors[t]);
            const bool sel = t == tab;
            const S32 w = 32 + (sel ? sm->getWidth(kvtr(kTabName[t])) + 6 : 0);
            const LLRect r(x, mH - 3, x + w, mH - kStripH + 4);
            const bool hov = over(r);
            if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
            else if (hov) { dx_rect_2d(r, kvpalette::veil(0.06f), true); }
            tabIcon(t, (F32)r.mLeft + 16.f, (F32)(r.mTop + r.mBottom) / 2.f, sel || hov ? col : mix(col, kDim, 0.4f), sel);
            if (sel) { addText(mText, kvtr(kTabName[t]), sm, r.mLeft + 30, (r.mTop + r.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER); }
            addHit(r, H_TAB, t);
            if (hov) { setToolTip(LLStringExplicit(kvtr(kTabTip[t]))); }
            x += w + 3;
        }
        tabs_end = x;
    }

    // DISP and the new window button on the right of the strip
    {
        const std::string tl = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const S32 tw = sm->getWidth(tl) + 18;
        const S32 top = mH - (kStripH - chip_h) / 2;
        const LLRect tr(mW - 6 - tw, top, mW - 6, top - chip_h);
        chip(tr, tl, false, nullptr);
        addHit(tr, H_THEME);
        if (over(tr)) { setToolTip(LLStringExplicit(kvtr("Colour scheme of the S24 windows"))); }

        const std::string nl = kvtr("New window");
        const S32 nw = sm->getWidth(nl) + 18;
        const LLRect nr(tr.mLeft - 4 - nw, top, tr.mLeft - 4, top - chip_h);
        if (nr.mLeft > tabs_end + 6)
        {
            chip(nr, nl, false, nullptr);
            addHit(nr, H_NEWWIN);
            if (over(nr)) { setToolTip(LLStringExplicit(kvtr("Open another Inventory window"))); }

            static const char* const kDensityName[3] = { KVTR_NOOP("Compact"), KVTR_NOOP("Normal"), KVTR_NOOP("Roomy") };
            const std::string rl = kvtrf("Rows: [NAME]", { { "[NAME]", kvtr(kDensityName[std::clamp(gSavedSettings.getS32("KVInventoryRowDensity"), 0, 2)]) } });
            const S32 rw = sm->getWidth(rl) + 18;
            const LLRect rr(nr.mLeft - 4 - rw, top, nr.mLeft - 4, top - chip_h);
            if (rr.mLeft > tabs_end + 6)
            {
                chip(rr, rl, false, nullptr);
                addHit(rr, H_DENSITY);
                if (over(rr)) { setToolTip(LLStringExplicit(kvtr("Row height of the item lists"))); }
            }
        }
    }

    drawRow(inv);

    // the chips: the search mode, then one per kind of item
    const S32 chips_top = mH - kSearchTop - kSearchH - 5;
    const U64 cur = inv->getKVTypeMask() & ~bit(LLInventoryType::IT_CATEGORY);
    for (size_t i = 0; i < rects.size(); ++i)
    {
        LLRect r = rects[i];
        r.translate(0, chips_top);
        if (i == 0)
        {
            chip(r, labels[0], mode != 0, nullptr);
            addHit(r, H_MODE);
            if (over(r)) { setToolTip(LLStringExplicit(kvtr("What the search box looks in. Click to change."))); }
            continue;
        }
        const ChipDef& c = kChips[i - 1];
        const LLColor4 sw = fromRgb(c.rgb);
        chip(r, labels[i], cur == c.mask, &sw);
        addHit(r, H_TYPE, (S32)i - 1);
    }

    flushText(mText);
}

// +--------------------------------------------------------------------------+
// | THE SEARCH ROW                                                           |
// |                                                                          |
// | The real buttons and the real search box stay where the layout stack     |
// | puts them and keep doing everything; their skin is made clear and the    |
// | S24 tile and icon are drawn behind them, so the menus still open from    |
// | the buttons themselves.                                                  |
// +--------------------------------------------------------------------------+

namespace
{
    enum RowIcon { RI_BACK, RI_FORWARD, RI_UP, RI_EYE, RI_GEAR, RI_SORT, RI_ADD, RI_VIEW };

    std::vector<LLVector2> ringPoints(F32 cx, F32 cy, F32 rx, F32 ry, S32 n = 24)
    {
        std::vector<LLVector2> pts;
        for (S32 i = 0; i <= n; ++i)
        {
            const F32 a = 6.2831853f * (F32)i / (F32)n;
            pts.push_back(LLVector2(cx + std::cos(a) * rx, cy + std::sin(a) * ry));
        }
        return pts;
    }
}

// one of the row buttons: a clear skin on the real button and the tile and icon behind it
void KVInventoryChrome::rowButton(LLPanelMainInventory* inv, const char* name, S32 icon)
{
    // the row lives in the top stack: search only there, never the whole panel, whose item lists hold thousands of views
    LLView* row = inv->findChild<LLView>("top_stack", false);
    LLButton* b = row ? row->findChild<LLButton>(name, true) : nullptr;
    if (!b || !b->isInVisibleChain()) { return; }

    b->setImageColor(LLColor4::transparent);
    b->setDisabledImageColor(LLColor4::transparent);
    b->setHoverGlowStrength(0.f);
    b->setFlashColor(LLColor4::transparent);
    b->setImageOverlay(std::string());

    LLRect r;
    b->localRectToOtherView(b->getLocalRect(), &r, this);
    S32 mx = 0, my = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
    const bool enabled = b->getEnabled();
    const bool hov = enabled && r.pointInRect(mx, my);
    bool open = false;
    if (LLMenuButton* mb = dynamic_cast<LLMenuButton*>(b))
    {
        if (LLToggleableMenu* menu = mb->getMenu()) { open = menu->getVisible(); }
    }
    const bool lit = hov || open;

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, mA, enabled, hov, false, open, false))
    {
        dx_rect_2d(r, open ? withAlpha(mA, 0.30f) : (hov ? withAlpha(mA, 0.20f) : kvpalette::veil(enabled ? 0.05f : 0.025f)), true);
        dx_rect_2d(r, lit ? withAlpha(mA, 0.9f) : kvpalette::veil(enabled ? 0.16f : 0.08f), false);
    }

    const F32 cx = (F32)(r.mLeft + r.mRight) / 2.f;
    const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
    const LLColor4 c = lit ? kText : (enabled ? kDim : withAlpha(kDim, 0.35f));
    auto stroke = [&](const std::vector<LLVector2>& pts) { ribbon(pts, 0.9f, c); };
    switch (icon)
    {
    case RI_BACK: stroke({ LLVector2(cx + 3.f, cy + 5.f), LLVector2(cx - 3.f, cy), LLVector2(cx + 3.f, cy - 5.f) }); break;
    case RI_FORWARD: stroke({ LLVector2(cx - 3.f, cy + 5.f), LLVector2(cx + 3.f, cy), LLVector2(cx - 3.f, cy - 5.f) }); break;
    case RI_UP:
        stroke({ LLVector2(cx, cy - 5.f), LLVector2(cx, cy + 5.f) });
        stroke({ LLVector2(cx - 4.f, cy + 1.f), LLVector2(cx, cy + 5.f), LLVector2(cx + 4.f, cy + 1.f) });
        break;
    case RI_EYE:
        stroke(ringPoints(cx, cy, 7.f, 3.8f));
        fillCircle(cx, cy, 2.2f, c, 12);
        break;
    case RI_GEAR:
        stroke(ringPoints(cx, cy, 3.2f, 3.2f, 16));
        for (S32 i = 0; i < 8; ++i)
        {
            const F32 a = 0.7853982f * (F32)i;
            stroke({ LLVector2(cx + std::cos(a) * 5.f, cy + std::sin(a) * 5.f), LLVector2(cx + std::cos(a) * 7.f, cy + std::sin(a) * 7.f) });
        }
        break;
    case RI_SORT:
        stroke({ LLVector2(cx - 6.f, cy + 4.f), LLVector2(cx + 6.f, cy + 4.f) });
        stroke({ LLVector2(cx - 4.f, cy), LLVector2(cx + 4.f, cy) });
        stroke({ LLVector2(cx - 2.f, cy - 4.f), LLVector2(cx + 2.f, cy - 4.f) });
        break;
    case RI_ADD:
        stroke({ LLVector2(cx, cy - 5.f), LLVector2(cx, cy + 5.f) });
        stroke({ LLVector2(cx - 5.f, cy), LLVector2(cx + 5.f, cy) });
        break;
    default:
        if (inv->isGalleryViewMode())
        {
            for (S32 i = 0; i < 2; ++i)
            {
                for (S32 j = 0; j < 2; ++j)
                {
                    dx_rect_2d(LLRect((S32)cx - 6 + i * 7, (S32)cy + 6 - j * 7, (S32)cx - 1 + i * 7, (S32)cy + 1 - j * 7), c, false);
                }
            }
        }
        else if (inv->isCombinationViewMode())
        {
            dx_rect_2d(LLRect((S32)cx - 7, (S32)cy + 6, (S32)cx + 7, (S32)cy - 6), c, false);
            dx_line_2d((S32)cx - 1, (S32)cy + 6, (S32)cx - 1, (S32)cy - 6, c);
        }
        else
        {
            tabIcon(0, cx, cy, c, false);
        }
        break;
    }
    if (icon == RI_EYE && inv->getKVSearchType() != 0)
    {
        fillCircle((F32)r.mRight - 5.f, (F32)r.mTop - 5.f, 2.5f, kvpalette::tone(kvpalette::T_WARN), 10);
    }
}

void KVInventoryChrome::drawRow(LLPanelMainInventory* inv)
{
    rowButton(inv, "back_btn", RI_BACK);
    rowButton(inv, "forward_btn", RI_FORWARD);
    rowButton(inv, "up_btn", RI_UP);
    rowButton(inv, "options_visibility_btn", RI_EYE);
    rowButton(inv, "options_gear_btn", RI_GEAR);
    rowButton(inv, "view_btn", RI_SORT);
    rowButton(inv, "add_btn", RI_ADD);
    rowButton(inv, "view_mode_btn", RI_VIEW);

    // the real search box in a field of its own
    LLView* row = inv->findChild<LLView>("top_stack", false);
    if (LLUICtrl* search = row ? row->findChild<LLUICtrl>("inventory search editor", true) : nullptr)
    {
        if (search->isInVisibleChain())
        {
            LLRect r;
            search->localRectToOtherView(search->getLocalRect(), &r, this);
            S32 mx = 0, my = 0;
            LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(r, kvpalette::veil(0.05f), true);
            dx_rect_2d(r, search->hasFocus() || r.pointInRect(mx, my) ? withAlpha(mA, 0.9f) : kvpalette::veil(0.16f), false);
        }
    }
}

// +--------------------------------------------------------------------------+
// | THE FOOT                                                                 |
// +--------------------------------------------------------------------------+

void KVInventoryFoot::draw()
{
    LLView* inv = getParent();
    LLTextBox* count = inv ? inv->findChild<LLTextBox>("ItemcountText", false) : nullptr;
    if (!count) { return; }
    // the count text is the classic one, kept as the state and made clear; this foot draws it
    count->setColor(LLColor4::transparent);
    LLColor4 a, b;
    themeColors(kvui::windowTheme(this), a, b);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLRect rect = getLocalRect();
    const std::string line = count->getText();
    const bool fetching = LLInventoryModelBackgroundFetch::instance().folderFetchActive();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, glassFill(kBar), true);
    dx_line_2d(0, rect.mTop - 1, rect.mRight, rect.mTop - 1, withAlpha(a, 0.25f));
    const S32 mid = (rect.mTop + rect.mBottom) / 2;
    const F32 pulse = fetching ? 0.55f + 0.45f * (F32)std::sin(LLTimer::getElapsedSeconds().value() * 5.0) : 1.f;
    fillCircle(12.f, (F32)mid, 3.f, fetching ? withAlpha(kvpalette::tone(kvpalette::T_WARN), pulse) : kvpalette::tone(kvpalette::T_GOOD), 10);
    kvui::TextList text;
    // [S24] a filter left on is easy to forget: say so, in the theme colour (the Worn tab is a filter by nature)
    LLPanelMainInventory* main = dynamic_cast<LLPanelMainInventory*>(inv);
    LLInventoryPanel* panel = main ? main->getActivePanel() : nullptr;
    const bool filtered = panel && panel->getName() != "Worn Items" && panel->getFilter().isNonTextFilterActive();
    const std::string shown = filtered ? kvtr("The list is filtered") + "  -  " + line : line;
    addText(text, fitText(sm, shown, std::max(20, rect.getWidth() - 34)), sm, 22, mid,
        fetching ? kvpalette::tone(kvpalette::T_WARN) : (filtered ? a : kDim), DXFont::LEFT, DXFont::VCENTER);
    flushText(text);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVInventoryChrome::activate(const Hit& h, LLPanelMainInventory* inv)
{
    switch (h.kind)
    {
    case H_TAB: inv->selectKVTab(h.a); break;
    case H_MODE: inv->cycleKVSearchType(); break;
    case H_TYPE:
    {
        const S32 tab = std::max(0, inv->getKVTab());
        const U64 cur = inv->getKVTypeMask() & ~bit(LLInventoryType::IT_CATEGORY);
        const U64 want = kChips[std::clamp(h.a, 0, kChipCount - 1)].mask;
        inv->setKVTypeMask(cur == want ? allTypes(tab) : want);
        break;
    }
    case H_THEME:
        kvui::nextWindowTheme(this);
        break;
    case H_NEWWIN: LLPanelMainInventory::newWindow(); break;
    case H_DENSITY:
        gSavedSettings.setS32("KVInventoryRowDensity", (std::clamp(gSavedSettings.getS32("KVInventoryRowDensity"), 0, 2) + 1) % 3);
        break;
    default: break;
    }
}

bool KVInventoryChrome::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    mMouseX = x;
    mMouseY = y;
    LLPanelMainInventory* inv = panel();
    for (auto it = mHits.rbegin(); inv && it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        activate(h, inv);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVInventoryChrome::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVInventoryChrome::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVInventoryChrome::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}
