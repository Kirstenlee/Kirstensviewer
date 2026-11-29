/**
 * @file kvlandtabs.h
 * @brief S24 About Land: a tab for each of several parcels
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

#ifndef LL_KVLANDTABS_H
#define LL_KVLANDTABS_H

#include "lltimer.h"
#include "llview.h"
#include "v3dmath.h"

#include <string>
#include <vector>

// The viewer holds one selected parcel, and every land transaction acts on it. A tab here is therefore a bookmark: the
// one in use is the parcel actually selected, and choosing another selects that one afresh. The nine pages are hidden
// from the moment of asking until the server's answer is shown to be for that parcel.
class KVLandTabs : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // About Land was opened: the parcel it was opened on gets a tab
    void opened();

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVLandTabs(const Params& p);

private:
    struct Plot
    {
        U64 handle = 0;
        std::string region, name;
        LLVector3d point;
        S32 local_id = 0;
        S32 area = 0;
    };
    enum Action { A_PLOT, A_CLOSE, A_ADD, A_TELEPORT, A_MAP, A_ACCEPT, A_RETRY };
    struct Hit { LLRect rect; Action action; S32 index; std::string tip; };

    void load();
    void save() const;
    void update();
    void choose(S32 index);
    // asks for the parcel at a place, safely; index -1 for one without a tab yet
    void request(const LLVector3d& point, U64 handle, S32 index);
    void showPages(bool show);
    S32 findPlot(U64 handle, S32 local_id) const;
    // the selected parcel, once the server has answered for the place asked about
    bool settled(Plot& plot) const;
    void remember(const Plot& plot, bool add);
    void press(const Hit& hit);

    LLHandle<LLView> mPages;    // the nine pages: looked up once, asked about every frame
    std::vector<Plot> mPlots;
    std::vector<Hit> mHits;
    LLTimer mAsked;
    LLVector3d mPoint;          // the place asked about
    U64 mHandle = 0;            // and its region
    S32 mPending = -1;          // the tab waited for, -1 for none or a new place
    bool mWaiting = false;
    bool mAdd = false;          // give the next settled parcel a tab
    S32 mFar = -1;              // a tab shown as a card because its region is out of reach
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif
