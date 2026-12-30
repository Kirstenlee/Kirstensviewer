/**
 * @file kvshape.cpp
 * @brief S24 drawn controls: colours for a control's state, and the shape shader's quad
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

#include "linden_common.h"

#include "kvshape.h"

#include "kvbuttonpaint.h"
#include "kvpalette.h"
#include "llmath.h"
#include "llcontrol.h"
#include "llui.h"
#include "DXDraw2D.h"
#include "DXShaderProgram.h"

// +--------------------------------------------------------------------------+
// | Legend                                                                   |
// |   drawing    state to colours, sizes to screen pixels                    |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | Window buttons                                                           |
// +--------------------------------------------------------------------------+

namespace
{
    S32 titleSet()
    {
        static LLCachedControl<S32> setting(*LLUI::getInstance()->mSettingGroups["config"], "KVWindowButtonStyle", kvshape::TITLE_THEMED);
        return llclamp((S32)setting, (S32)kvshape::TITLE_THEMED, (S32)kvshape::TITLE_MINIMAL);
    }

    // [S24] close takes the 2nd accent, the others the 1st; Standard keeps the colours already chosen
    void titleColours(S32 set, bool close, bool pale, const LLColor4& accent, const LLColor4& ground,
                      LLColor4& fill, LLColor4& hover, LLColor4& edge, LLColor4& ink)
    {
        const LLColor4 white(1.f, 1.f, 1.f, 1.f);
        if (set == kvshape::TITLE_STANDARD)
        {
            return;
        }
        if (set == kvshape::TITLE_GREY)
        {
            fill = pale ? LLColor4(0.87f, 0.87f, 0.87f, 0.95f) : LLColor4(0.21f, 0.21f, 0.21f, 0.95f);
            hover = pale ? LLColor4(0.74f, 0.74f, 0.74f, 1.f) : LLColor4(0.38f, 0.38f, 0.38f, 1.f);
            edge = pale ? LLColor4(0.55f, 0.55f, 0.55f, 0.85f) : LLColor4(0.52f, 0.52f, 0.52f, 0.85f);
            if (close)
            {
                hover = pale ? LLColor4(0.93f, 0.55f, 0.51f, 1.f) : LLColor4(0.86f, 0.27f, 0.22f, 1.f);
            }
            return;
        }

        LLColor4 tone = close ? kvbutton::second() : accent;
        tone.mV[3] = 1.f;
        const LLColor4 base = lerp(ground, white, pale ? 0.6f : 0.09f);
        fill = lerp(base, tone, 0.3f);
        hover = lerp(base, tone, close ? 0.95f : 0.6f);
        edge = LLColor4(tone.mV[0], tone.mV[1], tone.mV[2], 0.85f);
        if (set == kvshape::TITLE_MINIMAL)
        {
            // the mark alone; its plate arrives with the pointer
            fill = LLColor4(hover.mV[0], hover.mV[1], hover.mV[2], 0.f);
            edge.mV[3] = 0.f;
            if (close)
            {
                ink = tone;
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | Drawing                                                                  |
// +--------------------------------------------------------------------------+

// [S24] a control that fills the rect; sizes are worked out in screen pixels, so it is sharp at any UI scale
bool kvshape::draw(const LLRect& rect, const Shape& shape)
{
    if ((!shape.always && kvbutton::style() == kvbutton::STYLE_CLASSIC) || !gKVShapeProgram.isComplete())
    {
        return false;
    }

    LLColor4 accent, ground;
    kvbutton::theme(accent, ground);
    const F32 lit = shape.enabled ? llclamp(shape.lit, 0.f, 1.f) : 0.f;
    const bool box = shape.plate == PLATE_BOX || shape.plate == PLATE_ROUND;
    const LLColor4 solid(accent.mV[0], accent.mV[1], accent.mV[2], 1.f);
    const LLColor4 white(1.f, 1.f, 1.f, 1.f);

    const bool pale = kvpalette::light();
    LLColor4 fill = box ? LLColor4(0.07f, 0.10f, 0.15f, 1.f) : LLColor4(0.14f, 0.19f, 0.28f, 0.95f);
    LLColor4 hover = box ? LLColor4(0.13f, 0.18f, 0.27f, 1.f) : LLColor4(0.24f, 0.33f, 0.47f, 1.f);
    LLColor4 edge(0.40f, 0.50f, 0.66f, 0.85f);
    LLColor4 ink(0.91f, 0.93f, 0.96f, 1.f);
    if (pale)
    {
        fill = box ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.87f, 0.89f, 0.93f, 0.95f);
        hover = box ? LLColor4(0.88f, 0.92f, 0.98f, 1.f) : LLColor4(0.77f, 0.83f, 0.93f, 1.f);
        ink = kvpalette::tone(kvpalette::T_TEXT);
    }
    if (shape.danger)
    {
        fill = pale ? LLColor4(0.96f, 0.80f, 0.79f, 0.95f) : LLColor4(0.45f, 0.17f, 0.16f, 0.95f);
        hover = pale ? LLColor4(0.93f, 0.55f, 0.51f, 1.f) : LLColor4(0.86f, 0.27f, 0.22f, 1.f);
        edge = LLColor4(0.72f, 0.42f, 0.42f, 0.85f);
    }
    const S32 set = shape.title ? titleSet() : TITLE_STANDARD;
    titleColours(set, shape.glyph == GLYPH_CLOSE, pale, accent, ground, fill, hover, edge, ink);
    if (shape.on)
    {
        fill = solid;
        hover = lerp(solid, white, 0.25f);
        edge = hover;
        ink = pale ? kvpalette::tone(kvpalette::T_INK) : LLColor4(0.03f, 0.06f, 0.11f, 1.f);
    }
    fill = lerp(fill, hover, lit);
    if (shape.title && set != TITLE_STANDARD)
    {
        // the edge brightens in its own colour, and the mark stays readable on a strong plate
        edge = lerp(edge, LLColor4(hover.mV[0], hover.mV[1], hover.mV[2], 1.f), lit);
        if (lit > 0.5f)
        {
            const F32 level = 0.2126f * hover.mV[0] + 0.7152f * hover.mV[1] + 0.0722f * hover.mV[2];
            ink = level > 0.55f ? LLColor4(0.03f, 0.06f, 0.11f, 1.f) : white;
        }
    }
    else
    {
        edge = lerp(edge, lerp(solid, white, 0.2f), shape.focus ? 1.f : lit);
    }
    if (shape.pressed)
    {
        fill = lerp(fill, LLColor4(0.f, 0.f, 0.f, 1.f), pale ? 0.18f : 0.4f);
    }
    if (!shape.enabled)
    {
        fill = pale ? LLColor4(0.88f, 0.89f, 0.91f, 0.8f) : LLColor4(0.17f, 0.19f, 0.23f, 0.8f);
        edge = LLColor4(0.40f, 0.44f, 0.52f, 0.45f);
        ink = pale ? LLColor4(0.45f, 0.50f, 0.58f, 0.8f) : LLColor4(0.62f, 0.66f, 0.72f, 0.8f);
    }
    // rails, thumbs and bare marks
    if (shape.plate == PLATE_TRACK)
    {
        fill = kvpalette::veil(0.07f);
        edge.mV[3] = 0.f;
    }
    else if (shape.plate == PLATE_THUMB)
    {
        const LLColor4& tone = shape.ink.mV[3] > 0.f ? shape.ink : accent;    // a bar may bring its own colour
        fill = LLColor4(tone.mV[0], tone.mV[1], tone.mV[2], shape.enabled ? lerp(0.55f, 0.95f, lit) : 0.2f);
        edge = shape.focus ? lerp(solid, white, 0.4f) : LLColor4(0.f, 0.f, 0.f, 0.f);
    }
    else if (shape.plate == PLATE_KNOB && shape.enabled)
    {
        fill = shape.pressed ? solid : pale ? lerp(white, solid, 0.25f * lit) : lerp(ink, white, lit);
        edge = lerp(solid, white, 0.3f * lit);
    }
    else if (shape.plate == PLATE_NONE)
    {
        fill.mV[3] = 0.f;
        edge.mV[3] = 0.f;
        if (shape.enabled) { ink = lerp(ink, lerp(solid, white, 0.2f), lit); }
    }
    if (shape.ink.mV[3] > 0.f)
    {
        ink = shape.ink;
    }
    if (shape.fill.mV[3] > 0.f) { fill = shape.fill; }
    if (shape.rim.mV[3] > 0.f) { edge = shape.rim; }
    fill.mV[3] *= shape.alpha;
    edge.mV[3] *= shape.alpha;
    ink.mV[3] *= shape.alpha;

    dx_draw_shape_2d(gKVShapeProgram, rect, [&](F32 half_width, F32 half_height)
    {
        static LLStaticHashedString sBox("kv_box");
        static LLStaticHashedString sFill("kv_fill");
        static LLStaticHashedString sEdge("kv_edge");
        static LLStaticHashedString sInk("kv_ink");
        static LLStaticHashedString sParam("kv_param");

        const F32 half = llmin(half_width, half_height);
        const bool round = shape.plate == PLATE_ROUND || shape.plate == PLATE_THUMB || shape.plate == PLATE_TRACK
            || shape.plate == PLATE_KNOB || set == TITLE_ROUND;
        const F32 radius = round ? half - 0.5f : half * (shape.plate == PLATE_BOX ? 0.42f : 0.36f);
        gKVShapeProgram.uniform4f(sBox, half_width - 0.5f, half_height - 0.5f, radius, (F32)shape.glyph);
        gKVShapeProgram.uniform4f(sFill, fill.mV[0], fill.mV[1], fill.mV[2], fill.mV[3]);
        gKVShapeProgram.uniform4f(sEdge, edge.mV[0], edge.mV[1], edge.mV[2], edge.mV[3]);
        gKVShapeProgram.uniform4f(sInk, ink.mV[0], ink.mV[1], ink.mV[2], ink.mV[3]);
        // a 16 px button gets a stroke about 1.6 px wide and a mark 7 px across; box marks and bare arrows are bolder
        const F32 mark = shape.plate == PLATE_NONE ? 0.62f : box ? 0.48f : 0.44f;
        gKVShapeProgram.uniform4f(sParam, llmax(0.7f, half * (box || shape.plate == PLATE_NONE ? 0.13f : 0.1f)), half * mark,
                                  shape.plate == PLATE_BUTTON && shape.enabled && set != TITLE_MINIMAL ? 0.24f : 0.f, shape.angle * DEG_TO_RAD);
    });
    return true;
}

// [S24] arrows are one mark turned to suit; pictures with art of their own keep it
bool kvshape::arrow(const std::string& image_name, Shape& shape)
{
    struct Stock { const char* name; F32 angle; EPlate plate; };
    static const Stock stock[] =
    {
        { "ScrollArrow_Up", 90.f, PLATE_BUTTON }, { "ScrollArrow_Down", -90.f, PLATE_BUTTON },
        { "ScrollArrow_Left", 180.f, PLATE_BUTTON }, { "ScrollArrow_Right", 0.f, PLATE_BUTTON },
        { "Stepper_Up_Off", 90.f, PLATE_BUTTON }, { "Stepper_Down_Off", -90.f, PLATE_BUTTON },
        { "Arrow_Left_Off", 180.f, PLATE_NONE }, { "Arrow_Right_Off", 0.f, PLATE_NONE },
        { "Arrow_Left", 180.f, PLATE_NONE }, { "Arrow_Right", 0.f, PLATE_NONE },
        { "Arrow_Up", 90.f, PLATE_NONE }, { "Arrow_Down", -90.f, PLATE_NONE },
        { "UpArrow_Off", 90.f, PLATE_NONE }, { "DownArrow_Off", -90.f, PLATE_NONE },
        { "BackArrow_Off", 180.f, PLATE_NONE }, { "ForwardArrow_Off", 0.f, PLATE_NONE }
    };
    for (const Stock& s : stock)
    {
        if (image_name == s.name)
        {
            shape.glyph = GLYPH_CHEVRON;
            shape.angle = s.angle;
            shape.plate = s.plate;
            return true;
        }
    }
    return false;
}
