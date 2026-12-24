/**
 * @file kvdropdown.h
 * @brief S24 top bar drop-downs: the drawn glass panel the four small pull-downs are built on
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

#ifndef LL_KVDROPDOWN_H
#define LL_KVDROPDOWN_H

#include "llpanelpulldown.h"
#include "kvuidraw.h"

#include <functional>
#include <string>
#include <vector>

// the ground the drop-downs and the pop-up tips stand on; returns its top colour
LLColor4 kvDrawGlass(const LLRect& r, F32 alpha);

// +--------------------------------------------------------------------------+
// | KVDropPanel - a drop-down drawn by code. The subclass lays its contents  |
// | out in layout(), top to bottom; the same pass measures the panel, draws  |
// | it and records what can be clicked, so the three cannot disagree.        |
// +--------------------------------------------------------------------------+
class KVDropPanel : public LLPanelPulldown
{
public:
    // sizes the panel for its contents and puts it under the top bar control, kept on screen
    void openUnder(LLView* anchor);

    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseCaptureLost() override;

protected:
    typedef std::function<void()> click_t;
    typedef std::function<void(F32)> drag_t;

    struct Pill
    {
        std::string label;
        bool enabled;
        bool on;
        click_t click;
    };

    explicit KVDropPanel(S32 width) : mWidth(width) {}

    virtual void layout() = 0;
    void drawContent() override;

    // ---- building blocks, for use inside layout() only ----
    LLRect take(S32 height, S32 gap = 0);           // the next band of the panel
    void skip(S32 height) { mY += height; }
    void header(const std::string& title);
    void separator();
    void note(const std::string& text);
    void pills(const std::vector<Pill>& row);
    void listRow(const std::string& name, bool active, click_t click);
    void slider(const LLRect& r, F32 value, bool enabled, drag_t drag);
    void fill(const LLRect& r, const LLColor4& color);
    void circle(F32 x, F32 y, F32 radius, const LLColor4& color);
    void text(const std::string& s, const DXFont* font, S32 x, S32 mid_y, const LLColor4& color, S32 max_width,
              DXFont::HAlign align = DXFont::LEFT);
    void hit(const LLRect& r, click_t click, const std::string& tip = std::string(), drag_t drag = nullptr);

    bool hovering(const LLRect& r) const { return !mMeasuring && r.pointInRect(mMouseX, mMouseY); }

    // a list longer than max_rows scrolls: returns the first row to show
    S32 scrollFirst(S32 count, S32 max_rows);

    const LLColor4& accent() const { return mAccent; }
    LLColor4 ink(F32 alpha = 1.f) const { const LLColor4& t = kvpalette::tone(kvpalette::T_TEXT); return LLColor4(t.mV[0], t.mV[1], t.mV[2], alpha); }

private:
    struct Hit
    {
        LLRect rect;
        click_t click;
        drag_t drag;
        std::string tip;
    };

    S32 measure();
    void run();
    const Hit* hitAt(S32 x, S32 y) const;
    void dragTo(S32 x);
    LLColor4 faded(const LLColor4& c) const { return LLColor4(c.mV[0], c.mV[1], c.mV[2], c.mV[3] * mAlpha); }

    std::vector<Hit> mHits;
    kvui::TextList mText;
    LLColor4 mAccent;
    S32 mWidth;
    S32 mY = 0;
    S32 mTop = 0;
    S32 mNotchX = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    F32 mAlpha = 1.f;
    bool mMeasuring = false;

    Hit mPressed;
    bool mDown = false;
};

#endif
