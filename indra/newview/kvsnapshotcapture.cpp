/**
 * @file kvsnapshotcapture.cpp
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

// +-------------------------------------------------------------------------+
// | KVSNAPSHOTCAPTURE                                                       |
// |   The renderer is never resized. The same view is drawn K x K times at  |
// |   its normal size, each shifted by a fraction of a pixel, and the       |
// |   frames are woven into a picture K times wider and taller, which is    |
// |   then cropped and resampled to the size asked for.                     |
// |                                                                         |
// |   Nothing runs idle between the frames, so animation clocks stand still.|
// |                                                                         |
// |   HELPERS                                                               |
// |   CAPTURE                                                               |
// +-------------------------------------------------------------------------+

#include "llviewerprecompiledheaders.h"

#include "kvsnapshotcapture.h"

#include "DXReadback.h"
#include "DXRenderTarget.h"
#include "DXSampler.h"
#include "llimage.h"
#include "llviewercamera.h"
#include "llviewerdisplay.h"
#include "dxpipeline.h"

#include <algorithm>
#include <cmath>
#include <vector>

extern DXRenderTarget* gLastCompositedPostTarget;

// +-------------------------------------------------------------------------+
// | HELPERS - frame rendering, state restore, resampling                    |
// +-------------------------------------------------------------------------+

#include <DirectXPackedVector.h>
#include "tinyexr/tinyexr.h" // implementation lives in llsphereprobes.cpp

namespace
{
    constexpr S32 SETTLE_FRAMES_REBUILT = 8; // empty history: SSR needs one frame to have a scene to reflect
    constexpr S32 MIN_WEAVE = 2;
    constexpr S32 MAX_WEAVE = 4;             // 16 frames

    // [S24] One frame of the world, not presented. Returns the finished image, or null.
    DXRenderTarget* render_frame(bool rebuild)
    {
        gDisplaySwapBuffers = false;
        gDepthDirty = true;
        gLastCompositedPostTarget = nullptr;
        display(rebuild, true);
        return gLastCompositedPostTarget;
    }

    // [S24] Puts back the camera shift, the texture sharpness and the anti-aliasing choice.
    struct CaptureState
    {
        const U32 mFSAAType = DXPipeline::RenderFSAAType;

        CaptureState() { DXPipeline::RenderFSAAType = 0; } // anti-aliasing comes from resampling the woven picture

        ~CaptureState()
        {
            LLViewerCamera::getInstance()->setCaptureJitter(0.f, 0.f);
            DXSampler::setMipBias(0.f);
            DXPipeline::RenderFSAAType = mFSAAType;
        }
    };

    inline void store(U8& out, F64 value)  { out = (U8)llclamp(value + 0.5, 0.0, 255.0); }
    inline void store(F32& out, F64 value) { out = (F32)value; }

    // [S24] What goes into each output sample along one axis. Lanczos-3 keeps fine lines crisp when a
    // picture is shrunk; the area average is for HDR, where its negative lobes would ring round lights.
    // Enlarging blends linearly either way.
    struct Taps
    {
        S32 first = 0;
        std::vector<F64> weights; // add up to 1
    };

    inline F64 lanczos3(F64 x)
    {
        x = std::fabs(x);
        if (x < 1e-6) { return 1.0; }
        if (x >= 3.0) { return 0.0; }
        const F64 px = 3.14159265358979323846 * x;
        return 3.0 * std::sin(px) * std::sin(px / 3.0) / (px * px);
    }

    std::vector<Taps> make_taps(S32 src_len, S32 dst_len, bool sharp)
    {
        const F64 ratio = (F64)src_len / (F64)dst_len;
        const bool lanczos = sharp && ratio > 1.0;
        const F64 span = llmax(ratio, 1.0);
        const F64 reach = lanczos ? 3.0 * ratio : span * 0.5;

        std::vector<Taps> taps(dst_len);
        for (S32 o = 0; o < dst_len; ++o)
        {
            const F64 centre = (o + 0.5) * ratio;
            const F64 lo = llmax(0.0, centre - reach);
            const F64 hi = llmin((F64)src_len, centre + reach);
            const S32 first = (S32)lo;
            const S32 last = llmin(src_len - 1, (S32)std::ceil(hi) - 1);

            Taps& tap = taps[o];
            tap.first = first;
            F64 total = 0.0;
            for (S32 s = first; s <= last; ++s)
            {
                const F64 weight = lanczos ? lanczos3((s + 0.5 - centre) / ratio)
                                           : llmin(hi, (F64)(s + 1)) - llmax(lo, (F64)s);
                tap.weights.push_back(weight);
                total += weight;
            }
            for (F64& weight : tap.weights)
            {
                weight /= total;
            }
        }
        return taps;
    }

    // step is between samples, line between runs; 8 bit is sharpened, float is averaged
    template <typename T>
    void resample_axis(const T* src, S32 src_len, size_t src_step, size_t src_line,
                       T* dst, S32 dst_len, size_t dst_step, size_t dst_line, S32 lines)
    {
        const std::vector<Taps> taps = make_taps(src_len, dst_len, sizeof(T) == 1);

        for (S32 o = 0; o < dst_len; ++o)
        {
            const Taps& tap = taps[o];
            for (S32 l = 0; l < lines; ++l)
            {
                F64 sum[3] = { 0.0, 0.0, 0.0 };
                const T* p = src + l * src_line + tap.first * src_step;
                for (const F64 weight : tap.weights)
                {
                    sum[0] += p[0] * weight;
                    sum[1] += p[1] * weight;
                    sum[2] += p[2] * weight;
                    p += src_step;
                }
                T* q = dst + l * dst_line + o * dst_step;
                for (S32 c = 0; c < 3; ++c)
                {
                    store(q[c], sum[c]);
                }
            }
        }
    }
}

namespace
{
    // [S24] The lit scene of the frame just rendered, RGBA half float, top row first.
    bool read_scene(S32 width, S32 height, std::vector<U16>& out)
    {
        DXRenderTarget& screen = gPipeline.mRT->screen;
        ID3D11Texture2D* texture = screen.getColorTexture(0);
        if (!texture || (S32)screen.getWidth() != width || (S32)screen.getHeight() != height)
        {
            return false;
        }

        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        return desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT // 8 bit when HDR rendering is off
            && DXReadback::readPixels(texture, 0, 0, width, height, 8, out.data());
    }

    inline F32 from_half(U16 value)
    {
        const F32 f = DirectX::PackedVector::XMConvertHalfToFloat(value);
        return std::isfinite(f) ? f : 0.f; // one bad pixel would spread through the resample
    }
}

// +-------------------------------------------------------------------------+
// | EXR                                                                     |
// +-------------------------------------------------------------------------+

bool KVSnapshotCapture::HDRImage::save(const std::string& path) const
{
    if (width <= 0 || height <= 0 || rgb.size() != (size_t)width * height * 3)
    {
        return false;
    }

    std::vector<F32> flipped; // the file starts at the top row
    try
    {
        flipped.resize(rgb.size());
    }
    catch (const std::bad_alloc&)
    {
        LL_WARNS("Snapshot") << "Not enough memory to write " << path << LL_ENDL;
        return false;
    }

    const size_t row = (size_t)width * 3;
    for (S32 y = 0; y < height; ++y)
    {
        std::copy_n(rgb.data() + (size_t)(height - 1 - y) * row, row, flipped.data() + (size_t)y * row);
    }

    unsigned char* bytes = nullptr;
    const char* error = nullptr;
    const int size = SaveEXRToMemory(flipped.data(), width, height, 3, 1 /*half float*/, &bytes, &error);
    if (size <= 0)
    {
        LL_WARNS("Snapshot") << "EXR encode failed: " << (error ? error : "unknown") << LL_ENDL;
        FreeEXRErrorMessage(error);
        return false;
    }

    llofstream file(path.c_str(), std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes), size);
    free(bytes);
    file.close();
    return !file.fail();
}

// +-------------------------------------------------------------------------+
// | CAPTURE                                                                 |
// +-------------------------------------------------------------------------+

bool KVSnapshotCapture::resize(LLImageRaw* raw, S32 width, S32 height)
{
    if (!raw || raw->isBufferInvalid() || raw->getComponents() != 3 || width <= 0 || height <= 0)
    {
        return false;
    }

    const S32 src_w = raw->getWidth();
    const S32 src_h = raw->getHeight();
    std::vector<U8> source;
    std::vector<U8> narrowed;
    try
    {
        source.assign(raw->getData(), raw->getData() + (size_t)src_w * src_h * 3);
        narrowed.resize((size_t)width * src_h * 3);
    }
    catch (const std::bad_alloc&)
    {
        LL_WARNS("Snapshot") << "Not enough memory to resize to " << width << " x " << height << LL_ENDL;
        return false;
    }

    raw->resize(width, height, 3);
    if (raw->isBufferInvalid())
    {
        return false;
    }

    resample_axis(source.data(), src_w, 3, (size_t)src_w * 3, narrowed.data(), width, 3, (size_t)width * 3, src_h);
    resample_axis(narrowed.data(), src_h, (size_t)width * 3, 3, raw->getData(), height, (size_t)width * 3, 3, width);
    return true;
}

void KVSnapshotCapture::settle(bool rebuild, bool buffers_rebuilt)
{
    const S32 frames = buffers_rebuilt ? SETTLE_FRAMES_REBUILT : 1;
    for (S32 i = 0; i < frames; ++i)
    {
        render_frame(rebuild);
    }
}

bool KVSnapshotCapture::capture(LLImageRaw* raw, S32 width, S32 height, bool rebuild, bool buffers_rebuilt, HDRImage* hdr)
{
    if (!raw || width <= 0 || height <= 0)
    {
        return false;
    }

    CaptureState state;

    settle(rebuild, buffers_rebuilt);
    DXRenderTarget* frame = render_frame(rebuild);
    if (!frame)
    {
        LL_WARNS("Snapshot") << "No finished frame to capture" << LL_ENDL;
        return false;
    }

    const S32 src_w = (S32)frame->getWidth();
    const S32 src_h = (S32)frame->getHeight();

    // the centre of the view in the requested shape, in rendered pixels: cropped, never stretched
    const F64 aspect = (F64)width / (F64)height;
    F64 crop_w = src_w;
    F64 crop_h = src_h;
    if (aspect < (F64)src_w / (F64)src_h)
    {
        crop_w = src_h * aspect;
    }
    else
    {
        crop_h = src_w / aspect;
    }

    // twice the needed detail where the limit allows, so that the resample smooths edges
    const F64 need = llmax(width / crop_w, height / crop_h);
    const S32 k = llclamp((S32)std::ceil(need * 2.0 - 0.01), MIN_WEAVE, MAX_WEAVE);

    const S32 woven_w = llclamp(ll_round((F32)(crop_w * k)), 1, src_w * k);
    const S32 woven_h = llclamp(ll_round((F32)(crop_h * k)), 1, src_h * k);
    const S32 left = (src_w * k - woven_w) / 2;
    const S32 bottom = (src_h * k - woven_h) / 2;

    std::vector<U8> woven;
    std::vector<U8> narrowed;
    std::vector<U8> pixels;
    std::vector<F32> woven_hdr;
    std::vector<F32> narrowed_hdr;
    std::vector<U16> scene;
    try
    {
        woven.resize((size_t)woven_w * woven_h * 3);
        narrowed.resize((size_t)width * woven_h * 3);
        pixels.resize((size_t)src_w * src_h * 4);
        if (hdr)
        {
            woven_hdr.resize(woven.size());
            narrowed_hdr.resize(narrowed.size());
            hdr->rgb.resize((size_t)width * height * 3);
            scene.resize((size_t)src_w * src_h * 4);
        }
    }
    catch (const std::bad_alloc&)
    {
        LL_WARNS("Snapshot") << "Not enough memory for a " << width << " x " << height << " snapshot" << LL_ENDL;
        return false;
    }

    // textures are chosen for the finished picture's pixel size, not the rendered one
    DXSampler::setMipBias(-std::log2((F32)k));

    for (S32 j = 0; j < k; ++j)
    {
        for (S32 i = 0; i < k; ++i)
        {
            // where this frame samples, in rendered pixels from the pixel centre (x right, y up)
            const F32 dx = (i + 0.5f) / k - 0.5f;
            const F32 dy = (j + 0.5f) / k - 0.5f;
            LLViewerCamera::getInstance()->setCaptureJitter(-2.f * dx / src_w, -2.f * dy / src_h);

            frame = render_frame(rebuild);
            ID3D11Texture2D* texture = frame ? frame->getColorTexture(0) : nullptr;
            if (!texture || (S32)frame->getWidth() != src_w || (S32)frame->getHeight() != src_h
                || !DXReadback::readPixels(texture, 0, 0, src_w, src_h, 4, pixels.data()))
            {
                LL_WARNS("Snapshot") << "Frame " << (j * k + i) << " could not be read" << LL_ENDL;
                return false;
            }

            if (hdr && !read_scene(src_w, src_h, scene))
            {
                LL_WARNS("Snapshot") << "No HDR scene to read: saving without EXR" << LL_ENDL;
                hdr->rgb.clear();
                hdr = nullptr;
            }

            for (S32 y = 0; y < src_h; ++y) // y counts up from the bottom; the texture's first row is the top
            {
                const S32 out_y = y * k + j - bottom;
                if (out_y < 0 || out_y >= woven_h)
                {
                    continue;
                }

                const U8* src_row = pixels.data() + (size_t)(src_h - 1 - y) * src_w * 4;
                U8* dst_row = woven.data() + (size_t)out_y * woven_w * 3;
                for (S32 x = 0; x < src_w; ++x)
                {
                    const S32 out_x = x * k + i - left;
                    if (out_x >= 0 && out_x < woven_w)
                    {
                        U8* dst = dst_row + (size_t)out_x * 3;
                        dst[0] = src_row[x * 4 + 0];
                        dst[1] = src_row[x * 4 + 1];
                        dst[2] = src_row[x * 4 + 2];
                    }
                }

                if (hdr)
                {
                    const U16* scene_row = scene.data() + (size_t)(src_h - 1 - y) * src_w * 4;
                    F32* hdr_row = woven_hdr.data() + (size_t)out_y * woven_w * 3;
                    for (S32 x = 0; x < src_w; ++x)
                    {
                        const S32 out_x = x * k + i - left;
                        if (out_x >= 0 && out_x < woven_w)
                        {
                            F32* dst = hdr_row + (size_t)out_x * 3;
                            dst[0] = from_half(scene_row[x * 4 + 0]);
                            dst[1] = from_half(scene_row[x * 4 + 1]);
                            dst[2] = from_half(scene_row[x * 4 + 2]);
                        }
                    }
                }
            }
        }
    }

    LLImageDataLock lock(raw);
    raw->resize(width, height, 3);
    if (raw->isBufferInvalid())
    {
        return false;
    }

    // width, then height
    resample_axis(woven.data(), woven_w, 3, (size_t)woven_w * 3, narrowed.data(), width, 3, (size_t)width * 3, woven_h);
    resample_axis(narrowed.data(), woven_h, (size_t)width * 3, 3, raw->getData(), height, (size_t)width * 3, 3, width);

    if (hdr)
    {
        resample_axis(woven_hdr.data(), woven_w, 3, (size_t)woven_w * 3, narrowed_hdr.data(), width, 3, (size_t)width * 3, woven_h);
        resample_axis(narrowed_hdr.data(), woven_h, (size_t)width * 3, 3, hdr->rgb.data(), height, (size_t)width * 3, 3, width);
        hdr->width = width;
        hdr->height = height;
    }

    return true;
}

// +-------------------------------------------------------------------------+
// | 3D                                                                      |
// +-------------------------------------------------------------------------+

bool KVSnapshotCapture::capture_stereo(LLImageRaw* raw, S32 width, S32 height, bool rebuild, const Stereo& stereo)
{
    if (!raw || width <= 0 || height <= 0)
    {
        return false;
    }

    LLViewerCamera& camera = *LLViewerCamera::getInstance();
    const LLCoordFrame mono = camera;
    const LLVector3 point_of_interest = camera.getPointOfInterest();

    LLPointer<LLImageRaw> left = new LLImageRaw;
    LLPointer<LLImageRaw> right = new LLImageRaw;
    left->enableOverSize();
    right->enableOverSize();

    bool ok = true;
    for (S32 side : { 1, -1 }) // left eye, then right
    {
        LLImageRaw* eye = side > 0 ? left.get() : right.get();
        camera.placeSnapshotEye(mono, point_of_interest, side);
        // settled for each eye, so that reflections never carry over from the other one
        ok = capture(eye, width, height, rebuild, true);
        if (!ok)
        {
            break;
        }
        if (stereo.finish_eye)
        {
            stereo.finish_eye(eye);
        }
    }

    camera.setOrigin(mono.getOrigin());
    camera.setAxes(mono);
    if (!ok)
    {
        return false;
    }

    const bool side_by_side = stereo.layout == STEREO_SIDE_BY_SIDE;
    const S32 out_width = side_by_side ? width * 2 : width;

    LLImageDataLock lock(raw);
    raw->enableOverSize();
    raw->resize(out_width, height, 3);
    if (raw->isBufferInvalid())
    {
        return false;
    }

    const size_t row = (size_t)width * 3;
    for (S32 y = 0; y < height; ++y)
    {
        const U8* l = left->getData() + (size_t)y * row;
        const U8* r = right->getData() + (size_t)y * row;
        U8* out = raw->getData() + (size_t)y * out_width * 3;
        if (side_by_side)
        {
            std::copy_n(l, row, out);
            std::copy_n(r, row, out + row);
        }
        else // red from the left eye, green and blue from the right: the live view's colour mix
        {
            for (S32 x = 0; x < width; ++x, l += 3, r += 3, out += 3)
            {
                out[0] = l[0];
                out[1] = r[1];
                out[2] = r[2];
            }
        }
    }

    return true;
}
