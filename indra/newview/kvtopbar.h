/**
 * @file kvtopbar.h
 * @brief S24 top bar: the look of the navigation bar and where it sits - docked, floating glass or a pill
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

#ifndef KV_KVTOPBAR_H
#define KV_KVTOPBAR_H

#include "stdtypes.h"
#include "llrect.h"

class LLView;

namespace kvtopbar
{
    // docked takes its own strip above the 3D view; the other two sit over the world, so moving them never resizes it
    enum EStyle { STYLE_DOCKED = 0, STYLE_FLOATING, STYLE_PILL, STYLE_COUNT };

    EStyle style();
    bool floating();            // over the world (floating or pill)
    void registerMenus();       // before the first top bar menu is built

    // called by the navigation bar around its own drawing
    F32 alpha(LLView* bar);
    void drawUnder(LLView* bar);
    void drawOver(LLView* bar);
    void drawIsland(const LLRect& rect);   // the pill's glass, behind a group of top bar controls
}

#endif // KV_KVTOPBAR_H
