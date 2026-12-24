/**
 * @file kvthemefile.h
 * @brief S24 theme - theme files: capture, apply, import and export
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

#include "llsd.h"
#include "v4color.h"

#include <string>
#include <vector>

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// A theme is an LLSD XML map:
//   name     string
//   version  integer (1)
//   light    boolean
//   roles    map  tone name -> [r,g,b,a]          (kvpalette::toneName)
//   colours  map  colors.xml name -> [r,g,b,a] or "-> OtherName"
//   settings map  appearance setting -> value     (only the listed settings are read)
// Built-in themes: app_settings/themes. The user's: user_settings/themes.
// Applying a theme replaces the whole look: what it leaves out goes back to the
// default. Main thread only.
namespace kvthemefile
{
    struct Entry
    {
        std::string name;
        std::string path;
        bool builtin = false;
        bool light = false;
        LLColor4 accent, second, ground;    // for a preview swatch
    };

    std::vector<Entry> list();              // built-ins first, each group by name
    U32 revision();                         // moves on when the user themes change, so lists can refill

    // the look as it is now. all_colours: every colors.xml name, for hand editing.
    LLSD capture(const std::string& name, bool all_colours);
    bool apply(const LLSD& theme);
    bool applyFile(const std::string& path, std::string& error);

    bool load(const std::string& path, LLSD& theme, std::string& error);
    bool save(const LLSD& theme, const std::string& path);      // pretty XML

    // copies a valid theme into the user's folder; name_out is its name
    bool importFile(const std::string& path, std::string& name_out, std::string& error);
    // the current look as a theme of the user's own, overwriting one of the same name
    bool saveUser(const std::string& name, bool all_colours, std::string& error);
    bool removeUser(const std::string& path);                   // never a built-in

    std::string currentName();

    // live edits, remembered between sessions
    void setLight(bool light);
    void setTone(int tone, const LLColor4& color);
    void setColour(const std::string& name, const LLColor4& color);      // carries to followers
    void resetColour(const std::string& name);
    bool isColourSet(const std::string& name);
    std::vector<std::string> colourNames();                             // every colors.xml name
    std::vector<std::string> followers(const std::string& name);        // direct and indirect
    std::string follows(const std::string& name);                       // "" when it follows nothing

    void restore();                         // once, at start-up
    void followAccent(const LLColor4& accent, const LLColor4& ground); // [S24] per frame: links, and light repaint
    void refreshPictures();                 // again at start-up, once the UI pictures are loaded
}
