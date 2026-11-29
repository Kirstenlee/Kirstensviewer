/**
 * @file kvscriptedit.h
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

#ifndef LL_KVSCRIPTEDIT_H
#define LL_KVSCRIPTEDIT_H

#include "llview.h"

// The frame of the Script windows (the inventory script LLPreviewLSL and the in-object script LLLiveLSLEditor): the name, a
// toolbar, a card with the code, a colour scheme and a text size, the compile errors, and the buttons. The code is the real
// script editor of the panel (LLScriptEdCore), placed by the view; every rule (compiling, saving, the experience, the running
// state) stays in the classic code behind its own controls, which stay as hidden state that the view reads and presses.
class KVScriptView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVScriptView(const Params& p);

private:
    struct Hit;
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVScriptView() override;
};

#endif  // LL_KVSCRIPTEDIT_H
