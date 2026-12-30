/**
 * @file kvbuttonpaint.h
 * @brief S24 drawn buttons: one painter for the shape, state and role of a button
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

#ifndef KV_BUTTONPAINT_H
#define KV_BUTTONPAINT_H

#include "llrect.h"
#include "v4color.h"

namespace kvbutton
{
    // values of the KVButtonStyle setting
    enum EStyle { STYLE_CLASSIC = 0, STYLE_PILL = 1, STYLE_KEY = 2, STYLE_SOFT = 3 };

    // what a button does: danger destroys or cannot be undone, caution costs money or clears something
    enum ERole { ROLE_NORMAL = 0, ROLE_CAUTION = 1, ROLE_DANGER = 2 };

    // the chevron of a drop-down
    enum EArrow { ARROW_NONE = 0, ARROW_DOWN = 1, ARROW_UP = 2 };

    struct State
    {
        bool enabled = true;
        bool hover = false;
        F32 lit = -1.f;         // 0 to 1 easing into hover; below 0, hover is taken as it is
        bool pressed = false;
        bool on = false;        // toggled or selected
        bool focus = false;     // has keyboard focus
        bool primary = false;   // the panel's default button
        bool flash = false;     // lit half of a flash
        LLColor4 flashColor;
        F32 alpha = 1.f;
        LLColor4 accent = LLColor4(0.f, 0.f, 0.f, 0.f);    // alpha 0: the theme's; else a window's own or a tone
        bool solid = false;             // plate filled with the accent, for a lit tool or the main call to action
        bool joinLeft = false;          // square against a neighbour on that side
        bool joinRight = false;
        bool compact = false;           // gentler ends, for controls with text hard against them
        ERole role = ROLE_NORMAL;
        EArrow arrow = ARROW_NONE;
    };

    // llui cannot see the S24 theme: the viewer hands the accent and ground colours over through this
    typedef void (*ThemeFunc)(LLColor4& accent, LLColor4& ground);
    void setThemeFunc(ThemeFunc func);

    // the theme's 2nd accent, handed over the same way
    typedef LLColor4 (*SecondFunc)();
    void setSecondFunc(SecondFunc func);
    LLColor4 second();

    // the accent and ground the S24 theme gives, for other drawn controls
    void theme(LLColor4& accent, LLColor4& ground);

    // the style in force; STYLE_CLASSIC means the skin images are used
    S32 style();

    void paint(const LLRect& rect, S32 style, const State& state);

    // the glass behind a bar, with the same ends as the buttons: fill and edge shade from top to bottom
    void tray(const LLRect& rect, S32 style, const LLColor4& top, const LLColor4& bottom,
              const LLColor4& edge_top, const LLColor4& edge_bottom);
}

#endif
