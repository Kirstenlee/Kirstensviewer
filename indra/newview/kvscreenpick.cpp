/**
 * @file kvscreenpick.cpp
 * @brief S24 eyedropper: take any colour seen in the main view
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

#include "llviewerprecompiledheaders.h"

#include "kvscreenpick.h"

#include "DXReadback.h"
#include "DXSwapChain.h"
#include "lltoolmgr.h"
#include "llviewerwindow.h"
#include "llwindow.h"

KVScreenPick::KVScreenPick()
    : LLTool(std::string("ScreenPick"))
{
}

void KVScreenPick::begin(const void* owner, callback_t callback)
{
    if (mOwner) { end(LLColor4::black, CANCELLED); }
    mOwner = owner;
    mCallback = callback;
    mClicked = false;
    mOverWorld = false;
    LLToolMgr::getInstance()->setTransientTool(this);
}

void KVScreenPick::cancel(const void* owner)
{
    if (!isPicking(owner)) { return; }
    mOwner = nullptr;
    mCallback = nullptr;
    mClicked = false;
    if (LLToolMgr::getInstance()->getCurrentTool() == this) { LLToolMgr::getInstance()->clearTransientTool(); }
}

void KVScreenPick::end(const LLColor4& color, State state)
{
    const callback_t callback = mCallback;
    mOwner = nullptr;
    mCallback = nullptr;
    mClicked = false;
    if (callback) { callback(color, state); }
}

// the colour is read at the next frame, from the place clicked
bool KVScreenPick::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mClick.set(x, y);
    mClicked = true;
    return true;
}

bool KVScreenPick::handleMouseUp(S32 x, S32 y, MASK mask)
{
    LLToolMgr::getInstance()->clearTransientTool();
    return true;
}

bool KVScreenPick::handleHover(S32 x, S32 y, MASK mask)
{
    gViewerWindow->setCursor(UI_CURSOR_PIPETTE);
    mOverWorld = true;
    return true;
}

void KVScreenPick::sample()
{
    if (instanceExists()) { getInstance()->update(); }
}

void KVScreenPick::update()
{
    if (!mOwner) { return; }
    // another tool has taken over
    if (!mClicked && LLToolMgr::getInstance()->getCurrentTool() != this)
    {
        end(LLColor4::black, CANCELLED);
        return;
    }
    // no preview while the pointer is over the interface
    if (!mClicked && !mOverWorld) { return; }
    mOverWorld = false;

    const LLCoordYUp at = mClicked ? mClick : gViewerWindow->getCurrentMouse();
    const LLVector2& scale = gViewerWindow->getDisplayScale();
    const S32 x = llclamp(ll_round((F32)at.mX * scale.mV[VX]), 0, gDXSwapChain.getWidth() - 1);
    const S32 y = llclamp(ll_round((F32)at.mY * scale.mV[VY]), 0, gDXSwapChain.getHeight() - 1);

    U8 pixel[4] = { 0, 0, 0, 0 };
    bool read = false;
    if (ID3D11Texture2D* back_buffer = gDXSwapChain.getBackBufferTexture())
    {
        read = DXReadback::readPixels(back_buffer, x, gDXSwapChain.getHeight() - 1 - y, 1, 1, 4, pixel);
        back_buffer->Release();
    }
    const LLColor4 color(pixel[0] / 255.f, pixel[1] / 255.f, pixel[2] / 255.f, 1.f);
    if (mClicked)
    {
        end(color, read ? TAKEN : CANCELLED);
    }
    else if (read && mCallback)
    {
        mCallback(color, PREVIEW);
    }
}
