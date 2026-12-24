/**
 * @file DXTextureBase.h
 * @brief texture object shared by the libraries and the viewer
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
 * Portions of this file derive from llgltexture.h of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2012&license=viewerlgpl$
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
// | DXTextureBase.h - texture object shared by libraries and viewer          |
// |                                                                          |
// | Tags:         [LL] Linden logic retained   [S24] written by S24          |
// |                                                                          |
// | Sections:     CLASS (TYPES | LIFETIME | VIEWER HOOKS | PRIORITY |        |
// |               IMAGE CREATION | CONTENT AND SAMPLING | QUERIES |          |
// |               MEMORY STATE | INTERNALS | STATE) | TEXTURE PROVIDER       |
// +--------------------------------------------------------------------------+

#ifndef DXTEXTUREBASE_H
#define DXTEXTUREBASE_H

#include "llrefcount.h"
#include "DXImage.h"
#include "lluuid.h"
#include "llerror.h"

class LLImageRaw;
class DXImage;
class DXTexUnit;
class DXFont;

// +--------------------------------------------------------------------------+
// | CLASS - DXTextureBase                                                    |
// +--------------------------------------------------------------------------+
// [LL] base of LLViewerTexture. Libraries below the viewer reach viewer textures
// through its virtuals.
class DXTextureBase : public virtual LLRefCount
{
    friend class DXTexUnit;
    friend class DXFont;

public:
    // +----------------------------------------------------------------------+
    // | TYPES                                                                |
    // +----------------------------------------------------------------------+
    // [LL] limits
    enum
    {
        MAX_IMAGE_SIZE_DEFAULT = 2048,
        INVALID_DISCARD_LEVEL = 0x7fff
    };

    // [LL] fetch priority, then the categories used for memory statistics. BOOST_TERRAIN
    // stays below BOOST_HIGH because minimap and terrain manage its stats themselves.
    // Values are used as numbers: do not reorder or remove (BOOST_UNUSED_1 holds a place).
    enum EBoostLevel
    {
        BOOST_NONE             = 0,
        BOOST_AVATAR        ,
        BOOST_AVATAR_BAKED  ,
        BOOST_TERRAIN       ,
        
        BOOST_HIGH             = 10,
        BOOST_SCULPTED      ,
        BOOST_BUMP          ,
        BOOST_UNUSED_1      ,
        BOOST_SELECTED        ,        
        BOOST_AVATAR_BAKED_SELF    ,
        BOOST_AVATAR_SELF    ,
        BOOST_SUPER_HIGH    ,
        BOOST_HUD            ,
        BOOST_ICON            ,
        BOOST_THUMBNAIL        ,
        BOOST_UI            ,
        BOOST_PREVIEW        ,
        BOOST_MAP            ,
        BOOST_MAP_VISIBLE    ,        
        BOOST_MAX_LEVEL,

        LOCAL = BOOST_MAX_LEVEL,
        AVATAR_SCRATCH_TEX,
        DYNAMIC_TEX,
        MEDIA,
        OTHER,
        MAX_GL_IMAGE_CATEGORY
    };

    // [LL] whether the texture may be dropped from memory
    typedef enum 
    {
        DELETED = 0,
        ACTIVE,
        NO_DELETE = 99
    } DXTextureState;

    // +----------------------------------------------------------------------+
    // | LIFETIME                                                             |
    // +----------------------------------------------------------------------+
protected:
    // [LL] reference counted: released through LLPointer
    virtual ~DXTextureBase();
    LOG_CLASS(DXTextureBase);

public:
    // [LL] empty, from a raw image, or with a size only
    DXTextureBase(bool usemipmaps = true);
    DXTextureBase(const LLImageRaw* raw, bool usemipmaps) ;
    DXTextureBase(const U32 width, const U32 height, const U8 components, bool usemipmaps) ;

    // +----------------------------------------------------------------------+
    // | VIEWER HOOKS - overridden by LLViewerTexture                         |
    // +----------------------------------------------------------------------+
    // [LL] writes the image state to the log

    // [LL] null id here
    virtual const LLUUID& getID() const;

    // [S24] from the retired LLTexture interface; these assert if reached
    virtual S8         getType() const;
    virtual void       setKnownDrawSize(S32 width, S32 height);
    virtual bool       bindDefaultImage(const S32 stage = 0);
    virtual bool       bindDebugImage(const S32 stage = 0);
    virtual void       forceImmediateUpdate();
    virtual bool       isActiveFetching();

    // +----------------------------------------------------------------------+
    // | PRIORITY AND SIZE                                                    |
    // +----------------------------------------------------------------------+
    // [LL] most levels also pin the texture in memory
    void setBoostLevel(S32 level);
    S32  getBoostLevel() { return mBoostLevel; }

    // [LL] size at discard level 0
    S32 getFullWidth() const { return mFullWidth; }
    S32 getFullHeight() const { return mFullHeight; }    

    // +----------------------------------------------------------------------+
    // | IMAGE CREATION - forwarded to DXImage                                |
    // +----------------------------------------------------------------------+
    // [LL] makes or releases the DXImage resource
    void generateGLTexture() ;
    void destroyGLTexture() ;

    // [LL] size at a discard level
    /*virtual*/S32           getWidth(S32 discard_level = -1) const;
    /*virtual*/S32           getHeight(S32 discard_level = -1) const;

    // [LL] resource state
    bool       hasGLTexture() const ;
    U32   getTexName() const ;        
    bool       createGLTexture() ;
    
    // [LL] creates the resource from a raw image at discard_level (0 is full size).
    // usename: explicit name override. to_create false: do not create.
    // defer_copy: allocate without copying the image. tex_name: receives the name.
    bool       createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename = 0, bool to_create = true, bool defer_copy = false, U32* tex_name = nullptr);

    // +----------------------------------------------------------------------+
    // | CONTENT AND SAMPLING                                                 |
    // +----------------------------------------------------------------------+
    // [LL] sampler and format settings
    void       setFilteringOption(DXTexUnit::eTextureFilterOptions option);
    void       setExplicitFormat(DXPixelFormat source_format);
    void       setAddressMode(DXTexUnit::eTextureAddressMode mode);
    // [LL] overwrite part of the image
    bool       setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, U32 use_name = 0);
    bool       setSubImage(const U8* datap, S32 data_width, S32 data_height, S32 x_pos, S32 y_pos, S32 width, S32 height, U32 use_name = 0);

    // [S24] for a texture rewritten every frame while still being sampled (web media).
    // updateDynamic() needs createDynamicGLTexture() and rewrites the whole resource.
    bool       createDynamicGLTexture(const LLImageRaw* imageraw);
    bool       updateDynamic(const U8* datap, S32 data_width, S32 data_height);

    // [LL] state overrides; setTexName is for externally created textures
    void       setGLTextureCreated (bool initialized);
    void       setTexName(U32);

    // +----------------------------------------------------------------------+
    // | QUERIES                                                              |
    // +----------------------------------------------------------------------+
    // [LL] read from the DXImage resource
    DXTexUnit::eTextureAddressMode getAddressMode(void) const ;
    S32        getMaxDiscardLevel() const;
    S32        getDiscardLevel() const;
    S8         getComponents() const;
    bool       getBoundRecently() const;
    S32Bytes   getTextureMemory() const ;
    DXPixelFormat getSourceFormat() const;
    bool       getIsAlphaMask() const ;
    DXTexUnit::eTextureType getTarget(void) const ;
    bool       getMask(const LLVector2 &tc);
    F32        getTimePassedSinceLastBound();
    void       forceUpdateBindStats(void) const;

    bool       isGLTextureCreated() const ;
    DXTextureState getTextureState() const { return mTextureState; }

    // +----------------------------------------------------------------------+
    // | MEMORY STATE                                                         |
    // +----------------------------------------------------------------------+
    // [LL] keeps a texture from being dropped
    /*virtual*/ void setActive() ;
    void forceActive() ;
    void setNoDelete() ;
    void dontDiscard() { mDontDiscard = 1; mTextureState = NO_DELETE; }

    // +----------------------------------------------------------------------+
    // | INTERNALS                                                            |
    // +----------------------------------------------------------------------+
private:
    // [LL] shared construction and release
    void cleanup();
    void init();
    virtual void updateBindStatsForTester();

protected:
    // [LL] texel count, capped at MAX_IMAGE_SIZE_DEFAULT per side
    void setTexelsPerImage();

public:
    // [LL] the resource; asserts if there is none
    /*virtual*/ DXImage* getGLTexture() const ;

protected:
    // +----------------------------------------------------------------------+
    // | STATE                                                                |
    // +----------------------------------------------------------------------+
    S32 mBoostLevel;
    U32 mFullWidth;
    U32 mFullHeight;
    bool mUseMipMaps;
    S8  mComponents;
    U32 mTexelsPerImage;
    mutable S8  mNeedsGLTexture;

    LLPointer<DXImage> mGLTexturep ;
    S8 mDontDiscard;

protected:
    DXTextureState  mTextureState ;
};

// +--------------------------------------------------------------------------+
// | TEXTURE PROVIDER                                                         |
// +--------------------------------------------------------------------------+
// [LL] texture source for libraries that cannot see the viewer's texture list
// (llappearance). The viewer installs it in LLViewerTextureManager::init().
class DXTextureProvider
{
public:
    virtual ~DXTextureProvider() {}

    virtual LLPointer<DXTextureBase> getLocalTexture(bool usemipmaps) = 0;
    virtual LLPointer<DXTextureBase> getLocalTexture(const U32 width, const U32 height, const U8 components, bool usemipmaps) = 0;
    virtual DXTextureBase* getFetchedTexture(const LLUUID& image_id) = 0;
};

// [LL] null until the viewer installs its provider
extern DXTextureProvider* gDXTextureProvider;

#endif // DXTEXTUREBASE_H

