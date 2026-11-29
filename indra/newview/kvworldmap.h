/**
 * @file kvworldmap.h
 * @brief S24 World Map: the body of the World Map window, one custom-drawn view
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

#ifndef LL_KVWORLDMAP_H
#define LL_KVWORLDMAP_H

#include "llview.h"

// The body of the World Map floater (LLFloaterWorldMap): the layer chips, the find, selection and events cards, the zoom, and the
// tools laid over the map. The floater keeps all the logic. The real map (LLWorldMapView) is placed in the frame by this view;
// its classic buttons, check boxes, lists and spinners stay as hidden state that this view reads and presses.
class KVWorldMapView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // drawn by the floater after its children, in the floater's own coordinates: the tools over the map
    void drawOverlay();
    // the floater asks first, because the map covers these tools and would take the click
    bool overlayMouseDown(S32 x, S32 y);
    void overlayHover(S32 x, S32 y);

protected:
    friend class LLUICtrlFactory;
    KVWorldMapView(const Params& p);

private:
    struct Impl;
    Impl* mImpl = nullptr;

public:
    ~KVWorldMapView() override;
};

#endif  // LL_KVWORLDMAP_H
