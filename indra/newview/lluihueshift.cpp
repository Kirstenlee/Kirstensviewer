/**
 * @file lluihueshift.cpp
 * @brief S24: per-category HSL hue rotation of every LLUIColorTable-driven UI color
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

#include "lluihueshift.h"

#include "llui.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"
#include "v3color.h"
#include "lldir.h"
#include "llfile.h"
#include "llsdserialize.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace LLUIHueShift
{

namespace
{
    enum Category : U8
    {
        CAT_FLOATERS = 0,
        CAT_MENUS,
        CAT_CONTROLS,
        CAT_TEXT,
        CAT_INVENTORY,
        CAT_MAP,
        CAT_SCRIPT,
        CAT_MISC,
        CAT_COUNT
    };

    struct CategorySetting
    {
        Category    cat;
        const char* setting_name;
    };

    // S24: order matches the Category enum, but that's not load-bearing - each entry is looked up
    // by name, not index.
    const CategorySetting kCategorySettings[CAT_COUNT] = {
        { CAT_FLOATERS,  "RenderUIHueShiftFloaters" },
        { CAT_MENUS,     "RenderUIHueShiftMenus" },
        { CAT_CONTROLS,  "RenderUIHueShiftControls" },
        { CAT_TEXT,      "RenderUIHueShiftText" },
        { CAT_INVENTORY, "RenderUIHueShiftInventory" },
        { CAT_MAP,       "RenderUIHueShiftMap" },
        { CAT_SCRIPT,    "RenderUIHueShiftScript" },
        { CAT_MISC,      "RenderUIHueShiftMisc" },
    };

    // S24: the global effect toggles (llui/llui.cpp's bindUIEffectsShader()) - not per-category
    // hue values, so kept as a separate list, but a saved color profile needs to capture these
    // too or it wouldn't reproduce the look the user actually had on screen when they saved it.
    const char* kGlobalEffectSettings[] = {
        "RenderUIContrast",
        "RenderUIGrayscale",
        "RenderUIShine",
    };

    // [S24] the theme, saved with a profile. A profile from before the theme has none of these: loading it turns the
    // theme off, which gives back exactly the look it was saved with.
    const char* kThemeSettings[] = {
        "KVThemePreset", "KVThemeAccent", "KVThemeSecond", "KVThemeGround", "KVThemeMatchDesktop",
        "KVThemeEffect", "KVThemeSpeed", "KVThemeStrength", "KVThemeEffectGround", "KVThemeClassic", "KVThemeClassicStrength",
    };

    // S24: snapshot of every UI color's ORIGINAL (skin-authored, resolved) value, captured once at
    // init() before any shift is ever applied - every applyCategory() call recomputes from this,
    // never from the table's current (possibly already-shifted) state, so repeated slider nudges
    // never compound/drift, and resetting a slider to 0 exactly restores the skin's own color.
    std::unordered_map<std::string, LLColor4> sOriginalColors;
    bool sInitialized = false;
    // [S24] the theme's tint (see setTheme), and the hue the skin is painted in with how near counts
    Tint sTint;
    F32 sSkinHue = 0.57f;
    F32 sSkinFull = 0.06f;
    F32 sSkinFade = 0.095f;

    bool starts_with(const std::string& name, const char* prefix)
    {
        size_t len = strlen(prefix);
        return name.size() >= len && name.compare(0, len, prefix) == 0;
    }

    // S24: bucket every LLUIColorTable entry by name prefix into one of 8 broad, user-meaningful
    // categories. Not a hand-curated per-name list (344 entries and growing) - prefix matching
    // against this codebase's actual naming conventions (colors.xml) covers the overwhelming
    // majority correctly, and CAT_MISC is a genuine, honest catch-all for whatever doesn't cleanly
    // fit rather than a forced/wrong bucket. Pure grays/white/black (zero saturation) are naturally
    // hue-invariant regardless of category - no exclusion list needed for those.
    Category categorize(const std::string& name)
    {
        if (starts_with(name, "Floater") || starts_with(name, "Panel") || starts_with(name, "TitleBar") ||
            starts_with(name, "Resizebar") || starts_with(name, "ColorSwatchBorder"))
        {
            return CAT_FLOATERS;
        }
        if (starts_with(name, "Menu") || starts_with(name, "Pie") || starts_with(name, "Toolbar") ||
            starts_with(name, "Chiclet") || starts_with(name, "SysWell"))
        {
            return CAT_MENUS;
        }
        if (starts_with(name, "Button") || starts_with(name, "Slider") || starts_with(name, "MultiSlider") ||
            starts_with(name, "Scroll") || starts_with(name, "Badge") || starts_with(name, "ColorSwatch"))
        {
            return CAT_CONTROLS;
        }
        if (starts_with(name, "Text") || starts_with(name, "Chat") || starts_with(name, "IM") ||
            starts_with(name, "NameTag") || starts_with(name, "Conversation") || starts_with(name, "Notify") ||
            starts_with(name, "Toast") || starts_with(name, "ToolTip") || starts_with(name, "Inspector") ||
            starts_with(name, "Help") || starts_with(name, "Mention") || starts_with(name, "System") ||
            starts_with(name, "Direct") || starts_with(name, "Object") || starts_with(name, "User") ||
            starts_with(name, "Agent") || starts_with(name, "Time") || starts_with(name, "Health") ||
            starts_with(name, "Speaking") || starts_with(name, "Alert"))
        {
            return CAT_TEXT;
        }
        if (starts_with(name, "Inventory") || starts_with(name, "Filter") || starts_with(name, "Outfit") ||
            starts_with(name, "Worn") || starts_with(name, "Selected") || starts_with(name, "Group"))
        {
            return CAT_INVENTORY;
        }
        if (starts_with(name, "Map") || starts_with(name, "NetMap") || starts_with(name, "Silhouette") ||
            starts_with(name, "Highlight") || starts_with(name, "Beacon") || starts_with(name, "Pathfinding") ||
            starts_with(name, "Property") || starts_with(name, "Context") || starts_with(name, "Parcel") ||
            starts_with(name, "Grid"))
        {
            return CAT_MAP;
        }
        if (starts_with(name, "Script") || starts_with(name, "Syntax"))
        {
            return CAT_SCRIPT;
        }
        return CAT_MISC;
    }

    bool followsTheme(const std::string& name, Category cat)
    {
        return cat == CAT_FLOATERS || cat == CAT_MENUS || cat == CAT_CONTROLS || starts_with(name, "Emphasis");
    }

    // the same rule the picture shader uses: only the skin's own hue changes, and its brightness stays
    void tintToTheme(LLColor3& rgb)
    {
        if (sTint.amount <= 0.f) { return; }
        F32 h, s, l;
        rgb.calcHSL(&h, &s, &l);
        const F32 away = fabsf(fmodf(h - sSkinHue + 1.5f, 1.f) - 0.5f);
        const F32 near_hue = 1.f - llclamp((away - sSkinFull) / llmax(sSkinFade - sSkinFull, 0.001f), 0.f, 1.f);
        const F32 weight = near_hue * llclamp((s - 0.04f) / 0.08f, 0.f, 1.f);
        if (weight <= 0.f) { return; }

        LLColor3 tinted;
        tinted.setHSL(sTint.hue, s * sTint.colour, l);
        auto luma = [](const LLColor3& c) { return 0.2126f * c.mV[0] + 0.7152f * c.mV[1] + 0.0722f * c.mV[2]; };
        const F32 was = luma(rgb);
        const F32 now = luma(tinted);
        for (int i = 0; i < 3; ++i)
        {
            const F32 matched = now > was ? tinted.mV[i] * (was / llmax(now, 0.0001f))
                                          : tinted.mV[i] + (1.f - tinted.mV[i]) * ((was - now) / llmax(1.f - now, 0.0001f));
            rgb.mV[i] += (matched - rgb.mV[i]) * weight * sTint.amount;
        }
    }

    void applyColor(const std::string& name, const LLColor4& orig, Category cat, F32 shift_turns)
    {
        // S24: many real UI colors in a dark/minimalist skin are pure grays (zero saturation) -
        // hue rotation alone is a mathematical no-op on those (there's no hue to rotate), which is
        // why an all-gray category like "Floaters & Panels" visibly did nothing. Raise saturation
        // from that near-zero base toward this ceiling as the slider moves away from 0, so gray UI
        // actually picks up the chosen hue instead of staying inert. Uses max(), never lowers an
        // already-saturated color's own saturation - a genuinely colorful entry still just gets its
        // hue rotated as before, unchanged from the original behavior.
        static const F32 kMaxInjectedSaturation = 0.4f;
        F32 injected_saturation = kMaxInjectedSaturation * llmin(fabsf(shift_turns) / 0.5f, 1.0f);

        // S24: saturation alone can't do anything at the lightness extremes (L=0/1 is always
        // black/white in HSL regardless of H or S - no room for chroma) - real floater/panel tints
        // are exactly this (e.g. FloaterDefaultBackgroundColor = pure black at low alpha, live-
        // confirmed during investigation), which is why floaters stayed inert even after the
        // saturation fix above. Nudge only colors AT OR NEAR the extremes toward a floor/ceiling as
        // shift increases, giving the injected saturation something to actually show against -
        // genuinely mid-tone colors (already well clear of the extremes) are untouched. This is a
        // real, visible trade-off for near-black/near-white UI chrome specifically: it reads as
        // slightly less pure-black/pure-white once shifted, in exchange for actually being tintable.
        static const F32 kMaxLightnessInject = 0.15f;
        F32 lightness_range = kMaxLightnessInject * llmin(fabsf(shift_turns) / 0.5f, 1.0f);

        LLColor3 rgb(orig.mV[VRED], orig.mV[VGREEN], orig.mV[VBLUE]);
        if (followsTheme(name, cat)) { tintToTheme(rgb); }
        F32 h, s, l;
        rgb.calcHSL(&h, &s, &l);

        h = fmodf(h + shift_turns, 1.0f);
        if (h < 0.0f)
        {
            h += 1.0f;
        }
        s = llmax(s, injected_saturation);
        if (l < lightness_range)
        {
            l = lightness_range;
        }
        else if (l > 1.0f - lightness_range)
        {
            l = 1.0f - lightness_range;
        }

        rgb.setHSL(h, s, l);

        LLColor4 new_color(rgb.mV[0], rgb.mV[1], rgb.mV[2], orig.mV[VALPHA]);
        LLUIColorTable::instance().setTransientColor(name, new_color);
    }

    void applyCategory(Category cat, F32 shift_turns)
    {
        for (const auto& [name, orig] : sOriginalColors)
        {
            if (categorize(name) == cat)
            {
                applyColor(name, orig, cat, shift_turns);
            }
        }
    }

    std::string profilesFilePath()
    {
        return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "ui_hue_profiles.xml");
    }

    // S24: on first run (no per-user profile file yet), seed it from the shipped app_settings
    // copy that ships with the client - the same "copy a shipped file into the user's dir on
    // first run" convention LLPresetsManager already uses for water presets (see its
    // PRESETS_WATER branch, newview/llpresetsmanager.cpp), just for one combined file instead of
    // one-file-per-preset. Never overwrites an existing user file, so a returning user's own
    // saved/edited profiles are always left alone.
    void seedDefaultProfilesIfMissing()
    {
        std::string user_path = profilesFilePath();
        if (LLFile::isfile(user_path))
        {
            return;
        }

        std::string shipped_path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "ui_hue_profiles.xml");
        if (LLFile::isfile(shipped_path))
        {
            LLFile::copy(shipped_path, user_path);
        }
    }

    LLSD loadProfilesFile();
    bool writeProfilesFile(const LLSD& data);

    // [S24] the ready-made hue profiles were tuned for the old way of recolouring and no longer match anything. One
    // saved again since the theme arrived carries theme settings, and is the user's own: it stays.
    void removeOutdatedProfiles()
    {
        LLSD data = loadProfilesFile();
        bool changed = false;
        for (const char* name : { "CyberDeck ( Midnight Base )", "Malachite", "Royale ( LindenX Base )", "S19 Classic",
                                  "Stealth ( Universal )", "Vista Pro" })
        {
            if (data.has(name) && !data[name].has("KVThemePreset"))
            {
                data.erase(name);
                changed = true;
            }
        }
        if (changed)
        {
            writeProfilesFile(data);
        }
    }

    // S24: returns an empty (undefined) LLSD map if the file doesn't exist yet - same "missing
    // file is not an error" convention as LLSpellChecker's user-dictionary loader.
    LLSD loadProfilesFile()
    {
        LLSD data;
        llifstream file(profilesFilePath().c_str(), std::ios::binary);
        if (file.is_open())
        {
            LLSDSerialize::fromXMLDocument(data, file);
        }
        if (!data.isMap())
        {
            data = LLSD::emptyMap();
        }
        return data;
    }

    bool writeProfilesFile(const LLSD& data)
    {
        llofstream file(profilesFilePath().c_str(), std::ios::trunc);
        if (!file.is_open())
        {
            return false;
        }
        LLSDSerialize::toPrettyXML(data, file);
        return true;
    }
} // namespace

void setTheme(const Tint& tint)
{
    if (!sInitialized || (tint.amount == sTint.amount && tint.hue == sTint.hue && tint.colour == sTint.colour))
    {
        return;
    }
    sTint = tint;
    LLUI::sThemeTint = { tint.amount, tint.hue, tint.colour, sSkinHue, sSkinFull, sSkinFade };

    // only the colours the theme reaches are worked out again, from the skin's own
    F32 turns[CAT_COUNT] = {};
    for (const auto& cs : kCategorySettings)
    {
        turns[cs.cat] = gSavedSettings.getF32(cs.setting_name) / 360.0f;
    }
    for (const auto& [name, orig] : sOriginalColors)
    {
        const Category cat = categorize(name);
        if (followsTheme(name, cat))
        {
            applyColor(name, orig, cat, turns[cat]);
        }
    }
}

bool originalColor(const std::string& name, LLColor4& color)
{
    const auto found = sOriginalColors.find(name);
    if (found == sOriginalColors.end())
    {
        return false;
    }
    color = found->second;
    return true;
}

void applyAll()
{
    if (!sInitialized)
    {
        return;
    }

    for (const auto& cs : kCategorySettings)
    {
        // S24: slider is in degrees (KVTweaks convention, -180..180) - hue math here is turns [0,1).
        F32 degrees = gSavedSettings.getF32(cs.setting_name);
        applyCategory(cs.cat, degrees / 360.0f);
    }
}

void init()
{
    if (sInitialized)
    {
        return;
    }

    // S24 : user color overrides belong to the skin they were made under. After a skin change they
    // would otherwise carry the previous skin's highlight and emphasis colors onto the new one
    // (the saved hue shift writes them into colors.xml), so they are put back to the new skin's values.
    {
        const std::string skin = gSavedSettings.getString("SkinCurrent");
        if (gSavedSettings.getString("UIColorsSkin") != skin)
        {
            LLUIColorTable::instance().resetAllToSkinDefaults();
            gSavedSettings.setString("UIColorsSkin", skin);
        }
    }

    sOriginalColors.clear();
    for (const auto& color_pair : LLUIColorTable::instance().getLoadedColors())
    {
        sOriginalColors.emplace(color_pair.first, color_pair.second.get());
    }
    sInitialized = true;

    // red: the hue, green: how near counts fully, blue: where it stops counting (all as fractions of the colour wheel)
    const auto art = sOriginalColors.find("KVSkinArtHue");
    if (art != sOriginalColors.end())
    {
        sSkinHue = art->second.mV[VRED];
        sSkinFull = art->second.mV[VGREEN];
        sSkinFade = art->second.mV[VBLUE];
    }

    for (const auto& cs : kCategorySettings)
    {
        LLControlVariable* control = gSavedSettings.getControl(cs.setting_name);
        if (control)
        {
            control->getSignal()->connect([](LLControlVariable*, const LLSD&, const LLSD&) { applyAll(); });
        }
    }

    // S24: skip applyAll() here - a 0-degree shift is a math no-op, but applyCategory() still
    // overwrites any hand-picked Preferences > Colors value with the skin default. Only reapply
    // categories actually dialed away from zero; the live slider signal above still calls the
    // real applyAll() unconditionally, so dragging back to 0 mid-session still restores correctly.
    for (const auto& cs : kCategorySettings)
    {
        F32 degrees = gSavedSettings.getF32(cs.setting_name);
        if (degrees != 0.0f)
        {
            applyCategory(cs.cat, degrees / 360.0f);
        }
    }

    seedDefaultProfilesIfMissing();
    removeOutdatedProfiles();
}

std::vector<std::string> getProfileNames()
{
    std::vector<std::string> names;
    LLSD data = loadProfilesFile();
    for (LLSD::map_const_iterator it = data.beginMap(); it != data.endMap(); ++it)
    {
        names.push_back(it->first);
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool saveProfile(const std::string& name)
{
    if (name.empty())
    {
        return false;
    }

    LLSD profile;
    for (const auto& cs : kCategorySettings)
    {
        profile[cs.setting_name] = gSavedSettings.getF32(cs.setting_name);
    }
    for (const char* setting_name : kGlobalEffectSettings)
    {
        LLControlVariable* control = gSavedSettings.getControl(setting_name);
        if (control)
        {
            // S24: getValue() (not getF32()) so this stays correct regardless of the control's
            // real type (RenderUIGrayscale is a Boolean, not F32).
            profile[setting_name] = control->getValue();
        }
    }

    for (const char* setting_name : kThemeSettings)
    {
        if (LLControlVariable* control = gSavedSettings.getControl(setting_name))
        {
            profile[setting_name] = control->getValue();
        }
    }

    LLSD data = loadProfilesFile();
    data[name] = profile;
    return writeProfilesFile(data);
}

bool loadProfile(const std::string& name)
{
    LLSD data = loadProfilesFile();
    LLSD profile = data[name];
    if (!profile.isMap())
    {
        return false;
    }

    for (const auto& cs : kCategorySettings)
    {
        if (profile.has(cs.setting_name))
        {
            gSavedSettings.setF32(cs.setting_name, (F32)profile[cs.setting_name].asReal());
        }
    }
    for (const char* setting_name : kGlobalEffectSettings)
    {
        if (profile.has(setting_name))
        {
            LLControlVariable* control = gSavedSettings.getControl(setting_name);
            if (control)
            {
                control->setValue(profile[setting_name]);
            }
        }
    }
    const bool themed = profile.has("KVThemePreset");
    for (const char* setting_name : kThemeSettings)
    {
        if (LLControlVariable* control = gSavedSettings.getControl(setting_name))
        {
            if (themed && profile.has(setting_name))
            {
                control->setValue(profile[setting_name]);
            }
            else if (!themed)
            {
                control->resetToDefault(true);
            }
        }
    }
    return true;
}

bool deleteProfile(const std::string& name)
{
    LLSD data = loadProfilesFile();
    if (!data.has(name))
    {
        return false;
    }
    data.erase(name);
    return writeProfilesFile(data);
}

} // namespace LLUIHueShift
