/**
 * @file /interface/kvshapeF.hlsl
 * @brief S24 shape shader, pixel stage: a small control's plate, edge and mark from signed distances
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

uniform float4 kv_box;      // half width, half height, corner radius (pixels), glyph
uniform float4 kv_fill;
uniform float4 kv_edge;
uniform float4 kv_ink;
uniform float4 kv_param;    // half stroke (pixels), mark size (pixels), gloss, mark angle (radians)

// SV_Position first, to match the vertex stage's registers
struct PSInput
{
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
};

// glyph numbers: kvshape::EGlyph
static const int GLYPH_CLOSE = 1;
static const int GLYPH_MINIMISE = 2;
static const int GLYPH_RESTORE = 3;
static const int GLYPH_POPOUT = 4;
static const int GLYPH_DOCK = 5;
static const int GLYPH_HELP = 6;
static const int GLYPH_TICK = 7;
static const int GLYPH_DOT = 8;
static const int GLYPH_DASH = 9;
static const int GLYPH_CHEVRON = 10;
static const int GLYPH_ARC = 11;

float box_distance(float2 p, float2 half_size, float radius)
{
    float2 q = abs(p) - half_size + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

float line_distance(float2 p, float2 a, float2 b)
{
    float2 pa = p - a;
    float2 ba = b - a;
    return length(pa - ba * saturate(dot(pa, ba) / dot(ba, ba)));
}

// distance to the centre of the mark's strokes; p and the result are in units of the mark size, y up
float glyph_distance(int glyph, float2 p)
{
    float d = 1000.0;
    if (glyph == GLYPH_CLOSE)
    {
        d = min(line_distance(p, float2(-1, -1), float2(1, 1)), line_distance(p, float2(-1, 1), float2(1, -1)));
    }
    else if (glyph == GLYPH_MINIMISE)
    {
        d = line_distance(p, float2(-1.1, -0.7), float2(1.1, -0.7));
    }
    else if (glyph == GLYPH_RESTORE)
    {
        d = abs(box_distance(p - float2(-0.25, -0.25), float2(0.8, 0.8), 0.2));
        d = min(d, line_distance(p, float2(-0.25, 1.05), float2(1.05, 1.05)));
        d = min(d, line_distance(p, float2(1.05, 1.05), float2(1.05, -0.25)));
    }
    else if (glyph == GLYPH_POPOUT)
    {
        d = min(line_distance(p, float2(-0.35, 0.65), float2(-1, 0.65)), line_distance(p, float2(-1, 0.65), float2(-1, -1)));
        d = min(d, min(line_distance(p, float2(-1, -1), float2(0.65, -1)), line_distance(p, float2(0.65, -1), float2(0.65, -0.35))));
        d = min(d, line_distance(p, float2(-0.15, -0.15), float2(1.05, 1.05)));
        d = min(d, min(line_distance(p, float2(0.25, 1.05), float2(1.05, 1.05)), line_distance(p, float2(1.05, 1.05), float2(1.05, 0.25))));
    }
    else if (glyph == GLYPH_DOCK)
    {
        d = min(line_distance(p, float2(-1, 1.05), float2(1, 1.05)), line_distance(p, float2(0, -1), float2(0, 0.4)));
        d = min(d, min(line_distance(p, float2(-0.65, -0.25), float2(0, 0.4)), line_distance(p, float2(0, 0.4), float2(0.65, -0.25))));
    }
    else if (glyph == GLYPH_HELP)
    {
        d = min(line_distance(p, float2(-0.65, 0.55), float2(-0.4, 1.0)), line_distance(p, float2(-0.4, 1.0), float2(0.1, 1.15)));
        d = min(d, min(line_distance(p, float2(0.1, 1.15), float2(0.6, 0.85)), line_distance(p, float2(0.6, 0.85), float2(0.6, 0.45))));
        d = min(d, min(line_distance(p, float2(0.6, 0.45), float2(0.0, -0.05)), line_distance(p, float2(0.0, -0.05), float2(0.0, -0.4))));
        d = min(d, length(p - float2(0.0, -1.1)) - 0.08);
    }
    else if (glyph == GLYPH_TICK)
    {
        d = min(line_distance(p, float2(-1.05, 0.0), float2(-0.35, -0.75)), line_distance(p, float2(-0.35, -0.75), float2(1.1, 0.75)));
    }
    else if (glyph == GLYPH_DOT)
    {
        d = length(p) - 0.5;
    }
    else if (glyph == GLYPH_DASH)
    {
        d = line_distance(p, float2(-0.9, 0.0), float2(0.9, 0.0));
    }
    else if (glyph == GLYPH_CHEVRON)
    {
        d = min(line_distance(p, float2(-0.45, 0.9), float2(0.5, 0.0)), line_distance(p, float2(0.5, 0.0), float2(-0.45, -0.9)));
    }
    else if (glyph == GLYPH_ARC)
    {
        // a ring of radius 1.3, open for 0.8 radians each side of pointing right
        d = abs(atan2(p.y, p.x)) > 0.8 ? abs(length(p) - 1.3) : length(float2(p.x, abs(p.y)) - float2(0.906, 0.933));
    }
    return d;
}

// paint a colour over what is there, by how much of the pixel it covers
float4 over(float4 under, float4 colour, float coverage)
{
    float a = colour.a * coverage;
    float total = a + under.a * (1.0 - a);
    return float4((colour.rgb * a + under.rgb * under.a * (1.0 - a)) / max(total, 0.0001), total);
}

float4 main(PSInput IN) : SV_Target
{
    float2 p = IN.local;
    float plate = box_distance(p, kv_box.xy, kv_box.z);

    float4 colour = float4(kv_fill.rgb, kv_fill.a * saturate(0.5 - plate));
    // gloss: the upper half catches the light, strongest along the top
    float upper = saturate(p.y + 0.5) * saturate(0.45 + 0.55 * p.y / kv_box.y);
    colour = over(colour, float4(1.0, 1.0, 1.0, kv_param.z), upper * saturate(0.5 - plate));
    colour = over(colour, kv_edge, saturate(1.0 - abs(plate + 0.5)));

    // turn the point back by the mark's angle
    float s = sin(kv_param.w);
    float c = cos(kv_param.w);
    float2 turned = float2(c * p.x + s * p.y, c * p.y - s * p.x);
    float mark = glyph_distance((int)kv_box.w, turned / kv_param.y) * kv_param.y - kv_param.x;
    colour = over(colour, kv_ink, saturate(0.5 - mark));

    clip(colour.a - 0.001);
    return colour;
}
