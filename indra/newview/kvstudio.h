/**
 * @file kvstudio.h
 * @brief S24 Theme Studio - the window, and the drawing kit its tabs use
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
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

#pragma once

#include "kvuidraw.h"

#include <functional>
#include <map>

class LLLineEditor;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Theme Studio is one drawn view. Each tab is a free function in its own file,
// called every frame with a Canvas: it draws, and registers what each click or
// drag does. Those callbacks run LATER, after the function has returned, so
// they must capture by value (never [&] of a local). Rects are view-local,
// y up, inside the page rect given. Labels go through kvtr().
namespace kvstudio
{
    typedef std::function<void()> Click;
    typedef std::function<void(F32)> Drag;              // 0..1 along the control

    struct Hit { LLRect rect; Click click; Drag drag; };
    struct Scroll { LLRect rect; S32 offset = 0; S32 content = 0; };

    // lives as long as the window
    struct State
    {
        std::vector<Hit> hits;
        std::map<std::string, Scroll> scrolls;
        std::map<std::string, std::string> notes;       // a page's own remembered choices
        std::string status;
        LLLineEditor* name = nullptr;
        LLLineEditor* search = nullptr;
        S32 mouseX = -1, mouseY = -1;
        S32 tab = 0;
    };

    class Canvas
    {
    public:
        Canvas(State& state, kvui::TextList& text);

        State& state;
        LLColor4 accent, second;

        DXFont* font(bool bold = false) const;
        S32 lineHeight() const;

        // text is cut to max_w when max_w > 0; y is the top of the line
        void text(S32 x, S32 y, const std::string& s, const LLColor4& c, bool bold = false, S32 max_w = 0, DXFont::HAlign h = DXFont::LEFT);
        S32 wrapped(S32 x, S32 y, S32 w, const std::string& s, const LLColor4& c);      // returns the height used
        void heading(S32 x, S32 y, const std::string& s);                               // small caps-style, in the accent
        void fill(const LLRect& r, const LLColor4& c);
        void card(const LLRect& r);                                                     // a raised panel
        void outline(const LLRect& r, const LLColor4& c);
        bool hovered(const LLRect& r) const;

        void clickable(const LLRect& r, Click click);
        void button(const LLRect& r, const std::string& label, bool on, Click click, bool primary = false, bool enabled = true);
        void check(S32 x, S32 y, const std::string& label, bool on, Click click);       // 22 high
        void swatch(const LLRect& r, const LLColor4& c, bool selected, Click click);
        void slider(const LLRect& r, F32 frac, Drag drag);
        // label, slider, value text on one 24 high row
        void labelledSlider(S32 x, S32 y, S32 w, const std::string& label, F32 value, F32 min, F32 max, int decimals, std::function<void(F32)> set);
        // hue, saturation, lightness (and opacity) sliders with a swatch and hex text; returns the height used
        S32 colourEditor(S32 x, S32 y, S32 w, const LLColor4& colour, bool alpha, std::function<void(const LLColor4&)> set);

        // one row of choices for a setting: label at x, the choices wrapping to the right of label_w; returns the height used
        struct Choice { const char* label; LLSD value; };                               // label untranslated (KVTR_NOOP)
        S32 choices(S32 x, S32 y, S32 w, S32 label_w, const std::string& label, const std::string& setting, const std::vector<Choice>& list,
                    std::function<void()> picked = nullptr, bool enabled = true);              // picked: after a click

        // a scrolling region: draws nothing itself; returns the current offset. Set content to its full height.
        S32 scrollRegion(const std::string& key, const LLRect& r, S32 content);

        // the two real line editors, placed where asked for this frame
        std::string nameBox(const LLRect& r);
        std::string searchBox(const LLRect& r);

    private:
        kvui::TextList& mText;
    };

    void drawThemesPage(Canvas& c, const LLRect& r);    // kvstudio_themes.cpp
    void drawColourPage(Canvas& c, const LLRect& r);    // kvstudio_colour.cpp
    void drawItemsPage(Canvas& c, const LLRect& r);     // kvstudio_items.cpp
    void drawShapePage(Canvas& c, const LLRect& r);     // kvstudio_shape.cpp
    void drawEffectsPage(Canvas& c, const LLRect& r);   // kvstudio_colour.cpp
}

class KVFloaterThemeStudio : public LLFloater
{
public:
    KVFloaterThemeStudio(const LLSD& key) : LLFloater(key) {}

    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;

    void keep();
    void revert();
    bool hasChanges();      // since opening or the last Apply

private:
    LLSD mKept;             // the look to go back to
    LLFrameTimer mChangeCheck;
    bool mChanged = false;
};
