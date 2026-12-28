/**
 * @file /deferred/greenScreenF.hlsl
 * @brief Lays the green screen behind the avatars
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

// diffuseMap: the finished picture, drawn over black. altDiffuseMap: the lit scene target, whose alpha says how much of
// each pixel shows what is behind: 1 where nothing was drawn, part way through hair and other see-through faces.
Texture2D diffuseMap : register(t0);
SamplerState diffuseMapSampler : register(s0);

Texture2D altDiffuseMap : register(t1);
SamplerState altDiffuseMapSampler : register(s1);

uniform float4 key_color; // rgb as it must appear on screen; a = 0 when a scene is already there to blend over

struct PSInput
{
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float3 toLinear(float3 c)
{
    return c <= 0.04045 ? c / 12.92 : pow(abs((c + 0.055) / 1.055), 2.4);
}

float3 toScreen(float3 c)
{
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(abs(c), 1.0 / 2.4) - 0.055;
}

float4 main(PSInput IN) : SV_Target
{
    float2 tc = float2(IN.vary_fragcoord.x, 1.0 - IN.vary_fragcoord.y);
    float behind = saturate(altDiffuseMap.Sample(altDiffuseMapSampler, tc).a);

    if (key_color.a < 0.5)
    {   // blended as this + scene * alpha
        if (behind >= 0.996)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        return float4(diffuseMap.Sample(diffuseMapSampler, tc).rgb, behind);
    }

    // exactly the key colour, so that glow or a lens effect cannot shade the backdrop
    if (behind >= 0.996)
    {
        return float4(key_color.rgb, 0.0);
    }

    float3 front = toLinear(saturate(diffuseMap.Sample(diffuseMapSampler, tc).rgb));
    return float4(saturate(toScreen(front + toLinear(key_color.rgb) * behind)), 0.0);
}
