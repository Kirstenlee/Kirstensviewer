/**
 * @file kvEffectCelShadeF.hlsl
 * @brief KV Effects, cel shading (posterise plus dark edges) as a GPU pixel pass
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

// Replaces the OpenCL "celShade" kernel with the same integer byte arithmetic, including its behaviour of wrapping a
// posterised value that rounds up past 255 (an 8-bit store), so the look matches the old effect.

Texture2D diffuseRect : register(t0);

uniform float4 cel_param; // shade interval (whole number), low-variance threshold

struct PSInput
{
    // SV_Position must stay declared here so the VS output registers line up - see uiF.hlsl.
    float4 position : SV_Position;
    float2 vary_fragcoord : TEXCOORD0;
};

int4 bytesAt(int2 q)
{
    return int4(round(diffuseRect.Load(int3(q, 0)) * 255.0));
}

float4 main(PSInput IN) : SV_Target
{
    int2 p = int2(IN.position.xy);

    uint wu, hu;
    diffuseRect.GetDimensions(wu, hu);
    int width = (int)wu;
    int height = (int)hu;

    float4 outColor = diffuseRect.Load(int3(p, 0));

    // border pixels stay as they are
    if (p.x >= 1 && p.y >= 1 && p.x < width - 1 && p.y < height - 1)
    {
        int4 px = bytesAt(p);

        // Sobel on the red channel
        int tl = bytesAt(p + int2(-1, -1)).x;
        int tc = bytesAt(p + int2(0, -1)).x;
        int tr = bytesAt(p + int2(1, -1)).x;
        int ml = bytesAt(p + int2(-1, 0)).x;
        int mr = bytesAt(p + int2(1, 0)).x;
        int bl = bytesAt(p + int2(-1, 1)).x;
        int bc = bytesAt(p + int2(0, 1)).x;
        int br = bytesAt(p + int2(1, 1)).x;

        int gx = -tl + tr - 2 * ml + 2 * mr - bl + br;
        int gy = -tl - 2 * tc - tr + bl + 2 * bc + br;

        float edgeIntensity = sqrt((float)(gx * gx + gy * gy));
        edgeIntensity = min(255.0, edgeIntensity * 1.5);

        int avgBrightness = (int)((uint)(px.x + px.y + px.z) / 3u);
        float brightnessScale = 1.0 + ((128.0 - (float)avgBrightness) / 128.0);
        int adjustedEdgeIntensity = (int)clamp(edgeIntensity * brightnessScale, 20.0, 255.0);

        // root-mean-square brightness of the 3x3 neighbourhood (the old kernel calls this "variance")
        float variance = 0.0;
        for (int ky = -1; ky <= 1; ++ky)
        {
            for (int kx = -1; kx <= 1; ++kx)
            {
                int4 nb = bytesAt(p + int2(kx, ky));
                float intensity = (float)(nb.x + nb.y + nb.z) / 3.0;
                variance += intensity * intensity;
            }
        }
        variance = sqrt(variance / 9.0);

        // all values from here on are non-negative, so the divides are unsigned
        uint shadeInterval = (uint)max((int)cel_param.x, 1);
        uint3 result = (uint3)px.xyz;
        if (variance >= cel_param.y && shadeInterval > 1u)
        {
            // posterise; the store is 8-bit, so a value that rounds up past 255 wraps
            result = (((result + shadeInterval / 2u) / shadeInterval) * shadeInterval) & 255u;
        }

        uint edgeValue = (uint)(255 - adjustedEdgeIntensity);
        result = (result * edgeValue) / 255u;

        outColor = float4((float3)result / 255.0, outColor.a);
    }

    return outColor;
}
