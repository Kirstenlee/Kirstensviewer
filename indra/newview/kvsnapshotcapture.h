/**
 * @file kvsnapshotcapture.h
 * @brief S24 snapshot capture: high resolution stills woven from sub-pixel shifted frames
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

#ifndef KV_SNAPSHOTCAPTURE_H
#define KV_SNAPSHOTCAPTURE_H

#include "llimagepng.h"
#include "stdtypes.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class LLImageRaw;

namespace KVSnapshotCapture
{
    // [S24] The lit scene before tone mapping and post effects, linear light.
    struct HDRImage
    {
        S32 width = 0;
        S32 height = 0;
        std::vector<F32> rgb; // bottom row first, empty if it could not be taken

        bool save(const std::string& path) const; // OpenEXR, half float
    };

    enum EStereoLayout : S32 { STEREO_OFF = 0, STEREO_ANAGLYPH = 1, STEREO_SIDE_BY_SIDE = 2 };

    // [S24] A 3D pair from two real camera positions.
    struct Stereo
    {
        S32 layout = STEREO_ANAGLYPH;
        std::function<void(LLImageRaw*)> finish_eye; // per eye, before the two are combined
    };

    // [S24] World only. raw: width x height for anaglyph, twice as wide for side by side (left eye on the left).
    bool capture_stereo(LLImageRaw* raw, S32 width, S32 height, bool rebuild, const Stereo& stereo);

    // [S24] resizes an RGB picture, with Lanczos-3 when it shrinks
    bool resize(LLImageRaw* raw, S32 width, S32 height);

    // [S24] Render frames without reading them, so temporal effects (SSR, AO, exposure) have history again.
    void settle(bool rebuild, bool buffers_rebuilt);

    // [S24] World only picture larger than the render buffers. Fills raw (RGB, bottom row first).
    // hdr, if given, is filled from the same frames.
    bool capture(LLImageRaw* raw, S32 width, S32 height, bool rebuild, bool buffers_rebuilt, HDRImage* hdr = nullptr);
}

// [S24] A PNG carrying its HDR twin: LLViewerWindow::saveImageLocal writes the .exr beside it.
class KVImagePNGWithEXR : public LLImagePNG
{
public:
    explicit KVImagePNGWithEXR(std::shared_ptr<const KVSnapshotCapture::HDRImage> hdr) : mHDR(std::move(hdr)) {}

    const KVSnapshotCapture::HDRImage& hdr() const { return *mHDR; }

private:
    std::shared_ptr<const KVSnapshotCapture::HDRImage> mHDR;
};

#endif // KV_SNAPSHOTCAPTURE_H
