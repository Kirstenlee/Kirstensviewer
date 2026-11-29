/**
 * @file kvscreenpick.h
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

#ifndef LL_KVSCREENPICK_H
#define LL_KVSCREENPICK_H

#include "llcoord.h"
#include "llsingleton.h"
#include "lltool.h"
#include "v4color.h"

#include <functional>

// A transient tool that reads the drawn 3D view under the pointer, before any interface goes on top of it: sky, water,
// textures and skin all as lit. While active the owner is given the colour under the pointer; a click takes it.
class KVScreenPick : public LLTool, public LLSingleton<KVScreenPick>
{
    LLSINGLETON(KVScreenPick);

public:
    enum State { PREVIEW, TAKEN, CANCELLED };
    typedef std::function<void(const LLColor4&, State)> callback_t;

    void begin(const void* owner, callback_t callback);
    // does nothing unless this owner's pick is running
    void cancel(const void* owner);
    bool isPicking(const void* owner) const { return owner && mOwner == owner; }

    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;

    // from render_ui(), once the scene is in the back buffer
    static void sample();

private:
    void update();
    void end(const LLColor4& color, State state);

    const void* mOwner = nullptr;
    callback_t mCallback;
    LLCoordYUp mClick;
    bool mClicked = false;
    bool mOverWorld = false;
};

#endif
