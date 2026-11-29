/**
 * @file kvEffectVignetteF.hlsl
 * @brief KV Effects, vignette (radial darkening) as a GPU pixel pass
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

// Replaces the OpenCL "vignette" kernel: darkening that falls off with the square of the distance from the centre,
// blended by the intensity setting. The distance is taken from the pixel's integer position, as before.

Texture2D diffuseRect : register(t0);

uniform float4 vig_param; // intensity

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);
    float4 src = diffuseRect.Load(int3(p, 0));

    uint wu, hu;
    diffuseRect.GetDimensions(wu, hu);
    float centerX = (float)wu * 0.5;
    float centerY = (float)hu * 0.5;

    float dx = (float)p.x - centerX;
    float dy = (float)p.y - centerY;
    float distance = sqrt(dx * dx + dy * dy);
    float maxDistance = sqrt(centerX * centerX + centerY * centerY);

    float vignetteFactor = 1.0 - (distance / maxDistance);
    vignetteFactor = vignetteFactor * vignetteFactor;

    float intensityFactor = 1.0 - vig_param.x;
    vignetteFactor = intensityFactor + (vignetteFactor * vig_param.x);

    // truncated to a byte, alpha untouched
    float3 bytes = round(src.rgb * 255.0);
    float3 result = clamp(floor(bytes * vignetteFactor), 0.0, 255.0);
    return float4(result / 255.0, src.a);
}
