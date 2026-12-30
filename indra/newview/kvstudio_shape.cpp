/**
 * @file kvstudio_shape.cpp
 * @brief S24 Theme Studio - shape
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

#include "llviewerprecompiledheaders.h"

#include "kvstudio.h"

#include "kvlang.h"
#include "kvthemefile.h"
#include "kvtoolbar.h"
#include "llfloaterreg.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"

#include <set>

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// Three tabs. Shape: window frames, opacity, buttons, menus and bars. Chat:
// chat and name tag colours, and the windows with a look of their own.
// S24 Preferences. Sections: SHARED, SHAPE, CHAT, PICTURE.
namespace
{
    typedef std::vector<kvstudio::Canvas::Choice> Choices;

    // +---------------------------------------------------------------------+
    // | SHARED                                                              |
    // +---------------------------------------------------------------------+
    // a label of any length, then the kit's slider starting label_w along
    void settingSlider(kvstudio::Canvas& c, S32 x, S32 y, S32 w, S32 label_w, const std::string& label,
                       const std::string& setting, F32 min, F32 max, int decimals)
    {
        LLControlVariable* control = gSavedSettings.getControl(setting);
        if (!control) { return; }
        c.text(x, y - 5, label, kvpalette::tone(kvpalette::T_TEXT), false, label_w - 8);
        c.labelledSlider(x + label_w - 122, y, w - label_w + 122, std::string(), (F32)control->getValue().asReal(), min, max, decimals,
                         [setting](F32 v)
        {
            if (LLControlVariable* s = gSavedSettings.getControl(setting)) { s->setValue(LLSD((F64)v)); }
        });
    }

    // a scrolling column: rows that are not wholly inside are neither drawn nor clickable
    struct Column
    {
        kvstudio::Canvas& c;
        LLRect r;
        S32 start, y;

        Column(kvstudio::Canvas& canvas, const LLRect& rect, const std::string& key)
            : c(canvas), r(rect), start(rect.mTop + canvas.state.scrolls[key].offset), y(start) {}

        // true when a row of this height at y is to be drawn
        bool shows(S32 h) const { return y <= r.mTop && y - h >= r.mBottom; }

        void heading(const std::string& s)
        {
            if (shows(18)) { c.heading(r.mLeft, y - 2, s); }
            y -= 22;
        }

        void choices(S32 label_w, const char* label, const std::string& setting, const Choices& list, std::function<void()> picked = nullptr, bool enabled = true)
        {
            // the same wrapping Canvas::choices does, to know the height before drawing
            const S32 w = r.getWidth() - 10;
            S32 cx = label_w;
            S32 lines = 1;
            for (const auto& choice : list)
            {
                const S32 bw = (S32)c.font()->getWidth(kvtr(choice.label)) + 22;
                if (cx + bw > w && cx > label_w) { cx = label_w; ++lines; }
                cx += bw + 4;
            }
            const S32 h = lines * 28;
            if (shows(h)) { c.choices(r.mLeft, y, w, label_w, kvtr(label), setting, list, picked, enabled); }
            y -= h;
        }

        // dimmed words over the full width
        void note(const std::string& s)
        {
            const S32 w = llmin(r.getWidth() - 10, 560);
            S32 h = ((S32)c.font()->getWidth(s) / llmax(1, w) + 2) * c.lineHeight();
            if (shows(h)) { h = c.wrapped(r.mLeft, y, w, s, kvpalette::tone(kvpalette::T_DIM)); }
            y -= h + 8;
        }

        void slider(S32 label_w, const char* label, const std::string& setting, F32 min, F32 max)
        {
            if (shows(24)) { settingSlider(c, r.mLeft, y, llmin(r.getWidth() - 10, 560), label_w, kvtr(label), setting, min, max, 2); }
            y -= 26;
        }

        void finish(const std::string& key) { c.scrollRegion(key, r, start - y); }
    };

    // +---------------------------------------------------------------------+
    // | SHAPE                                                               |
    // +---------------------------------------------------------------------+
    // the style goes through kvtoolbar, which also changes the bar's labels for "icons"
    void toolbarRow(Column& col, S32 label_w, const char* label, LLToolBarEnums::EToolBarLocation bar)
    {
        static const char* const kStyles[kvtoolbar::STYLE_COUNT] =
            { KVTR_NOOP("Glow on hover"), KVTR_NOOP("Sleep and rise"), KVTR_NOOP("Icons, floating names") };
        if (col.shows(28))
        {
            kvstudio::Canvas& c = col.c;
            c.text(col.r.mLeft, col.y - 5, kvtr(label), kvpalette::tone(kvpalette::T_TEXT), false, label_w - 8);
            const kvtoolbar::EStyle now = kvtoolbar::style(bar);
            S32 x = col.r.mLeft + label_w;
            for (S32 i = 0; i < kvtoolbar::STYLE_COUNT; ++i)
            {
                const std::string name = kvtr(kStyles[i]);
                const S32 bw = (S32)c.font()->getWidth(name) + 22;
                c.button(LLRect(x, col.y, x + bw, col.y - 23), name, now == i,
                         [bar, i]() { kvtoolbar::setStyle(bar, (kvtoolbar::EStyle)i); });
                x += bw + 4;
            }
        }
        col.y -= 28;
    }

    // windows with elements in KVWindowFrames, or a colourway other than Auto in KVWindowThemes
    void ownLooks(Column& col)
    {
        kvstudio::Canvas& c = col.c;
        const LLRect& r = col.r;
        const LLSD themes = gSavedSettings.getLLSD("KVWindowThemes");
        const LLSD frames = gSavedSettings.getLLSD("KVWindowFrames");
        std::set<std::string> windows;
        for (auto it = themes.beginMap(); it != themes.endMap(); ++it)
        {
            if (it->second.asInteger() != 0) { windows.insert(it->first); }
        }
        for (auto it = frames.beginMap(); it != frames.endMap(); ++it)
        {
            if (it->second.size() > 0) { windows.insert(it->first); }
        }
        if (windows.empty())
        {
            if (col.shows(22)) { c.text(r.mLeft, col.y - 5, kvtr("Every window follows the theme."), kvpalette::tone(kvpalette::T_MUTE)); }
            col.y -= 26;
            return;
        }

        for (const std::string& window : windows)
        {
            if (col.shows(26))
            {
                LLFloater* floater = LLFloaterReg::findInstance(window);
                std::string title = floater ? floater->getTitle() : std::string();
                if (title.empty()) { title = window; }
                const bool frame = frames[window].size() > 0;
                const bool colour = themes[window].asInteger() != 0;
                const std::string what = frame && colour ? kvtr("Frame and colour") : frame ? kvtr("Frame") : kvtr("Colour");
                const S32 bx = r.mRight - 94;
                c.text(r.mLeft, col.y - 5, title, kvpalette::tone(kvpalette::T_TEXT), false, bx - r.mLeft - 128);
                c.text(bx - 8, col.y - 5, what, kvpalette::tone(kvpalette::T_DIM), false, 112, DXFont::RIGHT);
                c.button(LLRect(bx, col.y, r.mRight - 10, col.y - 23), kvtr("Reset"), false, [window]()
                {
                    for (const char* key : { "KVWindowThemes", "KVWindowFrames" })
                    {
                        LLSD all = gSavedSettings.getLLSD(key);
                        all.erase(window);
                        gSavedSettings.setLLSD(key, all);
                    }
                });
            }
            col.y -= 26;
        }
    }
}

// +-------------------------------------------------------------------------+
// | SHAPE PAGE                                                              |
// +-------------------------------------------------------------------------+
void kvstudio::drawShapePage(Canvas& c, const LLRect& r)
{
    const S32 label_w = 180;
    Column col(c, LLRect(r.mLeft + 6, r.mTop, r.mRight, r.mBottom), "shape");

    col.heading(kvtr("Window design"));
    col.choices(label_w, KVTR_NOOP("Window design"), "KVFrameDesign",
                { { KVTR_NOOP("Glass Slate"), "glass" }, { KVTR_NOOP("Cut Deck"), "cut" },
                  { KVTR_NOOP("Frameless"), "frameless" }, { KVTR_NOOP("Classic"), "classic" } },
                []()
                {
                    // the rows below are laid over the design: a new pick starts from the design as it is
                    for (const char* element : { "KVFrameCorner", "KVFrameShadow", "KVFrameOutline", "KVFrameFocus",
                                                 "KVFrameTitle", "KVFrameHeader", "KVFrameOpacity", "KVFrameBlur" })
                    {
                        gSavedSettings.setString(element, "auto");
                    }
                });
    col.note(kvtr("Classic uses the old window pictures, so the choices below do not apply to it. Popped-out windows are "
                  "always square, with no shadow, glow or blur. Frosted blur needs a see-through window."));
    const bool drawn = gSavedSettings.getString("KVFrameDesign") != "classic";
    col.choices(label_w, KVTR_NOOP("Corners"), "KVFrameCorner",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Square"), "square" },
                  { KVTR_NOOP("Rounded"), "round" }, { KVTR_NOOP("Chamfer"), "chamfer" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Drop shadow"), "KVFrameShadow",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Off"), "off" },
                  { KVTR_NOOP("Hard edge"), "hard" }, { KVTR_NOOP("Soft"), "soft" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Outline"), "KVFrameOutline",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("None"), "none" }, { KVTR_NOOP("Hairline"), "hair" },
                  { KVTR_NOOP("Accent"), "accent" }, { KVTR_NOOP("Gradient"), "gradient" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Focus highlight"), "KVFrameFocus",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("None"), "none" }, { KVTR_NOOP("Top line"), "line" },
                  { KVTR_NOOP("Outline"), "outline" }, { KVTR_NOOP("Glow"), "glow" }, { KVTR_NOOP("Line and shadow"), "all" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Title bar"), "KVFrameTitle",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Separate"), "separate" },
                  { KVTR_NOOP("Merged"), "merged" }, { KVTR_NOOP("None"), "none" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Title strip"), "KVFrameHeader",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Strip"), "bar" }, { KVTR_NOOP("Plain"), "plain" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("See-through"), "KVFrameOpacity",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Follow opacity settings"), "follow" },
                  { KVTR_NOOP("Solid"), "solid" }, { KVTR_NOOP("Light glass"), "glass" }, { KVTR_NOOP("Clear glass"), "clear" } }, nullptr, drawn);
    col.choices(label_w, KVTR_NOOP("Frosted blur"), "KVFrameBlur",
                { { KVTR_NOOP("As the design has it"), "auto" }, { KVTR_NOOP("Off"), "off" }, { KVTR_NOOP("On"), "on" } }, nullptr, drawn);
    if (col.shows(23))
    {
        const std::string label = kvtr("Reset every window to the default");
        const S32 x = col.r.mLeft + label_w;
        c.button(LLRect(x, col.y, x + (S32)c.font()->getWidth(label) + 22, col.y - 23), label, false,
                 []() { gSavedSettings.setLLSD("KVWindowFrames", LLSD::emptyMap()); });
    }
    col.y -= 34;

    col.heading(kvtr("Opacity"));
    col.slider(label_w, KVTR_NOOP("Glass"), "KVWindowGlass", 0.2f, 1.f);
    col.slider(label_w, KVTR_NOOP("Active window opacity"), "ActiveFloaterTransparency", 0.f, 1.f);
    col.slider(label_w, KVTR_NOOP("Inactive window opacity"), "InactiveFloaterTransparency", 0.f, 1.f);
    col.slider(label_w, KVTR_NOOP("Menu transparency"), "KVMenuTransparency", 0.f, 0.65f);
    col.slider(label_w, KVTR_NOOP("Name tag background opacity"), "ChatBubbleOpacity", 0.f, 1.f);
    col.y -= 8;

    col.heading(kvtr("Buttons, menus and bars"));
    col.choices(label_w, KVTR_NOOP("Button style"), "KVButtonStyle",
                { { KVTR_NOOP("Pill"), 1 }, { KVTR_NOOP("Key"), 2 }, { KVTR_NOOP("Soft"), 3 }, { KVTR_NOOP("Classic"), 0 } });
    // the Classic button style uses the skin's own pictures for these
    col.choices(label_w, KVTR_NOOP("Window buttons"), "KVWindowButtonStyle",
                { { KVTR_NOOP("Themed"), 0 }, { KVTR_NOOP("Standard"), 1 }, { KVTR_NOOP("Greyscale"), 2 },
                  { KVTR_NOOP("Round"), 3 }, { KVTR_NOOP("Minimal"), 4 } },
                nullptr, gSavedSettings.getS32("KVButtonStyle") != 0);
    col.choices(label_w, KVTR_NOOP("Right-click menu"), "KVMenuStyle",
                { { KVTR_NOOP("S24 Glass"), 1 }, { KVTR_NOOP("Starship"), 2 }, { KVTR_NOOP("Cyber"), 3 }, { KVTR_NOOP("Classic"), 0 } });
    col.choices(label_w, KVTR_NOOP("Top of screen"), "KVTopStyle",
                { { KVTR_NOOP("Classic"), 0 }, { KVTR_NOOP("Living centre"), 1 }, { KVTR_NOOP("Clusters"), 2 } });
    col.choices(label_w, KVTR_NOOP("Top bar"), "KVTopBarStyle",
                { { KVTR_NOOP("Docked bar"), 0 }, { KVTR_NOOP("Floating glass bar"), 1 }, { KVTR_NOOP("Pill"), 2 } });
    toolbarRow(col, label_w, KVTR_NOOP("Left toolbar"), LLToolBarEnums::TOOLBAR_LEFT);
    toolbarRow(col, label_w, KVTR_NOOP("Right toolbar"), LLToolBarEnums::TOOLBAR_RIGHT);
    toolbarRow(col, label_w, KVTR_NOOP("Bottom toolbar"), LLToolBarEnums::TOOLBAR_BOTTOM);
    col.y -= 8;

    col.heading(kvtr("Interface tone"));
    if (col.shows(22))
    {
        const bool grey = gSavedSettings.getBOOL("RenderUIGrayscale");
        c.check(col.r.mLeft, col.y, kvtr("Grayscale"), grey, [grey]() { gSavedSettings.setBOOL("RenderUIGrayscale", !grey); });
    }
    col.y -= 26;
    col.slider(label_w, KVTR_NOOP("Contrast"), "RenderUIContrast", 0.5f, 2.f);
    col.slider(label_w, KVTR_NOOP("Shine"), "RenderUIShine", 0.f, 1.f);
    col.y -= 8;

    col.heading(kvtr("Hue shift by area"));
    col.slider(label_w, KVTR_NOOP("Windows and panels"), "RenderUIHueShiftFloaters", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Menu bar and pie menu"), "RenderUIHueShiftMenus", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Buttons and icons"), "RenderUIHueShiftControls", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Text, chat and tooltips"), "RenderUIHueShiftText", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Inventory"), "RenderUIHueShiftInventory", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Map and world overlays"), "RenderUIHueShiftMap", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Script editor"), "RenderUIHueShiftScript", -180.f, 180.f);
    col.slider(label_w, KVTR_NOOP("Everything else"), "RenderUIHueShiftMisc", -180.f, 180.f);
    col.y -= 8;

    col.heading(kvtr("Windows with their own look"));
    ownLooks(col);
    col.finish("shape");
}
