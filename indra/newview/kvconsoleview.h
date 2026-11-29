/**
 * @file kvconsoleview.h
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

#ifndef KV_KVCONSOLEVIEW_H
#define KV_KVCONSOLEVIEW_H

#include "lltexteditor.h"
#include "llview.h"
#include "v4color.h"

#include <deque>
#include <string>
#include <vector>

// The console's output: one stream, each line coloured by what it is. Warnings and errors also get a bar down the left.
class KVConsoleText : public LLTextEditor
{
public:
    enum Kind { K_NORMAL, K_COMMAND, K_GOOD, K_WARN, K_BAD, K_LOG };

    struct Params : public LLInitParam::Block<Params, LLTextEditor::Params> {};

    // Hides LLTextEditor's on purpose: everything the console prints is coloured here, by how each line begins
    void appendText(const std::string& text, bool prepend_newline);
    // for text whose kind is already known
    void write(Kind kind, const std::string& text);

    void clear() override;
    void draw() override;
    // the colour of typed commands, which follows the DISP choice
    void setAccent(const LLColor4& accent);

protected:
    friend class LLUICtrlFactory;
    KVConsoleText(const Params& p) : LLTextEditor(p) {}

private:
    struct Span
    {
        S32 start;
        S32 end;
        Kind kind;
    };

    static Kind kindOfLine(const std::string& line);
    LLColor4 colorOf(Kind kind) const;
    void put(Kind kind, const std::string& text);
    void trim();

    std::deque<Span> mSpans;    // in order, together covering the text
    LLColor4 mAccent = LLColor4(0.37f, 0.82f, 0.91f, 1.f);
    S32 mLines = 0;
};

// The window around the text: ground, header with its buttons, and the wells behind the output and the prompt
class KVConsoleFrame : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> {};

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVConsoleFrame(const Params& p) : LLView(p) {}

private:
    enum Action { A_PAUSE, A_COPY, A_CLEAR, A_DISP };
    struct Hit
    {
        LLRect rect;
        Action action;
    };
    void act(Action action);

    std::vector<Hit> mHits;
    LLFrameTimer mCopied;
    bool mShowCopied = false;
    bool mInside = false;
    S32 mMouseX = 0;
    S32 mMouseY = 0;
};

#endif // KV_KVCONSOLEVIEW_H
