/**
 * @file kvconsoleview.cpp
 * @brief S24 Console - its drawn window and its coloured text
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

#include "kvconsoleview.h"
#include "kvdebugconsole.h"
#include "kvlang.h"
#include "kvuidraw.h"

#include "DXDraw2D.h"
#include "llclipboard.h"
#include "llviewercontrol.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVConsoleText> r_console_text("kv_console_text");
static LLDefaultChildRegistry::Register<KVConsoleFrame> r_console_frame("kv_console_frame");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    const S32 MAX_LINES = 10000;
    const S32 TRIM_TO_LINES = 7500;


    std::string upper(const std::string& s)
    {
        LLWString out = utf8str_to_wstring(s);
        LLWStringUtil::toUpper(out);
        return wstring_to_utf8str(out);
    }

    bool begins(const std::string& line, size_t at, const char* with)
    {
        return line.compare(at, strlen(with), with) == 0;
    }
}

// +--------------------------------------------------------------------------+
// | THE TEXT                                                                 |
// +--------------------------------------------------------------------------+

// the console's commands mark their own results: a tick, a cross, a warning sign, "Usage:"
KVConsoleText::Kind KVConsoleText::kindOfLine(const std::string& line)
{
    const size_t at = line.find_first_not_of(' ');
    if (at == std::string::npos) { return K_NORMAL; }
    if (at == 0 && begins(line, 0, "> ")) { return K_COMMAND; }
    if (begins(line, at, "\xE2\x9C\x93") || begins(line, at, "\xE2\x88\x9A")) { return K_GOOD; }
    if (begins(line, at, "\xE2\x9C\x97") || begins(line, at, "ERROR:") || begins(line, at, "Error:")
        || line.find("is not recognized as") != std::string::npos) { return K_BAD; }
    if (begins(line, at, "\xE2\x9A\xA0") || begins(line, at, "Usage:") || begins(line, at, "WARNING:")) { return K_WARN; }
    return K_NORMAL;
}

LLColor4 KVConsoleText::colorOf(Kind kind) const
{
    switch (kind)
    {
    case K_COMMAND: return mAccent;
    case K_GOOD:    return kvpalette::light() ? kvpalette::tone(kvpalette::T_GOOD) : kGood;
    case K_WARN:    return kvpalette::light() ? kvpalette::tone(kvpalette::T_WARN) : kWarn;
    case K_BAD:     return kBad;
    case K_LOG:     return kDim;
    default:        return kText;
    }
}

void KVConsoleText::put(Kind kind, const std::string& text)
{
    if (text.empty()) { return; }
    const S32 start = getLength();
    LLStyle::Params style;
    style.color(LLUIColor(colorOf(kind)));
    style.readonly_color(LLUIColor(colorOf(kind)));
    LLTextEditor::appendText(text, false, style);
    const S32 end = getLength();
    if (end <= start) { return; }
    mLines += (S32)std::count(text.begin(), text.end(), '\n');
    if (!mSpans.empty() && mSpans.back().kind == kind && mSpans.back().end == start) { mSpans.back().end = end; }
    else { mSpans.push_back({ start, end, kind }); }
}

void KVConsoleText::appendText(const std::string& text, bool prepend_newline)
{
    if (prepend_newline && getLength() > 0) { put(K_NORMAL, "\n"); }

    // neighbouring lines of one kind go in together
    std::string run;
    Kind run_kind = K_NORMAL;
    for (size_t from = 0; from < text.size();)
    {
        const size_t nl = text.find('\n', from);
        const size_t to = nl == std::string::npos ? text.size() : nl + 1;
        const std::string line = text.substr(from, to - from);
        const Kind kind = kindOfLine(line);
        if (kind != run_kind)
        {
            put(run_kind, run);
            run.clear();
            run_kind = kind;
        }
        run += line;
        from = to;
    }
    put(run_kind, run);
    trim();
}

void KVConsoleText::write(Kind kind, const std::string& text)
{
    put(kind, text);
    trim();
}

// the oldest lines go in one cut, which keeps the colours of what stays
void KVConsoleText::trim()
{
    if (mLines <= MAX_LINES) { return; }

    const LLWString& all = getWText();
    S32 cut = 0;
    S32 removed_lines = 0;
    const S32 wanted = mLines - TRIM_TO_LINES;
    while (removed_lines < wanted)
    {
        const size_t nl = all.find(static_cast<llwchar>('\n'), cut);
        if (nl == LLWString::npos) { break; }
        cut = (S32)nl + 1;
        ++removed_lines;
    }
    if (cut <= 0) { return; }

    deselect();
    removeStringNoUndo(0, cut);
    needsReflow();
    mLines -= removed_lines;

    while (!mSpans.empty() && mSpans.front().end <= cut) { mSpans.pop_front(); }
    for (Span& span : mSpans)
    {
        span.start = std::max(0, span.start - cut);
        span.end -= cut;
    }
    setCursorPos(getLength());
}

void KVConsoleText::clear()
{
    LLTextEditor::clear();
    mSpans.clear();
    mLines = 0;
}

void KVConsoleText::setAccent(const LLColor4& accent)
{
    if (accent == mAccent) { return; }
    mAccent = accent;
    if (std::none_of(mSpans.begin(), mSpans.end(), [](const Span& s) { return s.kind == K_COMMAND; })) { return; }

    // text already printed keeps the colour it was given, so print it again
    const LLWString all = getWText();
    std::deque<Span> spans;
    spans.swap(mSpans);
    LLTextEditor::clear();
    mLines = 0;
    for (const Span& span : spans)
    {
        if (span.end <= (S32)all.size()) { put(span.kind, wstring_to_utf8str(all.substr(span.start, span.end - span.start))); }
    }
}

void KVConsoleText::draw()
{
    LLTextEditor::draw();
    if (mSpans.empty() || getLineCount() == 0) { return; }

    const std::pair<S32, S32> lines = getVisibleLines(false);
    if (lines.second <= lines.first) { return; }
    const S32 first = getLineStart(lines.first);
    const S32 last = getLineEnd(lines.second - 1);
    const LLRect clip = getVisibleTextRect();

    auto it = std::lower_bound(mSpans.begin(), mSpans.end(), first, [](const Span& s, S32 pos) { return s.end <= pos; });
    for (; it != mSpans.end() && it->start < last; ++it)
    {
        if (it->kind != K_WARN && it->kind != K_BAD) { continue; }
        const S32 from = std::max(it->start, first);
        const S32 to = std::max(from, std::min(it->end, last) - 1);
        const S32 top = std::min(getLocalRectFromDocIndex(from).mTop, clip.mTop);
        const S32 bottom = std::max(getLocalRectFromDocIndex(to).mBottom, clip.mBottom);
        if (top <= bottom) { continue; }
        const LLColor4 color = colorOf(it->kind);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(clip.mLeft - 8, top, clip.mRight, bottom), kvui::withAlpha(color, 0.07f), true);
        dx_rect_2d(LLRect(clip.mLeft - 8, top, clip.mLeft - 5, bottom), color, true);
    }
}

// +--------------------------------------------------------------------------+
// | THE FRAME                                                                |
// +--------------------------------------------------------------------------+

void KVConsoleFrame::draw()
{
    KVDebugConsole* console = getParentByType<KVDebugConsole>();
    if (!console) { return; }

    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    // printed text is redone when its colour changes, so it takes the theme's steady colour, not the moving one
    LLColor4 steady, steady2;
    themeColors(kvui::windowTheme(this), steady, steady2, true);
    console->setAccent(steady);

    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 10;
    const S32 row = lh + 12;
    TextList text;
    mHits.clear();

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    // ---- the header
    const S32 top = H - 6;
    S32 right = W - pad;
    auto chip = [&](const std::string& label, bool on, Action action)
    {
        const LLRect rc(right - sm->getWidth(label) - 22, top, right, top - row);
        const bool hov = mInside && rc.pointInRect(mMouseX, mMouseY);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, accent, true, hov, false, on, false))
        {
            dx_rect_2d(rc, on ? withAlpha(accent, 0.28f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
            dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.85f) : kvpalette::veil(0.16f), false);
        }
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, on || hov ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
        mHits.push_back({ rc, action });
        right = rc.mLeft - 6;
    };

    if (mShowCopied && mCopied.getElapsedTimeF32() > 1.2f) { mShowCopied = false; }
    chip(std::string("DISP: ") + themeName(kvui::windowTheme(this)), false, A_DISP);
    chip(upper(kvtr("Clear")), false, A_CLEAR);
    chip(mShowCopied ? kvtr("COPIED") : kvtr("COPY"), mShowCopied, A_COPY);
    chip(upper(console->isPaused() ? kvtr("Resume") : kvtr("Pause")), console->isPaused(), A_PAUSE);
    addText(text, "S24 CONSOLE", bold, pad, top - row / 2, accent, DXFont::LEFT, DXFont::VCENTER);

    const S32 rule = top - row - 5;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, rule + 1, W, rule), withAlpha(accent, 0.40f), true);

    // ---- the wells behind the output and the prompt (floater_debug_console.xml places the controls in them)
    const LLRect output(pad, rule - 5, W - pad, 40);
    dx_rect_2d(output, LLColor4(0.f, 0.f, 0.f, 0.45f), true);
    dx_rect_2d(output, kvpalette::veil(0.12f), false);
    const LLRect prompt(pad + 16, 35, W - pad, 9);
    dx_rect_2d(prompt, LLColor4(0.f, 0.f, 0.f, 0.45f), true);
    dx_rect_2d(prompt, withAlpha(accent, 0.55f), false);
    addText(text, "\xE2\x80\xBA", bold, pad + 6, (prompt.mTop + prompt.mBottom) / 2, accent, DXFont::HCENTER, DXFont::VCENTER);

    flushText(text);
}

void KVConsoleFrame::act(Action action)
{
    KVDebugConsole* console = getParentByType<KVDebugConsole>();
    if (!console) { return; }
    switch (action)
    {
    case A_PAUSE:
        console->onClickPause();
        break;
    case A_COPY:
        console->copyOutput();
        mShowCopied = true;
        mCopied.reset();
        break;
    case A_CLEAR:
        console->clearOutput();
        break;
    case A_DISP:
        kvui::nextWindowTheme(this);
        break;
    }
}

bool KVConsoleFrame::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& hit : mHits)
    {
        if (hit.rect.pointInRect(x, y))
        {
            make_ui_sound("UISndClick");
            act(hit.action);
            return true;
        }
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVConsoleFrame::handleHover(S32 x, S32 y, MASK mask)
{
    mInside = true;
    mMouseX = x;
    mMouseY = y;
    return LLView::handleHover(x, y, mask);
}

void KVConsoleFrame::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
}
