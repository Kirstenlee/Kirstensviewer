/**
 * @file kvshape.h
 * @brief S24 drawn controls: one description of a small control, drawn by the shape shader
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

#ifndef KV_SHAPE_H
#define KV_SHAPE_H

#include "llrect.h"
#include "v4color.h"

#include <string>

// +--------------------------------------------------------------------------+
// | Legend                                                                   |
// |   types      what to draw and its state                                  |
// |   drawing    the one call                                                |
// +--------------------------------------------------------------------------+

namespace kvshape
{
    // +--------------------------------------------------------------------------+
    // | Types                                                                    |
    // +--------------------------------------------------------------------------+

    // numbers are shared with interface/kvshapeF.hlsl
    enum EGlyph
    {
        GLYPH_NONE = 0,
        GLYPH_CLOSE = 1,
        GLYPH_MINIMISE = 2,
        GLYPH_RESTORE = 3,
        GLYPH_POPOUT = 4,
        GLYPH_DOCK = 5,
        GLYPH_HELP = 6,
        GLYPH_TICK = 7,
        GLYPH_DOT = 8,
        GLYPH_DASH = 9,
        GLYPH_CHEVRON = 10,     // points right; turn it with angle
        GLYPH_ARC = 11          // the loading spinner; turn it over time
    };

    // the plate behind the mark: a glossy button, a checkbox, a radio button, a scroll thumb or rail, none, or a slider knob
    enum EPlate { PLATE_BUTTON = 0, PLATE_BOX = 1, PLATE_ROUND = 2, PLATE_THUMB = 3, PLATE_TRACK = 4, PLATE_NONE = 5, PLATE_KNOB = 6 };

    // values of the KVWindowButtonStyle setting: the look of close, minimise, pop-out, dock and help
    enum ETitleSet { TITLE_THEMED = 0, TITLE_STANDARD = 1, TITLE_GREY = 2, TITLE_ROUND = 3, TITLE_MINIMAL = 4 };

    struct Shape
    {
        EPlate plate = PLATE_BUTTON;
        EGlyph glyph = GLYPH_NONE;
        bool enabled = true;
        bool pressed = false;
        bool danger = false;    // red, brighter under the pointer
        bool on = false;        // ticked or chosen: the plate takes the accent
        bool focus = false;     // has keyboard focus
        F32 lit = 0.f;          // 0 at rest to 1 under the pointer or flashing
        F32 alpha = 1.f;
        F32 angle = 0.f;        // turns the mark, degrees anticlockwise
        LLColor4 ink = LLColor4(0.f, 0.f, 0.f, 0.f);    // alpha 0: the usual colour for the plate
        LLColor4 fill = LLColor4(0.f, 0.f, 0.f, 0.f);   // alpha 0: the usual fill
        LLColor4 rim = LLColor4(0.f, 0.f, 0.f, 0.f);    // alpha 0: the usual edge
        bool always = false;    // drawn in the Classic style too: the KV windows have no skin pictures
        bool title = false;     // a window button: takes the KVWindowButtonStyle set
    };

    // +--------------------------------------------------------------------------+
    // | Drawing                                                                  |
    // +--------------------------------------------------------------------------+

    // false when the style is Classic (unless always) or the shader is not there: draw the skin's picture instead
    bool draw(const LLRect& rect, const Shape& shape);

    // turns shape into the chevron that replaces a stock arrow or stepper picture; false for any other picture
    bool arrow(const std::string& image_name, Shape& shape);
}

#endif
