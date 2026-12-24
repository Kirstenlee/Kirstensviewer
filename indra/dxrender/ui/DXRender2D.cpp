/**
 * @file DXRender2D.cpp
 * @brief DXRender2D implementation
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
 * Portions of this file (the functions tagged [LL]) derive from
 * llrender2dutils.cpp of the Second Life Viewer and remain under the license
 * below; everything else in this file is under the MIT license above.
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

#include "linden_common.h"

#include "DXRender2D.h"
#include "DXFont.h"
#include "DXRender.h"
#include "DXUIImage.h"

// +--------------------------------------------------------------------------+
// | DXRender2D - UI image provider registry and UI matrix wrappers           |
// +--------------------------------------------------------------------------+

// [LL] registers with the image provider so a dying provider clears our pointer
DXRender2D::DXRender2D(DXImageProviderInterface* image_provider)
{
    mImageProvider = image_provider;
    if (mImageProvider)
    {
        mImageProvider->addOnRemovalCallback(resetProvider);
    }
}

// [LL] cleans up the provider and unregisters the removal callback
DXRender2D::~DXRender2D()
{
    if (mImageProvider)
    {
        mImageProvider->cleanUp();
        mImageProvider->deleteOnRemovalCallback(resetProvider);
    }
}

// [LL] UI translation that also tracks the font origin and depth
void DXRender2D::translate(F32 x, F32 y, F32 z)
{
    gDX.translateUI(x, y, z);
    DXFont::sCurOrigin.mX += (S32)x;
    DXFont::sCurOrigin.mY += (S32)y;
    DXFont::sCurDepth += z;
}

// [LL] pushes the UI matrix and the font origin/depth
void DXRender2D::pushMatrix()
{
    gDX.pushUIMatrix();
    DXFont::sOriginStack.push_back(std::make_pair(DXFont::sCurOrigin, DXFont::sCurDepth));
}

// [LL] pops the UI matrix and restores the font origin/depth
void DXRender2D::popMatrix()
{
    gDX.popUIMatrix();
    DXFont::sCurOrigin = DXFont::sOriginStack.back().first;
    DXFont::sCurDepth = DXFont::sOriginStack.back().second;
    DXFont::sOriginStack.pop_back();
}

// [LL] resets the UI matrix and the font origin/depth
void DXRender2D::loadIdentity()
{
    gDX.loadUIIdentity();
    DXFont::sCurOrigin.mX = 0;
    DXFont::sCurOrigin.mY = 0;
    DXFont::sCurDepth = 0.f;
}

// [LL] UI image by asset id from the provider, or null
LLPointer<DXUIImage> DXRender2D::getUIImageByID(const LLUUID& image_id, S32 priority)
{
    if (mImageProvider)
    {
        return mImageProvider->getUIImageByID(image_id, priority);
    }
    else
    {
        return NULL;
    }
}

// [LL] UI image by name from the provider, or null
LLPointer<DXUIImage> DXRender2D::getUIImage(const std::string& name, S32 priority)
{
    if (!name.empty() && mImageProvider)
        return mImageProvider->getUIImage(name, priority);
    else
        return NULL;
}

// [LL] called when the provider dies: forgets it
void DXRender2D::resetProvider()
{
    if (DXRender2D::instanceExists())
    {
        DXRender2D::getInstance()->mImageProvider = NULL;
    }
}

// +--------------------------------------------------------------------------+
// | DXImageProviderInterface - removal notification                          |
// +--------------------------------------------------------------------------+

// [LL] notifies every registered holder that the provider is gone
DXImageProviderInterface::~DXImageProviderInterface()
{
    for (callback_list_t::iterator iter = mCallbackList.begin(); iter != mCallbackList.end();)
    {
        callback_list_t::iterator curiter = iter++;
        (*curiter)();
    }
}

// [LL] registers a callback to run when the provider is destroyed
void DXImageProviderInterface::addOnRemovalCallback(callback_t func)
{
    if (!func)
    {
        return;
    }
    mCallbackList.push_back(func);
}

// [LL] unregisters a removal callback
void DXImageProviderInterface::deleteOnRemovalCallback(callback_t func)
{
    callback_list_t::iterator iter = std::find(mCallbackList.begin(), mCallbackList.end(), func);
    if (iter != mCallbackList.end())
    {
        mCallbackList.erase(iter);
    }
}
