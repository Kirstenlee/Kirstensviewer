/**
 * @file DXCubeMapFaces.h
 * @brief Probe cube face capture convention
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

#pragma once

// Probe-cube capture convention. The HLSL side is interface/
// cubeFaceConvention.hlsli, and the two must agree.
//
// Face index is D3D11's TextureCube slice order: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
//
// Capture stores each face mirrored in x. LLCoordFrame::lookDir() gives screen
// right = look x up, so the texel at (x, y) holds the world direction
// cubeFaceDir(face, -x, y). For each face, with A and B the sc and tc axes of
// cubeFaceDir(face, sc, tc), the pair below satisfies up = -B and
// look x up = -A. Changing one entry without the other breaks face selection,
// not just within-face orientation.
struct DXCubeMapFaces
{
    // Camera up vector per face.
    static const float sUpVecs[6][3];

    // Camera look direction per face.
    static const float sLookDirs[6][3];
};
