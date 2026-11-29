/**
 * @file kvcamera.h
 * @brief S24 Camera Controls: the orbit dial, track pad, zoom and quick views, with the presets, lens, guides and recorder one arrow away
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

#ifndef LL_KVCAMERA_H
#define LL_KVCAMERA_H

#include "llview.h"

// The whole body of the Camera Controls floater (LLFloaterCamera): one custom-drawn view. The floater owns the camera
// modes, the presets and the recorder; this view draws them and sends the clicks back.
class KVCameraView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // the size the floater should have right now: compact, or opened to the tab that is showing
    S32 desiredWidth();
    S32 desiredHeight();

    // the list of saved presets changed
    void presetsChanged() { mPresetsDirty = true; }

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    void onMouseCaptureLost() override;

protected:
    friend class LLUICtrlFactory;
    KVCameraView(const Params& p);

private:
    struct Hit;
    struct Impl;
    Impl* mImpl = nullptr;
    bool mPresetsDirty = true;

public:
    ~KVCameraView() override;
};

#endif  // LL_KVCAMERA_H
