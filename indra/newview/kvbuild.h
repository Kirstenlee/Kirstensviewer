/**
 * @file kvbuild.h
 * @brief S24 Build Tools: the frame, tool row, tool options, command row and selection bar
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

#ifndef LL_KVBUILD_H
#define LL_KVBUILD_H

#include "llview.h"

#include <string>
#include <vector>

class LLFloaterTools;
class LLMenuItemGL;
class LLUICtrl;

// A titled group box on a tab page, drawn behind the controls that XUI lays over it.
class KVBuildSection : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Optional<std::string> label;
        Params() : label("label") {}
    };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVBuildSection(const Params& p);

private:
    std::string mTitle;
};

// The ground of the Build Tools floater (LLFloaterTools), drawn behind the real controls. The classic tool buttons,
// radio groups and check boxes stay in the floater, parked out of sight: updatePopup() still sets their state, this
// view reads it and presses them. The command row and Select list press the Build menu's own items, so what they do
// and when they are greyed out is exactly what the menu does.
class KVBuildView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // moves the classic controls into place, or out of sight; once, after the floater is built
    void arrange(LLFloaterTools* floater);

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    // the Select list lies over the tabs, so the floater draws it last and offers it the mouse first (floater coords)
    void drawOverlay();
    bool overlayMouseDown(S32 x, S32 y);
    void overlayHover(S32 x, S32 y);
    void closeOverlay() { mListOpen = false; }

protected:
    friend class LLUICtrlFactory;
    KVBuildView(const Params& p);

private:
    enum Action { A_NONE, A_BUTTON, A_CHECK, A_RADIO, A_MENU, A_SELECT, A_DISP };
    struct Hit { LLRect rect; Action action = A_NONE; LLUICtrl* ctrl = nullptr; std::string value; S32 index = 0; std::string tip; };
    struct Command
    {
        const char* item = "";      // the menu item's name inside the Build menu
        LLHandle<LLView> handle;
        bool enabled = false;
        bool checked = false;
    };

    LLMenuItemGL* menuItem(Command& command);
    void refreshCommands();
    void runCommand(S32 index);
    void press(const Hit& hit);
    void adoptCheckBoxes(LLView* view);
    void drawCheckBoxes();

    LLFloaterTools* mFloater = nullptr;
    std::vector<Hit> mHits;
    std::vector<Hit> mListHits;
    std::vector<Command> mCommands;
    std::vector<LLHandle<LLView>> mCheckBoxes;      // on the tab pages: their skin art is cleared and drawn here
    LLRect mSelectButton;
    F64 mRefreshed = 0.0;
    bool mListOpen = false;
    bool mInside = false;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    S32 mOverX = -1;
    S32 mOverY = -1;
};

#endif
