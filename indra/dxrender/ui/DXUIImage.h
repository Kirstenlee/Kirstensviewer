/**
 * @file DXUIImage.h
 * @brief wrapper for images used in the UI that handles smart scaling, etc.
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
 * Portions of this file derive from lluiimage.h and lluiimage.inl of the Second Life
 * Viewer and remain under the license below; everything else in this file is under
 * the MIT license above.
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2026, Linden Research, Inc.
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
// | DXUIImage.h - a UI image: a texture region drawn with nine-slice scaling |
// |                                                                          |
// | Tags:         [LL] Linden logic retained   [S24] written by S24          |
// |                                                                          |
// | Sections:     TYPES | LIFETIME | REGIONS | DRAWING | SIZE AND LOADING |  |
// |               INLINE | XUI PARAMETER                                     |
// +--------------------------------------------------------------------------+

#ifndef DXUIIMAGE_H
#define DXUIIMAGE_H

#include "v4color.h"
#include "llpointer.h"
#include "llrefcount.h"
#include "llrect.h"
#include "llinitparam.h"
#include "DXTextureBase.h"
#include "DXDraw2D.h"
#include "DXRender2D.h"

#include <boost/signals2.hpp>

#include <type_traits>

extern const LLColor4 UI_VERTEX_COLOR;

class DXUIImage : public LLRefCount
{
public:
    // +-----------------------------------------------------------------------
    // | TYPES                                                                |
    // +-----------------------------------------------------------------------
    // [LL] which part of the image stretches
    enum EScaleStyle
    {
        SCALE_INNER,
        SCALE_OUTER
    };

    // [LL] raised when the texture has loaded
    typedef boost::signals2::signal<void (void)> image_loaded_signal_t;

    // +-----------------------------------------------------------------------
    // | LIFETIME                                                             |
    // +-----------------------------------------------------------------------
    // [LL] wraps a texture; the regions default to the whole image
    DXUIImage(const std::string& name, LLPointer<DXTextureBase> image);
    virtual ~DXUIImage();

    // +-----------------------------------------------------------------------
    // | REGIONS - normalised to the texture                                  |
    // +-----------------------------------------------------------------------
    // [LL] the part of the texture holding the image
    LL_FORCE_INLINE void setClipRegion(const LLRectf& region)
    {
        mClipRegion = region;
    }

    // [LL] the stretching centre of the nine-slice
    LL_FORCE_INLINE void setScaleRegion(const LLRectf& region)
    {
        mScaleRegion = region;
    }

    // [LL] stretch the centre, or keep it at a fixed size
    LL_FORCE_INLINE void setScaleStyle(EScaleStyle style)
    {
        mScaleStyle = style;
    }

    // [LL] the texture
    LL_FORCE_INLINE LLPointer<DXTextureBase> getImage() { return mImage; }
    LL_FORCE_INLINE const LLPointer<DXTextureBase>& getImage() const { return mImage; }

    // +-----------------------------------------------------------------------
    // | DRAWING                                                              |
    // +-----------------------------------------------------------------------
    // [LL] textured; solid_color draws the image shape in one colour
    LL_FORCE_INLINE void draw(S32 x, S32 y, S32 width, S32 height, const LLColor4& color, bool solid_color) const;
    LL_FORCE_INLINE void draw(S32 x, S32 y, S32 width, S32 height, const LLColor4& color = UI_VERTEX_COLOR) const;
    LL_FORCE_INLINE void draw(S32 x, S32 y, const LLColor4& color = UI_VERTEX_COLOR) const;
    LL_FORCE_INLINE void draw(const LLRect& rect, const LLColor4& color = UI_VERTEX_COLOR) const { draw(rect.mLeft, rect.mBottom, rect.getWidth(), rect.getHeight(), color); }

    // [LL] the image shape in one colour
    LL_FORCE_INLINE void drawSolid(S32 x, S32 y, S32 width, S32 height, const LLColor4& color) const;
    LL_FORCE_INLINE void drawSolid(const LLRect& rect, const LLColor4& color) const { drawSolid(rect.mLeft, rect.mBottom, rect.getWidth(), rect.getHeight(), color); }
    LL_FORCE_INLINE void drawSolid(S32 x, S32 y, const LLColor4& color) const { drawSolid(x, y, getWidth(), getHeight(), color); }

    // [LL] a solid outline, drawn as a larger copy behind the image
    LL_FORCE_INLINE void drawBorder(S32 x, S32 y, S32 width, S32 height, const LLColor4& color, S32 border_width) const;
    LL_FORCE_INLINE void drawBorder(const LLRect& rect, const LLColor4& color, S32 border_width) const { drawBorder(rect.mLeft, rect.mBottom, rect.getWidth(), rect.getHeight(), color, border_width); }
    LL_FORCE_INLINE void drawBorder(S32 x, S32 y, const LLColor4& color, S32 border_width) const { drawBorder(x, y, getWidth(), getHeight(), color, border_width); }

    // [LL] in the world, used by name tags
    void draw3D(const LLVector3& origin_agent, const LLVector3& x_axis, const LLVector3& y_axis, const LLRect& rect, const LLColor4& color);

    // +-----------------------------------------------------------------------
    // | SIZE AND LOADING                                                     |
    // +-----------------------------------------------------------------------
    // [LL] name in textures.xml, or the asset id
    LL_FORCE_INLINE const std::string& getName() const { return mName; }

    // [S24] a light theme: the picture keeps its shape and see-through, and takes this colour (nullptr: its own again)
    void setThemeFill(const LLColor4* fill) { mFilled = fill != nullptr; if (fill) { mFill = *fill; } }

    // [LL] size of the clipped image area
    virtual S32 getWidth() const;
    virtual S32 getHeight() const;

    // [LL] despite the name, the clipped size as first read (in the constructor)
    LL_FORCE_INLINE S32 getTextureWidth() const;
    LL_FORCE_INLINE S32 getTextureHeight() const;

    // [LL] subscribes to the load signal
    boost::signals2::connection addLoadedCallback( const image_loaded_signal_t::slot_type& cb );

    // [LL] raises the load signal
    void onImageLoaded();

protected:
    image_loaded_signal_t* mImageLoaded;

    std::string             mName;
    LLRectf                 mScaleRegion;
    LLRectf                 mClipRegion;
    LLPointer<DXTextureBase>    mImage;
    EScaleStyle             mScaleStyle;
    mutable S32             mCachedW;
    mutable S32             mCachedH;
    bool                    mFilled = false;
    LLColor4                mFill;
};

// +--------------------------------------------------------------------------+
// | INLINE                                                                   |
// +--------------------------------------------------------------------------+

// [LL] at its natural size
void DXUIImage::draw(S32 x, S32 y, const LLColor4& color) const
{
    draw(x, y, getWidth(), getHeight(), color);
}

// [LL] nine-slice draw
void DXUIImage::draw(S32 x, S32 y, S32 width, S32 height, const LLColor4& color, bool solid_color) const
{
    const bool fill = mFilled && !solid_color;
    dx_draw_scaled_image_with_border(
        x, y,
        width, height,
        mImage,
        fill ? LLColor4(mFill.mV[0], mFill.mV[1], mFill.mV[2], mFill.mV[3] * color.mV[3]) : color,
        solid_color || fill,
        mClipRegion,
        mScaleRegion,
        mScaleStyle == SCALE_INNER);
}

// [LL] textured
void DXUIImage::draw(S32 x, S32 y, S32 width, S32 height, const LLColor4& color) const
{
    draw(x, y, width, height, color, false);
}

// [LL] solid colour
void DXUIImage::drawSolid(S32 x, S32 y, S32 width, S32 height, const LLColor4& color) const
{
    draw(x, y, width, height, color, true);
}

// [LL] stretches the rect by the border width
void DXUIImage::drawBorder(S32 x, S32 y, S32 width, S32 height, const LLColor4& color, S32 border_width) const
{
    LLRect border_rect;
    border_rect.setOriginAndSize(x, y, width, height);
    border_rect.stretch(border_width, border_width);
    drawSolid(border_rect, color);
}

// [LL] cached clipped width
S32 DXUIImage::getTextureWidth() const
{
    mCachedW = (mCachedW == -1) ? getWidth() : mCachedW;
    return mCachedW;
}

// [LL] cached clipped height
S32 DXUIImage::getTextureHeight() const
{
    mCachedH = (mCachedH == -1) ? getHeight() : mCachedH;
    return mCachedH;
}

// +--------------------------------------------------------------------------+
// | XUI PARAMETER - lets XUI name an image                                   |
// +--------------------------------------------------------------------------+

namespace LLInitParam
{
    // [LL] parameter block holding the image name
    template<>
    class ParamValue<DXUIImage*>
    :   public CustomParamValue<DXUIImage*>
    {
        typedef std::add_lvalue_reference<std::add_const<DXUIImage*>::type>::type  T_const_ref;
        typedef CustomParamValue<DXUIImage*> super_t;
    public:
        Optional<std::string> name;

        ParamValue(DXUIImage* const& image = NULL)
        :   super_t(image)
        {
            updateBlockFromValue(false);
            addSynonym(name, "name");
        }

        void updateValueFromBlock();
        void updateBlockFromValue(bool make_block_authoritative);
    };

    // [LL] custom equality: two null images count as different
    template<>
    struct ParamCompare<DXUIImage*, false>
    {
        static bool equals(DXUIImage* const &a, DXUIImage* const &b);
    };
}

// [LL] shared handle
typedef LLPointer<DXUIImage> DXUIImagePtr;
#endif
