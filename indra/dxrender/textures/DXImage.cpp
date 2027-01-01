/**
 * @file DXImage.cpp
 * @brief Object for managing images and their textures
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
 *
 * Portions of this file derive from llimagegl.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

// +--------------------------------------------------------------------------+
// | DXImage.cpp - image to D3D11 texture: create, upload, update, release    |
// |                                                                          |
// | Tags:     [LL]  Linden logic or structure retained                       |
// |           [S24] S24-written, incl. DX versions of Linden functions       |
// |                                                                          |
// | Sections: STATE | MEMORY ACCOUNTING | GLOBAL SERVICES | LIFETIME |       |
// |           SIZE, FORMAT AND DEBUG | CREATION AND UPLOAD | ASYNC BUILD |   |
// |           PARTIAL AND STREAMING UPDATES | READBACK AND RELEASE |         |
// |           QUERIES | SAMPLING AND ALPHA MASK | DOWNSCALE                  |
// +--------------------------------------------------------------------------+

#include "linden_common.h"

#include "DXImage.h"

#include "llerror.h"
#include "llfasttimer.h"
#include "llimage.h"
#include <unordered_map>

#include "llmath.h"
#include "DXDeviceInfo.h"
#include "DXShaderProgram.h"
#include "DXRender.h"
#include "llwindow.h"
#include "llframetimer.h"
#include <format>
#include <unordered_set>

#include "DXReadback.h"

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

// [LL] a texture bound within this many seconds counts as recently bound
const F32 MIN_TEXTURE_LIFETIME = 10.f;

// [S24] VRAM accounting: guard, running total, bytes per owning DXImage
static LLMutex sTexMemMutex;
static std::atomic<U64> sTextureBytes{0};
static std::unordered_map<const void*, U64> sDXTextureAllocs;

using namespace DXImageMemory;

// [LL] class statics ([S24] sAsyncRepackEnabled)
U32 DXImage::sUniqueCount             = 0;
U32 DXImage::sBindCount               = 0;
F32 DXImage::sLastFrameTime           = 0.f;
DXImage* DXImage::sDefaultGLTexture = NULL ;
bool DXImage::sAsyncRepackEnabled = true;
bool DXImage::sPickMaskEnabled = true;
bool DXImage::sSkipAnalyzeAlpha;


// +--------------------------------------------------------------------------+
// | MEMORY ACCOUNTING - fallback estimate if there is no VRAM query          |
// +--------------------------------------------------------------------------+

// [S24] records or updates this image's size
void DXImageMemory::allocDXTextureBytes(const void* key, U64 size)
{
    sTexMemMutex.lock();
    auto iter = sDXTextureAllocs.find(key);
    if (iter != sDXTextureAllocs.end())
    {
        // re-uploads reuse the same DXImage without a free, so replace the size
        sTextureBytes.fetch_sub(iter->second, std::memory_order_relaxed);
        iter->second = size;
    }
    else
    {
        sDXTextureAllocs[key] = size;
    }
    sTextureBytes.fetch_add(size, std::memory_order_relaxed);
    sTexMemMutex.unlock();
}

// [S24] drops this image's size
void DXImageMemory::freeDXTextureBytes(const void* key)
{
    sTexMemMutex.lock();
    auto iter = sDXTextureAllocs.find(key);
    if (iter != sDXTextureAllocs.end())
    {
        llassert(iter->second <= sTextureBytes); // sTextureBytes MUST NOT go below zero
        sTextureBytes.fetch_sub(iter->second, std::memory_order_relaxed);
        sDXTextureAllocs.erase(iter);
    }
    sTexMemMutex.unlock();
}

// +--------------------------------------------------------------------------+
// | GLOBAL SERVICES - statistics, names, unbind, size check                  |
// +--------------------------------------------------------------------------+

// [LL] the running total
U64 DXImage::getTextureBytesAllocated()
{
    return sTextureBytes;
}

// [LL] one-time setup
void DXImage::initClass(bool skip_analyze_alpha /* = false */)
{
    sSkipAnalyzeAlpha = skip_analyze_alpha;
}

// [LL] frame time for the bind statistics
void DXImage::updateStats(F32 current_time)
{
    sLastFrameTime = current_time;
}

// [LL] unbinds every texture unit
void DXImage::destroyDX()
{
    for (S32 stage = 0; stage < gDXDeviceInfo.mNumTextureImageUnits; stage++)
    {
        gDX.getTexUnit(stage)->unbind(DXTexUnit::TT_TEXTURE);
    }
}

// [S24] hands out counter values
void DXImage::generateTextures(S32 numTextures, U32 *textures)
{
    // only an opaque unique key is needed; a repeated value would alias textures
    static U32 s_next_name = 1;
    for (S32 i = 0; i < numTextures; ++i)
    {
        textures[i] = s_next_name++;
    }
}

// [LL] marks as bound this frame
void DXImage::forceUpdateBindStats(void) const
{
    mLastBindTime = sLastFrameTime;
}

// [LL] counts a bind; true on the first one this frame (DXTexUnit.cpp)
bool DXImage::updateBindStats() const
{
    if (mTexName != 0)
    {
        sBindCount++;
        if (mLastBindTime != sLastFrameTime)
        {
            // first use this frame
            sUniqueCount++;
            mLastBindTime = sLastFrameTime;

            return true ;
        }
    }
    return false ;
}

// [LL] seconds since the last bind
F32 DXImage::getTimePassedSinceLastBound()
{
    return sLastFrameTime - mLastBindTime ;
}

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

// [LL] empty
DXImage::DXImage(bool usemipmaps/* = true*/, bool allow_compression/* = true*/)
{
    init(usemipmaps, allow_compression);
    setSize(0, 0, 0);
}

// [LL] sized
DXImage::DXImage(U32 width, U32 height, U8 components, bool usemipmaps/* = true*/, bool allow_compression/* = true*/)
{
    llassert( components <= 4 );
    init(usemipmaps, allow_compression);
    setSize(width, height, components);
}

// [LL] built from a raw image
DXImage::DXImage(const LLImageRaw* imageraw, bool usemipmaps/* = true*/, bool allow_compression/* = true*/)
{
    init(usemipmaps, allow_compression);
    setSize(0, 0, 0);

    createGLTexture(0, imageraw);
}

// [LL] nothing is released once the device info is shut down
DXImage::~DXImage()
{
    if (gDXDeviceInfo.mInited)
    {
        DXImage::cleanup();
    }
}

// [LL] member defaults
void DXImage::init(bool usemipmaps, bool allow_compression)
{
    // same order as declared in DXImage.h, so a missed member stands out
    mTextureMemory = S64Bytes(0);
    mLastBindTime = 0.f;

    mPickMask.clear();
    mPickMaskWidth = 0;
    mPickMaskHeight = 0;
    mUseMipMaps = usemipmaps;
    mHasExplicitFormat = false;

    mIsMask = false;
    mNeedsAlphaAndPickMask = true ;

    mGLTextureCreated = false ;
    mTexName = 0;
    mWidth = 0;
    mHeight = 0;
    mCurrentDiscardLevel = -1;

    mAllowCompression = allow_compression;

    mBindTarget = DXTexUnit::TT_TEXTURE;
    mHasMipMaps = false;

    mComponents = 0;
    mMaxDiscardLevel = MAX_DISCARD_LEVEL;

    mAddressMode = DXTexUnit::TAM_WRAP;
    mFilterOption = DXTexUnit::TFO_ANISOTROPIC;

    mSourceFormat = DXPixelFormat::Auto;
}

// [LL] releases the texture and pick mask
void DXImage::cleanup()
{
    if (!gDXDeviceInfo.mIsDisabled)
    {
        destroyGLTexture();
    }
    clearAlphaResults();
}

// +--------------------------------------------------------------------------+
// | SIZE, FORMAT AND DEBUG                                                   |
// +--------------------------------------------------------------------------+

// [LL] negative sizes fail
static bool check_power_of_two(S32 dim)
{
    if(dim < 0)
    {
        return false ;
    }
    if(!dim) // 0 counts as a power of two
    {
        return true ;
    }
    return !(dim & (dim - 1)) ;
}

// [LL] both sides a power of two, or zero
bool DXImage::checkSize(S32 width, S32 height)
{
    return check_power_of_two(width) && check_power_of_two(height);
}

// [LL] rejects non power of two; discard levels stop when a side reaches 1
bool DXImage::setSize(S32 width, S32 height, S32 ncomponents, S32 discard_level)
{
    if (width != mWidth || height != mHeight || ncomponents != mComponents)
    {
        if (!checkSize(width, height))
        {
            LL_WARNS() << llformat("Texture has non power of two dimension: %dx%d",width,height) << LL_ENDL;
            return false;
        }

        mWidth = width;
        mHeight = height;
        mComponents = ncomponents;
        if (ncomponents > 0)
        {
            mMaxDiscardLevel = 0;
            while (width > 1 && height > 1 && mMaxDiscardLevel < MAX_DISCARD_LEVEL)
            {
                mMaxDiscardLevel++;
                width >>= 1;
                height >>= 1;
            }

            if(discard_level > 0)
            {
                mMaxDiscardLevel = llmax(mMaxDiscardLevel, (S8)discard_level);
            }
        }
        else
        {
            mMaxDiscardLevel = MAX_DISCARD_LEVEL;
        }
    }

    return true;
}

// [LL] logs the image state
// [S24] dump() removed: it only fed LL_INFOS, which is compiled out.

// [LL] overrides the format derived from the component count
void DXImage::setExplicitFormat(DXPixelFormat source_format)
{
    // call before creating the texture; the caller matches format to component count
    mHasExplicitFormat = true;
    mSourceFormat = source_format;
}

// [LL] 1 to 4 components; anything else is fatal
void DXImage::setImplicitFormatFromComponents()
{
    if (mHasExplicitFormat)
    {
        return;
    }

    switch (mComponents)
    {
    case 1:
        mSourceFormat = DXPixelFormat::Luminance8;
        break;
    case 2:
        mSourceFormat = DXPixelFormat::LuminanceAlpha8;
        break;
    case 3:
        mSourceFormat = DXPixelFormat::RGB8;
        break;
    case 4:
        mSourceFormat = DXPixelFormat::RGBA8;
        break;
    default:
        LL_ERRS() << "Bad number of components for texture: " << (U32)getComponents() << LL_ENDL;
    }
}

// +--------------------------------------------------------------------------+
// | CREATION AND UPLOAD                                                      |
// +--------------------------------------------------------------------------+

// [S24] reserves a name only
bool DXImage::createGLTexture()
{
    if (gDXDeviceInfo.mIsDisabled)
    {
        LL_WARNS() << "Trying to create a texture while GL is disabled!" << LL_ENDL;
        return false;
    }

    mGLTextureCreated = false ; // not saved when the device goes

    // no storage until a create or update supplies size and data
    mTexName = 1; // non-zero marker, not a handle
    return true;
}

// [LL] checks the raw image, sets size and format, then uploads its bytes
bool DXImage::createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename/*=0*/, bool to_create, bool defer_copy, U32* tex_name)
{
    if (!imageraw || imageraw->isBufferInvalid())
    {
        LL_WARNS() << "Trying to create a texture from invalid image data" << LL_ENDL;
        mGLTextureCreated = false;
        return false;
    }

    if (discard_level < 0)
    {
        llassert(mCurrentDiscardLevel >= 0);
        discard_level = mCurrentDiscardLevel;
    }
    discard_level = llmin(discard_level, MAX_DISCARD_LEVEL);

    // full size = raw size * 2^discard_level
    S32 raw_w = imageraw->getWidth() ;
    S32 raw_h = imageraw->getHeight() ;

    S32 w = raw_w << discard_level;
    S32 h = raw_h << discard_level;

    if (!setSize(w, h, imageraw->getComponents(), discard_level))
    {
        LL_WARNS() << "Trying to create a texture with incorrect dimensions!" << LL_ENDL;
        mGLTextureCreated = false;
        return false;
    }

    if (mHasExplicitFormat && isExplicitFormatMismatched())
    {
        LL_WARNS()  << "Incorrect format: " << S32(mSourceFormat) << " components: " << (U32)mComponents <<  LL_ENDL;
        mHasExplicitFormat = false;
    }

    setImplicitFormatFromComponents();

    if(!to_create) // record the level, create nothing
    {
        destroyGLTexture();
        mCurrentDiscardLevel = discard_level;
        mLastBindTime = sLastFrameTime;
        mGLTextureCreated = false;
        return true ;
    }

    const U8* rawdata = imageraw->getData();
    return createGLTexture(discard_level, rawdata, false, usename, defer_copy, tex_name);
}

// [S24] uploads via setImage(); defer_copy allocates without data; usename is unused.
// mTexName becomes a non-zero marker so callers see the texture as created.
bool DXImage::createGLTexture(S32 discard_level, const U8* data_in, bool data_hasmips, S32 usename, bool defer_copy, U32* tex_name)
{
    if (defer_copy)
    {
        data_in = nullptr;
    }

    if (discard_level < 0)
    {
        discard_level = llmax((S32)mCurrentDiscardLevel, 0);
    }
    discard_level = llclamp(discard_level, 0, (S32)mMaxDiscardLevel);
    discard_level = llmin(discard_level, MAX_DISCARD_LEVEL);
    mCurrentDiscardLevel = discard_level;

    bool success = setImage(data_in, data_hasmips);
    mGLTextureCreated = success;
    mTexName = success ? 1 : 0;

    // footprint, and the fallback VRAM total
    if (success)
    {
        mTextureMemory = (S64Bytes)getMipBytes(mCurrentDiscardLevel);
        DXImageMemory::allocDXTextureBytes(this, mTextureMemory.value());
        // counts as used now, so it cannot expire before its first bind
        mLastBindTime = sLastFrameTime;
    }
    else
    {
        // [S24] the create released the old resource: drop its accounting and level too
        mTextureMemory = (S64Bytes)0;
        DXImageMemory::freeDXTextureBytes(this);
        mCurrentDiscardLevel = -1;
    }

    if (tex_name != nullptr)
    {
        *tex_name = mTexName;
    }
    return success;
}

// [S24] creates mDXTexture from data_in or from the async slot
bool DXImage::setImage(const U8* data_in, bool data_hasmips /* = false */, S32 usename /* = 0 */)
{
    // data_in may be null: streaming creates the texture before its pixels arrive.
    // data_in points at the current discard level; any pre-baked mips after it are unread.
    bool dx_success = false;
    {
        // Use the async job's work if it is done and the size still matches; otherwise build
        // inline. Moving the pointer out consumes the slot exactly once.
        std::shared_ptr<DXAsyncBuildSlot> slot = std::move(mAsyncRepackSlot);

        if (slot && slot->built.exchange(false) &&
            slot->width == getWidth() && slot->height == getHeight())
        {
            // finished resource: adopt it and null the slot's pointers so it does not Release() them
            mDXTexture.adopt(slot->texture, slot->srv, slot->generateMips);
            slot->texture = nullptr;
            slot->srv = nullptr;
            dx_success = true;
        }
        else if (slot && slot->ready.exchange(false) &&
                 slot->width == getWidth() && slot->height == getHeight())
        {
            // repacked RGBA8 bytes
            dx_success = mDXTexture.create(slot->rgba8.data(), getWidth(), getHeight(), 4, mUseMipMaps, false, false);
        }
        else
        {
            dx_success = mDXTexture.create(data_in, getWidth(), getHeight(), mComponents, mUseMipMaps, isAlphaOnlyFormat(), isBGRAFormat());
        }
        if (!dx_success)
        {
            LL_WARNS("Texture") << "DXImage::setImage: DXTexture::create failed" << LL_ENDL;
        }
    }

    updatePickMask(dx_success ? data_in : nullptr);
    analyzeAlpha(dx_success ? data_in : nullptr);

    // bumped on failure too: a pending BC7 job's source pixels are stale either way
    ++mDXUploadGeneration;

    return dx_success;
}

// +--------------------------------------------------------------------------+
// | ASYNC BUILD                                                              |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] RGBA8 mip chain from mip0 down to 1x1 (mips[0] is mip0), as D3D11's auto chain would.
    // Here rather than DXTexture.cpp: llimage.h there clashes with <d3d11.h>'s windows.h ordering.
    // generateMip() needs an exact 2x source (it reads past the buffer otherwise).
    void buildMipChain(const U8* mip0, int width, int height, std::vector<std::vector<uint8_t>>& mips)
    {
        mips.clear();
        mips.emplace_back(mip0, mip0 + (size_t)width * height * 4);

        int w = width, h = height;
        const U8* curPtr = mips.back().data();

        // the iteration cap only guards against bad input
        for (int i = 0; i < 16 && !(w <= 1 && h <= 1); ++i)
        {
            const int nw = std::max(1, w / 2);
            const int nh = std::max(1, h / 2);
            std::vector<uint8_t> next((size_t)nw * nh * 4);

            if (w == nw * 2 && h == nh * 2)
            {
                LLImageBase::generateMip(curPtr, next.data(), nw, nh, 4);
            }
            else
            {
                // not exactly 2x: nearest neighbour
                for (int y = 0; y < nh; ++y)
                {
                    int sy = std::min(h - 1, y * h / nh);
                    for (int x = 0; x < nw; ++x)
                    {
                        int sx = std::min(w - 1, x * w / nw);
                        const U8* s = curPtr + ((size_t)sy * w + sx) * 4;
                        uint8_t* d = next.data() + ((size_t)y * nw + x) * 4;
                        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                    }
                }
            }

            mips.push_back(std::move(next));
            curPtr = mips.back().data();
            w = nw; h = nh;
        }
    }
}

// [S24] queues the repack and off-thread build on "DXPool"
void DXImage::scheduleAsyncBuild(LLImageRaw* raw)
{
    if (!raw || !sAsyncRepackEnabled)
    {
        return;
    }

    const S32 components = raw->getComponents();
    const bool bgra = isBGRAFormat();
    const bool mipped = (mUseMipMaps != 0);

    LL::WorkQueue::ptr_t queue = LL::WorkQueue::getInstance("DXPool");
    if (!queue)
    {
        return;
    }

    const S32 width = raw->getWidth();
    const S32 height = raw->getHeight();
    const bool alpha_only = isAlphaOnlyFormat();

    // copy the pixels here: the worker must own them and never touch an LLPointer<LLImageRaw>
    // or LLPointer<DXImage> (LLRefCount is not thread-safe; that corrupted the heap)
    std::vector<U8> src(raw->getData(), raw->getData() + (size_t)width * height * components);

    auto slot = std::make_shared<DXAsyncBuildSlot>();
    mAsyncRepackSlot = slot; // an older slot is orphaned; its destructor cleans up

    queue->post([slot, src = std::move(src), width, height, components, alpha_only, bgra, mipped]() mutable
    {
        std::vector<U8> rgba8;
        if (components == 4 && !bgra)
        {
            rgba8 = std::move(src); // already RGBA
        }
        else if (!DXTexture::repackToRGBA8(src.data(), width, height, components, rgba8, alpha_only, bgra, false))
        {
            return; // slot stays empty, setImage() builds inline
        }

        // whole build off-thread: device calls only, no context calls (the device is not
        // single-threaded)
        std::vector<std::vector<U8>> mip_chain;
        if (mipped)
        {
            buildMipChain(rgba8.data(), width, height, mip_chain);
        }
        else
        {
            // copy: rgba8 is still needed if the build fails
            mip_chain.push_back(rgba8);
        }

        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (DXTexture::buildOffThread(mip_chain, width, height, &tex, &srv))
        {
            slot->texture = tex;
            slot->srv = srv;
            slot->width = width;
            slot->height = height;
            slot->generateMips = mipped;
            slot->built = true;
            return;
        }
        // build failed: publish the repacked bytes instead

        slot->rgba8 = std::move(rgba8);
        slot->width = width;
        slot->height = height;
        slot->ready = true;
    });
}

// +--------------------------------------------------------------------------+
// | PARTIAL AND STREAMING UPDATES                                            |
// +--------------------------------------------------------------------------+

// [S24] writes a rectangle of a data_width source into the texture; force_fast_update is unused.
// [LL] argument checks: out of range is fatal. A failed update only warns.
bool DXImage::setSubImage(const U8* datap, S32 data_width, S32 data_height, S32 x_pos, S32 y_pos, S32 width, S32 height, bool force_fast_update /* = false */, U32 use_name)
{
    if (!width || !height)
    {
        return true;
    }
    U32 tex_name = use_name != 0 ? use_name : mTexName;
    if (0 == tex_name)
    {
        return false;
    }
    if (datap == NULL)
    {
        return false;
    }

    // never route a full-extent write to setImage(): it recreates the texture, which would
    // rebuild the font atlas on every new glyph
    if (mUseMipMaps)
    {
        LL_ERRS() << "setSubImage called with mipmapped image (not supported)" << LL_ENDL;
    }
    llassert_always(mCurrentDiscardLevel == 0);
    llassert_always(x_pos >= 0 && y_pos >= 0);

    if (((x_pos + width) > getWidth()) ||
        (y_pos + height) > getHeight())
    {
        LL_ERRS() << "Subimage not wholly in target image!"
               << " x_pos " << x_pos
               << " y_pos " << y_pos
               << " width " << width
               << " height " << height
               << " getWidth() " << getWidth()
               << " getHeight() " << getHeight()
               << LL_ENDL;
    }

    if ((x_pos + width) > data_width ||
        (y_pos + height) > data_height)
    {
        LL_ERRS() << "Subimage not wholly in source image!"
               << " x_pos " << x_pos
               << " y_pos " << y_pos
               << " width " << width
               << " height " << height
               << " source_width " << data_width
               << " source_height " << data_height
               << LL_ENDL;
    }

    // per-repaint path for web media, so the BGRA flag matters here too
    if (!mDXTexture.updateSubImage(datap, data_width, x_pos, y_pos, width, height, mComponents, isAlphaOnlyFormat(), isBGRAFormat()))
    {
        LL_WARNS("Texture") << "DXImage::setSubImage: DXTexture::updateSubImage failed" << LL_ENDL;
    }
    clearAlphaResults();
    ++mDXUploadGeneration; // [S24] pixels changed
    mGLTextureCreated = true;
    return true;
}

// [LL] from a raw image
bool DXImage::setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, bool force_fast_update /* = false */, U32 use_name)
{
    return setSubImage(imageraw->getData(), imageraw->getWidth(), imageraw->getHeight(), x_pos, y_pos, width, height, force_fast_update, use_name);
}

// [S24] copies from the bound render target
bool DXImage::setSubImageFromFrameBuffer(S32 fb_x, S32 fb_y, S32 x_pos, S32 y_pos, S32 width, S32 height)
{
    // for dynamic textures and the PBR terrain paint map
    if (!mDXTexture.copySubImageFromFrameBuffer(fb_x, fb_y, x_pos, y_pos, width, height))
    {
        return false;
    }
    clearAlphaResults();
    ++mDXUploadGeneration; // [S24] pixels changed
    mGLTextureCreated = true;
    return true;
}

// [S24] creates a DYNAMIC usage texture with its first contents
bool DXImage::createDynamicGLTexture(const LLImageRaw* imageraw)
{
    if (!imageraw || imageraw->isBufferInvalid())
    {
        LL_WARNS() << "Trying to create a dynamic texture from invalid image data" << LL_ENDL;
        mGLTextureCreated = false;
        return false;
    }

    S32 w = imageraw->getWidth();
    S32 h = imageraw->getHeight();

    // dynamic textures are always discard level 0
    if (!setSize(w, h, imageraw->getComponents(), 0))
    {
        LL_WARNS() << "Trying to create a dynamic texture with incorrect dimensions!" << LL_ENDL;
        mGLTextureCreated = false;
        return false;
    }

    if (mHasExplicitFormat && isExplicitFormatMismatched())
    {
        LL_WARNS() << "Incorrect format: " << S32(mSourceFormat) << " components: " << (U32)mComponents << LL_ENDL;
        mHasExplicitFormat = false;
    }

    setImplicitFormatFromComponents();

    mCurrentDiscardLevel = 0;

    bool success = mDXTexture.createDynamic(imageraw->getData(), w, h, mComponents, isAlphaOnlyFormat(), isBGRAFormat(), false, mUseMipMaps);
    mGLTextureCreated = success;
    mTexName = success ? 1 : 0;

    if (success)
    {
        mTextureMemory = (S64Bytes)getMipBytes(mCurrentDiscardLevel);
        DXImageMemory::allocDXTextureBytes(this, mTextureMemory.value());
        // counts as used now, so it cannot expire before its first bind
        mLastBindTime = sLastFrameTime;
    }
    else
    {
        // [S24] the create released the old resource: drop its accounting and level too
        mTextureMemory = (S64Bytes)0;
        DXImageMemory::freeDXTextureBytes(this);
        mCurrentDiscardLevel = -1;
    }

    clearAlphaResults();
    ++mDXUploadGeneration; // [S24] pixels changed, or gone
    return success;
}

// [S24] rewrites the whole dynamic texture
bool DXImage::updateDynamic(const U8* datap, S32 data_width, S32 data_height)
{
    if (!datap || data_width <= 0 || data_height <= 0)
    {
        return false;
    }

    if (!mDXTexture.updateDynamic(datap, data_width, data_height, mComponents, isAlphaOnlyFormat(), isBGRAFormat()))
    {
        LL_WARNS("Texture") << "DXImage::updateDynamic: DXTexture::updateDynamic failed" << LL_ENDL;
        return false;
    }
    clearAlphaResults();
    ++mDXUploadGeneration; // [S24] pixels changed
    mGLTextureCreated = true;
    return true;
}

// +--------------------------------------------------------------------------+
// | READBACK AND RELEASE                                                     |
// +--------------------------------------------------------------------------+

// [S24] GPU read-back of the current discard level into imageraw
bool DXImage::readBackRaw(S32 discard_level, LLImageRaw* imageraw, bool compressed_ok) const
{
    if (discard_level < 0)
    {
        discard_level = mCurrentDiscardLevel;
    }

    // DXTexture keeps no separate discard levels
    if (discard_level != mCurrentDiscardLevel)
    {
        return false;
    }

    ID3D11Texture2D* dx_tex = mDXTexture.getTexture();
    if (!dx_tex)
    {
        return false;
    }

    // readPixels() assumes RGBA8: reading a BC7 resource that way runs out of bounds
    if (mDXTexture.isCompressedFormat())
    {
        return false;
    }

    S32 dx_width = getWidth(discard_level);
    S32 dx_height = getHeight(discard_level);
    S32 dx_ncomponents = getComponents();
    if (dx_ncomponents == 0 || dx_width <= 0 || dx_height <= 0)
    {
        return false;
    }

    LLImageDataLock dx_lock(imageraw);
    if (!imageraw->allocateDataSize(dx_width, dx_height, dx_ncomponents))
    {
        return false;
    }

    // the GPU copy is always RGBA8: read that, then keep the image's own components
    std::vector<uint8_t> rgba((size_t)dx_width * dx_height * 4);
    if (!DXReadback::readPixels(dx_tex, 0, 0, dx_width, dx_height, 4, rgba.data()))
    {
        return false;
    }

    U8* dx_dst = imageraw->getData();
    for (S32 i = 0; i < dx_width * dx_height; ++i)
    {
        const uint8_t* src = &rgba[(size_t)i * 4];
        U8* d = dx_dst + (size_t)i * dx_ncomponents;
        switch (dx_ncomponents)
        {
        case 1: d[0] = src[0]; break;
        case 2: d[0] = src[0]; d[1] = src[3]; break;
        case 3: d[0] = src[0]; d[1] = src[1]; d[2] = src[2]; break;
        case 4: d[0] = src[0]; d[1] = src[1]; d[2] = src[2]; d[3] = src[3]; break;
        default: return false;
        }
    }

    return true;
}

// [LL] no-op without a name; also drops the VRAM accounting
void DXImage::destroyGLTexture()
{
    if (mTexName != 0)
    {
        if(mTextureMemory != S64Bytes(0))
        {
            mTextureMemory = (S64Bytes)0;
        }

        DXImageMemory::freeDXTextureBytes(this);
        mDXTexture.destroy();
        mCurrentDiscardLevel = -1 ; //invalidate mCurrentDiscardLevel.
        mTexName = 0;
        mGLTextureCreated = false ;
        ++mDXUploadGeneration; // [S24] a pending BC7 result belongs to the old texture
    }
}

// [LL] resets the discard level even without a texture (sculpt textures)
void DXImage::forceToInvalidateGLTexture()
{
    if (mTexName != 0)
    {
        destroyGLTexture();
    }
    else
    {
        mCurrentDiscardLevel = -1 ; //invalidate mCurrentDiscardLevel.
    }
}

// +--------------------------------------------------------------------------+
// | QUERIES                                                                  |
// +--------------------------------------------------------------------------+

// mCurrentDiscardLevel is -1 until created and a negative shift is undefined,
// so the size functions clamp it to 0.
// [LL] height and width at a discard level, at least 1
S32 DXImage::getHeight(S32 discard_level) const
{
    if (discard_level < 0)
    {
        discard_level = llmax((S32)mCurrentDiscardLevel, 0);
    }
    S32 height = mHeight >> discard_level;
    if (height < 1) height = 1;
    return height;
}

// [LL] as getHeight()
S32 DXImage::getWidth(S32 discard_level) const
{
    if (discard_level < 0)
    {
        discard_level = llmax((S32)mCurrentDiscardLevel, 0);
    }
    S32 width = mWidth >> discard_level;
    if (width < 1) width = 1;
    return width;
}

// [S24] resident bytes at a discard level
S64 DXImage::getMipBytes(S32 discard_level) const
{
    if (discard_level < 0)
    {
        discard_level = llmax((S32)mCurrentDiscardLevel, 0);
    }
    S32 w = mWidth>>discard_level;
    S32 h = mHeight>>discard_level;
    // the GPU copy is 4 bytes per texel whatever the source. A background BC7 upgrade leaves
    // mSourceFormat alone, so ask the resource: 16 bytes per block.
    if (isGpuResourceCompressed())
    {
        // [S24] the whole chain, as DXBC7UploadManager builds it (halving, floor 4)
        S32 mw = llmax(w, 1), mh = llmax(h, 1);
        S64 res = 0;
        for (;;)
        {
            res += (S64)((mw + 3) / 4) * ((mh + 3) / 4) * 16;
            if (mw <= 4 && mh <= 4)
            {
                break;
            }
            mw = llmax(4, mw / 2);
            mh = llmax(4, mh / 2);
        }
        return res;
    }

    S64 res = (S64)w * h * 4;
    if (mUseMipMaps)
    {
        while (w > 1 && h > 1)
        {
            w >>= 1; if (w == 0) w = 1;
            h >>= 1; if (h == 0) h = 1;
            res += (S64)w * h * 4;
        }
    }
    return res;
}

// [LL] bound within MIN_TEXTURE_LIFETIME
bool DXImage::getBoundRecently() const
{
    return (bool)(sLastFrameTime - mLastBindTime < MIN_TEXTURE_LIFETIME);
}

// +--------------------------------------------------------------------------+
// | SAMPLING AND ALPHA MASK                                                  |
// +--------------------------------------------------------------------------+

// [LL] true where analyzeAlpha() judged the pixels a cut-out
bool DXImage::getIsAlphaMask() const
{
    llassert_always(!sSkipAnalyzeAlpha);
    return mIsMask;
}

// [LL] bind target
void DXImage::setTarget(const DXTexUnit::eTextureType bind_target)
{
    mBindTarget = bind_target;
}

// [LL] stored only; bindFast() builds the sampler from it
void DXImage::setAddressMode(DXTexUnit::eTextureAddressMode mode)
{
    if (mAddressMode != mode)
    {
        mAddressMode = mode;
    }
}

// [LL] stored only; bindFast() builds the sampler from it
void DXImage::setFilteringOption(DXTexUnit::eTextureFilterOptions option)
{
    if (mFilterOption != option)
    {
        mFilterOption = option;
    }
}

// [LL] no mask or analysis for this image when off
void DXImage::setNeedsAlphaAndPickMask(bool need_mask)
{
    mNeedsAlphaAndPickMask = need_mask;
    if (!need_mask)
    {
        clearAlphaResults();
    }
}

// [S24] drops the results derived from the pixels
void DXImage::clearAlphaResults()
{
    mPickMask.clear();
    mPickMask.shrink_to_fit();
    mPickMaskWidth = mPickMaskHeight = 0;
    mIsMask = false;
}

namespace
{
    // [LL] llimagegl.cpp analyzeAlphaData. Leaves early: the counts only grow
    bool isMaskAlpha(const U8* alpha, S32 w, S32 h, S32 stride)
    {
        // [S24] odd sizes take the single-sample path: the 2x2 walk would read past the buffer
        const bool quads = w >= 2 && h >= 2 && !(w & 1) && !(h & 1);
        const U64 length = (U64)w * h * (quads ? 2 : 1);
        const U64 limit = length / 48;
        U64 total = 0;
        U64 sample[16] = {};
        auto midrange = [&sample]() { U64 n = 0; for (S32 i = 2; i < 13; ++i) n += sample[i]; return n; };

        if (quads)
        {
            const size_t row = (size_t)w * stride;
            for (S32 y = 0; y < h; y += 2)
            {
                const U8* p = alpha + (size_t)y * row;
                for (S32 x = 0; x < w; x += 2, p += 2 * stride)
                {
                    const U32 s1 = p[0], s2 = p[row], s3 = p[stride], s4 = p[row + stride];
                    const U32 sum = s1 + s2 + s3 + s4;
                    total += 2 * sum;
                    ++sample[s1 / 16]; ++sample[s2 / 16]; ++sample[s3 / 16]; ++sample[s4 / 16];
                    sample[sum / 64] += 4;
                }
                if (midrange() > limit)
                {
                    return false;
                }
            }
        }
        else
        {
            for (U64 i = 0; i < length; ++i)
            {
                const U32 s = alpha[i * stride];
                total += s;
                ++sample[s / 16];
            }
        }

        U64 lower = 0, upper = 0;
        for (S32 i = 0; i < 8; ++i)  lower += sample[i];
        for (S32 i = 8; i < 16; ++i) upper += sample[i];
        return !(midrange() > limit ||
                 (lower == length && total != 0) ||
                 (upper == length && total != 255 * length));
    }
}

// [S24] luminance uploads with alpha 255, so 1 component counts only for Alpha8
void DXImage::analyzeAlpha(const U8* data)
{
    mIsMask = false;
    if (!data || !mNeedsAlphaAndPickMask || sSkipAnalyzeAlpha)
    {
        return;
    }
    if (mComponents == 4 || mComponents == 2 || (mComponents == 1 && isAlphaOnlyFormat()))
    {
        mIsMask = isMaskAlpha(data + mComponents - 1, getWidth(), getHeight(), mComponents);
    }
}

// [LL] llimagegl.cpp updatePickMask: 1 bit per 2x2 texels, set where alpha > 32
void DXImage::updatePickMask(const U8* data)
{
    clearAlphaResults();
    if (!data || !mNeedsAlphaAndPickMask || mComponents != 4 || isBGRAFormat())
    {
        return;
    }

    const S32 w = getWidth(), h = getHeight();
    const U32 pw = w / 2 + 1, ph = h / 2 + 1;
    std::vector<U8> bits((pw * ph + 7) / 8, 0);
    U32 bit = 0;
    bool any_clear = false;
    for (S32 y = 0; y < h; y += 2)
    {
        for (S32 x = 0; x < w; x += 2, ++bit)
        {
            if (data[((size_t)y * w + x) * 4 + 3] > 32)
            {
                bits[bit / 8] |= (U8)(1 << (bit % 8));
            }
            else
            {
                any_clear = true;
            }
        }
    }
    if (!any_clear)
    {
        return; // fully pickable, store nothing
    }
    mPickMask = std::move(bits);
    mPickMaskWidth = (U16)(pw - 1);
    mPickMaskHeight = (U16)(ph - 1);
}

// [LL] true where the mask is set, or if there is no mask
bool DXImage::getMask(const LLVector2 &tc)
{
    bool res = true;

    if (sPickMaskEnabled && !mPickMask.empty())
    {
        F32 u,v;
        if (LL_LIKELY(tc.isFinite()))
        {
            u = tc.mV[0] - floorf(tc.mV[0]);
            v = tc.mV[1] - floorf(tc.mV[1]);
        }
        else
        {
            LL_WARNS_ONCE("render") << "Ugh, non-finite u/v in mask pick" << LL_ENDL;
            u = v = 0.f;
        }

        if (LL_UNLIKELY(u < 0.f || u > 1.f ||
                v < 0.f || v > 1.f))
        {
            LL_WARNS_ONCE("render") << "Ugh, u/v out of range in image mask pick" << LL_ENDL;
            u = v = 0.f;
        }

        S32 x = llfloor(u * mPickMaskWidth);
        S32 y = llfloor(v * mPickMaskHeight);

        if (LL_UNLIKELY(x > mPickMaskWidth))
        {
            LL_WARNS_ONCE("render") << "Ooh, width overrun on pick mask read, that coulda been bad." << LL_ENDL;
            x = llmax((U16)0, mPickMaskWidth);
        }
        if (LL_UNLIKELY(y > mPickMaskHeight))
        {
            LL_WARNS_ONCE("render") << "Ooh, height overrun on pick mask read, that woulda been bad." << LL_ENDL;
            y = llmax((U16)0, mPickMaskHeight);
        }

        S32 idx = y*mPickMaskWidth+x;
        S32 offset = idx%8;

        res = (mPickMask[idx/8] & (1 << offset)) != 0;
    }

    return res;
}

// +--------------------------------------------------------------------------+
// | DOWNSCALE                                                                |
// +--------------------------------------------------------------------------+

// [S24] drops top mips under VRAM pressure
bool DXImage::scaleDown(S32 desired_discard)
{
    // GPU-to-GPU mip copy; relies on the full mip chain LOD textures have
    if (mSourceFormat == DXPixelFormat::Auto) // not initialized
    {
        return false;
    }

    desired_discard = llmin(desired_discard, mMaxDiscardLevel);

    if (desired_discard <= mCurrentDiscardLevel)
    {
        return false;
    }

    S32 mip = desired_discard - mCurrentDiscardLevel;
    S32 desired_width = getWidth(desired_discard);
    S32 desired_height = getHeight(desired_discard);

    if (!mDXTexture.scaleDown(mip, desired_width, desired_height))
    {
        return false;
    }

    mCurrentDiscardLevel = desired_discard;
    mTextureMemory = (S64Bytes)getMipBytes(mCurrentDiscardLevel);
    DXImageMemory::allocDXTextureBytes(this, mTextureMemory.value());

    return true;
}
