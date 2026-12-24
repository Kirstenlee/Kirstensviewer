/**
 * @file DXImage.h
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
 * Portions of this file derive from llimagegl.h of the Second Life Viewer and remain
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
// | DXImage.h - an image and the D3D11 texture that holds it                 |
// |                                                                          |
// | Tags:     [LL]  Linden logic or structure retained                       |
// |           [S24] S24-written, incl. DX versions of Linden functions       |
// |                                                                          |
// | Sections: MEMORY ACCOUNTING | ASYNC BUILD | CLASS (GLOBAL SERVICES |     |
// |           LIFETIME | SIZE, FORMAT AND DEBUG | CREATION AND UPLOAD |      |
// |           ASYNC BUILD | PARTIAL AND STREAMING UPDATES | READBACK AND     |
// |           RELEASE | QUERIES | BACKGROUND COMPRESSION | SAMPLING AND      |
// |           ALPHA MASK | REINITIALISE AND DOWNSCALE | INTERNALS | STATE)   |
// +--------------------------------------------------------------------------+

#ifndef DXIMAGE_H
#define DXIMAGE_H

#include "llimage.h"

#include "DXTypes.h"
#include "llpointer.h"
#include "llrefcount.h"
#include "v2math.h"
#include "llunits.h"
#include "llthreadsafequeue.h"
#include "DXRender.h"
#include "threadpool.h"
#include <atomic>
#include <memory>
#include "workqueue.h"
#include <unordered_set>

#include "DXTexture.h"

// +--------------------------------------------------------------------------+
// | MEMORY ACCOUNTING                                                        |
// +--------------------------------------------------------------------------+
// [S24] VRAM bytes per owning DXImage (mTexName is a shared value, not a key)
namespace DXImageMemory
{
    void allocDXTextureBytes(const void* key, U64 size);
    void freeDXTextureBytes(const void* key);
}

// +--------------------------------------------------------------------------+
// | ASYNC BUILD - worker to main thread hand-off                             |
// +--------------------------------------------------------------------------+
// [S24] filled by scheduleAsyncBuild()'s job, consumed by setImage(). A job publishes one of:
//   ready + rgba8           repacked pixels, uploaded on the main thread
//   built + texture + srv   a finished resource to adopt
// Plain struct with raw COM pointers: AddRef()/Release() are thread-safe, LLRefCount is not.
struct DXAsyncBuildSlot
{
    std::atomic<bool> ready{false};
    std::vector<U8> rgba8;
    S32 width = 0;
    S32 height = 0;

    std::atomic<bool> built{false};
    ID3D11Texture2D* texture = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    bool generateMips = false; // for DXTexture::adopt()

    // [S24] releases a built resource that was never adopted; setImage() nulls both after adopt()
    ~DXAsyncBuildSlot()
    {
        if (srv) srv->Release();
        if (texture) texture->Release();
    }
};

// +--------------------------------------------------------------------------+
// | CLASS - DXImage                                                          |
// +--------------------------------------------------------------------------+
// [LL] reference counted image and its texture. [S24] the count is atomic.
class DXImage : public LLThreadSafeRefCount
{
    friend class DXTexUnit;
public:
    // +----------------------------------------------------------------------+
    // | GLOBAL SERVICES - statistics, names, unbind                          |
    // +----------------------------------------------------------------------+
    // [LL] estimate of texture VRAM in bytes
    static U64 getTextureBytesAllocated();

    // [S24] unique non-zero texture names
    static void generateTextures(S32 numTextures, U32 *textures);

    // [LL] per-frame bind statistics
    bool updateBindStats() const ;
    F32 getTimePassedSinceLastBound();
    void forceUpdateBindStats(void) const;

    // [LL] call once per frame
    static void updateStats(F32 current_time);

    // [LL] unbinds every texture unit
    static void destroyDX();

    // [LL] both sides a power of two (or zero)
    static bool checkSize(S32 width, S32 height);

public:

    // +----------------------------------------------------------------------+
    // | LIFETIME                                                             |
    // +----------------------------------------------------------------------+
    // [LL] empty, sized, or built from a raw image
    DXImage(bool usemipmaps = true, bool allow_compression = true);
    DXImage(U32 width, U32 height, U8 components, bool usemipmaps = true, bool allow_compression = true);
    DXImage(const LLImageRaw* imageraw, bool usemipmaps = true, bool allow_compression = true);

protected:
    // [LL] releases only while the device info is live
    virtual ~DXImage();

    // +----------------------------------------------------------------------+
    // | SIZE, FORMAT AND DEBUG                                               |
    // +----------------------------------------------------------------------+
    // [LL] derives mSourceFormat from mComponents unless one was set explicitly
    void setImplicitFormatFromComponents();

public:

    // [LL] logs the image state

    // [LL] stores the size and derives the discard range
    bool setSize(S32 width, S32 height, S32 ncomponents, S32 discard_level = -1);
    // [LL] false keeps the texture uncompressed
    void setAllowCompression(bool allow) { mAllowCompression = allow; }

    // +----------------------------------------------------------------------+
    // | CREATION AND UPLOAD                                                  |
    // +----------------------------------------------------------------------+
    // [S24] reserves a name only; [LL] from a raw image at discard_level; [S24] from raw bytes
    bool createGLTexture() ;
    bool createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename = 0, bool to_create = true,
        bool defer_copy = false, U32* tex_name = nullptr);
    bool createGLTexture(S32 discard_level, const U8* data, bool data_hasmips = false, S32 usename = 0, bool defer_copy = false, U32* tex_name = nullptr);

    // [S24] uploads the current discard level into mDXTexture
    bool setImage(const U8* data_in, bool data_hasmips = false, S32 usename = 0);

    // +----------------------------------------------------------------------+
    // | ASYNC BUILD                                                          |
    // +----------------------------------------------------------------------+
    // [S24] does the channel repack and, where possible, the whole D3D11 build on "DXPool" ahead of
    // setImage(). The worker gets a copy of the pixels and the slot only, never `raw` or `this`.
    // Does nothing if disabled (sAsyncRepackEnabled) or the pool is missing.
    void scheduleAsyncBuild(LLImageRaw* raw);

    // +----------------------------------------------------------------------+
    // | PARTIAL AND STREAMING UPDATES                                        |
    // +----------------------------------------------------------------------+
    // [LL] from a raw image; [S24] from raw bytes. Not for mipmapped or block-compressed textures.
    bool setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, bool force_fast_update = false, U32 use_name = 0);
    bool setSubImage(const U8* datap, S32 data_width, S32 data_height, S32 x_pos, S32 y_pos, S32 width, S32 height, bool force_fast_update = false, U32 use_name = 0);
    // [S24] copies from the bound render target
    bool setSubImageFromFrameBuffer(S32 fb_x, S32 fb_y, S32 x_pos, S32 y_pos, S32 width, S32 height);

    // [S24] pair for a texture rewritten whole every frame while being sampled (web media).
    // updateDynamic() needs a texture made by createDynamicGLTexture().
    bool createDynamicGLTexture(const LLImageRaw* imageraw);
    bool updateDynamic(const U8* datap, S32 data_width, S32 data_height);

    // +----------------------------------------------------------------------+
    // | READBACK AND RELEASE                                                 |
    // +----------------------------------------------------------------------+
    // [S24] current discard level only, uncompressed only
    bool readBackRaw(S32 discard_level, LLImageRaw* imageraw, bool compressed_ok) const;
    // [LL] releases the texture; the second also resets the discard level
    void destroyGLTexture();
    void forceToInvalidateGLTexture();

    // +----------------------------------------------------------------------+
    // | QUERIES                                                              |
    // +----------------------------------------------------------------------+
    // [LL] format and discard level access
    void setExplicitFormat(DXPixelFormat source_format);
    void setComponents(S8 ncomponents) { mComponents = ncomponents; }

    S32  getDiscardLevel() const        { return mCurrentDiscardLevel; }
    S32  getMaxDiscardLevel() const     { return mMaxDiscardLevel; }

    // [LL] override, only for local textures you fully control
    void setDiscardLevel(S32 level) { mCurrentDiscardLevel = level; }

    // [LL] size, format and use
    S32  getCurrentWidth() const { return mWidth ;}
    S32  getCurrentHeight() const { return mHeight ;}
    S32  getWidth(S32 discard_level = -1) const;
    S32  getHeight(S32 discard_level = -1) const;
    U8   getComponents() const { return mComponents; }
    // [S24] resident bytes
    S64  getMipBytes(S32 discard_level = -1) const;
    // [S24] state of the resident resource; a BC7 upgrade does not change mSourceFormat
    bool isGpuResourceCompressed() const { return mDXTexture.isValid() && mDXTexture.isCompressedFormat(); }
    // [LL] use and format
    bool getBoundRecently() const;
    bool getHasExplicitFormat() const { return mHasExplicitFormat; }
    DXPixelFormat getSourceFormat() const { return mSourceFormat; }

    // [S24] asks the resource: mTexName is not a real handle
    bool getHasGLTexture() const
    {
        return mDXTexture.isValid();
    }
    // [LL] non-zero once created
    U32 getTexName() const { return mTexName; }

    // [S24] for LLCubeMap's face copies (it is not a friend)
    ID3D11Texture2D* getDXTexturePtr() const { return mDXTexture.getTexture(); }

    // +----------------------------------------------------------------------+
    // | BACKGROUND COMPRESSION                                               |
    // +----------------------------------------------------------------------+
    // [S24] bumped by everything that writes the pixels, so a late BC7 result is discarded. Main thread only.
    U32 getDXUploadGeneration() const { return mDXUploadGeneration; }

    // [S24] main thread: would a BC7 result for these pixels still be applied? False once the pixels have
    // been rewritten, the texture destroyed or the image scaled down.
    bool isUpgradeCurrent(U32 generation, S32 width, S32 height) const
    {
        return generation == mDXUploadGeneration && mTexName != 0 && width == getWidth() && height == getHeight();
    }

    // [S24] main thread: swaps in the BC7 mips. False if the result is stale or the create fails;
    // either way the current texture is kept.
    bool upgradeToCompressedMips(const std::vector<DXCompressedMipData>& mips, DXGI_FORMAT format, U32 expected_generation)
    {
        if (mips.empty() || !isUpgradeCurrent(expected_generation, mips[0].width, mips[0].height))
        {
            return false;
        }
        if (!mDXTexture.createCompressedMips(mips, format))
        {
            return false;
        }

        // account the compressed size: 16 bytes per 4x4 block, every mip
        U64 compressed_bytes = 0;
        for (const auto& mip : mips)
        {
            const U64 blocks_wide = (U64)((mip.width + 3) / 4);
            const U64 blocks_high = (U64)((mip.height + 3) / 4);
            compressed_bytes += blocks_wide * blocks_high * 16;
        }
        mTextureMemory = (S64Bytes)compressed_bytes;
        DXImageMemory::allocDXTextureBytes(this, compressed_bytes);

        return true;
    }

    // [LL] false for glyph atlases and the like
    bool getAllowCompression() const { return mAllowCompression; }

    // +----------------------------------------------------------------------+
    // | SAMPLING AND ALPHA MASK                                              |
    // +----------------------------------------------------------------------+
    // [LL] mask flag (set by analyzeAlpha), bind target, mip flags
    bool getIsAlphaMask() const;

    void setTarget(const DXTexUnit::eTextureType bind_target);

    DXTexUnit::eTextureType getTarget(void) const { return mBindTarget; }
    bool isGLTextureCreated(void) const { return mGLTextureCreated ; }
    void setGLTextureCreated (bool initialized) { mGLTextureCreated = initialized; }

    bool getUseMipMaps() const { return mUseMipMaps; }
    void setUseMipMaps(bool usemips) { mUseMipMaps = usemips; }
    void setHasMipMaps(bool hasmips) { mHasMipMaps = hasmips; }
    // [LL] pick mask test; true where there is no mask
    bool getMask(const LLVector2 &tc);

    // [LL] sampler settings, applied when the texture is next bound
    void setAddressMode(DXTexUnit::eTextureAddressMode mode);
    DXTexUnit::eTextureAddressMode getAddressMode(void) const { return mAddressMode; }
    void setFilteringOption(DXTexUnit::eTextureFilterOptions option);
    DXTexUnit::eTextureFilterOptions getFilteringOption(void) const { return mFilterOption; }

    // +----------------------------------------------------------------------+
    // | REINITIALISE AND DOWNSCALE                                           |
    // +----------------------------------------------------------------------+
    // [LL] resets members; cleanup() releases so the object can be reused (care in derived dtors)
    void init(bool usemipmaps, bool allow_compression);
    virtual void cleanup();

    // [LL] turns the pick mask and alpha analysis on or off
    void setNeedsAlphaAndPickMask(bool need_mask);

    // [S24] GPU downscale to desired_discard (clamped to the maximum). False if nothing was done.
    bool scaleDown(S32 desired_discard);

    // +----------------------------------------------------------------------+
    // | STATE - public                                                       |
    // +----------------------------------------------------------------------+
public:
    // [S24] RenderAlphaPickMask; off makes every texel pickable
    static bool sPickMaskEnabled;

    // [LL] size of the resource and last bind time
    S64Bytes mTextureMemory;
    mutable F32  mLastBindTime; // frame time of the last bind

private:

    // +----------------------------------------------------------------------+
    // | INTERNALS                                                            |
    // +----------------------------------------------------------------------+
    // [LL] builds the pick mask from RGBA8 pixels at the current size; clears it otherwise
    void updatePickMask(const U8* data);
    // [LL] sets mIsMask: is this alpha channel a cut-out rather than a soft blend?
    void analyzeAlpha(const U8* data);
    void clearAlphaResults();

    // [S24] data is in alpha only (terrain alpha ramps)
    bool isAlphaOnlyFormat() const { return mSourceFormat == DXPixelFormat::Alpha8; }

    // [S24] web plugin buffers; DXTexture swaps R and B
    bool isBGRAFormat() const { return mSourceFormat == DXPixelFormat::BGRA8; }

    // [S24] declared format needs more components than there are
    bool isExplicitFormatMismatched() const
    {
        return (mSourceFormat == DXPixelFormat::RGBA8 && mComponents < 4) ||
               (mSourceFormat == DXPixelFormat::RGB8 && mComponents < 3);
    }

    // +----------------------------------------------------------------------+
    // | STATE - members                                                      |
    // +----------------------------------------------------------------------+
    // [S24] pending job. A plain shared struct on purpose: the worker must never hold or release an
    // LLPointer<DXImage> or <LLImageRaw> (that corrupted the heap). The destructor here is main-thread
    // only. exchange() on ready/built publishes the worker's writes.
    std::shared_ptr<DXAsyncBuildSlot> mAsyncRepackSlot;

    // [LL] pick mask, format, alpha analysis and size
    std::vector<U8> mPickMask; // 1 bit per 2x2 texels; empty when every texel is pickable
    U16 mPickMaskWidth;
    U16 mPickMaskHeight;
    S8 mUseMipMaps;
    bool mHasExplicitFormat; // if false, the source format follows mComponents

    bool mIsMask;
    bool mNeedsAlphaAndPickMask;

    bool     mGLTextureCreated ;
    U32 mTexName;
    U16      mWidth;
    U16      mHeight;
    S8       mCurrentDiscardLevel;

    // [S24] the D3D11 resource; bound by DXTexUnit (a friend)
    DXTexture mDXTexture;

    // [S24] see getDXUploadGeneration()
    U32 mDXUploadGeneration = 0;

    // [LL] see getAllowCompression()
    bool mAllowCompression;

protected:
    // [LL] binding, mip and sampler state
    DXTexUnit::eTextureType mBindTarget; // normally TT_TEXTURE; cube maps differ
    bool mHasMipMaps;

    S8 mComponents;
    S8 mMaxDiscardLevel;

    DXTexUnit::eTextureAddressMode      mAddressMode; // default TAM_WRAP
    DXTexUnit::eTextureFilterOptions    mFilterOption; // default TFO_ANISOTROPIC

    DXPixelFormat mSourceFormat; // layout of the pixels uploaded; Auto until set

    // +----------------------------------------------------------------------+
    // | STATE - statics                                                      |
    // +----------------------------------------------------------------------+
public:
    // [LL] frame time and bind counters
    static F32 sLastFrameTime;

    static U32 sBindCount; // texture binds this frame
    static U32 sUniqueCount; // unique texture binds this frame
    static DXImage* sDefaultGLTexture ;

    // [S24] from RenderDXAsyncTextureRepack, set by the viewer (dxrender cannot read settings)
    static bool sAsyncRepackEnabled;

public:
    // [LL] skip_analyze_alpha: getIsAlphaMask() may not be called
    static void initClass(bool skip_analyze_alpha = false);

private:
    // [LL] see initClass()
    static bool sSkipAnalyzeAlpha;

public:
    // [LL] for textures named outside this class
    void setTexName(U32 texName) { mTexName = texName; }
};

#endif // DXIMAGE_H
