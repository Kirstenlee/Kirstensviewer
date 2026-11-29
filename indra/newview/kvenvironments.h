/**
 * @file kvenvironments.h
 * @brief S24 My Environments: inventory settings and the shipped Windlight presets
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

#ifndef LL_KVENVIRONMENTS_H
#define LL_KVENVIRONMENTS_H

#include "llview.h"

#include <string>
#include <vector>

// The body of the My Environments floater (LLFloaterMyEnvironment). The inventory tab places the real inventory list; its
// type check boxes, delete button and menus stay as the floater's own. The Windlight tab lists the presets that ship with
// the viewer, which apply to what you see only.
class KVEnvironmentsView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // up, down and return in the preset list; false when not for it
    bool listKey(KEY key, MASK mask);

protected:
    friend class LLUICtrlFactory;
    KVEnvironmentsView(const Params& p) : LLView(p) {}

private:
    enum Action { A_NONE, A_DISP, A_TAB, A_KIND, A_FOLDERS, A_PREVIEW, A_ROW, A_APPLY, A_EDIT, A_DELETE, A_SHARED };
    struct Hit { LLRect rect; Action action = A_NONE; S32 index = 0; };
    struct Preset { std::string name; std::string path; S32 kind = 0; };    // sky, water, day

    void loadPresets();
    void gatherPresets();
    void choose(S32 shown, bool apply);
    void applyPreset();

    S32 mTab = 0;
    bool mLoaded = false;
    bool mPreview = false;
    std::vector<Preset> mPresets;
    std::vector<S32> mShown;        // the presets passing the filters
    S32 mSelected = -1;             // index into mPresets
    S32 mScroll = 0;
    S32 mPage = 1;
    std::string mSeeing;            // the name of what was last applied from here
    std::string mNote;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif  // LL_KVENVIRONMENTS_H
