/**
 * @file kvstudio_colour.cpp
 * @brief S24 Theme Studio - colour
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
#include "kvtheme.h"
#include "kvthemefile.h"
#include "llviewercontrol.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// The Windows tab. Left: light or dark, the three base colours (kvtheme roles)
// and the eight tones (kvpalette), with one editor for the one picked. Right: a
// sample window and the tint of older windows. The Effects tab, also here, has
// the live effect. The picked
// colour is kept in state.notes: 0..2 a role, R_COUNT + tone otherwise.
namespace
{
    const char* const kRoleNames[kvtheme::R_COUNT] = { KVTR_NOOP("Accent"), KVTR_NOOP("Second accent"), KVTR_NOOP("Window ground") };
    const char* const kToneNames[kvpalette::T_COUNT] = {
        KVTR_NOOP("Text"), KVTR_NOOP("Dim text"), KVTR_NOOP("Muted text"), KVTR_NOOP("Good"),
        KVTR_NOOP("Warning"), KVTR_NOOP("Error"), KVTR_NOOP("Text on accent"), KVTR_NOOP("Faint washes"),
    };

    // a custom theme's own stored value, else the colour showing without effects
    LLColor4 roleRaw(S32 role)
    {
        return gSavedSettings.getS32("KVThemePreset") == kvtheme::P_CUSTOM ? gSavedSettings.getColor4(kvtheme::roleSetting(role))
                                                                            : kvtheme::stillColor(role);
    }

    // a swatch with its name, the whole cell picks it
    void pickCell(kvstudio::Canvas& c, S32 x, S32 y, S32 w, const std::string& label, const LLColor4& colour, S32 index, bool selected)
    {
        kvstudio::State* state = &c.state;
        c.swatch(LLRect(x, y, x + 22, y - 20), colour, selected, kvstudio::Click());
        c.text(x + 28, y - 3, label, kvpalette::tone(selected ? kvpalette::T_TEXT : kvpalette::T_DIM), selected, w - 30);
        c.clickable(LLRect(x, y, x + w - 4, y - 20), [state, index]() { state->notes["colour_pick"] = llformat("%d", index); });
    }

    void toggle(const char* setting) { gSavedSettings.setBOOL(setting, !gSavedSettings.getBOOL(setting)); }

    // +---------------------------------------------------------------------+
    // | COLOURS - light or dark, the picked colour and its editor           |
    // +---------------------------------------------------------------------+
    void drawColours(kvstudio::Canvas& c, const LLRect& r)
    {
        const S32 x = r.mLeft;
        const S32 w = r.getWidth();
        S32 y = r.mTop;
        const S32 pick = llclamp(atoi(c.state.notes["colour_pick"].c_str()), 0, (S32)kvtheme::R_COUNT + (S32)kvpalette::T_COUNT - 1);

        const bool light = kvpalette::light();
        c.button(LLRect(x, y, x + 90, y - 23), kvtr("Dark theme"), !light, [light]() { if (light) { kvthemefile::setLight(false); } });
        c.button(LLRect(x + 94, y, x + 184, y - 23), kvtr("Light theme"), light, [light]() { if (!light) { kvthemefile::setLight(true); } });
        y -= 32;

        c.heading(x, y, kvtr("Base colours"));
        y -= 18;
        const S32 cell = w / 3;
        for (S32 i = 0; i < kvtheme::R_COUNT; ++i)
        {
            pickCell(c, x + i * cell, y, cell, kvtr(kRoleNames[i]), kvtheme::color(i), i, pick == i);
        }
        y -= 26;
        const bool desktop = gSavedSettings.getBOOL("KVThemeMatchDesktop");
        c.check(x, y, kvtr("Follow the Windows accent colour"), desktop, []() { toggle("KVThemeMatchDesktop"); });
        y -= 30;

        c.heading(x, y, kvtr("Text and signal colours"));
        y -= 18;
        for (S32 i = 0; i < kvpalette::T_COUNT; ++i)
        {
            const S32 index = kvtheme::R_COUNT + i;
            pickCell(c, x + (i % 3) * cell, y - (i / 3) * 24, cell, kvtr(kToneNames[i]), kvpalette::tone(i), index, pick == index);
        }
        y -= 24 * ((kvpalette::T_COUNT + 2) / 3) + 8;

        // ---- the editor
        const bool role = pick < kvtheme::R_COUNT;
        const S32 tone = pick - kvtheme::R_COUNT;
        c.heading(x, y, kvtr(role ? kRoleNames[pick] : kToneNames[tone]));
        if (!role)
        {
            c.button(LLRect(x + w - 90, y + 3, x + w, y - 18), kvtr("Reset"), false,
                     [tone]() { kvthemefile::setTone(tone, kvpalette::defaultTone(tone, kvpalette::light())); });
        }
        y -= 22;
        if (role)
        {
            y -= c.colourEditor(x, y, w, roleRaw(pick), false, [pick](const LLColor4& colour) { kvtheme::setRole(pick, colour); });
        }
        else
        {
            y -= c.colourEditor(x, y, w, kvpalette::tone(tone), false, [tone](const LLColor4& colour) { kvthemefile::setTone(tone, colour); });
        }

        std::string note;
        if (desktop && role && pick != kvtheme::R_GROUND) { note = kvtr("The accents are following Windows."); }
        else if (kvtheme::groundLimited()) { note = kvtr("The ground is adjusted so that text stays readable."); }
        if (!note.empty()) { c.text(x, y - 2, note, kvpalette::tone(kvpalette::T_WARN), false, w); }
    }

    // +---------------------------------------------------------------------+
    // | PREVIEW - a sample window in the colours as they are now            |
    // +---------------------------------------------------------------------+
    void drawPreview(kvstudio::Canvas& c, const LLRect& r)
    {
        const LLColor4 accent = kvtheme::color(kvtheme::R_ACCENT);
        const LLColor4 second = kvtheme::color(kvtheme::R_SECOND);
        const S32 x = r.mLeft + 10;
        const S32 w = r.getWidth() - 20;

        c.fill(r, kvtheme::color(kvtheme::R_GROUND));
        c.fill(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - 24), kvpalette::veil(0.07f));
        c.fill(LLRect(r.mLeft, r.mTop - 24, r.mLeft + r.getWidth() / 2, r.mTop - 26), accent);
        c.fill(LLRect(r.mLeft + r.getWidth() / 2, r.mTop - 24, r.mRight, r.mTop - 26), second);
        c.outline(r, kvpalette::veil(0.25f));
        c.text(x, r.mTop - 5, kvtr("Sample window"), accent, true, w);

        const S32 step = c.lineHeight() + 4;
        S32 y = r.mTop - 32;
        c.text(x, y, kvtr("Ordinary text"), kvpalette::tone(kvpalette::T_TEXT), false, w);
        y -= step;
        c.text(x, y, kvtr("Dim text, for details"), kvpalette::tone(kvpalette::T_DIM), false, w);
        y -= step;
        c.text(x, y, kvtr("Muted text, for hints"), kvpalette::tone(kvpalette::T_MUTE), false, w);
        y -= step;
        c.fill(LLRect(x - 4, y + 2, r.mRight - 6, y - step + 4), kvpalette::veil(0.10f));
        c.text(x, y, kvtr("A highlighted row"), kvpalette::tone(kvpalette::T_TEXT), false, w);
        y -= step + 2;
        const S32 third = w / 3;
        c.text(x, y, kvtr("Good"), kvpalette::tone(kvpalette::T_GOOD), true, third);
        c.text(x + third, y, kvtr("Warning"), kvpalette::tone(kvpalette::T_WARN), true, third);
        c.text(x + 2 * third, y, kvtr("Error"), kvpalette::tone(kvpalette::T_BAD), true, third);

        // the button sits on the bottom edge, when there is room under the text
        if (y - step - 26 >= r.mBottom)
        {
            const LLRect b(r.mRight - 120, r.mBottom + 28, r.mRight - 10, r.mBottom + 6);
            c.fill(b, accent);
            c.text((b.mLeft + b.mRight) / 2, b.mTop - 4, kvtr("Text on accent"), kvpalette::tone(kvpalette::T_INK), true, b.getWidth() - 6, DXFont::HCENTER);
        }
    }

    // +---------------------------------------------------------------------+
    // | EFFECTS - the live effect, and the tint of older windows            |
    // +---------------------------------------------------------------------+
    void drawEffects(kvstudio::Canvas& c, const LLRect& r)
    {
        const S32 x = r.mLeft;
        const S32 w = r.getWidth();
        S32 y = r.mTop;
        const S32 effect = llclamp(gSavedSettings.getS32("KVThemeEffect"), 0, (S32)kvtheme::E_COUNT - 1);

        y -= c.choices(x, y, w, 60, kvtr("Effect"), "KVThemeEffect",
                       { { KVTR_NOOP("No effect"), LLSD((S32)kvtheme::E_NONE) }, { KVTR_NOOP("Colour cycle"), LLSD((S32)kvtheme::E_CYCLE) },
                         { KVTR_NOOP("Breathe"), LLSD((S32)kvtheme::E_BREATHE) }, { KVTR_NOOP("Drift"), LLSD((S32)kvtheme::E_DRIFT) } });
        y -= 2;
        if (effect != kvtheme::E_NONE)
        {
            c.labelledSlider(x, y, w, kvtr("Speed"), (F32)gSavedSettings.getS32("KVThemeSpeed"), 1.f, 10.f, 0,
                             [](F32 v) { gSavedSettings.setS32("KVThemeSpeed", ll_round(v)); });
            y -= 24;
            if (effect != kvtheme::E_CYCLE)
            {
                c.labelledSlider(x, y, w, kvtr("Strength"), (F32)gSavedSettings.getS32("KVThemeStrength"), 1.f, 10.f, 0,
                                 [](F32 v) { gSavedSettings.setS32("KVThemeStrength", ll_round(v)); });
                y -= 24;
            }
            c.check(x, y, kvtr("Tint window grounds too"), gSavedSettings.getBOOL("KVThemeEffectGround"),
                    []() { toggle("KVThemeEffectGround"); });
            y -= 26;
        }


    }

    void drawClassicTint(kvstudio::Canvas& c, const LLRect& r)
    {
        const S32 x = r.mLeft;
        const S32 w = r.getWidth();
        S32 y = r.mTop;
        const bool classic = gSavedSettings.getBOOL("KVThemeClassic");
        c.check(x, y, kvtr("Tint older windows to match"), classic, []() { toggle("KVThemeClassic"); });
        y -= 26;
        if (classic)
        {
            c.labelledSlider(x, y, w, kvtr("Tint"), (F32)gSavedSettings.getS32("KVThemeClassicStrength"), 0.f, 100.f, 0,
                             [](F32 v) { gSavedSettings.setS32("KVThemeClassicStrength", ll_round(v)); });
        }
    }
}

void kvstudio::drawEffectsPage(Canvas& c, const LLRect& r)
{
    c.card(r);
    const S32 half = llmin((r.getWidth() - 30) / 2, 460);
    drawEffects(c, LLRect(r.mLeft + 12, r.mTop - 12, r.mLeft + 12 + half, r.mBottom));
    drawPreview(c, LLRect(r.mLeft + half + 24, r.mTop - 12, r.mRight - 12, r.mTop - 212));
}

void kvstudio::drawColourPage(Canvas& c, const LLRect& r)
{
    const S32 half = (r.getWidth() - 20) / 2;
    drawColours(c, LLRect(r.mLeft, r.mTop, r.mLeft + half, r.mBottom));

    // the tint of older windows needs 60; the sample takes what is left
    const S32 sample = llclamp(r.getHeight() - 70, 130, 200);
    const S32 x = r.mLeft + half + 20;
    drawPreview(c, LLRect(x, r.mTop, r.mRight, r.mTop - sample));
    drawClassicTint(c, LLRect(x, r.mTop - sample - 10, r.mRight, r.mBottom));
}
