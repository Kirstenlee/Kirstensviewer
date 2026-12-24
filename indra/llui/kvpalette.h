/**
 * @file kvpalette.h
 * @brief S24 theme - the named colours drawn views and widgets share
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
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

#pragma once

#include "v4color.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// kvpalette: the colour roles of the S24 theme, held where both llui and
// newview can read them. A drawn view keeps a REFERENCE to a role:
//
//     const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
//
// so a theme change shows at once. Faint white washes (rows, lines, panels)
// are veil(alpha): white on a dark theme, ink on a light one.
namespace kvpalette
{
    enum ETone { T_TEXT = 0, T_DIM, T_MUTE, T_GOOD, T_WARN, T_BAD, T_INK, T_OVERLAY, T_COUNT };

    const LLColor4& tone(int tone);
    LLColor4 veil(float alpha);
    bool light();

    const char* toneName(int tone);             // the key in a theme file, untranslated
    LLColor4 defaultTone(int tone, bool light);
    void setTone(int tone, const LLColor4& color);
    void setLight(bool light);                  // also puts every tone back to that mode's default
}
