/**
 * @file kvtoolbar.h
 * @brief S24 look of the three toolbars, drawn around the skin's own buttons, and the style chosen for each bar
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

#ifndef KV_KVTOOLBAR_H
#define KV_KVTOOLBAR_H

#include "lltoolbar.h"

class LLView;

namespace kvtoolbar
{
    enum EStyle { STYLE_GLOW = 0, STYLE_SLEEP, STYLE_ICONS, STYLE_COUNT };

    // the style a bar is showing (icons only counts as its own style only while the bar still is icons only)
    EStyle style(LLToolBarEnums::EToolBarLocation bar);
    void setStyle(LLToolBarEnums::EToolBarLocation bar, EStyle style);
    void resetStyles();

    // called by the toolbar view around the drawing of its toolbars
    void drawUnder(LLView* view, bool bars_shown, bool dragging);
    void drawOver(LLView* view, bool bars_shown);
}

#endif // KV_KVTOOLBAR_H
