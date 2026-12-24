/**
 * @file kvtheme.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvtheme.h"
#include "kvlang.h"
#include "kvpalette.h"
#include "kvthemefile.h"
#include "lluihueshift.h"

#include "llframetimer.h"
#include "llwin32headers.h"
#include "lltimer.h"
#include "v3color.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <cmath>

namespace
{
    using namespace kvtheme;

    // the ground the S24 design was drawn on: every themed colour is measured against it
    const LLColor4 kNavy(11.f / 255.f, 17.f / 255.f, 29.f / 255.f, 1.f);

    struct Preset
    {
        const char* name;
        int rgb[R_COUNT][3];    // accent, second, ground
    };

    const Preset kPresets[P_COUNT] = {
        { KVTR_NOOP("Match Skin"), { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
        { KVTR_NOOP("Aero Navy"),  { { 95, 208, 232 }, { 138, 140, 255 }, { 11, 17, 29 } } },
        { KVTR_NOOP("Graphite"),   { { 205, 214, 229 }, { 120, 133, 153 }, { 48, 49, 53 } } },
        { KVTR_NOOP("Amber"),      { { 255, 180, 84 }, { 255, 122, 184 }, { 26, 18, 10 } } },
        { KVTR_NOOP("Malachite"),  { { 79, 227, 163 }, { 53, 209, 255 }, { 8, 24, 19 } } },
        { KVTR_NOOP("Royale"),     { { 255, 122, 184 }, { 164, 147, 255 }, { 24, 12, 32 } } },
        { KVTR_NOOP("CyberDeck"),  { { 204, 255, 0 }, { 0, 255, 214 }, { 1, 1, 2 } } },
        { KVTR_NOOP("Custom"),     { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } } },
    };

    const char* const kRoleSettings[R_COUNT] = { "KVThemeAccent", "KVThemeSecond", "KVThemeGround" };

    // zero at static initialisation: a colour asked for before the settings exist is left alone
    bool sEnabled = false;
    U32 sPaletteFrame = 0xFFFFFFFF;     // the frame the palette was worked out in; all bits: work it out again

    struct Palette
    {
        LLColor4 colors[R_COUNT];
        LLColor4 still[R_COUNT];    // the colours before any effect
        bool ownAccents = false;
        bool navy = true;           // the ground is the design's own: nothing to move
        bool limited = false;
        F32 groundLevel = 1.f;
    };

    F32 level(const LLColor4& c) { return 0.2126f * c.mV[0] + 0.7152f * c.mV[1] + 0.0722f * c.mV[2]; }

    F32 luminance(const LLColor4& c)
    {
        auto linear = [](F32 v) { return v <= 0.03928f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * linear(c.mV[0]) + 0.7152f * linear(c.mV[1]) + 0.0722f * linear(c.mV[2]);
    }

    LLColor4 fromBytes(const int* rgb) { return LLColor4(rgb[0] / 255.f, rgb[1] / 255.f, rgb[2] / 255.f, 1.f); }

    LLColor4 turned(const LLColor4& c, F32 turns)
    {
        LLColor3 rgb(c.mV[0], c.mV[1], c.mV[2]);
        F32 h, sat, l;
        rgb.calcHSL(&h, &sat, &l);
        h = fmodf(h + turns, 1.f);
        rgb.setHSL(h < 0.f ? h + 1.f : h, sat, l);
        return LLColor4(rgb.mV[0], rgb.mV[1], rgb.mV[2], 1.f);
    }

    // [S24] an accent is lightened on a dark theme and darkened on a light one until it can be seen
    void keepReadable(LLColor4& accent, F32 floor = 0.18f)
    {
        if (kvpalette::light())
        {
            for (int i = 0; i < 40 && luminance(accent) > 0.22f; ++i) { accent = lerp(accent, LLColor4::black, 0.08f); }
            return;
        }
        for (int i = 0; i < 40 && luminance(accent) < floor; ++i) { accent = lerp(accent, LLColor4::white, 0.08f); }
    }

    // [S24] true when the ground had to be moved to keep text readable on it
    bool keepGround(LLColor4& ground)
    {
        bool moved = false;
        const bool light = kvpalette::light();
        for (int i = 0; i < 60 && (light ? luminance(ground) < 0.62f : luminance(ground) > 0.045f); ++i)
        {
            if (light) { ground = lerp(ground, LLColor4::white, 0.07f); }
            else { ground.set(ground.mV[0] * 0.93f, ground.mV[1] * 0.93f, ground.mV[2] * 0.93f, 1.f); }
            ground.mV[3] = 1.f;
            moved = true;
        }
        return moved;
    }

    void resolve(Palette& p)
    {
        static LLCachedControl<S32> preset_setting(gSavedSettings, "KVThemePreset", 0);
        const S32 preset = llclamp((S32)preset_setting, 0, (S32)P_COUNT - 1);
        if (preset == P_SKIN)
        {
            LLColor4 accent = LLUIColorTable::instance().getColor("EmphasisColor").get();
            accent.mV[3] = 1.f;
            p.colors[R_ACCENT] = accent;
            p.colors[R_SECOND] = lerp(accent, LLColor4(0.643f, 0.576f, 1.f, 1.f), 0.55f);
            p.colors[R_GROUND] = LLUIColorTable::instance().getColor("KVSkinGround", kNavy).get();
        }
        else if (preset == P_CUSTOM)
        {
            for (S32 r = 0; r < R_COUNT; ++r) { p.colors[r] = gSavedSettings.getColor4(kRoleSettings[r]); }
        }
        else
        {
            for (S32 r = 0; r < R_COUNT; ++r) { p.colors[r] = fromBytes(kPresets[preset].rgb[r]); }
        }
        for (LLColor4& c : p.colors) { c.mV[3] = 1.f; }
        p.ownAccents = preset != P_SKIN;

        static LLCachedControl<bool> match_desktop(gSavedSettings, "KVThemeMatchDesktop", false);
        if (match_desktop)
        {
            p.colors[R_ACCENT] = kvtheme::desktopAccent();
            p.colors[R_SECOND] = lerp(p.colors[R_ACCENT], LLColor4::white, 0.35f);
            p.ownAccents = true;
        }

        // [S24] readability: the ground stays far enough from the text, and the accents from the ground
        p.limited = false;
        LLColor4& ground = p.colors[R_GROUND];
        p.limited = keepGround(ground);
        if (p.ownAccents || kvpalette::light())
        {
            keepReadable(p.colors[R_ACCENT]);
            keepReadable(p.colors[R_SECOND]);
        }
        for (S32 r = 0; r < R_COUNT; ++r) { p.still[r] = p.colors[r]; }

        // effects: slow and smooth on purpose, the quickest swing takes over four seconds - nothing that could flash
        static LLCachedControl<S32> effect_setting(gSavedSettings, "KVThemeEffect", 0);
        static LLCachedControl<S32> speed_setting(gSavedSettings, "KVThemeSpeed", 4);
        static LLCachedControl<S32> strength_setting(gSavedSettings, "KVThemeStrength", 5);
        static LLCachedControl<bool> on_ground(gSavedSettings, "KVThemeEffectGround", false);
        const S32 effect = llclamp((S32)effect_setting, 0, (S32)E_COUNT - 1);
        if (effect != E_NONE)
        {
            const F64 t = LLTimer::getElapsedSeconds().value();
            const F32 speed = (F32)llclamp((S32)speed_setting, 1, 10);
            const F32 strength = (F32)llclamp((S32)strength_setting, 1, 10) / 10.f;
            LLColor4& a = p.colors[R_ACCENT];
            LLColor4& b = p.colors[R_SECOND];
            F32 breath = 0.f;
            if (effect == E_CYCLE)
            {
                const F32 turns = (F32)fmod(t * speed / 120.0, 1.0);
                a = turned(a, turns);
                b = turned(b, turns);
            }
            else if (effect == E_BREATHE)
            {
                // between a dimmed and a lit version of the colour; strength sets how far apart they are
                const F32 k = (F32)(sin(t * (0.25 + speed * 0.12)) + 1.0) * 0.5f;
                for (LLColor4* c : { &a, &b })
                {
                    const LLColor4 dim(c->mV[0] * (1.f - 0.7f * strength), c->mV[1] * (1.f - 0.7f * strength), c->mV[2] * (1.f - 0.7f * strength), 1.f);
                    *c = lerp(dim, lerp(*c, LLColor4::white, 0.55f * strength), k);
                }
                breath = k;
            }
            else
            {
                // round a set of colours taken from the accent; strength sets how far from it they reach. The second
                // accent runs one colour ahead, so a window's top and bottom differ.
                const F32 reach = 0.12f + 0.38f * strength;
                const LLColor4 first = a;
                const LLColor4 set[4] = { first, turned(first, reach * 0.5f), turned(first, reach), turned(first, -reach * 0.5f) };
                const F64 seconds_each = 12.0 - speed;      // 11 down to 2
                const F64 at = fmod(t / seconds_each, 4.0);
                const S32 from = (S32)at;
                F32 k = (F32)(at - (F64)from);
                k = k * k * (3.f - 2.f * k);                // eases in and out of each colour
                a = lerp(set[from % 4], set[(from + 1) % 4], k);
                b = lerp(set[(from + 1) % 4], set[(from + 2) % 4], k);
            }
            // a breath may go darker than a steady accent may: it only passes through
            keepReadable(a, effect == E_BREATHE ? 0.05f : 0.18f);
            keepReadable(b, effect == E_BREATHE ? 0.05f : 0.18f);
            p.ownAccents = true;
            if (on_ground)
            {
                if (effect == E_BREATHE)
                {
                    // the ground breathes with the accent
                    const F32 scale = lerp(1.f - 0.6f * strength, 1.f + 2.2f * strength, breath);
                    ground.set(llmin(ground.mV[0] * scale, 1.f), llmin(ground.mV[1] * scale, 1.f), llmin(ground.mV[2] * scale, 1.f), 1.f);
                }
                else
                {
                    const LLColor4 tint(a.mV[0] * 0.28f, a.mV[1] * 0.28f, a.mV[2] * 0.28f, 1.f);
                    ground = lerp(ground, tint, strength * 0.5f);
                }
                keepGround(ground);
            }
        }

        p.navy = !kvpalette::light() && fabsf(ground.mV[0] - kNavy.mV[0]) < 0.004f && fabsf(ground.mV[1] - kNavy.mV[1]) < 0.004f
            && fabsf(ground.mV[2] - kNavy.mV[2]) < 0.004f;
        p.groundLevel = 1.f / level(kNavy);
    }

    // what the older windows are tinted with. Effects are left out: this reworks some hundreds of table entries.
    void tellClassicWindows(const Palette& p)
    {
        static LLCachedControl<bool> follow(gSavedSettings, "KVThemeClassic", true);
        static LLCachedControl<S32> strength(gSavedSettings, "KVThemeClassicStrength", 100);
        static LLCachedControl<S32> preset_setting(gSavedSettings, "KVThemePreset", 0);
        static LLCachedControl<bool> match_desktop(gSavedSettings, "KVThemeMatchDesktop", false);
        LLUIHueShift::Tint tint;
        if (follow && ((S32)preset_setting != P_SKIN || match_desktop))
        {
            const LLColor4& accent = p.still[R_ACCENT];
            F32 h, sat, l;
            LLColor3(accent.mV[0], accent.mV[1], accent.mV[2]).calcHSL(&h, &sat, &l);
            tint.amount = (F32)llclamp((S32)strength, 0, 100) / 100.f;
            tint.hue = h;
            // near grey, whatever its HSL saturation says at the light end
            const F32 spread = llmax(accent.mV[0], accent.mV[1], accent.mV[2]) - llmin(accent.mV[0], accent.mV[1], accent.mV[2]);
            tint.colour = spread < 0.16f ? 0.f : 1.f;
        }
        LLUIHueShift::setTheme(tint);
        kvthemefile::followAccent(p.still[R_ACCENT], p.still[R_GROUND]);
    }

    // worked out once a frame, however many colours are asked for
    const Palette& palette()
    {
        static Palette sPalette;
        const U32 frame = LLFrameTimer::getFrameCount();
        if (frame != sPaletteFrame)
        {
            sPaletteFrame = frame;
            resolve(sPalette);
            tellClassicWindows(sPalette);
        }
        return sPalette;
    }
}

const char* kvtheme::presetName(int preset) { return kPresets[llclamp(preset, 0, (int)P_COUNT - 1)].name; }

const char* kvtheme::roleSetting(int role) { return kRoleSettings[llclamp(role, 0, (int)R_COUNT - 1)]; }

void kvtheme::enable()
{
    sEnabled = true;    // [S24] first: restore() paints from the saved theme, not the navy stand-in
    kvthemefile::restore();
}

void kvtheme::settingsChanged() { sPaletteFrame = 0xFFFFFFFF; }

LLColor4 kvtheme::color(int role)
{
    return sEnabled ? palette().colors[llclamp(role, 0, (int)R_COUNT - 1)] : kNavy;
}

LLColor4 kvtheme::stillColor(int role)
{
    return sEnabled ? palette().still[llclamp(role, 0, (int)R_COUNT - 1)] : kNavy;
}

bool kvtheme::groundLimited() { return sEnabled && palette().limited; }

bool kvtheme::accents(LLColor4& accent, LLColor4& second, bool still)
{
    if (!sEnabled || !palette().ownAccents) { return false; }
    const Palette& p = palette();
    // without an effect the two are the same; "still" matters only while one runs
    accent = still ? p.still[0] : p.colors[R_ACCENT];
    second = still ? p.still[1] : p.colors[R_SECOND];
    return true;
}

LLColor4 kvtheme::desktopAccent()
{
    static LLColor4 sAccent(0.f, 0.47f, 0.83f, 1.f);    // Windows' own default blue
    static F64 sNext = 0.0;
    const F64 now = LLTimer::getElapsedSeconds().value();
    if (now >= sNext)
    {
        sNext = now + 2.0;
        DWORD value = 0;
        DWORD size = sizeof(value);
        // stored as 0xAABBGGRR
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS)
        {
            sAccent.set((value & 0xFF) / 255.f, ((value >> 8) & 0xFF) / 255.f, ((value >> 16) & 0xFF) / 255.f, 1.f);
        }
    }
    return sAccent;
}

LLColor4 kvtheme::themed(const LLColor4& navy)
{
    if (!sEnabled) { return navy; }
    const Palette& p = palette();
    if (p.navy) { return navy; }
    const F32 k = level(navy) * p.groundLevel;
    const LLColor4& g = p.colors[R_GROUND];
    if (kvpalette::light())
    {
        // [S24] mirrored: what sat below the ground on navy is paper-bright, what was raised is a shade deeper
        const F32 step = (level(kNavy) - level(navy)) * 0.9f;
        return LLColor4(llclamp(g.mV[0] + step, 0.f, 1.f), llclamp(g.mV[1] + step, 0.f, 1.f), llclamp(g.mV[2] + step, 0.f, 1.f), navy.mV[3]);
    }
    return LLColor4(llmin(g.mV[0] * k, 1.f), llmin(g.mV[1] * k, 1.f), llmin(g.mV[2] * k, 1.f), navy.mV[3]);
}

void kvtheme::setRole(int role, const LLColor4& color)
{
    if (gSavedSettings.getS32("KVThemePreset") != P_CUSTOM)
    {
        for (S32 r = 0; r < R_COUNT; ++r) { gSavedSettings.setColor4(kRoleSettings[r], kvtheme::stillColor(r)); }
        gSavedSettings.setS32("KVThemePreset", P_CUSTOM);
    }
    gSavedSettings.setColor4(kRoleSettings[llclamp(role, 0, (int)R_COUNT - 1)], color);
}
