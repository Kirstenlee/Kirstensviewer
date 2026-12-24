/**
 * @file kvtheme.h
 * @brief S24 theme - one set of colours for the drawn windows, the top bar and the toolbars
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

#ifndef KV_KVTHEME_H
#define KV_KVTHEME_H

#include "v4color.h"

namespace kvtheme
{
    // the stored values of KVThemePreset
    enum EPreset { P_SKIN = 0, P_NAVY, P_GRAPHITE, P_AMBER, P_MALACHITE, P_ROYALE, P_CYBERDECK, P_CUSTOM, P_COUNT };
    enum ERole { R_ACCENT = 0, R_SECOND, R_GROUND, R_COUNT };
    // the stored values of KVThemeEffect
    enum EEffect { E_NONE = 0, E_CYCLE, E_BREATHE, E_DRIFT, E_COUNT };

    const char* presetName(int preset);     // untranslated
    const char* roleSetting(int role);      // the setting a custom colour is kept in

    // call once the settings and the skin colours are loaded; until then every colour is returned as it is
    void enable();
    void settingsChanged();             // [S24] theme settings were just written: do not answer from this frame's cache

    // the theme's colour for a role, as it is used (after the readability limits)
    LLColor4 color(int role);
    // the same without any effect: what editing starts from
    LLColor4 stillColor(int role);
    // true while the ground had to be darkened so that text stays readable
    bool groundLimited();

    // false: the accents are the skin's own (Match Skin, with no effect and not following Windows)
    // still: without the effects, for anything that redoes work whenever its colour changes
    bool accents(LLColor4& accent, LLColor4& second, bool still = false);
    // the Windows accent colour, read again every couple of seconds
    LLColor4 desktopAccent();

    // a navy ground colour of the original design, moved to the theme's ground: the same brightness against the
    // ground as before, in the ground's colour. Unchanged on the navy theme.
    LLColor4 themed(const LLColor4& navy);

    // a ground colour constant that follows the theme wherever it is used
    class Themed
    {
    public:
        Themed(float r, float g, float b, float a) : mNavy(r, g, b, a) {}
        operator LLColor4() const { return themed(mNavy); }
        LLColor4 get() const { return themed(mNavy); }

    private:
        LLColor4 mNavy;
    };

    // change one role; the theme becomes Custom, starting from the colours showing now
    void setRole(int role, const LLColor4& color);
}

#endif // KV_KVTHEME_H
