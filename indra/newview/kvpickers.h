/**
 * @file kvpickers.h
 * @brief S24 colour and texture pickers: the ground drawn behind their controls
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

#ifndef LL_KVPICKERS_H
#define LL_KVPICKERS_H

#include "llview.h"
#include "v4color.h"

#include <functional>
#include <string>
#include <vector>

class LLButton;
class LLCheckBoxCtrl;

// The ground of a picker floater: backdrop, title line, window colours and any drawn buttons the floater asks for.
// Real push buttons and check boxes have their skin art cleared and are drawn here, behind their own labels.
class KVPickView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // 0 off, 1 lit, 2 cannot be pressed, 3 not shown
    typedef std::function<S32()> state_t;
    // how a real button is drawn: ordinary, one that moves money, one that gives land up, or a tab
    enum EFace { FACE_PLAIN, FACE_MONEY, FACE_DANGER, FACE_TAB, FACE_GO, FACE_STOP };

    void setTitleText(const std::string& title) { mTitle = title; }
    // only the underlay, faces and ticks: no backdrop, title or window colours (for use inside a scrolled page)
    void setPlain(bool plain) { mPlain = plain; }
    // drawn over the backdrop and under the buttons; given the accent colour
    void setUnderlay(std::function<void(const LLColor4&)> underlay) { mUnderlay = underlay; }
    // a drawn button: x from the left (negative: from the right edge), from_top down from the top of this view
    void addChip(const std::string& label, S32 x, S32 from_top, S32 w, S32 h, std::function<void()> press,
                 const std::string& tip = std::string(), state_t state = state_t());
    void addFace(LLButton* button, EFace style = FACE_PLAIN);
    void addCheck(LLCheckBoxCtrl* check);
    // draw the tick boxes as on/off switches; the caller makes room for them beside the labels
    void setSwitches(bool switches) { mSwitches = switches; }

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVPickView(const Params& p);

private:
    struct Chip { std::string label, tip; S32 x, from_top, w, h; std::function<void()> press; state_t state; };
    struct Face { LLHandle<LLView> button; EFace style; };

    LLRect chipRect(const Chip& chip) const;
    LLRect dispRect() const;

    std::string mTitle;
    bool mPlain = false;
    bool mSwitches = false;
    std::function<void(const LLColor4&)> mUnderlay;
    std::vector<Chip> mChips;
    std::vector<Face> mFaces;
    std::vector<LLHandle<LLView>> mChecks;
    bool mInside = false;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
};

#endif
