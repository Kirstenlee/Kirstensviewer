/**
 * @file kvwebframe.h
 * @brief S24 frame for the Search and Marketplace windows: toolbar, shortcuts and footer drawn around their web page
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

#ifndef KV_KVWEBFRAME_H
#define KV_KVWEBFRAME_H

#include "llframetimer.h"
#include "llview.h"
#include "llviewermediaobserver.h"

#include <string>
#include <vector>

class LLLineEditor;
class LLMediaCtrl;

class KVWebFrameView : public LLView, public LLViewerMediaObserver
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // the page this frames, and the search box over the toolbar (null for the Marketplace)
    void watch(LLMediaCtrl* web, LLLineEditor* search);

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    void handleMediaEvent(LLPluginClassMedia* self, EMediaEvent event) override;

    friend class LLUICtrlFactory;

private:
    KVWebFrameView(const Params& p) : LLView(p) {}

    enum Action { A_DISP, A_BACK, A_FORWARD, A_HOME, A_RELOAD, A_SEARCH, A_CHIP, A_COPY, A_BROWSER, A_LISTINGS, A_RECEIVED, A_BUY, A_RATINGS };
    struct Hit { LLRect rect; Action action; S32 index; std::string tip; };

    void act(Action action, S32 index);
    void runSearch();
    void goHome();
    LLMediaCtrl* web() const;
    LLLineEditor* searchBox() const;

    LLHandle<LLView> mWeb, mSearch;
    std::vector<Hit> mHits;
    std::string mTitle;     // the page's own title
    std::string mHover;     // the address of the link under the pointer
    LLFrameTimer mLoadTimer;
    bool mLoading = false;
    bool mFailed = false;
    bool mWasPopped = false;
    S32 mChip = 0;
    S32 mSearchSerial = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
};

#endif // KV_KVWEBFRAME_H
