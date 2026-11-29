/**
 * @file kvEffectRgbControlF.hlsl
 * @brief KV Effects, RGB control (contrast, hue, saturation, gamma, per-channel gain) as a GPU pixel pass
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

// Replaces the OpenCL "rgbControl" kernel, step for step and in the same 0-255 byte space: contrast about 128, RGB to
// HSL, hue rotation and saturation, HSL to RGB, gamma, per-channel gain, then the result is truncated to a byte.

Texture2D diffuseRect : register(t0);

uniform float4 rgb_gain;   // red, green, blue, boost multiplier
uniform float4 rgb_adjust; // hue rotation (degrees), saturation, contrast, gamma

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

// one channel of HSL -> RGB; a single flat chain with one return
float hueToChannel(float p, float q, float t)
{
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;

    float v;
    if (t < 1.0 / 6.0)
    {
        v = p + (q - p) * 6.0 * t;
    }
    else if (t < 0.5)
    {
        v = q;
    }
    else if (t < 2.0 / 3.0)
    {
        v = p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    }
    else
    {
        v = p;
    }
    return v;
}

float4 main(PSInput IN) : SV_Target
{
    float4 src = diffuseRect.Load(int3(int2(IN.position.xy), 0));

    // the pixel's bytes, as the old kernel saw them
    float3 v = round(src.rgb * 255.0);

    // contrast about 128, then to [0,1]
    v = (v - 128.0) * rgb_adjust.z + 128.0;
    float3 n = saturate(v / 255.0);

    // RGB to HSL
    float maxVal = max(max(n.r, n.g), n.b);
    float minVal = min(min(n.r, n.g), n.b);
    float d = maxVal - minVal;
    float l = (maxVal + minVal) * 0.5;
    float h = 0.0;
    float s = 0.0;

    if (d != 0.0)
    {
        s = (l > 0.5) ? d / (2.0 - maxVal - minVal) : d / (maxVal + minVal);

        if (maxVal == n.r)
        {
            h = ((n.g - n.b) / d) + (n.g < n.b ? 6.0 : 0.0);
        }
        else if (maxVal == n.g)
        {
            h = ((n.b - n.r) / d) + 2.0;
        }
        else
        {
            h = ((n.r - n.g) / d) + 4.0;
        }
        h *= 60.0;
    }

    // hue rotation and saturation
    h = fmod(h + rgb_adjust.x, 360.0);
    if (h < 0.0) h += 360.0;
    s = saturate(s * rgb_adjust.y);

    // HSL to RGB
    float q = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s);
    float p = 2.0 * l - q;
    float hNorm = h / 360.0;

    float3 c;
    c.r = hueToChannel(p, q, hNorm + 1.0 / 3.0);
    c.g = hueToChannel(p, q, hNorm);
    c.b = hueToChannel(p, q, hNorm - 1.0 / 3.0);

    // gamma in byte space (max() keeps pow(0, 0) at 1 like the C library, where the GPU form would give NaN)
    c = 255.0 * pow(max(c, float3(1e-6, 1e-6, 1e-6)), rgb_adjust.w);
    c = clamp(c, 0.0, 255.0);

    // per-channel gain
    c *= rgb_gain.rgb * rgb_gain.w;
    c = clamp(c, 0.0, 255.0);

    // truncated to a byte, alpha untouched
    return float4(floor(c) / 255.0, src.a);
}
