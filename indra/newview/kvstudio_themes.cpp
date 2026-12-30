/**
 * @file kvstudio_themes.cpp
 * @brief S24 Theme Studio - themes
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
#include "kvpalette.h"
#include "kvthemefile.h"
#include "llfilepicker.h"
#include "llfloaterreg.h"
#include "llframetimer.h"
#include "llviewermenufile.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// The Themes tab: a scrolling grid of theme cards (click applies), then Save
// as my theme, Import, Export and Delete. The list is cached and only read
// again after a change or when the tab is re-entered. File picker replies run
// later and hold no window references: they leave a message and a rescan flag
// here, picked up by the next draw.
namespace
{
    std::vector<kvthemefile::Entry> sThemes;
    bool sRescan = true;
    U32 sLastFrame = 0;
    std::string sMessage;

    constexpr S32 CARD_H = 66;
    constexpr S32 GAP = 6;

    // +---------------------------------------------------------------------+
    // | FILE PICKER                                                         |
    // +---------------------------------------------------------------------+
    void importTheme()
    {
        LLFilePickerReplyThread::startPicker(
            [](const std::vector<std::string>& files, LLFilePicker::ELoadFilter, LLFilePicker::ESaveFilter)
            {
                if (files.empty()) { return; }
                std::string name, error;
                if (!kvthemefile::importFile(files[0], name, error)) { sMessage = error; return; }
                sRescan = true;
                sMessage = kvtrf("Imported [NAME].", { { "[NAME]", name } });
                // applied only while the window is open, so that Revert still covers it
                LLFloater* studio = LLFloaterReg::findTypedInstance<KVFloaterThemeStudio>("kv_theme_studio");
                if (studio && studio->isShown() && !kvthemefile::applyFile(files[0], error)) { sMessage = error; }
            },
            LLFilePicker::FFLOAD_XML, false);
    }

    void exportTheme(const std::string& name, bool all_colours)
    {
        // the look is taken now, not when the picker closes
        const LLSD theme = kvthemefile::capture(name, all_colours);
        std::string file;
        for (const char ch : name)
        {
            if (std::string("\\/:*?\"<>|.").find(ch) == std::string::npos) { file += ch; }
        }
        if (file.empty()) { file = "theme"; }
        LLFilePickerReplyThread::startPicker(
            [theme](const std::vector<std::string>& files, LLFilePicker::ELoadFilter, LLFilePicker::ESaveFilter)
            {
                if (files.empty()) { return; }
                sMessage = kvthemefile::save(theme, files[0]) ? kvtr("Theme exported.") : kvtr("The theme could not be exported.");
                sRescan = true;
            },
            LLFilePicker::FFSAVE_XML, file + ".xml");
    }

    // +---------------------------------------------------------------------+
    // | CARDS                                                               |
    // +---------------------------------------------------------------------+
    void drawCard(kvstudio::Canvas& c, const LLRect& r, const kvthemefile::Entry& e, bool current)
    {
        c.card(r);
        if (c.hovered(r)) { c.fill(LLRect(r.mLeft + 2, r.mTop - 2, r.mRight - 2, r.mBottom + 2), kvpalette::veil(0.06f)); }
        if (current) { c.outline(r, c.accent); c.outline(LLRect(r.mLeft + 1, r.mTop - 1, r.mRight - 1, r.mBottom + 1), c.accent); }

        c.text(r.mLeft + 8, r.mTop - 6, e.name, kvpalette::tone(kvpalette::T_TEXT), true, r.getWidth() - 16);

        const LLColor4* dots[3] = { &e.accent, &e.second, &e.ground };
        for (S32 i = 0; i < 3; ++i)
        {
            const S32 x = r.mLeft + 8 + i * 22;
            c.swatch(LLRect(x, r.mBottom + 22, x + 18, r.mBottom + 8), *dots[i], false, kvstudio::Click());
        }
        std::string tag = e.builtin ? kvtr("Built-in") : kvtr("Yours");
        if (e.light) { tag += " - " + kvtr("Light theme"); }
        // a line of its own: beside the swatches a long tag ran over them
        c.text(r.mLeft + 8, r.mTop - 24, tag, kvpalette::tone(e.light ? kvpalette::T_WARN : kvpalette::T_DIM), false, r.getWidth() - 16);
    }

    void drawCards(kvstudio::Canvas& c, const LLRect& area)
    {
        if (sThemes.empty())
        {
            c.text(area.mLeft, area.mTop - 4, kvtr("No themes were found."), kvpalette::tone(kvpalette::T_DIM));
            return;
        }
        const S32 width = area.getWidth() - 10;     // room for the scroll thumb
        const S32 cols = llmax(1, (width + GAP) / (184 + GAP));
        const S32 card_w = (width - (cols - 1) * GAP) / cols;
        const S32 row_h = CARD_H + GAP;
        const S32 rows = ((S32)sThemes.size() + cols - 1) / cols;
        const S32 visible = llmax(1, (area.getHeight() + GAP) / row_h);
        // whole rows only: nothing is clipped, so a part row is not drawn
        const S32 content = rows <= visible ? rows * row_h - GAP : area.getHeight() + (rows - visible) * row_h;
        const S32 first = (c.scrollRegion("themes", area, content) + row_h / 2) / row_h;

        const std::string now = kvthemefile::currentName();
        kvstudio::State* state = &c.state;
        for (S32 i = first * cols; i < (S32)sThemes.size() && i < (first + visible) * cols; ++i)
        {
            const kvthemefile::Entry& e = sThemes[i];
            const S32 x = area.mLeft + (i % cols) * (card_w + GAP);
            const S32 y = area.mTop - (i / cols - first) * row_h;
            const LLRect r(x, y, x + card_w, y - CARD_H);
            drawCard(c, r, e, e.name == now);
            const std::string path = e.path, name = e.name;
            c.clickable(r, [state, path, name]()
            {
                std::string error;
                state->notes.erase("theme_delete");
                state->status = kvthemefile::applyFile(path, error) ? kvtrf("Applied [NAME].", { { "[NAME]", name } }) : error;
            });
        }
    }
}

void kvstudio::drawThemesPage(Canvas& c, const LLRect& r)
{
    const U32 frame = LLFrameTimer::getFrameCount();
    if (frame > sLastFrame + 1) { sRescan = true; c.state.notes.erase("theme_delete"); }
    sLastFrame = frame;
    if (sRescan) { sThemes = kvthemefile::list(); sRescan = false; }
    if (!sMessage.empty()) { c.state.status = sMessage; sMessage.clear(); }

    drawCards(c, LLRect(r.mLeft, r.mTop, r.mRight, r.mBottom + 108));

    State* state = &c.state;
    const bool all_colours = state->notes["theme_all"] == "1";

    // ---- name and save
    S32 y = r.mBottom + 100;
    c.text(r.mLeft, y - 5, kvtr("Name"), kvpalette::tone(kvpalette::T_TEXT), false, 60);
    std::string name = c.nameBox(LLRect(r.mLeft + 64, y, r.mLeft + 320, y - 23));
    LLStringUtil::trim(name);
    c.button(LLRect(r.mLeft + 328, y, r.mLeft + 508, y - 23), kvtr("Save as my theme"), false, [state, name, all_colours]()
    {
        std::string error;
        state->notes.erase("theme_delete");
        if (kvthemefile::saveUser(name, all_colours, error))
        {
            sRescan = true;
            if (KVFloaterThemeStudio* studio = LLFloaterReg::findTypedInstance<KVFloaterThemeStudio>("kv_theme_studio")) { studio->keep(); }
            state->status = kvtrf("Saved [NAME].", { { "[NAME]", name } });
        }
        else { state->status = error; }
    }, true);

    // ---- what goes into a saved or exported theme
    y -= 30;
    const std::string all_label = kvtr("All colours (for editing by hand)");
    c.check(r.mLeft, y, all_label, all_colours, [state, all_colours]() { state->notes["theme_all"] = all_colours ? "0" : "1"; });

    // ---- files
    y -= 30;
    c.button(LLRect(r.mLeft, y, r.mLeft + 160, y - 23), kvtr("Import theme file"), false, []() { importTheme(); });
    std::string export_name = !name.empty() ? name : kvthemefile::currentName();
    if (export_name.empty()) { export_name = kvtr("My theme"); }
    c.button(LLRect(r.mLeft + 168, y, r.mLeft + 328, y - 23), kvtr("Export theme file"), false,
             [export_name, all_colours]() { exportTheme(export_name, all_colours); });

    // delete: the current theme, and only one of the user's own; the second click does it
    const std::string now = kvthemefile::currentName();
    std::string own;
    for (const kvthemefile::Entry& e : sThemes)
    {
        if (!e.builtin && e.name == now) { own = e.path; break; }
    }
    const bool asked = !own.empty() && state->notes["theme_delete"] == own;
    c.button(LLRect(r.mLeft + 336, y, r.mLeft + 536, y - 23), asked ? kvtr("Click again to delete") : kvtr("Delete my theme"), asked,
             [state, own, asked, now]()
    {
        if (!asked)
        {
            state->notes["theme_delete"] = own;
            state->status = kvtrf("Delete [NAME]? Click again to confirm.", { { "[NAME]", now } });
            return;
        }
        state->notes.erase("theme_delete");
        state->status = kvthemefile::removeUser(own) ? kvtrf("Deleted [NAME].", { { "[NAME]", now } }) : kvtr("The theme could not be deleted.");
        sRescan = true;
    }, false, !own.empty());
}
