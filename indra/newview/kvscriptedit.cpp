/**
 * @file kvscriptedit.cpp
 * @brief S24 Script Editor: the frame of the script windows, one custom-drawn view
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
#include "kvpalette.h"

#include "kvscriptedit.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcombobox.h"
#include "DXFont.h"
#include "llinventory.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llmenugl.h"
#include "llpreview.h"
#include "llpreviewscript.h"
#include "llscripteditor.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "lltextbox.h"
#include "llkeyboard.h"
#include "lltimer.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

// +--------------------------------------------------------------------------+
// | S24 Script Editor                                                        |
// |                                                                          |
// | A toolbar, a card with the code, a colour scheme and a text size, the    |
// | compile errors, and the buttons. A colour scheme is the same set of      |
// | colours the old Script Colors window sets one at a time (the script text, |
// | the page, the cursor and the ten syntax colours), so the editor and its  |
// | keyword colouring read them as they always did.                          |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVScriptView> r("kv_script_view");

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
    // the code card keeps its scheme's dark page in every theme, so what is written on it stays light
    const LLColor4& kCodeText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kCodeWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kCodeBad = kvpalette::tone(kvpalette::T_BAD);

    enum HitKind
    {
        H_DISP = 1, H_TOOL, H_THEME, H_PICK, H_FDN, H_FUP, H_LINES, H_ERR, H_TARGET, H_SAVE, H_EDIT, H_RESET, H_RUN,
        H_XPSW, H_XPSEL, H_XPPROF, H_PICKAWAY
    };

    enum Tool
    {
        T_UNDO = 0, T_REDO, T_FIND, T_GOTO, T_INSERT, T_HELP, T_LOAD, T_SAVEFILE, T_REVERT, T_COUNT
    };
    const char* const kToolName[T_COUNT] = { KVTR_NOOP("UNDO"), KVTR_NOOP("REDO"), KVTR_NOOP("FIND"), KVTR_NOOP("GO TO"), KVTR_NOOP("INSERT"),
                                             KVTR_NOOP("HELP"), KVTR_NOOP("LOAD FILE"), KVTR_NOOP("SAVE FILE"), KVTR_NOOP("REVERT") };
    // a gap in the toolbar before these
    const bool kToolGap[T_COUNT] = { false, false, true, false, true, false, true, false, false };

    // the colours of the code: the page, the plain text, and the seven kinds of word
    struct Scheme
    {
        const char* name;
        LLColor4 bg, text, comment, string, constant, datatype, event, function, keyword;
    };
    LLColor4 hex(U32 rgb) { return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f); }
    const S32 kSchemeCount = 8;
    const Scheme kSchemes[kSchemeCount] = {
        { "PowerShell",     hex(0x012456), hex(0xEEEDF0), hex(0x8FC78F), hex(0xFFB8B8), hex(0xF4D58D), hex(0x7FD1FF), hex(0xFFFF98), hex(0xFFFF98), hex(0xE0A3FF) },
        { "Solarized Dark", hex(0x002B36), hex(0x93A1A1), hex(0x586E75), hex(0x2AA198), hex(0xD33682), hex(0xB58900), hex(0xCB4B16), hex(0x268BD2), hex(0x859900) },
        { "Dracula",        hex(0x282A36), hex(0xF8F8F2), hex(0x6272A4), hex(0xF1FA8C), hex(0xBD93F9), hex(0x8BE9FD), hex(0x50FA7B), hex(0x50FA7B), hex(0xFF79C6) },
        { "Monokai",        hex(0x272822), hex(0xF8F8F2), hex(0x75715E), hex(0xE6DB74), hex(0xAE81FF), hex(0x66D9EF), hex(0xA6E22E), hex(0xA6E22E), hex(0xF92672) },
        { "One Dark",       hex(0x282C34), hex(0xABB2BF), hex(0x5C6370), hex(0x98C379), hex(0xD19A66), hex(0xE5C07B), hex(0x61AFEF), hex(0x61AFEF), hex(0xC678DD) },
        { "Nord",           hex(0x2E3440), hex(0xD8DEE9), hex(0x616E88), hex(0xA3BE8C), hex(0xB48EAD), hex(0x8FBCBB), hex(0x88C0D0), hex(0x88C0D0), hex(0x81A1C1) },
        { "Gruvbox Dark",   hex(0x282828), hex(0xEBDBB2), hex(0x928374), hex(0xB8BB26), hex(0xD3869B), hex(0xFABD2F), hex(0xFE8019), hex(0x8EC07C), hex(0xFB4934) },
        { "VS Code Dark+",  hex(0x1E1E1E), hex(0xD4D4D4), hex(0x6A9955), hex(0xCE9178), hex(0xB5CEA8), hex(0x4EC9B0), hex(0xDCDCAA), hex(0xDCDCAA), hex(0xC586C0) }
    };

    // the five text sizes that exist, as the setting names them
    const S32 kSizeCount = 5;
    const char* const kSizeSetting[kSizeCount] = { "SmallLSL", "Monospace", "Medium", "Large", "HugeLSL" };
    const char* const kSizeLabel[kSizeCount] = { KVTR_NOOP("SMALL"), KVTR_NOOP("DEFAULT"), KVTR_NOOP("MEDIUM"), KVTR_NOOP("LARGE"), KVTR_NOOP("HUGE") };

    // the compile targets, as the classic combo holds them
    const char* const kTargetValue[4] = { "mono", "lsl2", "lsl-luau", "luau" };
    const char* const kTargetLabel[4] = { "LSL · MONO", KVTR_NOOP("LSL · LEGACY"), "LSL · LUAU", "LUA" };

    F64 nowSec() { return LLTimer::getElapsedSeconds().value(); }

    // writes a scheme into the colour table the editor reads
    void applyScheme(const Scheme& s)
    {
        LLUIColorTable& t = LLUIColorTable::instance();
        t.setColor("ScriptText", s.text);
        t.setColor("ScriptBackground", s.bg);
        t.setColor("ScriptCursorColor", s.text);
        t.setColor("ScriptBgReadOnlyColor", s.bg);
        t.setColor("SyntaxLslComment", s.comment);
        t.setColor("SyntaxLslStringLiteral", s.string);
        t.setColor("SyntaxLslConstant", s.constant);
        t.setColor("SyntaxLslDataType", s.datatype);
        t.setColor("SyntaxLslEvent", s.event);
        t.setColor("SyntaxLslFunction", s.function);
        t.setColor("SyntaxLslControlFlow", s.keyword);
        t.setColor("SyntaxLslControlLabel", s.constant);
        t.setColor("SyntaxLslDeprecated", mix(s.text, s.comment, 0.5f));
        t.setColor("SyntaxLslGodMode", kCodeBad);
    }

    // the scheme that the colour table holds now, shared by every open script window
    S32 sAppliedScheme = -1;
}

struct KVScriptView::Hit
{
    LLRect rect;
    S32 kind = 0;
    S32 a = 0;
};

struct KVScriptView::Impl
{
    explicit Impl(KVScriptView& view) : v(view) {}

    KVScriptView& v;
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
    bool pickOpen = false;
    S32 keywordsFor = -1;   // the scheme this window's keyword colours were built for

    // ---- sizes, from the line height ----
    S32 pad() const { return 12; }
    S32 headRow() const { return lh + 8; }
    S32 fieldHeight() const { return lh + 10; }
    S32 toolHeight() const { return lh + 8; }
    S32 stripHeight() const { return lh + 10; }
    S32 actionHeight() const { return lh * 2 + 16; }
    S32 foot() const { return lh + 10; }
    S32 minEditor() const { return 140; }

    bool over(const LLRect& rc) const { return inside && rc.pointInRect(mouseX, mouseY); }
    bool lit(const LLRect& rc) const { return over(rc) && nowSec() - pressAt < (pressed ? 2.0 : 0.18); }
    void addHit(const LLRect& rc, S32 kind, S32 a = 0)
    {
        Hit h;
        h.rect = rc;
        h.kind = kind;
        h.a = a;
        hits.push_back(h);
    }

    LLScriptEdCore* core() { return v.getParentByType<LLScriptEdCore>(); }
    LLFloater* floater() { return v.getParentByType<LLFloater>(); }
    template <class T> T* find(const char* name)
    {
        if (LLFloater* fl = floater()) { return fl->findChild<T>(name); }
        return nullptr;
    }
    void chip(const LLRect& rc, const std::string& label, bool filled, bool enabled, S32 kind, S32 a = 0);
    void flag(S32& right, S32 y, S32 h, const std::string& label, const LLColor4& tint);
    void button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind);
    void place(LLView* c, const LLRect& rc);
    void pressMenu(const char* name);
    void press(const Hit& h);
    void drawPicker(const LLRect& area, S32 current);
};

KVScriptView::KVScriptView(const Params& p)
    : LLView(p)
{
    mImpl = new Impl(*this);
}

KVScriptView::~KVScriptView()
{
    delete mImpl;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVScriptView::Impl::chip(const LLRect& rc, const std::string& label, bool filled, bool enabled, S32 kind, S32 a)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool hov = enabled && kind && over(rc);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(rc, colA, enabled, hov, false, filled, false))
    {
        dx_rect_2d(rc, filled ? withAlpha(colA, hov ? 0.34f : 0.2f) : (hov ? withAlpha(colA, 0.22f) : kvpalette::veil(enabled ? 0.05f : 0.02f)), true);
        dx_rect_2d(rc, filled || hov ? withAlpha(colA, 0.85f) : kvpalette::veil(enabled ? 0.16f : 0.07f), false);
    }
    addText(text, fitText(sm, label, rc.getWidth() - 6), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, !enabled ? kMute : (filled || hov ? kText : kDim), DXFont::HCENTER, DXFont::VCENTER);
    if (kind && enabled) { addHit(rc, kind, a); }
}

// a state chip in the header, from the right
void KVScriptView::Impl::flag(S32& right, S32 y, S32 h, const std::string& label, const LLColor4& tint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 w = sm->getWidth(label) + 16;
    const LLRect fr(right - w, y - 2, right, y - h + 2);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(fr, withAlpha(tint, 0.14f), true);
    dx_rect_2d(fr, withAlpha(tint, 0.55f), false);
    addText(text, label, sm, (fr.mLeft + fr.mRight) / 2, (fr.mTop + fr.mBottom) / 2, tint, DXFont::HCENTER, DXFont::VCENTER);
    right -= w + 6;
}

void KVScriptView::Impl::button(const LLRect& rc, const std::string& title, const std::string& sub, S32 tone, bool enabled, S32 kind)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const LLColor4 tint = tone == 1 ? kGood : (tone == 2 ? kWarn : colA);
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

// a real widget of the window, put where the layout wants it (it may live in another view than this one)
void KVScriptView::Impl::place(LLView* c, const LLRect& rc)
{
    if (!c || !c->getParent()) { return; }
    LLRect r;
    v.localRectToOtherView(rc, &r, c->getParent());
    if (!(c->getRect() == r)) { c->setShape(r); }
}

void KVScriptView::Impl::pressMenu(const char* name)
{
    if (LLScriptEdCore* c = core())
    {
        if (LLMenuItemCallGL* item = c->findChild<LLMenuItemCallGL>(name)) { item->onCommit(); }
    }
}

// the list of schemes, each row a few words of code in that scheme's own colours, laid over the code card
void KVScriptView::Impl::drawPicker(const LLRect& area, S32 current)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    DXFont* mono = DXFont::getFontMonospace();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(area, kvtheme::themed(LLColor4(0.012f, 0.027f, 0.047f, 1.f)), true);
    addHit(area, H_PICKAWAY);
    const S32 rows = kSchemeCount;
    const S32 gap = 4;
    const S32 rowh = std::max(lh * 2 + 8, std::min(lh * 3 + 12, (area.getHeight() - gap * (rows + 1)) / rows));
    S32 y = area.mTop - gap;
    for (S32 i = 0; i < rows; ++i)
    {
        const Scheme& s = kSchemes[i];
        const LLRect row(area.mLeft + 6, y, area.mRight - 6, y - rowh);
        if (row.mBottom < area.mBottom) { break; }
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(row, s.bg, true);
        const bool on = i == current;
        dx_rect_2d(row, on ? withAlpha(colA, 0.95f) : (over(row) ? withAlpha(colA, 0.60f) : kvpalette::veil(0.14f)), false);
        // the name, then the code in the scheme's colours
        addText(text, s.name, bold, row.mLeft + 10, row.mTop - 6, s.text, DXFont::LEFT, DXFont::TOP);
        const S32 cy = row.mBottom + 6;
        S32 x = row.mLeft + 10;
        struct Piece { const char* word; const LLColor4* colour; };
        const Piece pieces[] = {
            { "integer ", &s.datatype }, { "n = ", &s.text }, { "0", &s.constant }, { "; ", &s.text },
            { "state_entry", &s.event }, { "() ", &s.text }, { "llSay", &s.function }, { "(0, ", &s.text },
            { "\"hi\"", &s.string }, { "); ", &s.text }, { "// ok", &s.comment }
        };
        for (const Piece& p : pieces)
        {
            addText(text, p.word, mono, x, cy, *p.colour, DXFont::LEFT, DXFont::BOTTOM);
            x += mono->getWidth(p.word);
            if (x > row.mRight - 10) { break; }
        }
        if (on) { addText(text, kvtr("IN USE"), sm, row.mRight - 10, row.mTop - 6, colA, DXFont::RIGHT, DXFont::TOP); }
        addHit(row, H_PICK, i);
        y -= rowh + gap;
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVScriptView::draw()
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

    LLScriptEdCore* core = m.core();
    LLFloater* floater = m.floater();
    LLScriptEditor* editor = core ? core->getEditor() : nullptr;
    if (!core || !floater || !editor) { return; }
    LLPreview* preview = dynamic_cast<LLPreview*>(floater);
    const LLInventoryItem* item = preview ? preview->getItem() : nullptr;

    // ---- the colour scheme: written into the colour table once for all windows, and this window's keywords rebuilt ----
    const S32 scheme_index = std::clamp(gSavedSettings.getS32("KVScriptTheme"), 0, kSchemeCount - 1);
    const Scheme& scheme = kSchemes[scheme_index];
    if (sAppliedScheme != scheme_index)
    {
        applyScheme(scheme);
        sAppliedScheme = scheme_index;
    }
    if (m.keywordsFor != scheme_index)
    {
        m.keywordsFor = scheme_index;
        core->processKeywords();
    }
    // the line numbers
    {
        const bool want = gSavedSettings.getBOOL("KVScriptLineNumbers");
        if (editor->getShowLineNumbers() != want) { editor->setShowLineNumbers(want); }
    }

    // ---- what the classic controls say ----
    const bool live = m.find<LLButton>("Reset") != nullptr;
    const bool editable = editor->getEnabled();
    const bool changed = core->hasChanged();
    LLButton* save = core->findChild<LLButton>("Save_btn");
    LLButton* edit_btn = core->findChild<LLButton>("Edit_btn");
    LLComboBox* target = core->findChild<LLComboBox>("compile_target");
    LLScrollListCtrl* errors = core->findChild<LLScrollListCtrl>("lsl errors");
    LLCheckBoxCtrl* running = m.find<LLCheckBoxCtrl>("running");
    LLButton* reset = m.find<LLButton>("Reset");
    LLCheckBoxCtrl* xp_enable = m.find<LLCheckBoxCtrl>("enable_xp");
    LLComboBox* xp_list = m.find<LLComboBox>("Experiences...");
    LLButton* xp_profile = m.find<LLButton>("view_profile");
    LLLineEditor* desc = m.find<LLLineEditor>("desc");
    LLUICtrl* path_text = m.find<LLUICtrl>("path_txt");
    LLUICtrl* object_text = m.find<LLUICtrl>("obj_name");

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, m.colA, m.colB);
    LLLocalClipRect clip(rect);

    const S32 pad = m.pad();
    S32 y = m.H - pad;
    const S32 cw = m.W - pad * 2;

    // ---- header: the S24 mark, state chips, the language, DISP ----
    {
        const S32 h = m.headRow();
        addText(m.text, kvui::headTitle("S24 " + kvtr("SCRIPT")), bold, pad, y - h / 2, m.colA, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(theme);
        S32 right = m.W - pad;
        const S32 dw = sm->getWidth(disp) + 16;
        m.chip(LLRect(right - dw, y - 2, right, y - h + 2), disp, false, true, H_DISP);
        right -= dw + 6;
        std::string language = "LSL";
        if (target)
        {
            const std::string value = target->getValue().asString();
            for (S32 i = 0; i < 4; ++i) { if (value == kTargetValue[i]) { language = kvtr(kTargetLabel[i]); } }
        }
        const S32 lw = sm->getWidth(language) + 16;
        m.chip(LLRect(right - lw, y - 2, right, y - h + 2), language, true, true, 0);
        right -= lw + 6;
        if (!editable) { m.flag(right, y, h, kvtr("READ ONLY"), kWarn); }
        else if (changed) { m.flag(right, y, h, kvtr("UNSAVED"), kWarn); }
        if (live && running)
        {
            const bool on = running->getValue().asBoolean();
            m.flag(right, y, h, on ? kvtr("RUNNING") : kvtr("STOPPED"), on ? kGood : kWarn);
        }
        y -= h;
    }
    // ---- the name and where it is ----
    {
        const S32 h = m.headRow();
        const std::string name = item ? item->getName() : kvtr("Script");
        addText(m.text, fitText(big, name, m.W - pad * 2), big, pad, y - h / 2, kText, DXFont::LEFT, DXFont::VCENTER);
        y -= h;
        std::string where;
        if (live && object_text) { where = kvtrf("inside the object: [NAME]", { { "[NAME]", object_text->getValue().asString() } }); }
        else if (path_text) { where = kvtrf("in your inventory: [PATH]", { { "[PATH]", path_text->getValue().asString() } }); }
        addText(m.text, fitText(sm, where, m.W - pad * 2), sm, pad, y - m.lh / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
        y -= m.lh + 6;
    }
    // ---- the description of an inventory script ----
    if (desc)
    {
        addText(m.text, kvtr("DESCRIPTION"), sm, pad, y, kMute, DXFont::LEFT, DXFont::TOP);
        y -= m.lh + 3;
        m.place(desc, LLRect(pad, y, pad + cw, y - m.fieldHeight()));
        y -= m.fieldHeight() + 8;
    }

    // ---- the toolbar ----
    {
        const S32 th = m.toolHeight();
        S32 x = pad;
        S32 row_top = y;
        for (S32 t = 0; t < T_COUNT; ++t)
        {
            const S32 w = sm->getWidth(kvtr(kToolName[t])) + 16;
            const S32 gap = kToolGap[t] ? 14 : 4;
            if (x + (x > pad ? gap : 0) + w > m.W - pad && x > pad)
            {
                x = pad;
                row_top -= th + 4;
            }
            else if (x > pad)
            {
                x += gap;
            }
            bool on = true;
            switch (t)
            {
            case T_UNDO: on = editable && editor->canUndo(); break;
            case T_REDO: on = editable && editor->canRedo(); break;
            case T_INSERT: on = editable; break;
            case T_LOAD: on = editable && LLScriptEdCore::enableLoadFromFileMenu(core); break;
            case T_SAVEFILE: on = LLScriptEdCore::enableSaveToFileMenu(core); break;
            case T_REVERT: on = editable && changed; break;
            default: break;
            }
            const LLRect tr(x, row_top, x + w, row_top - th);
            m.chip(tr, kvtr(kToolName[t]), false, on, H_TOOL, t);
            if (t == T_INSERT)
            {
                // the function list is the classic combo's own; it opens from here. The combo is a one pixel widget at the
                // corner of the chip, because its list is drawn only while the combo is, and the list hangs from its corner
                m.place(core->findChild<LLView>("Insert..."), LLRect(tr.mLeft, tr.mBottom + 1, tr.mLeft + 1, tr.mBottom));
            }
            x += w;
        }
        y = row_top - th - 8;
    }

    // ---- the code card: a strip, the editor, the errors, a strip ----
    LLScrollListCtrl* error_list = errors;
    const S32 error_rows = error_list ? std::min(error_list->getItemCount(), 5) : 0;
    const S32 error_h = error_rows > 0 ? error_rows * (m.lh + 6) + 6 : 0;
    const S32 below = m.stripHeight() + 10 + m.actionHeight() + (live && xp_enable ? m.actionHeight() / 2 + 8 : 0) + 10 + m.foot();
    const S32 editor_h = std::max(m.minEditor(), y - below - m.stripHeight() - error_h);
    const S32 card_h = m.stripHeight() * 2 + editor_h + error_h;
    const LLRect card(pad, y, pad + cw, y - card_h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(card, scheme.bg, true);
    const LLColor4 bar = mix(scheme.bg, LLColor4(0.f, 0.f, 0.f, 1.f), 0.30f);
    dx_rect_2d(LLRect(card.mLeft, card.mTop, card.mRight, card.mTop - m.stripHeight()), bar, true);
    dx_rect_2d(LLRect(card.mLeft, card.mBottom + m.stripHeight(), card.mRight, card.mBottom), bar, true);
    dx_rect_2d(card, kvpalette::veil(0.10f), false);

    // the top strip: the scheme, the text size, the line numbers
    {
        const S32 h = m.stripHeight();
        addText(m.text, kvtr("CODE"), sm, card.mLeft + 8, y - h / 2, mix(scheme.text, scheme.comment, 0.5f), DXFont::LEFT, DXFont::VCENTER);
        S32 right = card.mRight - 6;
        const bool lines_on = gSavedSettings.getBOOL("KVScriptLineNumbers");
        const S32 lw = sm->getWidth(kvtr("LINES")) + 16;
        m.chip(LLRect(right - lw, y - 3, right, y - h + 3), kvtr("LINES"), lines_on, true, H_LINES);
        right -= lw + 8;
        // the text size: a step down, the name of the size, a step up
        std::string size_name = LLScriptEditor::getScriptFontSize();
        S32 size_index = 1;
        for (S32 i = 0; i < kSizeCount; ++i) { if (size_name == kSizeSetting[i]) { size_index = i; } }
        S32 widest = 0;
        for (S32 i = 0; i < kSizeCount; ++i) { widest = std::max(widest, (S32)sm->getWidth(kvtr(kSizeLabel[i]))); }
        const S32 sw = widest + 18;
        const S32 bw = sm->getWidth("A+") + 14;
        const LLRect up(right - bw, y - 3, right, y - h + 3);
        const LLRect lab(up.mLeft - sw, y - 3, up.mLeft, y - h + 3);
        const LLRect dn(lab.mLeft - bw, y - 3, lab.mLeft, y - h + 3);
        m.chip(up, "A+", false, size_index < kSizeCount - 1, H_FUP);
        m.chip(dn, "A-", false, size_index > 0, H_FDN);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(lab, kvpalette::veil(0.04f), true);
        dx_rect_2d(lab, kvpalette::veil(0.16f), false);
        addText(m.text, kvtr(kSizeLabel[size_index]), sm, (lab.mLeft + lab.mRight) / 2, (lab.mTop + lab.mBottom) / 2, kCodeText, DXFont::HCENTER, DXFont::VCENTER);
        right = dn.mLeft - 8;
        const std::string scheme_label = kvtrf("THEME: [NAME]", { { "[NAME]", scheme.name } });
        const S32 tw = sm->getWidth(scheme_label) + 20;
        m.chip(LLRect(right - tw, y - 3, right, y - h + 3), scheme_label, m.pickOpen, true, H_THEME);
        dx_line_2d(card.mLeft + 1, y - h, card.mRight - 1, y - h, kvpalette::veil(0.10f));
        y -= h;
    }
    // the editor, or the list of schemes over it
    const LLRect code_rect(card.mLeft + 1, y, card.mRight - 1, y - editor_h);
    m.place(editor, code_rect);
    if (editor->getVisible() == m.pickOpen) { editor->setVisible(!m.pickOpen); }
    if (m.pickOpen) { m.drawPicker(code_rect, scheme_index); }
    y -= editor_h;
    // the compile errors under the code
    if (error_rows > 0)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(card.mLeft + 1, y, card.mRight - 1, y, kvpalette::veil(0.10f));
        S32 ey = y - 3;
        for (S32 i = 0; i < error_rows; ++i)
        {
            LLScrollListItem* row = error_list->getItemByIndex(i);
            const LLScrollListCell* cell = row ? row->getColumn(0) : nullptr;
            const std::string line = cell ? cell->getValue().asString() : std::string();
            const LLRect rr(card.mLeft + 1, ey, card.mRight - 1, ey - (m.lh + 6));
            if (m.over(rr)) { gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE); dx_rect_2d(rr, withAlpha(kCodeBad, 0.12f), true); }
            addText(m.text, fitText(sm, line, rr.getWidth() - 16), sm, rr.mLeft + 10, (rr.mTop + rr.mBottom) / 2, kCodeBad, DXFont::LEFT, DXFont::VCENTER);
            m.addHit(rr, H_ERR, i);
            ey -= m.lh + 6;
        }
        y -= error_h;
    }
    // the bottom strip: where the cursor is, how much is written, the compiler, whether it is saved
    {
        const S32 h = m.stripHeight();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(card.mLeft + 1, y, card.mRight - 1, y, kvpalette::veil(0.10f));
        const S32 mid = y - h / 2;
        const LLColor4 strip_text = mix(scheme.text, scheme.comment, 0.45f);
        S32 line = 0, column = 0;
        editor->getCurrentLineAndColumn(&line, &column, false);
        if (editor->getIsLuauLanguage()) { ++line; ++column; }
        addText(m.text, kvtrf("Ln [LINE], Col [COLUMN]", { { "[LINE]", llformat("%d", line) }, { "[COLUMN]", llformat("%d", column) } }), sm, card.mLeft + 8, mid, strip_text, DXFont::LEFT, DXFont::VCENTER);
        S32 x = card.mLeft + 8 + sm->getWidth(kvtrf("Ln [LINE], Col [COLUMN]", { { "[LINE]", "0000" }, { "[COLUMN]", "000" } })) + 12;
        const S32 length = (S32)editor->getLength();
        addText(m.text, length == 1 ? kvtrf("[COUNT] character", { { "[COUNT]", "1" } }) : kvtrf("[COUNT] characters", { { "[COUNT]", llformat("%d", length) } }), sm, x, mid, strip_text, DXFont::LEFT, DXFont::VCENTER);
        addText(m.text, !editable ? kvtr("read only") : (changed ? kvtr("unsaved changes") : kvtr("saved")), sm, card.mRight - 8, mid, !editable || changed ? kCodeWarn : strip_text, DXFont::RIGHT, DXFont::VCENTER);
        // the compiler: its own list opens from the chip
        if (target)
        {
            std::string label = kvtr("COMPILER");
            const std::string value = target->getValue().asString();
            for (S32 i = 0; i < 4; ++i) { if (value == kTargetValue[i]) { label = kvtr(kTargetLabel[i]); } }
            const S32 tw = sm->getWidth(label) + 18;
            const S32 state_w = std::max({ (S32)sm->getWidth(kvtr("read only")), (S32)sm->getWidth(kvtr("unsaved changes")), (S32)sm->getWidth(kvtr("saved")) });
            const S32 right = card.mRight - 8 - state_w - 14;
            const LLRect tr(right - tw, y - 3, right, y - h + 3);
            const bool can = target->getEnabled() && editable;
            m.chip(tr, label, false, can, H_TARGET);
            m.place(target, LLRect(tr.mLeft, tr.mBottom + 1, tr.mLeft + 1, tr.mBottom));
        }
        y -= h + 10;
    }

    // ---- the buttons ----
    {
        const bool can_save = save && save->getEnabled();
        const bool can_edit = edit_btn && edit_btn->getEnabled();
        const S32 h = m.actionHeight();
        const S32 gap = 8;
        const S32 count = live ? 4 : 2;
        const S32 bw = (cw - gap * (count - 1)) / count;
        S32 x = pad;
        auto cell = [&]() { const LLRect rc(x, y, x + bw, y - h); x += bw + gap; return rc; };
        m.button(cell(), kvtr("SAVE"), can_save ? kvtr("Compile and save") : (editable ? kvtr("Nothing to save") : kvtr("Read only")), 1, can_save, H_SAVE);
        m.button(cell(), kvtr("EDIT OUTSIDE"), can_edit ? kvtr("VS Code or your editor") : kvtr("Not for this script"), 0, can_edit, H_EDIT);
        if (live)
        {
            // the running switch is the classic check box's: its label says why it may be locked
            const LLRect rr = cell();
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(rr, kvpalette::veil(0.025f), true);
            dx_rect_2d(rr, kvpalette::veil(0.10f), false);
            if (running)
            {
                const bool on = running->getValue().asBoolean();
                const bool can = running->getEnabled();
                drawSwitch(rr.mLeft + 12 + 34, (rr.mTop + rr.mBottom) / 2, on, kGlass, can ? m.colA : mix(m.colA, kMute, 0.6f));
                addText(m.text, fitText(bold, on ? kvtr("RUNNING") : kvtr("STOPPED"), rr.getWidth() - 62), bold, rr.mLeft + 12 + 34 + 10, (rr.mTop + rr.mBottom) / 2 + m.lh / 2 - 1, can ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
                addText(m.text, fitText(sm, running->getLabel(), rr.getWidth() - 70), sm, rr.mLeft + 12 + 34 + 10, (rr.mTop + rr.mBottom) / 2 - m.lh / 2 - 1, kMute, DXFont::LEFT, DXFont::VCENTER);
                if (can) { m.addHit(rr, H_RUN); }
            }
            m.button(cell(), kvtr("RESET"), kvtr("Restart the script"), 2, reset && reset->getEnabled(), H_RESET);
        }
        y -= h;
    }
    // the experience of an object script: a switch, the chosen experience, its profile
    if (live && xp_enable)
    {
        y -= 8;
        const S32 h = m.actionHeight() / 2;
        const LLRect rr(pad, y, pad + cw, y - h);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rr, kvpalette::veil(0.025f), true);
        dx_rect_2d(rr, kvpalette::veil(0.10f), false);
        const S32 mid = (rr.mTop + rr.mBottom) / 2;
        const bool on = xp_enable->getValue().asBoolean();
        const bool can = xp_enable->getEnabled();
        drawSwitch(rr.mLeft + 12 + 34, mid, on, kGlass, can ? m.colA : mix(m.colA, kMute, 0.6f));
        if (can) { m.addHit(LLRect(rr.mLeft + 10, mid + 11, rr.mLeft + 50, mid - 11), H_XPSW); }
        addText(m.text, kvtr("EXPERIENCE"), bold, rr.mLeft + 12 + 34 + 10, mid, on ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
        if (xp_list && on)
        {
            const std::string chosen = xp_list->getSimple();
            const S32 x0 = rr.mLeft + 12 + 34 + 10 + bold->getWidth(kvtr("EXPERIENCE")) + 16;
            const S32 right = rr.mRight - (xp_profile && xp_profile->getVisible() ? 40 : 10);
            const LLRect sel(x0, mid + m.lh / 2 + 3, right, mid - m.lh / 2 - 3);
            m.chip(sel, chosen.empty() ? kvtr("choose an experience") : chosen + "  v", false, xp_list->getEnabled(), H_XPSEL);
            m.place(xp_list, LLRect(sel.mLeft, sel.mBottom + 1, sel.mLeft + 1, sel.mBottom));
            if (xp_profile && xp_profile->getVisible())
            {
                m.chip(LLRect(rr.mRight - 34, mid + m.lh / 2 + 3, rr.mRight - 8, mid - m.lh / 2 - 3), ">", false, xp_profile->getEnabled(), H_XPPROF);
            }
        }
        y -= h;
    }

    // ---- the state line ----
    {
        const S32 h = m.foot();
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, h, m.W, h, kvpalette::veil(0.10f));
        std::string line;
        LLColor4 dot = kGood;
        const std::string comment = errors ? errors->getCommentText() : std::string();
        if (error_rows > 0) { line = errors->getItemCount() == 1 ? kvtrf("Compile failed: [COUNT] error", { { "[COUNT]", "1" } }) : kvtrf("Compile failed: [COUNT] errors", { { "[COUNT]", llformat("%d", errors->getItemCount()) } }); dot = kBad; }
        else if (!editable) { line = kvtr("You do not have permission to edit this script"); dot = kWarn; }
        else if (!comment.empty()) { line = comment; }
        else if (changed) { line = kvtr("You have unsaved changes"); dot = kWarn; }
        else { line = kvtr("Ready"); }
        fillCircle(pad + 4.f, (F32)(h / 2), 3.5f, dot);
        addText(m.text, fitText(sm, line, m.W - pad * 2 - 14), sm, pad + 14, h / 2, kDim, DXFont::LEFT, DXFont::VCENTER);
    }

    flushText(m.text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVScriptView::Impl::press(const Hit& h)
{
    LLScriptEdCore* c = core();
    LLScriptEditor* editor = c ? c->getEditor() : nullptr;
    switch (h.kind)
    {
    case H_DISP:
        kvui::nextWindowTheme(&v);
        break;
    case H_TOOL:
        switch (h.a)
        {
        case T_UNDO: if (editor) { editor->undo(); } break;
        case T_REDO: if (editor) { editor->redo(); } break;
        case T_FIND: pressMenu("Search / Replace..."); break;
        case T_GOTO: pressMenu("Go to line..."); break;
        case T_INSERT:
            if (c)
            {
                if (LLComboBox* combo = c->findChild<LLComboBox>("Insert...")) { combo->showList(); }
            }
            break;
        case T_HELP: pressMenu("Keyword Help..."); break;
        case T_LOAD: pressMenu("LoadFromFile"); break;
        case T_SAVEFILE: pressMenu("SaveToFile"); break;
        case T_REVERT: pressMenu("Revert All Changes"); break;
        default: break;
        }
        break;
    case H_THEME: pickOpen = !pickOpen; break;
    case H_PICK:
        gSavedSettings.setS32("KVScriptTheme", std::clamp(h.a, 0, kSchemeCount - 1));
        pickOpen = false;
        break;
    case H_PICKAWAY: break;
    case H_FDN:
    case H_FUP:
    {
        S32 index = 1;
        const std::string current = LLScriptEditor::getScriptFontSize();
        for (S32 i = 0; i < kSizeCount; ++i) { if (current == kSizeSetting[i]) { index = i; } }
        index = std::clamp(index + (h.kind == H_FUP ? 1 : -1), 0, kSizeCount - 1);
        gSavedSettings.setString("LSLFontSizeName", kSizeSetting[index]);
        break;
    }
    case H_LINES: gSavedSettings.setBOOL("KVScriptLineNumbers", !gSavedSettings.getBOOL("KVScriptLineNumbers")); break;
    case H_ERR:
        if (c)
        {
            if (LLScrollListCtrl* list = c->findChild<LLScrollListCtrl>("lsl errors"))
            {
                list->selectNthItem(h.a);
                list->onCommit();
            }
        }
        break;
    case H_TARGET:
        if (c)
        {
            if (LLComboBox* combo = c->findChild<LLComboBox>("compile_target")) { combo->showList(); }
        }
        break;
    case H_SAVE:
        if (c) { if (LLButton* b = c->findChild<LLButton>("Save_btn")) { b->onCommit(); } }
        break;
    case H_EDIT:
        if (c) { if (LLButton* b = c->findChild<LLButton>("Edit_btn")) { b->onCommit(); } }
        break;
    case H_RESET:
        if (LLButton* b = find<LLButton>("Reset")) { b->onCommit(); }
        break;
    case H_RUN:
        if (LLCheckBoxCtrl* box = find<LLCheckBoxCtrl>("running"))
        {
            box->setValue(LLSD(!box->getValue().asBoolean()));
            box->onCommit();
        }
        break;
    case H_XPSW:
        if (LLCheckBoxCtrl* box = find<LLCheckBoxCtrl>("enable_xp"))
        {
            box->setValue(LLSD(!box->getValue().asBoolean()));
            box->onCommit();
        }
        break;
    case H_XPSEL:
        if (LLComboBox* combo = find<LLComboBox>("Experiences...")) { combo->showList(); }
        break;
    case H_XPPROF:
        if (LLButton* b = find<LLButton>("view_profile")) { b->onCommit(); }
        break;
    default: break;
    }
}

bool KVScriptView::handleMouseDown(S32 x, S32 y, MASK mask)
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
    // a click anywhere else closes the list of schemes
    if (m.pickOpen) { m.pickOpen = false; return true; }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVScriptView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mImpl->pressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVScriptView::handleHover(S32 x, S32 y, MASK mask)
{
    mImpl->mouseX = x;
    mImpl->mouseY = y;
    mImpl->inside = true;
    return true;
}

// Ctrl and the wheel over the code steps through the text sizes
bool KVScriptView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (gKeyboard && (gKeyboard->currentMask(false) & MASK_CONTROL))
    {
        S32 index = 1;
        const std::string current = LLScriptEditor::getScriptFontSize();
        for (S32 i = 0; i < kSizeCount; ++i) { if (current == kSizeSetting[i]) { index = i; } }
        index = std::clamp(index + (clicks < 0 ? 1 : -1), 0, kSizeCount - 1);
        gSavedSettings.setString("LSLFontSizeName", kSizeSetting[index]);
        return true;
    }
    return LLView::handleScrollWheel(x, y, clicks);
}

void KVScriptView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mImpl->inside = false;
    LLView::onMouseLeave(x, y, mask);
}
