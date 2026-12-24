/**
 * @file DXTextureBase.cpp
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
 * Portions of this file derive from llgltexture.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
 *
 * $LicenseInfo:firstyear=2000&license=viewerlgpl$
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
// | DXTextureBase.cpp - texture object, forwarding to DXImage                |
// |                                                                          |
// | Tags:         [LL] Linden logic retained   [S24] written by S24          |
// |                                                                          |
// | Sections:     STATE | LIFETIME | VIEWER HOOKS | PRIORITY AND SIZE |      |
// |               IMAGE CREATION | CONTENT AND SAMPLING | QUERIES |          |
// |               MEMORY STATE                                               |
// +--------------------------------------------------------------------------+

#include "linden_common.h"

#include "DXTextureBase.h"

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

// [LL] set by the viewer
DXTextureProvider* gDXTextureProvider = NULL;

// [LL] returned by the base getID()
static LLUUID sStubUUID;

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

// [LL] empty, sized, or built from a raw image
DXTextureBase::DXTextureBase(bool usemipmaps)
{
    init();
    mUseMipMaps = usemipmaps;
}

DXTextureBase::DXTextureBase(const U32 width, const U32 height, const U8 components, bool usemipmaps)
{
    init();
    mFullWidth = width ;
    mFullHeight = height ;
    mUseMipMaps = usemipmaps;
    mComponents = components ;
    setTexelsPerImage();
}

DXTextureBase::DXTextureBase(const LLImageRaw* raw, bool usemipmaps)
{
    init();
    mUseMipMaps = usemipmaps ;
    mGLTexturep = new DXImage(raw, usemipmaps) ;
    mFullWidth = mGLTexturep->getWidth();
    mFullHeight = mGLTexturep->getHeight();
    mComponents = mGLTexturep->getComponents();
    setTexelsPerImage();
}

// [LL] releases the resource
DXTextureBase::~DXTextureBase()
{
    cleanup();
}

// [LL] defaults: pinned in memory, no boost
void DXTextureBase::init()
{
    mBoostLevel = DXTextureBase::BOOST_NONE;

    mFullWidth = 0;
    mFullHeight = 0;
    mTexelsPerImage = 0 ;
    mUseMipMaps = false ;
    mComponents = 0 ;

    mTextureState = NO_DELETE ;
    mDontDiscard = false;
    mNeedsGLTexture = false ;
}

// [LL] releases the resource contents
void DXTextureBase::cleanup()
{
    if(mGLTexturep) mGLTexturep->cleanup();
}

// +--------------------------------------------------------------------------+
// | VIEWER HOOKS - overridden by LLViewerTexture                             |
// +--------------------------------------------------------------------------+

// [LL] logs the image state
// [S24] dump() removed: it only fed LL_INFOS, which is compiled out.

// [LL] a null id
const LLUUID& DXTextureBase::getID() const { return sStubUUID; }

// [S24] stubs: reaching one means a viewer override is missing
S8   DXTextureBase::getType() const { llassert(false); return 0; }
void DXTextureBase::setKnownDrawSize(S32 width, S32 height) { llassert(false); }
bool DXTextureBase::bindDefaultImage(const S32 stage) { llassert(false); return false; }
bool DXTextureBase::bindDebugImage(const S32 stage) { llassert(false); return false; }
void DXTextureBase::forceImmediateUpdate() { llassert(false); }
bool DXTextureBase::isActiveFetching() { llassert(false); return false; }

// [LL] nothing to record here
void DXTextureBase::updateBindStatsForTester() { }

// +--------------------------------------------------------------------------+
// | PRIORITY AND SIZE                                                        |
// +--------------------------------------------------------------------------+

// [LL] none, icon, thumbnail and terrain leave the memory state alone
void DXTextureBase::setBoostLevel(S32 level)
{
    if(mBoostLevel != level)
    {
        mBoostLevel = level ;
        if(mBoostLevel != DXTextureBase::BOOST_NONE
           && mBoostLevel != DXTextureBase::BOOST_ICON
           && mBoostLevel != DXTextureBase::BOOST_THUMBNAIL
           && mBoostLevel != DXTextureBase::BOOST_TERRAIN)
        {
            setNoDelete() ;
        }
    }
}

// [LL] capped per side
void DXTextureBase::setTexelsPerImage()
{
    U32 fullwidth = llmin(mFullWidth,U32(MAX_IMAGE_SIZE_DEFAULT));
    U32 fullheight = llmin(mFullHeight,U32(MAX_IMAGE_SIZE_DEFAULT));
    mTexelsPerImage = (U32)fullwidth * fullheight;
}

// +--------------------------------------------------------------------------+
// | IMAGE CREATION                                                           |
// +--------------------------------------------------------------------------+

// [LL] makes the DXImage if there is none
void DXTextureBase::generateGLTexture()
{
    if(mGLTexturep.isNull())
    {
        mGLTexturep = new DXImage(mFullWidth, mFullHeight, mComponents, mUseMipMaps) ;
    }
}

// [LL] creates from the stored size, or from a raw image
bool DXTextureBase::createGLTexture()
{
    if(mGLTexturep.isNull())
    {
        generateGLTexture() ;
    }

    return mGLTexturep->createGLTexture() ;
}

bool DXTextureBase::createGLTexture(S32 discard_level, const LLImageRaw* imageraw, S32 usename, bool to_create, bool defer_copy, U32* tex_name)
{
    llassert(mGLTexturep.notNull());

    bool ret = mGLTexturep->createGLTexture(discard_level, imageraw, usename, to_create, defer_copy, tex_name) ;

    if(ret)
    {
        mFullWidth = mGLTexturep->getCurrentWidth() ;
        mFullHeight = mGLTexturep->getCurrentHeight() ;
        mComponents = mGLTexturep->getComponents() ;
        setTexelsPerImage();
    }

    return ret ;
}

// [S24] streaming texture; copies the new size back
bool DXTextureBase::createDynamicGLTexture(const LLImageRaw* imageraw)
{
    llassert(mGLTexturep.notNull());

    bool ret = mGLTexturep->createDynamicGLTexture(imageraw);

    if (ret)
    {
        mFullWidth = mGLTexturep->getCurrentWidth();
        mFullHeight = mGLTexturep->getCurrentHeight();
        mComponents = mGLTexturep->getComponents();
        setTexelsPerImage();
    }

    return ret;
}

// [S24] rewrites a streaming texture
bool DXTextureBase::updateDynamic(const U8* datap, S32 data_width, S32 data_height)
{
    llassert(mGLTexturep.notNull());

    return mGLTexturep->updateDynamic(datap, data_width, data_height);
}

// [LL] frees the resource and marks the texture deleted
void DXTextureBase::destroyGLTexture()
{
    if(mGLTexturep.notNull() && mGLTexturep->getHasGLTexture())
    {
        mGLTexturep->destroyGLTexture() ;
        mTextureState = DELETED ;
    }
}

// +--------------------------------------------------------------------------+
// | CONTENT AND SAMPLING                                                     |
// +--------------------------------------------------------------------------+

// [LL] forwarders
void DXTextureBase::setExplicitFormat(DXPixelFormat source_format)
{
    llassert(mGLTexturep.notNull()) ;

    mGLTexturep->setExplicitFormat(source_format) ;
}

void DXTextureBase::setAddressMode(DXTexUnit::eTextureAddressMode mode)
{
    llassert(mGLTexturep.notNull()) ;
    mGLTexturep->setAddressMode(mode) ;
}

void DXTextureBase::setFilteringOption(DXTexUnit::eTextureFilterOptions option)
{
    llassert(mGLTexturep.notNull()) ;
    mGLTexturep->setFilteringOption(option) ;
}

// [LL] partial update from a raw image, or from bytes
bool DXTextureBase::setSubImage(const LLImageRaw* imageraw, S32 x_pos, S32 y_pos, S32 width, S32 height, U32 use_name)
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->setSubImage(imageraw, x_pos, y_pos, width, height, 0, use_name) ;
}

bool DXTextureBase::setSubImage(const U8* datap, S32 data_width, S32 data_height, S32 x_pos, S32 y_pos, S32 width, S32 height, U32 use_name)
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->setSubImage(datap, data_width, data_height, x_pos, y_pos, width, height, 0, use_name) ;
}

// [LL] forwarders
void DXTextureBase::setGLTextureCreated (bool initialized)
{
    llassert(mGLTexturep.notNull()) ;

    mGLTexturep->setGLTextureCreated (initialized) ;
}

void DXTextureBase::setTexName(U32 texName)
{
    llassert(mGLTexturep.notNull());
    return mGLTexturep->setTexName(texName);
}

// +--------------------------------------------------------------------------+
// | QUERIES - read from the DXImage                                          |
// +--------------------------------------------------------------------------+

// [LL] forwarders; all but the has/bound checks assert there is a resource
DXImage* DXTextureBase::getGLTexture() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep ;
}

S32    DXTextureBase::getWidth(S32 discard_level) const
{
    llassert(mGLTexturep.notNull()) ;
    return mGLTexturep->getWidth(discard_level) ;
}

S32    DXTextureBase::getHeight(S32 discard_level) const
{
    llassert(mGLTexturep.notNull()) ;
    return mGLTexturep->getHeight(discard_level) ;
}

S32 DXTextureBase::getMaxDiscardLevel() const
{
    llassert(mGLTexturep.notNull()) ;
    return mGLTexturep->getMaxDiscardLevel() ;
}

S32 DXTextureBase::getDiscardLevel() const
{
    llassert(mGLTexturep.notNull()) ;
    return mGLTexturep->getDiscardLevel() ;
}

S8  DXTextureBase::getComponents() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getComponents() ;
}

U32 DXTextureBase::getTexName() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getTexName() ;
}

bool DXTextureBase::hasGLTexture() const
{
    if(mGLTexturep.notNull())
    {
        return mGLTexturep->getHasGLTexture() ;
    }
    return false ;
}

bool DXTextureBase::getBoundRecently() const
{
    if(mGLTexturep.notNull())
    {
        return mGLTexturep->getBoundRecently() ;
    }
    return false ;
}

DXTexUnit::eTextureType DXTextureBase::getTarget(void) const
{
    llassert(mGLTexturep.notNull()) ;
    return mGLTexturep->getTarget() ;
}

DXTexUnit::eTextureAddressMode DXTextureBase::getAddressMode(void) const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getAddressMode() ;
}

S32Bytes DXTextureBase::getTextureMemory() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->mTextureMemory ;
}

DXPixelFormat DXTextureBase::getSourceFormat() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getSourceFormat() ;
}

bool DXTextureBase::getIsAlphaMask() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getIsAlphaMask() ;
}

bool DXTextureBase::getMask(const LLVector2 &tc)
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getMask(tc) ;
}

F32 DXTextureBase::getTimePassedSinceLastBound()
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->getTimePassedSinceLastBound() ;
}

void DXTextureBase::forceUpdateBindStats(void) const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->forceUpdateBindStats() ;
}

bool DXTextureBase::isGLTextureCreated() const
{
    llassert(mGLTexturep.notNull()) ;

    return mGLTexturep->isGLTextureCreated() ;
}

// +--------------------------------------------------------------------------+
// | MEMORY STATE                                                             |
// +--------------------------------------------------------------------------+

// [LL] unpins: the texture may now expire
void DXTextureBase::forceActive()
{
    mTextureState = ACTIVE ;
}

// [LL] marks in use unless pinned
void DXTextureBase::setActive()
{
    if(mTextureState != NO_DELETE)
    {
        mTextureState = ACTIVE ;
    }
}

// [LL] pins
void DXTextureBase::setNoDelete()
{
    mTextureState = NO_DELETE ;
}
