/**
 * @file kvinvsettings.cpp
 * @brief S24 Inventory Settings: the body of the settings window, one custom-drawn view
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

#include "kvinvsettings.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcolorswatch.h"
#include "llfloater.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "llfontdx.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llviewercontrol.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Inventory Settings                                                   |
// |                                                                          |
// | Option groups as described buttons, the favourites with a live preview,  |
// | the attachment behaviour. Every choice is written to the same setting    |
// | the classic window used and applies as you click.                        |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVInvSettingsView> r("kv_invsettings_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);

    enum HitKind { H_DISP = 1, H_OPT, H_SWITCH, H_SWATCH, H_OK };

    struct OptionInfo { const char* title; const char* sub; };
    struct GroupInfo
    {
        const char* title;
        const char* question;
        S32 count;
        OptionInfo opt[3];
    };
    // groups 0..3 are settings: multi folder, single folder, find original, attachments
    const GroupInfo kGroups[4] = {
        { KVTR_NOOP("FOLDERS IN THE MULTI-FOLDER VIEW"), KVTR_NOOP("Double-click on a folder"), 3,
            { { KVTR_NOOP("Expand and collapse"), KVTR_NOOP("Opens it where it is") }, { KVTR_NOOP("New window"), KVTR_NOOP("Opens the folder alone") }, { KVTR_NOOP("Switch view"), KVTR_NOOP("Goes to single-folder") } } },
        { KVTR_NOOP("FOLDERS IN THE SINGLE-FOLDER VIEW"), KVTR_NOOP("Double-click on a folder"), 2,
            { { KVTR_NOOP("Stay in this window"), KVTR_NOOP("The window follows you in") }, { KVTR_NOOP("New window"), KVTR_NOOP("Each folder gets its own") }, { "", "" } } },
        { KVTR_NOOP("SHOW IN INVENTORY AND FIND ORIGINAL"), KVTR_NOOP("Where the item is shown"), 2,
            { { KVTR_NOOP("Main window"), KVTR_NOOP("Scrolls to it in the tree") }, { KVTR_NOOP("New single-folder window"), KVTR_NOOP("Opens its folder alone") }, { "", "" } } },
        { KVTR_NOOP("AVATAR ATTACHMENTS"), KVTR_NOOP("Pressing enter or double clicking on one"), 2,
            { { KVTR_NOOP("Add (recommended)"), KVTR_NOOP("Keeps what is on that point") }, { KVTR_NOOP("Wear"), KVTR_NOOP("Replaces what is on that point") }, { "", "" } } }
    };

    S32 getGroup(S32 g)
    {
        switch (g)
        {
        case 0: return (S32)gSavedSettings.getU32("MultiModeDoubleClickFolder");
        case 1: return gSavedSettings.getBOOL("SingleModeDoubleClickOpenWindow") ? 1 : 0;
        case 2: return gSavedSettings.getBOOL("FindOriginalOpenWindow") ? 1 : 0;
        default: return (S32)gSavedSettings.getU32("InventoryAddAttachmentBehavior");
        }
    }

    void setGroup(S32 g, S32 v)
    {
        switch (g)
        {
        case 0: gSavedSettings.setU32("MultiModeDoubleClickFolder", (U32)v); break;
        case 1: gSavedSettings.setBOOL("SingleModeDoubleClickOpenWindow", v != 0); break;
        case 2: gSavedSettings.setBOOL("FindOriginalOpenWindow", v != 0); break;
        default: gSavedSettings.setU32("InventoryAddAttachmentBehavior", (U32)v); break;
        }
    }

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVInvSettingsView::Impl
{
    struct Hit { LLRect rect; S32 kind = 0; S32 a = 0; S32 b = 0; };

    explicit Impl(KVInvSettingsView& view) : v(view) {}

    KVInvSettingsView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    F64 pressAt = -10.0;

    S32 pad() const { return 12; }
    S32 headRow() const { return lh + 8; }
    S32 tileH() const { return lh * 2 + 18; }
    S32 groupCard() const { return 10 + lh + 4 + lh + 8 + tileH() + 10; }
    S32 rowH() const { return lh + 14; }
    S32 previewH() const { return lh + 12; }
    S32 favCard() const { return 10 + lh + 8 + rowH() * 3 + 6 + previewH() * 2 + 6 + 10; }
    S32 okH() const { return lh + 16; }
    S32 foot() const { return lh + 10; }
    S32 contentHeight() const
    {
        return pad() + headRow() + 10 + groupCard() * 3 + 10 * 3 + favCard() + 10 + groupCard() + 10 + okH() + 12 + foot();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0, S32 b = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        h.b = b;
        hits.push_back(h);
    }

    LLFloater* floater() { return v.getParentByType<LLFloater>(); }
    template <class T> T* find(const char* name)
    {
        LLFloater* fl = floater();
        return fl ? fl->findChild<T>(name) : nullptr;
    }
    void card(const LLRect& rc, const std::string& title)
    {
        LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        addText(text, title, bold, rc.mLeft + 10, rc.mTop - 10, colA, LLFontDX::LEFT, LLFontDX::TOP);
    }
    void chip(const LLRect& rc, const std::string& label, S32 kind)
    {
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        const bool hov = over(rc);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, hov ? withAlpha(colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        dx_rect_2d(rc, hov ? withAlpha(colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addHit(rc, kind);
    }
    void group(S32 g, const LLRect& rc);
    void press(const Hit& h);
};

KVInvSettingsView::KVInvSettingsView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVInvSettingsView::~KVInvSettingsView()
{
    delete mImpl;
}

S32 KVInvSettingsView::desiredWidth()
{
    return 500;
}

S32 KVInvSettingsView::desiredHeight()
{
    mImpl->lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight();
}

// +--------------------------------------------------------------------------+
// | DRAWING                                                                  |
// +--------------------------------------------------------------------------+

void KVInvSettingsView::Impl::group(S32 g, const LLRect& rc)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const GroupInfo& gi = kGroups[g];
    card(rc, kvtr(gi.title));
    addText(text, kvtr(gi.question), sm, rc.mLeft + 10, rc.mTop - 10 - lh - 4, kMute, LLFontDX::LEFT, LLFontDX::TOP);
    const S32 sel = getGroup(g);
    const S32 gap = 6;
    const S32 tw = (rc.getWidth() - 20 - gap * (gi.count - 1)) / gi.count;
    const S32 top = rc.mTop - 10 - lh - 4 - lh - 8;
    for (S32 i = 0; i < gi.count; ++i)
    {
        const LLRect tr(rc.mLeft + 10 + i * (tw + gap), top, rc.mLeft + 10 + i * (tw + gap) + tw, top - tileH());
        const bool on = sel == i;
        const bool hov = over(tr);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(tr, on ? withAlpha(colA, 0.16f) : LLColor4(1.f, 1.f, 1.f, hov ? 0.06f : 0.02f), true);
        dx_rect_2d(tr, on ? withAlpha(colA, 0.65f) : (hov ? withAlpha(colA, 0.60f) : LLColor4(1.f, 1.f, 1.f, 0.12f)), false);
        addText(text, fitText(bold, kvtr(gi.opt[i].title), tr.getWidth() - 16), bold, tr.mLeft + 8, tr.mTop - 8, on ? kText : kDim, LLFontDX::LEFT, LLFontDX::TOP);
        addText(text, fitText(sm, kvtr(gi.opt[i].sub), tr.getWidth() - 16), sm, tr.mLeft + 8, tr.mBottom + 8, kMute, LLFontDX::LEFT, LLFontDX::BOTTOM);
        addHit(tr, H_OPT, g, i);
    }
}

void KVInvSettingsView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    themeColors(theme, m.colA, m.colB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    if (!m.floater()) { return; }

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    const S32 cw = m.W - pad * 2;
    S32 y = m.H - pad;

    // header: the S24 mark and DISP
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("INVENTORY SETTINGS"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        const S32 dw = sm->getWidth(disp) + 16;
        m.chip(LLRect(m.W - pad - dw, y - 2, m.W - pad, y - h + 2), disp, H_DISP);
        y -= h + 10;
    }

    // the three folder choices
    for (S32 g = 0; g < 3; ++g)
    {
        const S32 ch = m.groupCard();
        m.group(g, LLRect(pad, y, pad + cw, y - ch));
        y -= ch + 10;
    }

    // favourites
    {
        const S32 ch = m.favCard();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("FAVORITES"));
        S32 ry = card.mTop - 10 - m.lh - 8;
        const char* const labels[3] = { KVTR_NOOP("Star on favorite items"), KVTR_NOOP("Star on folders containing a favorite"), KVTR_NOOP("Colored text") };
        const char* const keys[3] = { "InventoryFavoritesUseStar", "InventoryFavoritesUseHollowStar", "InventoryFavoritesColorText" };
        bool on[3];
        for (S32 i = 0; i < 3; ++i)
        {
            on[i] = gSavedSettings.getBOOL(keys[i]);
            const S32 mid = ry - m.rowH() / 2;
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            drawSwitch(card.mRight - 12, mid, on[i], kGlass, m.colA);
            addText(m.text, kvtr(labels[i]), sm, card.mLeft + 10, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            m.addHit(LLRect(card.mLeft + 4, ry, card.mRight - 4, ry - m.rowH()), H_SWITCH, i);
            if (i == 2)
            {
                // the colour, opens the classic picker; greyed while Colored text is off
                const LLColor4 fav = LLUIColorTable::instance().getColor("InventoryFavoriteColor").get();
                const LLRect sw(card.mRight - 12 - 34 - 14 - 44, mid + 10, card.mRight - 12 - 34 - 14, mid - 10);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(sw, on[2] ? withAlpha(fav, 1.f) : withAlpha(fav, 0.3f), true);
                dx_rect_2d(sw, on[2] && m.over(sw) ? kText : LLColor4(1.f, 1.f, 1.f, 0.3f), false);
                if (on[2]) { m.addHit(sw, H_SWATCH); }
            }
            ry -= m.rowH();
        }
        ry -= 6;
        // live preview: a favourite row and a folder with a favourite inside
        const LLColor4 fav = LLUIColorTable::instance().getColor("InventoryFavoriteColor").get();
        const S32 ph = m.previewH();
        for (S32 i = 0; i < 2; ++i)
        {
            const LLRect pr(card.mLeft + 10, ry, card.mRight - 10, ry - ph);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(pr, LLColor4(1.f, 1.f, 1.f, 0.03f), true);
            dx_rect_2d(pr, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
            const S32 mid = (pr.mTop + pr.mBottom) / 2;
            if (i == 0)
            {
                S32 x = pr.mLeft + 8;
                if (on[0]) { kv_draw_type_glyph(KV_ICON_FAVORITES, x, mid - 7, kv_type_colour(KV_ICON_FAVORITES)); x += 20; }
                addText(m.text, kvtr("My Favorite Outfit"), sm, x, mid, on[2] ? fav : kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            }
            else
            {
                kv_draw_type_glyph(KV_ICON_FOLDER, pr.mLeft + 8, mid - 7, kv_type_colour(KV_ICON_FOLDER));
                addText(m.text, kvtr("Folder with a favorite inside"), sm, pr.mLeft + 28, mid, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                if (on[1]) { kv_draw_type_glyph(KV_ICON_FAVORITES, pr.mRight - 24, mid - 7, withAlpha(kv_type_colour(KV_ICON_FAVORITES), 0.55f)); }
            }
            ry -= ph;
        }
        y -= ch + 10;
    }

    // attachments
    {
        const S32 ch = m.groupCard();
        m.group(3, LLRect(pad, y, pad + cw, y - ch));
        y -= ch + 10;
    }

    // OK, and the state line
    {
        const S32 h = m.okH();
        const S32 bw = sm->getWidth(kvtr("OK")) + 64;
        const LLRect ok(m.W - pad - bw, y, m.W - pad, y - h);
        const bool hov = m.over(ok);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillChamfer(ok, 8, mix(kGlass, m.colA, hov ? 0.30f : 0.16f), mix(kGlass, m.colA, hov ? 0.20f : 0.08f));
        outlineChamfer(ok, 8, withAlpha(m.colA, hov ? 1.f : 0.55f));
        addText(m.text, kvtr("OK"), bold, (ok.mLeft + ok.mRight) / 2, (ok.mTop + ok.mBottom) / 2, kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
        m.addHit(ok, H_OK);

        const S32 fh = m.foot();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, fh, m.W, fh, LLColor4(1.f, 1.f, 1.f, 0.10f));
        fillCircle(pad + 4.f, (F32)(fh / 2), 3.5f, LLColor4(0.24f, 0.86f, 0.59f, 1.f));
        addText(m.text, kvtr("Every choice applies as you click"), sm, pad + 14, fh / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVInvSettingsView::Impl::press(const Hit& h)
{
    switch (h.kind)
    {
    case H_DISP:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    case H_OPT:
        setGroup(h.a, h.b);
        break;
    case H_SWITCH:
        if (h.a == 2)
        {
            // the classic check box keeps the swatch enabled state in step
            if (LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>("favorites_color"))
            {
                c->setValue(LLSD(!c->getValue().asBoolean()));
                c->onCommit();
            }
        }
        else
        {
            const char* key = h.a == 0 ? "InventoryFavoritesUseStar" : "InventoryFavoritesUseHollowStar";
            gSavedSettings.setBOOL(key, !gSavedSettings.getBOOL(key));
        }
        break;
    case H_SWATCH:
        if (LLColorSwatchCtrl* s = find<LLColorSwatchCtrl>("favorites_swatch")) { s->showPicker(true); }
        break;
    case H_OK:
        if (LLButton* b = find<LLButton>("ok_btn")) { b->onCommit(); }
        break;
    default:
        break;
    }
}

bool KVInvSettingsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    m.pressAt = nowSec();
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Impl::Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVInvSettingsView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVInvSettingsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
