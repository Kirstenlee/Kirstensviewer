/**
 * @file kvnotepreview.cpp
 * @brief S24 Notecard Preview: the frame of the notecard item window, one custom-drawn view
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

#include "kvnotepreview.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "DXFont.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llpreviewnotecard.h"
#include "lltexteditor.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewertexteditor.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Notecard Preview                                                     |
// |                                                                          |
// | The text is the real viewer text editor, in a card with a strip above it  |
// | and a strip below that counts what is written. Everything the editor    |
// | does (spell check, embedded items, undo, dragging items in) is its own;  |
// | Save, Edit Outside and Delete are the floater's own buttons, pressed from |
// | here.                                                                     |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVNoteView> r("kv_note_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    enum HitKind { H_THEME = 1, H_WRAP, H_STYLE, H_SAVE, H_EDIT, H_DELETE };

    // the colours of the text, from three well known editor schemes: the page, the bar over and under it, the text (to
    // type in, and to read), the cursor
    struct TextStyle
    {
        const char* name;
        LLColor4 page, bar, text, readOnly, cursor;
    };
    const S32 kStyleCount = 3;
    const TextStyle kStyles[kStyleCount] = {
        { "SOLARIZED", LLColor4(0.000f, 0.169f, 0.212f, 1.f), LLColor4(0.000f, 0.129f, 0.169f, 1.f), LLColor4(0.576f, 0.631f, 0.631f, 1.f), LLColor4(0.514f, 0.580f, 0.588f, 1.f), LLColor4(0.576f, 0.631f, 0.631f, 1.f) },
        { "DRACULA",   LLColor4(0.157f, 0.165f, 0.212f, 1.f), LLColor4(0.129f, 0.133f, 0.173f, 1.f), LLColor4(0.973f, 0.973f, 0.949f, 1.f), LLColor4(0.788f, 0.792f, 0.839f, 1.f), LLColor4(0.973f, 0.973f, 0.941f, 1.f) },
        { "NORD",      LLColor4(0.180f, 0.204f, 0.251f, 1.f), LLColor4(0.153f, 0.173f, 0.212f, 1.f), LLColor4(0.847f, 0.871f, 0.914f, 1.f), LLColor4(0.706f, 0.737f, 0.796f, 1.f), LLColor4(0.533f, 0.753f, 0.816f, 1.f) }
    };

    // the editor's own limit, from the classic window
    const S32 kMaxChars = 65536;

    // text and washes over a backdrop that is dark under every theme
    LLColor4 onDark(int role) { return kvpalette::light() ? kvpalette::defaultTone(role, false) : kvpalette::tone(role); }

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }
}

struct KVNoteView::Hit
{
    LLRect rect;
    S32 kind = 0;
};

struct KVNoteView::Impl
{
    explicit Impl(KVNoteView& view) : v(view) {}

    KVNoteView& v;
    TextList text;
    std::vector<Hit> hits;
    LLColor4 colA, colB;
    S32 lh = 12;
    S32 W = 0;
    S32 H = 0;
    S32 mouseX = -1;
    S32 mouseY = -1;
    bool inside = false;
    bool pressed = false;
    F64 pressAt = -10.0;
    bool loadedOnce = false;

    // ---- sizes, from the line height ----
    S32 pad() const { return 10; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 stripHeight() const { return lh + 10; }
    S32 actionHeight() const { return lh * 2 + 16; }
    S32 foot() const { return lh + 10; }
    S32 minEditor() const { return 120; }
    // everything but the editor itself
    S32 fixedHeight() const
    {
        return pad() + headRow() * 2 + 8 + lh + 3 + fieldHeight() + 10 + stripHeight() * 2 + 10 + actionHeight() + 10 + foot();
    }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& rc) const { return over(rc) && nowSec() - pressAt < (pressed ? 2.0 : 0.18); }
    void addHit(const LLRect& rc, S32 kind)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        hits.push_back(h);
    }

    LLPreviewNotecard* floater() { return v.getParentByType<LLPreviewNotecard>(); }
    const LLInventoryItem* item() { LLPreviewNotecard* f = floater(); return f ? f->getItem() : nullptr; }
    void button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind);
    void chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, bool on_card = false);
    void place(LLView* c, const LLRect& rc);
    void clickButton(const char* name);
    void press(const Hit& h);
};

KVNoteView::KVNoteView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVNoteView::~KVNoteView()
{
    delete mImpl;
}

S32 KVNoteView::minimumHeight()
{
    mImpl->lh = std::max(DXFont::getFontSansSerifSmall()->getLineHeight(), 10);
    return mImpl->fixedHeight() + mImpl->minEditor();
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVNoteView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLColor4 tint = tone == 1 ? kGood : (tone == 2 ? kBad : colA);
    const bool hov = enabled && over(rc);
    const bool down = hov && lit(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, tint, enabled, hov, down, false, tone != 0))
    {
        fillChamfer(rc, 8, down ? withAlpha(tint, 0.55f) : mix(kGlass, tint, hov ? 0.30f : 0.16f), mix(kGlass, tint, hov ? 0.20f : 0.08f));
        outlineChamfer(rc, 8, withAlpha(tint, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
    }
    const S32 x = rc.mLeft + 10;
    addText(text, fitText(bold, title, rc.getWidth() - 18), bold, x, rc.mTop - 8, enabled ? (tone ? tint : kText) : kMute, DXFont::LEFT, DXFont::TOP);
    addText(text, fitText(sm, sub, rc.getWidth() - 18), sm, x, rc.mBottom + 7, enabled ? kDim : kMute, DXFont::LEFT, DXFont::BOTTOM);
    if (enabled) { addHit(rc, kind); }
}

void KVNoteView::Impl::chip(const LLRect& rc, const std::string& label, bool filled, S32 kind, bool on_card)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = kind && over(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const bool plated = kvui::plate(rc, colA, true, hov, false, filled, false);
    const bool fixed = on_card && !plated;
    if (!plated)
    {
        dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : (fixed ? LLColor4(1.f, 1.f, 1.f, 0.05f) : kvpalette::veil(0.05f))), true);
        dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : (fixed ? LLColor4(1.f, 1.f, 1.f, 0.16f) : kvpalette::veil(0.16f)), false);
    }
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, fixed ? onDark(filled || hov ? kvpalette::T_TEXT : kvpalette::T_DIM) : (filled || hov ? kText : kDim), DXFont::HCENTER, DXFont::VCENTER);
    if (kind) { addHit(rc, kind); }
}

// a real widget of the floater, put where the layout wants it
void KVNoteView::Impl::place(LLView* c, const LLRect& rc)
{
    if (!c) { return; }
    LLRect r = rc;
    r.translate(v.getRect().mLeft, v.getRect().mBottom);
    if (!(c->getRect() == r)) { c->setShape(r); }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVNoteView::draw()
{
    Impl& m = *mImpl;
    const S32 theme = kvui::windowTheme(this);
    themeColors(theme, m.colA, m.colB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    DXFont* big = DXFont::getFontSansSerif();
    m.lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    m.W = rect.getWidth();
    m.H = rect.getHeight();
    m.hits.clear();
    setToolTip(LLStringExplicit(std::string()));

    LLPreviewNotecard* fl = m.floater();
    if (!fl) { return; }
    const LLInventoryItem* it = m.item();
    LLViewerTextEditor* editor = fl->findChild<LLViewerTextEditor>("Notecard Editor");
    LLLineEditor* desc = fl->findChild<LLLineEditor>("desc");
    LLButton* save = fl->findChild<LLButton>("Save");
    LLButton* del = fl->findChild<LLButton>("Delete");

    const LLPreview::EAssetStatus status = fl->getAssetStatus();
    const bool loaded = status == LLPreview::PREVIEW_ASSET_LOADED;
    const bool error = status == LLPreview::PREVIEW_ASSET_ERROR;
    if (loaded) { m.loadedOnce = true; }
    // before the first load there is nothing to show: a veil over the card; afterwards the text stays while it saves
    const bool veil = !m.loadedOnce && !error;
    const bool editable = editor && editor->getEnabled();
    const bool dirty = editor && !editor->isPristine();

    // the text colours: one scheme for reading and for typing, so the page is never light under light text
    const TextStyle& style = kStyles[std::clamp(gSavedSettings.getS32("KVNotecardStyle"), 0, kStyleCount - 1)];
    if (editor)
    {
        editor->setColor(style.text);
        editor->setReadOnlyColor(style.readOnly);
        editor->setBgReadOnlyColor(style.page);
        editor->setBgWriteableColor(style.page);
        editor->setBgFocusColor(style.page);
        editor->setCursorColor(style.cursor);
    }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    S32 y = m.H - pad;
    const S32 cw = m.W - pad * 2;

    // ---- header: the S24 mark, state chips, the type chip, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, kvui::headTitle("S24 " + kvtr("NOTECARD")), bold, pad, y - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        S32 right = m.W - pad;
        const S32 dw = sm->getWidth(disp) + 16;
        m.chip(LLRect(right - dw, y - 2, right, y - h + 2), disp, false, H_THEME);
        right -= dw + 8;
        const S32 tw = sm->getWidth(kvtr("NOTECARD")) + 16;
        m.chip(LLRect(right - tw, y - 2, right, y - h + 2), kvtr("NOTECARD"), true, 0);
        right -= tw + 8;
        auto flag = [&](const std::string& label, const LLColor4& tint)
        {
            const S32 w = sm->getWidth(label) + 16;
            const LLRect fr(right - w, y - 2, right, y - h + 2);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(fr, withAlpha(tint, 0.14f), true);
            dx_rect_2d(fr, withAlpha(tint, 0.55f), false);
            addText(m.text, label, sm, (fr.mLeft + fr.mRight) / 2, (fr.mTop + fr.mBottom) / 2, tint, DXFont::HCENTER, DXFont::VCENTER);
            right -= w + 8;
        };
        if (loaded && !editable) { flag(kvtr("READ ONLY"), kWarn); }
        else if (dirty) { flag(kvtr("UNSAVED"), kWarn); }
        y -= h;
    }
    // ---- the name ----
    {
        const S32 h = m.headRow();
        const std::string name = it ? it->getName() : kvtr("Notecard");
        addText(m.text, fitText(big, name, m.W - pad * 2), big, pad, y - h / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        y -= h + 8;
    }
    // ---- description ----
    addText(m.text, kvtr("DESCRIPTION"), sm, pad, y, kMute, DXFont::LEFT, DXFont::TOP);
    y -= m.lh + 3;
    m.place(desc, LLRect(pad, y, pad + cw, y - m.fieldHeight()));
    y -= m.fieldHeight() + 10;

    // ---- the card for the text: a strip, the editor, a strip ----
    const S32 below = m.stripHeight() + 10 + m.actionHeight() + 10 + m.foot();
    const S32 editor_h = std::max(m.minEditor(), y - below - m.stripHeight());
    const S32 card_h = m.stripHeight() * 2 + editor_h;
    const LLRect card(pad, y, pad + cw, y - card_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(card, style.page, true);
    dx_rect_2d(LLRect(card.mLeft, card.mTop, card.mRight, card.mTop - m.stripHeight()), style.bar, true);
    dx_rect_2d(LLRect(card.mLeft, card.mBottom + m.stripHeight(), card.mRight, card.mBottom), style.bar, true);
    dx_rect_2d(card, LLColor4(1.f, 1.f, 1.f, 0.10f), false);

    // the top strip: what it is, the colour scheme and the wrap switch
    {
        const S32 h = m.stripHeight();
        addText(m.text, kvtr("TEXT"), sm, card.mLeft + 8, y - h / 2, onDark(kvpalette::T_MUTE), DXFont::LEFT, DXFont::VCENTER);
        const bool wrap = editor && editor->getWordWrap();
        const S32 w = sm->getWidth(kvtr("WRAP")) + 16;
        const LLRect wrap_rect(card.mRight - 6 - w, y - 3, card.mRight - 6, y - h + 3);
        m.chip(wrap_rect, kvtr("WRAP"), wrap, H_WRAP, true);
        const std::string style_label = kvtrf("STYLE: [NAME]", { { "[NAME]", style.name } });
        const S32 sw = sm->getWidth(style_label) + 16;
        m.chip(LLRect(wrap_rect.mLeft - 6 - sw, y - 3, wrap_rect.mLeft - 6, y - h + 3), style_label, false, H_STYLE, true);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(card.mLeft + 1, y - h, card.mRight - 1, y - h, LLColor4(1.f, 1.f, 1.f, 0.10f));
        y -= h;
    }
    // the editor
    const LLRect text_rect(card.mLeft + 1, y, card.mRight - 1, y - editor_h);
    m.place(editor, text_rect);
    if (editor)
    {
        // the real editor is hidden behind the veil until the notecard has arrived
        if (editor->getVisible() == veil) { editor->setVisible(!veil); }
    }
    if (veil)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(text_rect, kvtheme::themed(LLColor4(0.01f, 0.03f, 0.05f, 0.85f)), true);
        addText(m.text, kvtr("LOADING NOTECARD..."), bold, (text_rect.mLeft + text_rect.mRight) / 2, (text_rect.mTop + text_rect.mBottom) / 2, m.colA, DXFont::HCENTER, DXFont::VCENTER);
    }
    else if (error)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(text_rect, LLColor4(0.06f, 0.02f, 0.03f, 0.88f), true);
        addText(m.text, fitText(bold, kvtr("THIS NOTECARD COULD NOT BE LOADED"), text_rect.getWidth() - 8), bold, (text_rect.mLeft + text_rect.mRight) / 2, (text_rect.mTop + text_rect.mBottom) / 2, onDark(kvpalette::T_BAD), DXFont::HCENTER, DXFont::VCENTER);
    }
    y -= editor_h;
    // the bottom strip: what has been written, and whether it is saved
    {
        const S32 h = m.stripHeight();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(card.mLeft + 1, y, card.mRight - 1, y, LLColor4(1.f, 1.f, 1.f, 0.10f));
        const S32 mid = y - h / 2;
        S32 chars = 0, lines = 1, embedded = 0;
        if (editor && loaded)
        {
            chars = editor->getLength();
            lines = std::max(1, editor->getLineCount());
            for (llwchar c : editor->getWText())
            {
                if (c >= LLTextEditor::FIRST_EMBEDDED_CHAR && c <= LLTextEditor::LAST_EMBEDDED_CHAR) { ++embedded; }
            }
        }
        const LLColor4 count_colour = onDark(chars >= kMaxChars ? kvpalette::T_BAD : (chars > kMaxChars * 9 / 10 ? kvpalette::T_WARN : kvpalette::T_DIM));
        std::string left_text = kvtrf("[COUNT] / [MAX] characters", { { "[COUNT]", llformat("%d", chars) }, { "[MAX]", llformat("%d", kMaxChars) } });
        addText(m.text, left_text, sm, card.mLeft + 8, mid, count_colour, DXFont::LEFT, DXFont::VCENTER);
        S32 x = card.mLeft + 8 + sm->getWidth(left_text) + 14;
        addText(m.text, lines == 1 ? kvtrf("[COUNT] line", { { "[COUNT]", "1" } }) : kvtrf("[COUNT] lines", { { "[COUNT]", llformat("%d", lines) } }), sm, x, mid, onDark(kvpalette::T_DIM), DXFont::LEFT, DXFont::VCENTER);
        x += sm->getWidth(kvtrf("[COUNT] lines", { { "[COUNT]", "000" } })) + 8;
        if (embedded > 0)
        {
            addText(m.text, embedded == 1 ? kvtrf("[COUNT] embedded item", { { "[COUNT]", "1" } }) : kvtrf("[COUNT] embedded items", { { "[COUNT]", llformat("%d", embedded) } }), sm, x, mid, m.colA, DXFont::LEFT, DXFont::VCENTER);
        }
        addText(m.text, dirty ? kvtr("unsaved changes") : kvtr("saved"), sm, card.mRight - 8, mid, onDark(dirty ? kvpalette::T_WARN : kvpalette::T_MUTE), DXFont::RIGHT, DXFont::VCENTER);
        y -= h + 10;
    }

    // ---- buttons ----
    {
        const S32 h = m.actionHeight();
        const S32 gap = 8;
        const S32 bw = (cw - gap * 2) / 3;
        const bool can_save = save && save->getEnabled();
        const bool can_delete = del && del->getEnabled();
        m.button(LLRect(pad, y, pad + bw, y - h), kvtr("SAVE"), can_save ? std::string("Ctrl+S") : (editable ? kvtr("Nothing to save") : kvtr("Read only")), 1, can_save, H_SAVE);
        m.button(LLRect(pad + bw + gap, y, pad + bw * 2 + gap, y - h), kvtr("EDIT OUTSIDE"), kvtr("In your text editor"), 0, loaded, H_EDIT);
        m.button(LLRect(pad + (bw + gap) * 2, y, m.W - pad, y - h), kvtr("DELETE"), can_delete ? kvtr("Move it to the trash") : kvtr("Not for this notecard"), 2, can_delete, H_DELETE);
        y -= h + 10;
    }

    // ---- state line ----
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, kvpalette::veil(0.10f));
        std::string line;
        LLColor4 dot = kGood;
        if (error) { line = kvtr("The notecard could not be loaded"); dot = kBad; }
        else if (veil) { line = kvtr("Fetching the notecard"); dot = kWarn; }
        else if (!editable) { line = kvtr("You do not have permission to edit this notecard"); dot = kWarn; }
        else if (dirty) { line = kvtr("You have unsaved changes"); dot = kWarn; }
        else { line = kvtr("Notecard loaded"); }
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// the floater keeps the save, edit and delete logic behind its own buttons; the view presses them
void KVNoteView::Impl::clickButton(const char* name)
{
    if (LLPreviewNotecard* fl = floater())
    {
        if (LLButton* b = fl->findChild<LLButton>(name)) { b->onCommit(); }
    }
}

void KVNoteView::Impl::press(const Hit& h)
{
    switch (h.kind)
    {
    case H_THEME:
        kvui::nextWindowTheme(&v);
        break;
    case H_STYLE:
        gSavedSettings.setS32("KVNotecardStyle", (std::clamp(gSavedSettings.getS32("KVNotecardStyle"), 0, kStyleCount - 1) + 1) % kStyleCount);
        break;
    case H_WRAP:
        if (LLPreviewNotecard* fl = floater())
        {
            if (LLViewerTextEditor* e = fl->findChild<LLViewerTextEditor>("Notecard Editor")) { e->setWordWrap(!e->getWordWrap()); }
        }
        break;
    case H_SAVE: clickButton("Save"); break;
    case H_EDIT: clickButton("Edit"); break;
    case H_DELETE: clickButton("Delete"); break;
    default: break;
    }
}

bool KVNoteView::handleMouseDown(S32 x, S32 y, MASK mask)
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

bool KVNoteView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVNoteView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

void KVNoteView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
