/**
 * @file kvgestureedit.cpp
 * @brief S24 Gesture Editor: the body of the gesture window, one custom-drawn view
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

#include "kvgestureedit.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcombobox.h"
#include "llfloater.h"
#include "llfolderviewitem.h"
#include "llfolderviewmodel.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llmultigesture.h"
#include "llradiogroup.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "lltextbox.h"
#include "llviewercontrol.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Gesture Editor                                                       |
// |                                                                          |
// | Trigger card, step chips and step list, the options of the chosen step,  |
// | Active, Preview, Save. The floater (LLPreviewGesture) does everything;   |
// | this view reads its lists and buttons and presses them.                  |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVGestureView> r("kv_gesture_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);
    const LLColor4 kWait(1.f, 0.616f, 0.416f, 1.f);

    enum HitKind { H_DISP = 1, H_LIB, H_STEP, H_TOOL, H_COMBO, H_SEG, H_CHECK, H_ACTIVE, H_PREVIEW, H_SAVE };
    enum Tool { T_UP = 0, T_DOWN, T_REMOVE };
    enum Combo { C_MODIFIER = 0, C_KEY, C_ANIM, C_SOUND };

    const S32 kVisibleRows = 6;

    // [S24] the full window's width; the wide low layout's width, the least width that takes it, and its fewest step rows
    const S32 kFullW = 470;
    const S32 kCompactW = 860;
    const S32 kCompactLeastW = 640;
    const S32 kLeastRows = 2;

    // the library rows are in the order of the step types: animation, sound, chat, wait
    const char* const kLibName[4] = { KVTR_NOOP("Animation"), KVTR_NOOP("Sound"), KVTR_NOOP("Chat"), KVTR_NOOP("Wait") };

    LLColor4 stepColour(S32 type)
    {
        switch (type)
        {
        case STEP_ANIMATION: return kv_type_colour(KV_ICON_ANIMATION);
        case STEP_SOUND: return kv_type_colour(KV_ICON_SOUND);
        case STEP_CHAT: return kv_type_colour(KV_ICON_NOTECARD);
        default: return kWait;
        }
    }

    // the small icon of a step type in a 12 pixel box at (x, y) bottom left
    void stepGlyph(S32 type, S32 x, S32 y)
    {
        const LLColor4 c = stepColour(type);
        switch (type)
        {
        case STEP_ANIMATION: kv_draw_type_glyph(KV_ICON_ANIMATION, x, y, c); break;
        case STEP_SOUND: kv_draw_type_glyph(KV_ICON_SOUND, x, y, c); break;
        case STEP_CHAT: kv_draw_type_glyph(KV_ICON_NOTECARD, x, y, c); break;
        default:
            // wait: a small clock
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillCircle((F32)x + 7.f, (F32)y + 7.f, 6.5f, c, 16);
            fillCircle((F32)x + 7.f, (F32)y + 7.f, 4.5f, kvtheme::themed(LLColor4(0.05f, 0.07f, 0.10f, 1.f)), 14);
            dx_line_2d(x + 7, y + 7, x + 7, y + 11, c);
            dx_line_2d(x + 7, y + 7, x + 10, y + 7, c);
            break;
        }
    }
}

struct KVGestureView::Impl
{
    struct Hit { LLRect rect; S32 kind = 0; S32 a = 0; };

    explicit Impl(KVGestureView& view) : v(view) {}

    KVGestureView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    S32 scroll = 0;            // first visible step
    S32 lastSelected = -2;
    S32 rows = kVisibleRows;   // [S24] step rows shown: fewer when the view is too low for them all
    bool compact = false;      // [S24] two columns side by side, for a screen too low for the full window
    bool widened = false;

    S32 pad() const { return 12; }
    S32 headRow() const { return lh + 8; }
    S32 fieldH() const { return lh + 14; }
    S32 triggerCard() const { return 10 + lh + 8 + fieldH() * 4 + 6 * 3 + 10; }
    S32 chipH() const { return lh + 14; }
    S32 rowH() const { return lh + 14; }
    S32 listH() const { return rowH() * rows + 2; }
    S32 optionsH() const { return (fieldH() + 6) * 3 - 6; }
    S32 stepsCard() const { return 10 + lh + 8 + chipH() + 8 + listH() + 8 + optionsH() + 8 + lh + 10; }
    S32 dropH() const { return lh + 12; }
    S32 barH() const { return lh * 2 + 18; }
    S32 foot() const { return lh + 10; }
    S32 contentHeight() const
    {
        return pad() + headRow() + 10 + triggerCard() + 10 + stepsCard() + 10 + dropH() + 10 + barH() + 12 + foot();
    }
    // [S24] the full layout with every step row; the compact layout is as tall as its steps column
    S32 fullHeight() const { return contentHeight() + (kVisibleRows - rows) * rowH(); }
    S32 compactHeight() const { return pad() + headRow() + 10 + stepsCard() + 12 + foot(); }
    // [S24] the layout and step rows for a view of this size. It depends on the size alone, so the same size always gives the same answer.
    void fit(S32 w, S32 h)
    {
        const S32 was = rows;
        compact = h < fullHeight() && w >= kCompactLeastW;
        rows = kVisibleRows;
        const S32 over = (compact ? compactHeight() : contentHeight()) - h;
        if (over > 0) { rows = std::max(kLeastRows, kVisibleRows - (over + rowH() - 1) / rowH()); }
        if (rows != was) { lastSelected = -2; }
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        hits.push_back(h);
    }

    LLFloater* floater() { return v.getParentByType<LLFloater>(); }
    template <class T> T* find(const char* name)
    {
        LLFloater* fl = floater();
        return fl ? fl->findChild<T>(name) : nullptr;
    }
    // a real widget of the window, put where the layout wants it
    void place(LLView* c, const LLRect& rc)
    {
        if (!c || !c->getParent()) { return; }
        LLRect r;
        v.localRectToOtherView(rc, &r, c->getParent());
        if (!(c->getRect() == r)) { c->setShape(r); }
    }
    // the combo list opens from a one pixel high widget on the bottom edge of the select box
    void placeCombo(LLView* c, const LLRect& box) { place(c, LLRect(box.mLeft, box.mBottom + 1, box.mLeft + 1, box.mBottom)); }

    void card(const LLRect& rc, const std::string& title)
    {
        LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        addText(text, title, bold, rc.mLeft + 10, rc.mTop - 10, colA, LLFontDX::LEFT, LLFontDX::TOP);
    }
    void field(const LLRect& rc, bool enabled)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, enabled ? 0.05f : 0.025f), true);
        dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f), false);
    }
    void chip(const LLRect& rc, const std::string& label, bool on, bool enabled, S32 kind, S32 a, const LLColor4& tint)
    {
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, on ? withAlpha(tint, hov ? 0.30f : 0.18f) : (hov ? withAlpha(tint, 0.20f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.05f : 0.025f)), true);
        dx_rect_2d(rc, on || hov ? withAlpha(tint, 0.85f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f), false);
        addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (on || hov ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        if (enabled) { addHit(rc, kind, a); }
    }
    // a select box whose list is a real combo box
    void select(const LLRect& rc, const std::string& value, bool enabled, S32 which)
    {
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        const bool hov = enabled && over(rc);
        field(rc, enabled);
        if (hov)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, withAlpha(colA, 0.7f), false);
        }
        addText(text, fitText(sm, value, rc.getWidth() - 26), sm, rc.mLeft + 8, (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(text, "v", sm, rc.mRight - 10, (rc.mTop + rc.mBottom) / 2, enabled ? kDim : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        if (enabled) { addHit(rc, H_COMBO, which); }
    }
    void button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind)
    {
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
        const LLColor4 tint = tone == 2 ? kBad : colA;
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillChamfer(rc, 8, mix(kGlass, tint, hov ? 0.30f : (enabled ? 0.16f : 0.05f)), mix(kGlass, tint, hov ? 0.20f : (enabled ? 0.08f : 0.02f)));
        outlineChamfer(rc, 8, withAlpha(tint, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
        addText(text, fitText(bold, title, rc.getWidth() - 18), bold, rc.mLeft + 12, rc.mTop - 8, enabled ? (tone ? tint : kText) : kMute, LLFontDX::LEFT, LLFontDX::TOP);
        addText(text, fitText(sm, sub, rc.getWidth() - 18), sm, rc.mLeft + 12, rc.mBottom + 7, enabled ? kDim : kMute, LLFontDX::LEFT, LLFontDX::BOTTOM);
        if (enabled) { addHit(rc, kind); }
    }
    void press(const Hit& h);
    void pressButton(const char* name)
    {
        if (LLButton* b = find<LLButton>(name)) { b->onCommit(); }
    }
};

KVGestureView::KVGestureView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVGestureView::~KVGestureView()
{
    delete mImpl;
}

void KVGestureView::desiredSize(S32 room_w, S32 room_h, S32& w, S32& h)
{
    Impl& m = *mImpl;
    m.lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    w = kFullW;
    h = m.fullHeight();
    if (room_h >= h) { return; }
    w = std::clamp(room_w, kCompactLeastW, kCompactW);
    m.fit(w, room_h);
    h = m.compactHeight();
}

S32 KVGestureView::widerTab(S32 room_w)
{
    Impl& m = *mImpl;
    m.lh = std::max(LLFontDX::getFontSansSerifSmall()->getLineHeight(), 10);
    if (m.widened || getRect().getHeight() >= m.fullHeight() || getRect().getWidth() >= kCompactLeastW || room_w < kCompactW + 8) { return 0; }
    m.widened = true;
    return kCompactW;
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVGestureView::draw()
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
    m.fit(m.W, m.H);
    m.hits.clear();

    LLFloater* floater = m.floater();
    LLScrollListCtrl* library = m.find<LLScrollListCtrl>("library_list");
    LLScrollListCtrl* steps = m.find<LLScrollListCtrl>("step_list");
    if (!floater || !library || !steps) { return; }

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    const S32 cw = m.W - pad * 2;
    S32 y = m.H - pad;

    LLLineEditor* desc = m.find<LLLineEditor>("desc");
    LLLineEditor* trigger = m.find<LLLineEditor>("trigger_editor");
    LLLineEditor* replace = m.find<LLLineEditor>("replace_editor");
    LLComboBox* modifier = m.find<LLComboBox>("modifier_combo");
    LLComboBox* key = m.find<LLComboBox>("key_combo");
    LLButton* save_btn = m.find<LLButton>("save_btn");
    LLButton* preview_btn = m.find<LLButton>("preview_btn");
    LLCheckBoxCtrl* active = m.find<LLCheckBoxCtrl>("active_check");

    const bool previewing = preview_btn && preview_btn->getLabelSelected() == floater->getString("stop_txt");
    const bool dirty = save_btn && save_btn->getEnabled();
    const bool read_only = !previewing && !steps->getEnabled();

    // header: the S24 mark, UNSAVED, DISP
    {
        const S32 h = m.headRow();
        addText(m.text, "S24 " + kvtr("GESTURE"), bold, pad, y - h / 2, m.colA, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        S32 right = m.W - pad;
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect dr(right - dw, y - 2, right, y - h + 2);
        const bool hov = m.over(dr);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(dr, hov ? withAlpha(m.colA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        dx_rect_2d(dr, hov ? withAlpha(m.colA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(m.text, disp, sm, (dr.mLeft + dr.mRight) / 2, (dr.mTop + dr.mBottom) / 2, hov ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        m.addHit(dr, H_DISP);
        right = dr.mLeft - 6;
        if (dirty)
        {
            const S32 uw = sm->getWidth(kvtr("UNSAVED")) + 16;
            const LLRect ur(right - uw, y - 2, right, y - h + 2);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(ur, withAlpha(kWarn, 0.12f), true);
            dx_rect_2d(ur, withAlpha(kWarn, 0.55f), false);
            addText(m.text, kvtr("UNSAVED"), sm, (ur.mLeft + ur.mRight) / 2, (ur.mTop + ur.mBottom) / 2, kWarn, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        y -= h + 10;
    }

    // [S24] compact: trigger, drop hint and buttons in a left column, the steps card in a right one
    const S32 col_top = y;
    const S32 left_w = m.compact ? (cw - 10) * 46 / 100 : cw;
    const S32 steps_x = m.compact ? pad + left_w + 10 : pad;
    const S32 steps_w = m.compact ? cw - left_w - 10 : cw;

    // ---- trigger card ----
    {
        const S32 ch = m.triggerCard();
        const LLRect card(pad, y, pad + left_w, y - ch);
        m.card(card, kvtr("TRIGGER"));
        const S32 label_w = 92;
        const S32 x0 = card.mLeft + 10 + label_w;
        const S32 fh = m.fieldH();
        S32 ry = card.mTop - 10 - m.lh - 8;

        auto label = [&](const std::string& s, S32 top, bool enabled)
        {
            addText(m.text, fitText(sm, s, 88), sm, card.mLeft + 10, top - fh / 2, enabled ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        };
        auto editor = [&](LLLineEditor* e, S32 top)
        {
            const LLRect fr(x0, top, card.mRight - 10, top - fh);
            m.field(fr, e && e->getEnabled());
            m.place(e, LLRect(fr.mLeft + 1, fr.mTop - 1, fr.mRight - 1, fr.mBottom + 1));
        };
        label(kvtr("Description"), ry, desc && desc->getEnabled());
        editor(desc, ry);
        ry -= fh + 6;
        label(kvtr("Trigger word"), ry, trigger && trigger->getEnabled());
        editor(trigger, ry);
        ry -= fh + 6;
        label(kvtr("Replace with"), ry, replace && replace->getEnabled());
        editor(replace, ry);
        ry -= fh + 6;
        label(kvtr("Shortcut key"), ry, modifier && modifier->getEnabled());
        const S32 sel_w = std::min(100, (card.mRight - 10 - x0 - 8) / 2);
        const LLRect mr(x0, ry, x0 + sel_w, ry - fh);
        const LLRect kr(mr.mRight + 8, ry, mr.mRight + 8 + sel_w, ry - fh);
        m.select(mr, modifier ? modifier->getSimple() : std::string(), modifier && modifier->getEnabled(), C_MODIFIER);
        m.select(kr, key ? key->getSimple() : std::string(), key && key->getEnabled(), C_KEY);
        m.placeCombo(modifier, mr);
        m.placeCombo(key, kr);
        y -= ch + 10;
    }
    const S32 left_y = y;
    if (m.compact) { y = col_top; }

    // ---- steps card ----
    S32 selected = steps->getFirstSelectedIndex();
    const S32 count = steps->getItemCount();
    if (selected >= count) { selected = -1; }
    {
        const S32 ch = m.stepsCard();
        const LLRect card(steps_x, y, steps_x + steps_w, y - ch);
        m.card(card, kvtr("STEPS"));

        // Up, Down and Remove in the corner of the card
        {
            const char* const names[3] = { "up_btn", "down_btn", "delete_btn" };
            const std::string labels[3] = { kvtr("UP"), kvtr("DOWN"), kvtr("REMOVE") };
            S32 right = card.mRight - 8;
            for (S32 i = 2; i >= 0; --i)
            {
                LLButton* b = m.find<LLButton>(names[i]);
                const bool enabled = b && b->getEnabled();
                const S32 w = sm->getWidth(labels[i]) + 14;
                const LLRect tr(right - w, card.mTop - 6, right, card.mTop - 6 - (m.lh + 6));
                m.chip(tr, labels[i], false, enabled, H_TOOL, i, i == T_REMOVE ? kBad : m.colA);
                right = tr.mLeft - 6;
            }
        }

        // the four step chips
        S32 ry = card.mTop - 10 - m.lh - 8;
        {
            const S32 h = m.chipH();
            const bool can_add = library->getEnabled();
            S32 x = card.mLeft + 10;
            const S32 kinds[4] = { STEP_ANIMATION, STEP_SOUND, STEP_CHAT, STEP_WAIT };
            // longer words than the card holds: four equal chips, the words cut to fit
            S32 natural = 3 * 6;
            for (S32 i = 0; i < 4; ++i) { natural += sm->getWidth(kvtr(kLibName[i])) + 50; }
            const S32 room = card.getWidth() - 20;
            for (S32 i = 0; i < 4; ++i)
            {
                const S32 w = natural > room ? (room - 3 * 6) / 4 : sm->getWidth(kvtr(kLibName[i])) + 50;
                const LLRect cr(x, ry, x + w, ry - h);
                const bool hov = can_add && m.over(cr);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(cr, hov ? withAlpha(stepColour(kinds[i]), 0.18f) : LLColor4(1.f, 1.f, 1.f, can_add ? 0.04f : 0.02f), true);
                dx_rect_2d(cr, hov ? withAlpha(stepColour(kinds[i]), 0.85f) : LLColor4(1.f, 1.f, 1.f, can_add ? 0.14f : 0.07f), false);
                stepGlyph(kinds[i], cr.mLeft + 8, (cr.mTop + cr.mBottom) / 2 - 7);
                addText(m.text, fitText(sm, kvtr(kLibName[i]), w - 46), sm, cr.mLeft + 26, (cr.mTop + cr.mBottom) / 2, can_add ? (hov ? kText : kDim) : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                addText(m.text, "+", bold, cr.mRight - 12, (cr.mTop + cr.mBottom) / 2, can_add ? m.colA : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                if (can_add) { m.addHit(cr, H_LIB, i); }
                x += w + 6;
            }
            ry -= h + 8;
        }

        // the step list
        {
            const S32 lh_total = m.listH();
            const LLRect lr(card.mLeft + 10, ry, card.mRight - 10, ry - lh_total);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(lr, LLColor4(0.f, 0.f, 0.f, 0.25f), true);
            dx_rect_2d(lr, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
            if (selected != m.lastSelected)
            {
                m.lastSelected = selected;
                if (selected >= 0)
                {
                    if (selected < m.scroll) { m.scroll = selected; }
                    if (selected >= m.scroll + m.rows) { m.scroll = selected - m.rows + 1; }
                }
            }
            m.scroll = std::clamp(m.scroll, 0, std::max(0, count - m.rows));
            if (count == 0)
            {
                addText(m.text, fitText(sm, kvtr("No steps yet. Pick a step type above."), lr.getWidth() - 12), sm, (lr.mLeft + lr.mRight) / 2, (lr.mTop + lr.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
            }
            const bool list_enabled = steps->getEnabled();
            for (S32 i = 0; i < m.rows && m.scroll + i < count; ++i)
            {
                const S32 idx = m.scroll + i;
                LLScrollListItem* item = steps->getItemByIndex(idx);
                if (!item) { continue; }
                const LLRect rr(lr.mLeft + 1, lr.mTop - 1 - i * m.rowH(), lr.mRight - 1, lr.mTop - 1 - (i + 1) * m.rowH());
                const bool on = idx == selected;
                const bool hov = list_enabled && m.over(rr);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                if (on) { dx_rect_2d(rr, withAlpha(m.colA, 0.16f), true); dx_rect_2d(LLRect(rr.mLeft, rr.mTop, rr.mLeft + 2, rr.mBottom), m.colA, true); }
                else if (hov) { dx_rect_2d(rr, LLColor4(1.f, 1.f, 1.f, 0.05f), true); }
                const S32 mid = (rr.mTop + rr.mBottom) / 2;
                addText(m.text, llformat("%d", idx + 1), sm, rr.mLeft + 10, mid, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                LLGestureStep* step = (LLGestureStep*)item->getUserdata();
                const S32 type = step ? (S32)step->getType() : -1;
                stepGlyph(type, rr.mLeft + 30, mid - 7);
                std::string label;
                if (const LLScrollListCell* cell = item->getColumn(0)) { label = cell->getValue().asString(); }
                addText(m.text, fitText(sm, label, rr.getWidth() - 58 - (count > m.rows ? 10 : 0)), sm, rr.mLeft + 50, mid, on ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                if (list_enabled) { m.addHit(rr, H_STEP, idx); }
            }
            // a thin scroll mark when there are more steps than rows
            if (count > m.rows)
            {
                const F32 frac = (F32)m.rows / (F32)count;
                const S32 track = lh_total - 4;
                const S32 bar = std::max(12, (S32)(track * frac));
                const S32 top = lr.mTop - 2 - (S32)((track - bar) * ((F32)m.scroll / (F32)(count - m.rows)));
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(LLRect(lr.mRight - 4, top, lr.mRight - 2, top - bar), withAlpha(m.colA, 0.6f), true);
            }
            ry -= lh_total + 8;
        }

        // the options of the chosen step: whichever real control the floater has made visible
        {
            LLComboBox* anim = m.find<LLComboBox>("animation_list");
            LLComboBox* sound = m.find<LLComboBox>("sound_list");
            LLRadioGroup* when = m.find<LLRadioGroup>("animation_trigger_type");
            LLLineEditor* chat = m.find<LLLineEditor>("chat_editor");
            LLCheckBoxCtrl* wk = m.find<LLCheckBoxCtrl>("wait_key_release_check");
            LLCheckBoxCtrl* wa = m.find<LLCheckBoxCtrl>("wait_anim_check");
            LLCheckBoxCtrl* wt = m.find<LLCheckBoxCtrl>("wait_time_check");
            LLLineEditor* wte = m.find<LLLineEditor>("wait_time_editor");
            const S32 fh = m.fieldH();
            const S32 x0 = card.mLeft + 10 + 92;
            S32 oy = ry;
            auto label = [&](const std::string& s, S32 top, bool enabled)
            {
                addText(m.text, fitText(sm, s, 88), sm, card.mLeft + 10, top - fh / 2, enabled ? kDim : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            };
            auto switch_row = [&](const std::string& s, LLCheckBoxCtrl* c, S32 which, S32 top)
            {
                const bool enabled = c && c->getEnabled();
                const bool on = c && c->getValue().asBoolean();
                const S32 mid = top - fh / 2;
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                drawSwitch(card.mRight - 12, mid, on, kGlass, m.colA);
                // the seconds box shares the third row
                addText(m.text, fitText(sm, s, card.getWidth() - (which == 2 ? 156 : 68)), sm, card.mLeft + 10, mid, enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                if (enabled) { m.addHit(LLRect(card.mRight - 12 - 40, top, card.mRight - 8, top - fh), H_CHECK, which); }
            };
            bool shown = true;
            if (anim && anim->getVisible())
            {
                const bool en = anim->getEnabled();
                label(kvtr("Animation"), oy, en);
                const LLRect sr(x0, oy, card.mRight - 10, oy - fh);
                m.select(sr, anim->getSimple(), en, C_ANIM);
                m.placeCombo(anim, sr);
                oy -= fh + 6;
                label(kvtr("When"), oy, en);
                const S32 sw = 80;
                const bool stop = when && when->getSelectedIndex() == 1;
                m.chip(LLRect(x0, oy, x0 + sw, oy - fh), kvtr("START"), !stop, en, H_SEG, 0, m.colA);
                m.chip(LLRect(x0 + sw, oy, x0 + sw * 2, oy - fh), kvtr("STOP"), stop, en, H_SEG, 1, m.colA);
            }
            else if (sound && sound->getVisible())
            {
                const bool en = sound->getEnabled();
                label(kvtr("Sound"), oy, en);
                const LLRect sr(x0, oy, card.mRight - 10, oy - fh);
                m.select(sr, sound->getSimple(), en, C_SOUND);
                m.placeCombo(sound, sr);
            }
            else if (chat && chat->getVisible())
            {
                label(kvtr("Say"), oy, chat->getEnabled());
                const LLRect fr(x0, oy, card.mRight - 10, oy - fh);
                m.field(fr, chat->getEnabled());
                m.place(chat, LLRect(fr.mLeft + 1, fr.mTop - 1, fr.mRight - 1, fr.mBottom + 1));
            }
            else if (wk && wk->getVisible())
            {
                switch_row(kvtr("until key is released"), wk, 0, oy);
                oy -= fh + 6;
                switch_row(kvtr("until animations are done"), wa, 1, oy);
                oy -= fh + 6;
                switch_row(kvtr("time in seconds"), wt, 2, oy);
                if (wte)
                {
                    const LLRect fr(card.mRight - 12 - 40 - 80, oy - 2, card.mRight - 12 - 44, oy - fh + 2);
                    m.field(fr, wte->getEnabled());
                    m.place(wte, LLRect(fr.mLeft + 1, fr.mTop - 1, fr.mRight - 1, fr.mBottom + 1));
                }
            }
            else
            {
                shown = false;
            }
            if (!shown)
            {
                addText(m.text, count > 0 ? kvtr("Select a step to edit its options") : std::string(), sm, (card.mLeft + card.mRight) / 2, oy - m.optionsH() / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
            }
            ry -= m.optionsH() + 8;
        }

        addText(m.text, fitText(sm, kvtr("All steps happen at the same time unless you add a Wait step."), card.getWidth() - 20), sm, card.mLeft + 10, ry - 2, kMute, LLFontDX::LEFT, LLFontDX::TOP);
        y -= ch + 10;
    }

    // ---- drop hint ----
    {
        const S32 h = m.dropH();
        // [S24] compact: the hint has the rest of the left column above the buttons, and its words wrap
        const LLRect dr = m.compact ? LLRect(pad, left_y, pad + left_w, y + 10 + m.barH() + 10) : LLRect(pad, y, pad + cw, y - h);
        const std::string hint = kvtr("Drop an animation or sound from Inventory on this window to add it as a step");
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(dr, LLColor4(1.f, 1.f, 1.f, 0.02f), true);
        dx_rect_2d(dr, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        if (m.compact && dr.getHeight() >= m.lh * 2 + 8)
        {
            std::vector<std::string> lines = wrapUtf8(sm, hint, dr.getWidth() - 16);
            const size_t most = (size_t)((dr.getHeight() - 8) / m.lh);
            if (lines.size() > most) { lines.resize(most); }
            S32 ty = (dr.mTop + dr.mBottom) / 2 + (S32)lines.size() * m.lh / 2;
            for (const std::string& line : lines)
            {
                addText(m.text, line, sm, (dr.mLeft + dr.mRight) / 2, ty, kMute, LLFontDX::HCENTER, LLFontDX::TOP);
                ty -= m.lh;
            }
        }
        else
        {
            addText(m.text, fitText(sm, hint, dr.getWidth() - 16), sm, (dr.mLeft + dr.mRight) / 2, (dr.mTop + dr.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        // compact: the buttons end level with the steps card
        y = m.compact ? y + 10 + m.barH() : y - (h + 10);
    }

    // ---- Active, Preview, Save ----
    {
        const S32 h = m.barH();
        const bool active_enabled = active && active->getEnabled();
        const bool active_on = active && active->getValue().asBoolean();
        const S32 mid = y - h / 2;
        // Active
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        drawSwitch(pad + 34, mid, active_on, kGlass, m.colA);
        addText(m.text, kvtr("Active", "gesture"), sm, pad + 34 + 10, mid, active_enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (active_enabled) { m.addHit(LLRect(pad, y, pad + 34 + 10 + sm->getWidth(kvtr("Active", "gesture")), y - h), H_ACTIVE); }
        // Preview and Save
        // [S24] in a narrow column the two buttons share what Active leaves
        const S32 bw = std::min(124, (left_w - (34 + 10 + (S32)sm->getWidth(kvtr("Active", "gesture"))) - 16) / 2);
        const LLRect save_r(pad + left_w - bw, y, pad + left_w, y - h);
        const LLRect prev_r(save_r.mLeft - 8 - bw, y, save_r.mLeft - 8, y - h);
        const bool preview_enabled = preview_btn && preview_btn->getEnabled();
        m.button(prev_r, previewing ? kvtr("STOP") : kvtr("PREVIEW"), previewing ? kvtr("Stop playing") : kvtr("Play it once"), previewing ? 2 : 0, preview_enabled, H_PREVIEW);
        m.button(save_r, kvtr("SAVE"), "Ctrl + S", 0, dirty, H_SAVE);
        y -= h + 12;
    }

    // ---- state line ----
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, LLColor4(1.f, 1.f, 1.f, 0.10f));
        const std::string line = previewing ? kvtr("Previewing: everything else is locked") : (read_only ? kvtr("Read only") : (dirty ? kvtr("Unsaved changes") : kvtr("Saved")));
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, dirty || read_only ? kWarn : LLColor4(0.24f, 0.86f, 0.59f, 1.f));
        addText(m.text, line, sm, pad + 14, h / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVGestureView::Impl::press(const Hit& h)
{
    switch (h.kind)
    {
    case H_DISP:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    case H_LIB:
        // pick the library row, then press Add: the same two things the classic window does
        if (LLScrollListCtrl* lib = find<LLScrollListCtrl>("library_list"))
        {
            if (lib->getEnabled())
            {
                lib->selectNthItem(h.a);
                lib->onCommit();
                pressButton("add_btn");
            }
        }
        break;
    case H_STEP:
        if (LLScrollListCtrl* steps = find<LLScrollListCtrl>("step_list"))
        {
            steps->selectNthItem(h.a);
            steps->onCommit();
        }
        break;
    case H_TOOL:
        pressButton(h.a == T_UP ? "up_btn" : (h.a == T_DOWN ? "down_btn" : "delete_btn"));
        break;
    case H_COMBO:
    {
        const char* name = h.a == C_MODIFIER ? "modifier_combo" : (h.a == C_KEY ? "key_combo" : (h.a == C_ANIM ? "animation_list" : "sound_list"));
        if (LLComboBox* combo = find<LLComboBox>(name)) { combo->showList(); }
        break;
    }
    case H_SEG:
        if (LLRadioGroup* g = find<LLRadioGroup>("animation_trigger_type"))
        {
            g->setSelectedIndex(h.a);
            g->onCommit();
        }
        break;
    case H_CHECK:
    {
        const char* name = h.a == 0 ? "wait_key_release_check" : (h.a == 1 ? "wait_anim_check" : "wait_time_check");
        if (LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>(name))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
            c->onCommit();
        }
        break;
    }
    case H_ACTIVE:
        if (LLCheckBoxCtrl* c = find<LLCheckBoxCtrl>("active_check"))
        {
            c->setValue(LLSD(!c->getValue().asBoolean()));
            c->onCommit();
        }
        break;
    case H_PREVIEW: pressButton("preview_btn"); break;
    case H_SAVE: pressButton("save_btn"); break;
    default: break;
    }
}

bool KVGestureView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    Impl& m = *mImpl;
    m.mouseX = x;
    m.mouseY = y;
    for (auto it = m.hits.rbegin(); it != m.hits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Impl::Hit h = *it;
        m.press(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGestureView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    Impl& m = *mImpl;
    LLScrollListCtrl* steps = m.find<LLScrollListCtrl>("step_list");
    if (!steps || steps->getItemCount() <= m.rows) { return LLView::handleScrollWheel(x, y, clicks); }
    for (const Impl::Hit& h : m.hits)
    {
        if (h.kind == H_STEP && h.rect.pointInRect(x, y))
        {
            m.scroll = std::clamp(m.scroll + clicks, 0, steps->getItemCount() - m.rows);
            return true;
        }
    }
    return LLView::handleScrollWheel(x, y, clicks);
}

bool KVGestureView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVGestureView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
