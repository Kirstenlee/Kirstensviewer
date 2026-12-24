/**
 * @file DXUIImage.cpp
 * @brief UI implementation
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
 * Portions of this file derive from lluiimage.cpp of the Second Life Viewer and remain
 * under the license below; everything else in this file is under the MIT
 * license above.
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
// | DXUIImage.cpp - UI image size, world-space draw, XUI parameter           |
// |                                                                          |
// | Tags:         [LL] Linden logic retained   [S24] written by S24          |
// |                                                                          |
// | Sections:     LIFETIME | SIZE | WORLD DRAW | LOADING | XUI PARAMETER     |
// |               2D drawing is inline in DXUIImage.h                        |
// +--------------------------------------------------------------------------+

#include "linden_common.h"

#include "DXUIImage.h"

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

// [LL] whole-image regions until the list sets them
DXUIImage::DXUIImage(const std::string& name, LLPointer<DXTextureBase> image)
:   mName(name),
    mImage(image),
    mScaleRegion(0.f, 1.f, 1.f, 0.f),
    mClipRegion(0.f, 1.f, 1.f, 0.f),
    mImageLoaded(NULL),
    mScaleStyle(SCALE_INNER),
    mCachedW(-1),
    mCachedH(-1)
{
    getTextureWidth();
    getTextureHeight();
}

// [LL] owns the load signal
DXUIImage::~DXUIImage()
{
    delete mImageLoaded;
}

// +--------------------------------------------------------------------------+
// | SIZE                                                                     |
// +--------------------------------------------------------------------------+

// [LL] clipped width of the image area
S32 DXUIImage::getWidth() const
{
    return ll_round((F32)mImage->getWidth(0) * mClipRegion.getWidth());
}

// [LL] clipped height of the image area
S32 DXUIImage::getHeight() const
{
    return ll_round((F32)mImage->getHeight(0) * mClipRegion.getHeight());
}

// +--------------------------------------------------------------------------+
// | WORLD DRAW                                                               |
// +--------------------------------------------------------------------------+

// [LL] nine-slice on a world-space plane; borders shrink when the rect is smaller than them
void DXUIImage::draw3D(const LLVector3& origin_agent, const LLVector3& x_axis, const LLVector3& y_axis,
                        const LLRect& rect, const LLColor4& color)
{
    F32 border_scale = 1.f;
    F32 border_height = (1.f - mScaleRegion.getHeight()) * getHeight();
    F32 border_width = (1.f - mScaleRegion.getWidth()) * getWidth();
    if (rect.getHeight() < border_height || rect.getWidth() < border_width)
    {
         if(border_height - rect.getHeight() > border_width - rect.getWidth())
         {
             border_scale = (F32)rect.getHeight() / border_height;
         }
         else
         {
             border_scale = (F32)rect.getWidth() / border_width;
         }
    }

    DXRender2D::pushMatrix();
    {
        LLVector3 rect_origin = origin_agent + ((F32)rect.mLeft * x_axis) + ((F32)rect.mBottom * y_axis);
        DXRender2D::translate(rect_origin.mV[VX],
                                            rect_origin.mV[VY],
                                            rect_origin.mV[VZ]);
        gDX.getTexUnit(0)->bind(getImage());
        gDX.color4fv(color.mV);

        LLRectf center_uv_rect(mClipRegion.mLeft + mScaleRegion.mLeft * mClipRegion.getWidth(),
                            mClipRegion.mBottom + mScaleRegion.mTop * mClipRegion.getHeight(),
                            mClipRegion.mLeft + mScaleRegion.mRight * mClipRegion.getWidth(),
                            mClipRegion.mBottom + mScaleRegion.mBottom * mClipRegion.getHeight());
        dx_segmented_rect_3d_tex(mClipRegion,
                                center_uv_rect,
                                LLRectf(border_width * border_scale * 0.5f / (F32)rect.getWidth(),
                                        (rect.getHeight() - (border_height * border_scale * 0.5f)) / (F32)rect.getHeight(),
                                        (rect.getWidth() - (border_width * border_scale * 0.5f)) / (F32)rect.getWidth(),
                                        (border_height * border_scale * 0.5f) / (F32)rect.getHeight()),
                                (F32)rect.getWidth() * x_axis,
                                (F32)rect.getHeight() * y_axis);

    } DXRender2D::popMatrix();
}

// +--------------------------------------------------------------------------+
// | LOADING                                                                  |
// +--------------------------------------------------------------------------+

// [LL] the signal is created on first subscribe
boost::signals2::connection DXUIImage::addLoadedCallback( const image_loaded_signal_t::slot_type& cb )
{
    if (!mImageLoaded)
    {
        mImageLoaded = new image_loaded_signal_t();
    }
    return mImageLoaded->connect(cb);
}

// [LL] tells subscribers
void DXUIImage::onImageLoaded()
{
    if (mImageLoaded)
    {
        (*mImageLoaded)();
    }
}

// +--------------------------------------------------------------------------+
// | XUI PARAMETER                                                            |
// +--------------------------------------------------------------------------+

namespace LLInitParam
{
    // [LL] name to image
    void ParamValue<DXUIImage*>::updateValueFromBlock()
    {
        // "none" clears an image inherited from a template
        if (name() == "none")
        {
            updateValue(NULL);
            return;
        }

        DXUIImage* imagep =  DXRender2D::getInstance()->getUIImage(name());
        if (imagep)
        {
            updateValue(imagep);
        }
    }

    // [LL] image to name
    void ParamValue<DXUIImage*>::updateBlockFromValue(bool make_block_authoritative)
    {
        if (getValue() == NULL)
        {
            name.set("none", make_block_authoritative);
        }
        else
        {
            name.set(getValue()->getName(), make_block_authoritative);
        }
    }


    // [LL] null never equals null, so XUI export always writes it
    bool ParamCompare<DXUIImage*, false>::equals(
        DXUIImage* const &a,
        DXUIImage* const &b)
    {
        if (!a && !b)
            return false;
        else
            return (a == b);
    }
}
