/**
 * @file kvinventoryfinder.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvinventoryfinder.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "DXFont.h"
#include "lllocalcliprect.h"
#include "llradiogroup.h"
#include "llspinctrl.h"
#include "lltimer.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Inventory Filters                                                    |
// |                                                                          |
// | The same filter as before, in cards: the item types as icon tiles, the   |
// | show options as switches, the time filter with steppers, and a line in   |
// | words. The floater applies the filter itself every frame from its own    |
// | check boxes and spinners, which this view reads and sets.                |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVFinderView> r("kv_finder_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);

    enum HitKind { H_DISP = 1, H_ALL, H_NONE, H_TYPE, H_SWITCH, H_DIR, H_STEP, H_RESET, H_CLOSE };

    // the item types: the name, the classic check box that holds it, and the row icon it takes
    struct TypeInfo { const char* name; const char* box; S32 kind; };
    const S32 kTypeCount = 13;
    const TypeInfo kTypes[kTypeCount] = {
        { KVTR_NOOP("Animation"),    "check_animation",    KV_ICON_ANIMATION },
        { KVTR_NOOP("Calling card"), "check_calling_card", KV_ICON_CALLINGCARD },
        { KVTR_NOOP("Clothing"),     "check_clothing",     KV_ICON_CLOTHING },
        { KVTR_NOOP("Gesture"),      "check_gesture",      KV_ICON_GESTURE },
        { KVTR_NOOP("Landmark"),     "check_landmark",     KV_ICON_LANDMARK },
        { KVTR_NOOP("Material"),     "check_material",     KV_ICON_MATERIAL },
        { KVTR_NOOP("Notecard"),     "check_notecard",     KV_ICON_NOTECARD },
        { KVTR_NOOP("Object"),       "check_object",       KV_ICON_OBJECT },
        { KVTR_NOOP("Script"),       "check_script",       KV_ICON_SCRIPT },
        { KVTR_NOOP("Sound"),        "check_sound",        KV_ICON_SOUND },
        { KVTR_NOOP("Texture"),      "check_texture",      KV_ICON_TEXTURE },
        { KVTR_NOOP("Snapshot"),     "check_snapshot",     KV_ICON_TEXTURE },
        { KVTR_NOOP("Settings"),     "check_settings",     KV_ICON_SETTINGS }
    };

    // the switches: the classic check box behind each
    enum Switch { SW_EMPTY = 0, SW_ME, SW_OTHERS, SW_LOGOFF };
    const char* const kSwitchBox[4] = { "check_show_empty", "check_created_by_me", "check_created_by_others", "check_since_logoff" };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVFinderView::Hit
{
    LLRect rect;
    S32 kind = 0;
    S32 a = 0;
    S32 b = 0;
};

struct KVFinderView::Impl
{
    explicit Impl(KVFinderView& view) : v(view) {}

    KVFinderView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    LLColor4 accent;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    bool pressed = false;
    F64 pressAt = -10.0;

    // ---- sizes, from the line height ----
    S32 pad() const { return 12; }
    S32 headRow() const { return lh + 8; }
    S32 tile() const { return lh + 14; }
    S32 rowH() const { return lh + 18; }
    S32 actionHeight() const { return lh * 2 + 16; }
    S32 foot() const { return lh + 10; }
    S32 typesCard() const { return 10 + lh + 8 + ((kTypeCount + 2) / 3) * (tile() + 6) - 6 + 10; }
    S32 showCard() const { return 10 + lh + 8 + rowH() * 3 + 10; }
    S32 timeCard() const { return 10 + lh + 8 + rowH() + 22 + (lh + 12) + 10 + (lh + 14) * 2 + 6 + 10; }
    S32 summaryHeight() const { return lh * 2 + 18; }
    S32 contentHeight() const
    {
        return pad() + headRow() + 10 + typesCard() + 10 + showCard() + 10 + timeCard() + 10 + summaryHeight() + 10 + actionHeight() + 10 + foot();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& rc) const { return over(rc) && nowSec() - pressAt < (pressed ? 2.0 : 0.18); }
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
    bool box(const char* name)
    {
        LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>(name);
        return c && c->getValue().asBoolean();
    }
    void chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a = 0, S32 b = 0);
    void button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, S32 kind);
    void card(const LLRect& rc, const std::string& title);
    void press(const Hit& h);
    void clickButton(const char* name);
};

KVFinderView::KVFinderView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVFinderView::~KVFinderView()
{
    delete mImpl;
}

S32 KVFinderView::desiredWidth()
{
    return 380;
}

S32 KVFinderView::desiredHeight()
{
    mImpl->lh = std::max(DXFont::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->contentHeight();
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVFinderView::Impl::chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, S32 a, S32 b)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = kind && over(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, colA, true, hov, false, filled, false))
    {
        dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : kvpalette::veil(0.05f)), true);
        dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : kvpalette::veil(0.16f), false);
    }
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, filled || hov ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
    if (kind) { addHit(rc, kind, a, b); }
}

void KVFinderView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, S32 kind)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLColor4 tint = tone == 2 ? kWarn : colA;
    const bool hov = over(rc);
    const bool down = hov && lit(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, tint, true, hov, down, false, tone != 0))
    {
        fillChamfer(rc, 8, down ? withAlpha(tint, 0.55f) : mix(kGlass, tint, hov ? 0.30f : 0.16f), mix(kGlass, tint, hov ? 0.20f : 0.08f));
        outlineChamfer(rc, 8, withAlpha(tint, hov ? 1.f : 0.55f));
    }
    const S32 x = rc.mLeft + 10;
    addText(text, fitText(bold, title, rc.getWidth() - 18), bold, x, rc.mTop - 8, tone ? tint : kText, DXFont::LEFT, DXFont::TOP);
    addText(text, fitText(sm, sub, rc.getWidth() - 18), sm, x, rc.mBottom + 7, kDim, DXFont::LEFT, DXFont::BOTTOM);
    addHit(rc, kind);
}

void KVFinderView::Impl::card(const LLRect& rc, const std::string& title)
{
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rc, kvpalette::veil(0.025f), true);
    dx_rect_2d(rc, kvpalette::veil(0.10f), false);
    addText(text, title, bold, rc.mLeft + 10, rc.mTop - 10, accent, DXFont::LEFT, DXFont::TOP);
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVFinderView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));

    LLFloater* floater = m.floater();
    if (!floater) { return; }

    // the window takes the colour of the tab whose filter it edits, from the name of that filter
    std::string name = floater->getTitle();
    std::string lowered = name;
    LLStringUtil::toLower(lowered);
    m.accent = LLColor4(0.353f, 0.820f, 1.f, 1.f);
    if (lowered.find("recent") != std::string::npos) { m.accent = LLColor4(1.f, 0.416f, 0.784f, 1.f); }
    else if (lowered.find("worn") != std::string::npos) { m.accent = LLColor4(0.239f, 0.863f, 0.592f, 1.f); }
    else if (lowered.find("favor") != std::string::npos) { m.accent = LLColor4(1.f, 0.706f, 0.329f, 1.f); }
    LLStringUtil::toUpper(name);

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    S32 y = m.H - pad;
    const S32 cw = m.W - pad * 2;

    // ---- header: the S24 mark, the tab, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, kvui::headTitle("S24 " + kvtr("FILTERS")), bold, pad, y - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        S32 right = m.W - pad;
        const S32 dw = sm->getWidth(disp) + 16;
        m.chip(LLRect(right - dw, y - 2, right, y - h + 2), disp, false, H_DISP);
        right -= dw + 6;
        if (!name.empty())
        {
            const S32 tw = sm->getWidth(name) + 16;
            const LLRect tr(right - tw, y - 2, right, y - h + 2);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(tr, withAlpha(m.accent, 0.14f), true);
            dx_rect_2d(tr, withAlpha(m.accent, 0.55f), false);
            addText(m.text, name, sm, (tr.mLeft + tr.mRight) / 2, (tr.mTop + tr.mBottom) / 2, m.accent, DXFont::HCENTER, DXFont::VCENTER);
        }
        y -= h + 10;
    }

    // ---- item types ----
    S32 types_on = 0;
    {
        const S32 ch = m.typesCard();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("ITEM TYPES"));
        // ALL and NONE in the corner of the card
        {
            const S32 aw = sm->getWidth(kvtr("ALL")) + 14, nw = sm->getWidth(kvtr("NONE")) + 14;
            const LLRect none_r(card.mRight - 8 - nw, card.mTop - 6, card.mRight - 8, card.mTop - 6 - (m.lh + 6));
            const LLRect all_r(none_r.mLeft - 6 - aw, none_r.mTop, none_r.mLeft - 6, none_r.mBottom);
            m.chip(all_r, kvtr("ALL"), false, H_ALL);
            m.chip(none_r, kvtr("NONE"), false, H_NONE);
        }
        const S32 gap = 6;
        const S32 tw = (card.getWidth() - 20 - gap * 2) / 3;
        S32 ty = card.mTop - 10 - m.lh - 8;
        for (S32 i = 0; i < kTypeCount; ++i)
        {
            const S32 col = i % 3, row = i / 3;
            const LLRect tr(card.mLeft + 10 + col * (tw + gap), ty - row * (m.tile() + gap), card.mLeft + 10 + col * (tw + gap) + tw, ty - row * (m.tile() + gap) - m.tile());
            const bool on = m.box(kTypes[i].box);
            if (on) { ++types_on; }
            const bool hov = m.over(tr);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(tr, on ? withAlpha(m.accent, hov ? 0.22f : 0.13f) : kvpalette::veil(hov ? 0.06f : 0.025f), true);
            dx_rect_2d(tr, on ? withAlpha(m.accent, 0.65f) : (hov ? withAlpha(m.accent, 0.60f) : kvpalette::veil(0.12f)), false);
            const LLColor4 ic = kv_type_colour(kTypes[i].kind);
            kv_draw_type_glyph(kTypes[i].kind, tr.mLeft + 8, (tr.mTop + tr.mBottom) / 2 - 7, on ? ic : withAlpha(ic, 0.35f));
            addText(m.text, fitText(sm, kvtr(kTypes[i].name), tr.getWidth() - 32), sm, tr.mLeft + 28, (tr.mTop + tr.mBottom) / 2, on ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
            m.addHit(tr, H_TYPE, i);
        }
        y -= ch + 10;
    }

    // ---- show ----
    {
        const S32 ch = m.showCard();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("SHOW"));
        S32 ry = card.mTop - 10 - m.lh - 8;
        const char* const labels[3] = { KVTR_NOOP("Always show empty folders"), KVTR_NOOP("Created by me"), KVTR_NOOP("Created by others") };
        const char* const subs[3] = { KVTR_NOOP("Folders with nothing in them stay in the list"), "", "" };
        const S32 sw_of[3] = { SW_EMPTY, SW_ME, SW_OTHERS };
        for (S32 i = 0; i < 3; ++i)
        {
            const S32 mid = ry - m.rowH() / 2;
            const bool on = m.box(kSwitchBox[sw_of[i]]);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            drawSwitch(card.mRight - 12, mid, on, kGlass, m.colA);
            if (subs[i][0])
            {
                addText(m.text, kvtr(labels[i]), sm, card.mLeft + 10, mid + m.lh / 2 + 1, kText, DXFont::LEFT, DXFont::VCENTER);
                addText(m.text, fitText(sm, kvtr(subs[i]), card.getWidth() - 80), sm, card.mLeft + 10, mid - m.lh / 2 - 1, kMute, DXFont::LEFT, DXFont::VCENTER);
            }
            else
            {
                addText(m.text, kvtr(labels[i]), sm, card.mLeft + 10, mid, kText, DXFont::LEFT, DXFont::VCENTER);
            }
            m.addHit(LLRect(card.mLeft + 4, ry, card.mRight - 4, ry - m.rowH()), H_SWITCH, sw_of[i]);
            ry -= m.rowH();
        }
        y -= ch + 10;
    }

    // ---- time ----
    LLSpinCtrl* days = m.find<LLSpinCtrl>("spin_days_ago");
    LLSpinCtrl* hours = m.find<LLSpinCtrl>("spin_hours_ago");
    LLSpinCtrl* years = m.find<LLSpinCtrl>("spin_years_ago");
    LLRadioGroup* direction = m.find<LLRadioGroup>("date_search_direction");
    const bool since_logoff = m.box(kSwitchBox[SW_LOGOFF]);
    const S32 day_count = days ? (S32)days->get() : 0;
    const S32 year_count = years ? (S32)years->get() : 0;
    const S32 hour_count = hours ? (S32)hours->get() : 0;
    const S32 dir_index = direction ? direction->getSelectedIndex() : 0;
    {
        const S32 ch = m.timeCard();
        const LLRect card(pad, y, pad + cw, y - ch);
        m.card(card, kvtr("TIME"));
        S32 ry = card.mTop - 10 - m.lh - 8;
        // since logoff
        {
            const S32 mid = ry - m.rowH() / 2;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            drawSwitch(card.mRight - 12, mid, since_logoff, kGlass, m.colA);
            addText(m.text, kvtr("Since logoff"), sm, card.mLeft + 10, mid + m.lh / 2 + 1, kText, DXFont::LEFT, DXFont::VCENTER);
            addText(m.text, fitText(sm, kvtr("Only what has arrived since you logged off"), card.getWidth() - 80), sm, card.mLeft + 10, mid - m.lh / 2 - 1, kMute, DXFont::LEFT, DXFont::VCENTER);
            m.addHit(LLRect(card.mLeft + 4, ry, card.mRight - 4, ry - m.rowH()), H_SWITCH, SW_LOGOFF);
            ry -= m.rowH();
        }
        // OR
        {
            const S32 mid = ry - 11;
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            const S32 ow = sm->getWidth(kvtr("OR"));
            dx_line_2d(card.mLeft + 10, mid, (card.mLeft + card.mRight) / 2 - ow / 2 - 8, mid, kvpalette::veil(0.10f));
            dx_line_2d((card.mLeft + card.mRight) / 2 + ow / 2 + 8, mid, card.mRight - 10, mid, kvpalette::veil(0.10f));
            addText(m.text, kvtr("OR"), sm, (card.mLeft + card.mRight) / 2, mid, kMute, DXFont::HCENTER, DXFont::VCENTER);
            ry -= 22;
        }
        // newer than / older than
        {
            const S32 h = m.lh + 12;
            const S32 half = (card.getWidth() - 20) / 2;
            m.chip(LLRect(card.mLeft + 10, ry, card.mLeft + 10 + half, ry - h), kvtr("NEWER THAN"), dir_index == 0, H_DIR, 0);
            m.chip(LLRect(card.mLeft + 10 + half, ry, card.mRight - 10, ry - h), kvtr("OLDER THAN"), dir_index == 1, H_DIR, 1);
            ry -= h + 10;
        }
        // days and hours
        {
            const S32 h = m.lh + 14;
            const S32 bw = sm->getWidth("+") + 20;
            const S32 vw = sm->getWidth("0000") + 16;
            auto stepper = [&](S32 left, S32 which, S32 value, const std::string& unit)
            {
                const LLRect minus(left, ry, left + bw, ry - h);
                const LLRect val(minus.mRight, ry, minus.mRight + vw, ry - h);
                const LLRect plus(val.mRight, ry, val.mRight + bw, ry - h);
                m.chip(minus, "-", false, H_STEP, which, -1);
                m.chip(plus, "+", false, H_STEP, which, 1);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(val, kvpalette::veil(0.04f), true);
                dx_rect_2d(val, kvpalette::veil(0.16f), false);
                addText(m.text, llformat("%d", value), bold, (val.mLeft + val.mRight) / 2, (val.mTop + val.mBottom) / 2, since_logoff ? kMute : kText, DXFont::HCENTER, DXFont::VCENTER);
                addText(m.text, unit, sm, plus.mRight + 8, (plus.mTop + plus.mBottom) / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
                return plus.mRight + 8 + sm->getWidth(unit);
            };
            const S32 after_days = stepper(card.mLeft + 10, 0, day_count, kvtr("DAYS"));
            stepper(after_days + 18, 1, hour_count, kvtr("HOURS"));
            ry -= h + 6;
            stepper(card.mLeft + 10, 2, year_count, kvtr("YEARS"));
            ry -= h;
        }
        y -= ch + 10;
    }

    // ---- what the filter does, in words ----
    {
        const S32 h = m.summaryHeight();
        const LLRect sr(pad, y, pad + cw, y - h);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(sr, kvpalette::veil(0.025f), true);
        dx_rect_2d(sr, kvpalette::veil(0.10f), false);
        const bool me = m.box(kSwitchBox[SW_ME]);
        const bool others = m.box(kSwitchBox[SW_OTHERS]);
        // a list of clauses, each a whole phrase of its own
        std::string line = types_on == kTypeCount ? kvtr("Showing all types") : (types_on == 0 ? kvtr("Showing no types")
            : kvtrf("Showing [COUNT] of [TOTAL] types", { { "[COUNT]", llformat("%d", types_on) }, { "[TOTAL]", llformat("%d", kTypeCount) } }));
        line += ", ";
        line += me && others ? kvtr("made by anyone") : (me ? kvtr("made by you") : (others ? kvtr("made by others") : kvtr("made by nobody")));
        if (since_logoff) { line += ", " + kvtr("since logoff"); }
        else if (year_count > 0 || day_count > 0 || hour_count > 0)
        {
            std::string age;
            if (year_count > 0)
            {
                const std::string n = llformat("%d", year_count);
                age = year_count == 1 ? kvtrf("[COUNT] year", { { "[COUNT]", n } }) : kvtrf("[COUNT] years", { { "[COUNT]", n } });
            }
            if (day_count > 0)
            {
                if (!age.empty()) { age += " "; }
                const std::string n = llformat("%d", day_count);
                age += day_count == 1 ? kvtrf("[COUNT] day", { { "[COUNT]", n } }) : kvtrf("[COUNT] days", { { "[COUNT]", n } });
            }
            if (!age.empty() && hour_count > 0) { age += " "; }
            if (hour_count > 0)
            {
                const std::string n = llformat("%d", hour_count);
                age += hour_count == 1 ? kvtrf("[COUNT] hour", { { "[COUNT]", n } }) : kvtrf("[COUNT] hours", { { "[COUNT]", n } });
            }
            line += ", ";
            line += dir_index == 1 ? kvtrf("older than [TIME]", { { "[TIME]", age } }) : kvtrf("newer than [TIME]", { { "[TIME]", age } });
        }
        if (m.box(kSwitchBox[SW_EMPTY])) { line += ", " + kvtr("empty folders shown"); }
        // wrapped over two lines by words
        std::string first = line, second;
        const S32 max_w = sr.getWidth() - 20;
        while (sm->getWidth(first) > max_w && first.find(' ') != std::string::npos)
        {
            const size_t cut = first.rfind(' ');
            second = first.substr(cut + 1) + (second.empty() ? "" : " ") + second;
            first = first.substr(0, cut);
        }
        addText(m.text, fitText(sm, first, max_w), sm, sr.mLeft + 10, sr.mTop - 9, kDim, DXFont::LEFT, DXFont::TOP);
        if (!second.empty()) { addText(m.text, fitText(sm, second, max_w), sm, sr.mLeft + 10, sr.mTop - 9 - m.lh - 2, kDim, DXFont::LEFT, DXFont::TOP); }
        y -= h + 10;
    }

    // ---- buttons ----
    {
        const S32 h = m.actionHeight();
        const S32 half = (cw - 8) / 2;
        m.button(LLRect(pad, y, pad + half, y - h), kvtr("RESET"), kvtr("Show everything again"), 2, H_RESET);
        m.button(LLRect(pad + half + 8, y, pad + cw, y - h), kvtr("CLOSE"), kvtr("Keep the filter"), 0, H_CLOSE);
    }

    // ---- state line ----
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, kvpalette::veil(0.10f));
        const bool me = m.box(kSwitchBox[SW_ME]);
        const bool others = m.box(kSwitchBox[SW_OTHERS]);
        const bool none = types_on == 0 || (!me && !others);
        const bool filtered = !(types_on == kTypeCount && me && others && !since_logoff && year_count == 0 && day_count == 0 && hour_count == 0 && !m.box(kSwitchBox[SW_EMPTY]));
        const std::string line = none ? kvtr("Nothing matches this filter") : (filtered ? kvtr("The list is filtered") : kvtr("Showing everything"));
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, none ? kWarn : kvpalette::tone(kvpalette::T_GOOD));
        addText(m.text, line, sm, pad + 14, h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVFinderView::Impl::clickButton(const char* name)
{
    if (LLButton* b = find<LLButton>(name)) { b->onCommit(); }
}

void KVFinderView::Impl::press(const Hit& h)
{
    switch (h.kind)
    {
    case H_DISP:
        kvui::nextWindowTheme(&v);
        break;
    case H_ALL: clickButton("All"); break;
    case H_NONE: clickButton("None"); break;
    case H_TYPE:
        if (LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>(kTypes[std::clamp(h.a, 0, kTypeCount - 1)].box))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
        }
        break;
    case H_SWITCH:
        if (LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>(kSwitchBox[std::clamp(h.a, 0, 3)]))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
            // the two "created by" boxes keep one of themselves on and say so to the filter
            if (h.a == SW_ME || h.a == SW_OTHERS) { c->onCommit(); }
        }
        break;
    case H_DIR:
        if (LLRadioGroup* g = find<LLRadioGroup>("date_search_direction")) { g->setSelectedIndex(h.a); }
        break;
    case H_STEP:
    {
        LLSpinCtrl* spin = find<LLSpinCtrl>(h.a == 0 ? "spin_days_ago" : (h.a == 1 ? "spin_hours_ago" : "spin_years_ago"));
        if (spin)
        {
            spin->set(std::clamp(spin->get() + (F32)h.b, 0.f, h.a == 2 ? 100.f : F32_MAX));
            // the spinner's own commit rolls 24 hours into a day and clears Since logoff
            spin->onCommit();
        }
        break;
    }
    case H_RESET: clickButton("KVReset"); break;
    case H_CLOSE: clickButton("Close"); break;
    default: break;
    }
}

bool KVFinderView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.pressed = true;
    m.pressAt = nowSec();
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVFinderView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVFinderView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVFinderView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
