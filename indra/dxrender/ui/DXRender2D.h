/**
 * @file DXRender2D.h
 * @brief DXRender2D: UI image provider registry and UI matrix wrappers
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

#pragma once

#include "llpointer.h"
#include "llsingleton.h"
#include "llerror.h"
#include <list>
#include <string>

class DXUIImage;
class LLUUID;

// +--------------------------------------------------------------------------+
// | DXRender2D - UI image provider registry and UI matrix wrappers           |
// +--------------------------------------------------------------------------+

class DXImageProviderInterface;

// [LL] singleton holding the image provider; its static matrix wrappers also track the font origin and depth
class DXRender2D : public LLSimpleton<DXRender2D>
{
    LOG_CLASS(DXRender2D);
public:
    DXRender2D(DXImageProviderInterface* image_provider);
    ~DXRender2D();

    static void pushMatrix();
    static void popMatrix();
    static void loadIdentity();
    static void translate(F32 x, F32 y, F32 z = 0.0f);

    LLPointer<DXUIImage> getUIImageByID(const LLUUID& image_id, S32 priority = 0);
    LLPointer<DXUIImage> getUIImage(const std::string& name, S32 priority = 0);

protected:
    // called when the provider dies so DXRender2D drops its pointer
    static void resetProvider();

private:
    DXImageProviderInterface* mImageProvider;
};

// [LL] image source for DXRender2D; notifies registered holders when it is destroyed
class DXImageProviderInterface
{
protected:
    DXImageProviderInterface() {};
    virtual ~DXImageProviderInterface();
public:
    virtual LLPointer<DXUIImage> getUIImage(const std::string& name, S32 priority) = 0;
    virtual LLPointer<DXUIImage> getUIImageByID(const LLUUID& id, S32 priority) = 0;
    virtual void cleanUp() = 0;

    typedef void(*callback_t)();
    void addOnRemovalCallback(callback_t func);
    void deleteOnRemovalCallback(callback_t func);

private:
    typedef std::list< callback_t > callback_list_t;
    callback_list_t mCallbackList;
};
