/**
 * @file kvthemefile.cpp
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

#include "llviewerprecompiledheaders.h"
#include "llui.h"

#include "kvthemefile.h"

#include "kvpalette.h"
#include "kvtheme.h"
#include "lluihueshift.h"
#include "lldir.h"
#include "lldiriterator.h"
#include "llfile.h"
#include "llsdserialize.h"
#include "lluicolortable.h"
#include "llviewercontrol.h"
#include "llxmlnode.h"

#include <algorithm>
#include <map>
#include <set>

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// The live state is kept in settings: KVThemeName, KVThemeLight, KVThemeRoles
// and KVThemeColours, plus the appearance settings themselves. colors.xml
// overrides are applied as session-only colours, so they never reach the
// user's colors.xml. Sections: SETTINGS, COLOUR TABLE, FILES, APPLY, LIVE.
namespace
{
    // +---------------------------------------------------------------------+
    // | SETTINGS - the only ones a theme file may carry                     |
    // +---------------------------------------------------------------------+
    const char* const kSettings[] = {
        "KVThemePreset", "KVThemeAccent", "KVThemeSecond", "KVThemeGround", "KVThemeClassic", "KVThemeClassicStrength",
        "KVThemeMatchDesktop", "KVThemeEffect", "KVThemeSpeed", "KVThemeStrength", "KVThemeEffectGround", "KVToolbarTheme",
        "KVFrameDesign", "KVFrameCorner", "KVFrameShadow", "KVFrameOutline", "KVFrameFocus", "KVFrameTitle", "KVFrameHeader",
        "KVFrameOpacity", "KVFrameBlur", "KVWindowGlass", "ActiveFloaterTransparency", "InactiveFloaterTransparency",
        "KVButtonStyle", "KVWindowButtonStyle", "KVMenuStyle", "KVMenuTransparency", "KVToolbarStyleLeft", "KVToolbarStyleRight", "KVToolbarStyleBottom", "KVTopBarStyle",
        "KVTopStyle", "ChatBubbleOpacity", "RenderUIGrayscale",
        "RenderUIContrast", "RenderUIShine", "RenderUIHueShiftFloaters", "RenderUIHueShiftMenus", "RenderUIHueShiftControls",
        "RenderUIHueShiftText", "RenderUIHueShiftInventory", "RenderUIHueShiftMap", "RenderUIHueShiftScript", "RenderUIHueShiftMisc",
    };

    constexpr S64 MAX_FILE = 512 * 1024;    // a theme with every colour is well under this

    // [S24] a value from a file goes in only if it is the kind the setting holds
    void putSetting(const char* name, const LLSD& v)
    {
        LLControlVariable* control = gSavedSettings.getControl(name);
        if (!control) { return; }
        switch (control->type())
        {
        case TYPE_BOOLEAN: if (v.isBoolean() || v.isInteger()) { control->setValue(v.asBoolean()); } break;
        case TYPE_S32:
        case TYPE_U32:     if (v.isInteger() || v.isBoolean()) { control->setValue(llclamp(v.asInteger(), 0, 1000)); } break;
        case TYPE_F32:     if (v.isReal() || v.isInteger()) { control->setValue(llclamp(v.asReal(), -180.0, 360.0)); } break;
        case TYPE_STRING:  if (v.isString() && v.asString().size() < 32) { control->setValue(v.asString()); } break;
        case TYPE_COL4:    if (v.isArray() && v.size() == 4) { control->setValue(v); } break;
        default: break;
        }
    }

    bool colourOf(const LLSD& v, LLColor4& out)
    {
        if (!v.isArray() || v.size() < 3) { return false; }
        for (S32 i = 0; i < 4; ++i) { out.mV[i] = i < (S32)v.size() ? llclamp((F32)v[i].asReal(), 0.f, 1.f) : 1.f; }
        return true;
    }

    LLSD sdOf(const LLColor4& c)
    {
        LLSD v = LLSD::emptyArray();
        for (S32 i = 0; i < 4; ++i) { v.append((F64)(ll_round(c.mV[i] * 1000.f) / 1000.0)); }
        return v;
    }

    // +---------------------------------------------------------------------+
    // | COLOUR TABLE - which name follows which, from the skin's colors.xml |
    // +---------------------------------------------------------------------+
    const std::map<std::string, std::string>& references()     // name -> the name it follows, or ""
    {
        static std::map<std::string, std::string> sMap;
        if (sMap.empty())
        {
            LLXMLNodePtr root;
            const std::string path = gDirUtilp->add(gDirUtilp->getSkinBaseDir(), "default", "colors.xml");
            if (LLXMLNode::parseFile(path, root, nullptr) && root.notNull())
            {
                for (LLXMLNodePtr child = root->getFirstChild(); child.notNull(); child = child->getNextSibling())
                {
                    std::string name, ref;
                    if (!child->getAttributeString("name", name)) { continue; }
                    child->getAttributeString("reference", ref);
                    sMap[name] = ref;
                }
            }
        }
        return sMap;
    }

    // names given a colour this session, directly or because they follow one that was
    std::set<std::string> sPainted;

    // [S24] KVThemeColours laid over the skin table; a follower takes its lead's colour unless it has its own
    // [S24] the skin's elements are light on dark: a light theme that names no colour of its own for one gets these
    void paintLightElements(const LLSD& set)
    {
        using namespace kvpalette;
        LLColor4 ground = kvtheme::stillColor(kvtheme::R_GROUND);
        ground.mV[VALPHA] = 1.f;
        const auto ground_at = [&ground](F32 shade, F32 alpha) { return LLColor4(llmin(ground.mV[0] * shade, 1.f), llmin(ground.mV[1] * shade, 1.f), llmin(ground.mV[2] * shade, 1.f), alpha); };
        LLColor4 accent = kvtheme::stillColor(kvtheme::R_ACCENT);
        accent.mV[VALPHA] = 1.f;
        const std::pair<const char*, LLColor4> elements[] = {
            { "UiTextBright", tone(T_TEXT) }, { "UiText", tone(T_TEXT) }, { "UiTextDim", tone(T_DIM) }, { "UiTextDisabled", tone(T_MUTE) },
            { "UiTextFaint", tone(T_MUTE) },     // links and accent text: followAccent()
            { "UiButtonText", tone(T_TEXT) }, { "UiButtonTextDisabled", tone(T_MUTE) }, { "UiListSelectedText", tone(T_TEXT) },
            { "UiMenuText", tone(T_TEXT) }, { "UiMenuTextDisabled", tone(T_MUTE) }, { "UiMenuHighlightText", tone(T_TEXT) },
            { "UiMenuBg", ground }, { "MenuItemHighlightBgColor", veil(0.12f) },
            { "UiWindowBg", ground_at(1.f, 0.92f) }, { "UiWindowBgFocused", ground_at(1.f, 0.97f) },
            { "UiPanelBg", ground_at(0.96f, 0.95f) }, { "UiPanelBgFocused", ground_at(0.98f, 0.95f) },
            { "UiFieldBg", ground_at(0.93f, 1.f) },
            // the skin's black and grey panel backs: a light theme shades its own ground instead
            { "UiBackdrop", ground_at(0.90f, 1.f) }, { "UiBackdropStrong", veil(0.10f) }, { "UiBackdropSoft", ground_at(1.04f, 0.85f) },
            { "UiSurface", ground_at(0.95f, 1.f) }, { "UiSurfaceAlt", ground_at(0.97f, 1.f) }, { "UiSurfaceSheer", ground_at(0.95f, 0.66f) },
            { "TextBgWriteableColor", ground_at(1.04f, 1.f) },
            { "UiSliderThumb", tone(T_DIM) }, { "UiWarning", tone(T_WARN) }, { "UiError", tone(T_BAD) },
        };
        LLUIColorTable& table = LLUIColorTable::instance();
        for (const char* name : { "UserChatColor", "AgentChatColor", "SystemChatColor", "NameTagChat", "NameTagLegacy", "NameTagMatch", "NameTagMismatch" })
        {
            if (set.has(name) || !references().count(name) || !table.isDefault(name)) { continue; }
            table.setThemeColor(name, tone(std::string(name) == "SystemChatColor" ? T_DIM : T_TEXT));
            sPainted.insert(name);
        }
        for (const auto& [name, color] : elements)
        {
            if (set.has(name) || !references().count(name)) { continue; }
            table.setThemeColor(name, color);
            sPainted.insert(name);
            for (const std::string& follower : kvthemefile::followers(name))
            {
                if (set.has(follower)) { continue; }
                table.setThemeColor(follower, color);
                sPainted.insert(follower);
            }
        }
    }

    // [S24] the skin's dark background pictures: on a light theme each is drawn in the theme's ground
    void paintPictures()
    {
        static const struct { const char* name; F32 shade; } kDark[] = {
            { "Window_Foreground", 1.f }, { "Window_Background", 0.97f }, { "Window_NoTitle_Foreground", 1.f }, { "Window_NoTitle_Background", 0.97f },
            { "Inspector_Background", 0.98f }, { "Toast_Background", 0.97f }, { "Toast_Over", 0.99f }, { "NavBar_BG", 0.94f }, { "FileMenu_BG", 0.94f },
        };
        const bool light = gSavedSettings.getBOOL("KVThemeLight");
        const LLColor4 ground = kvtheme::stillColor(kvtheme::R_GROUND);
        if (!DXRender2D::instanceExists()) { return; }     // start-up: kvthemefile::refreshPictures comes later
        for (const auto& picture : kDark)
        {
            DXUIImagePtr image = LLUI::getUIImage(picture.name);
            if (image.isNull()) { continue; }
            const LLColor4 fill(ground.mV[0] * picture.shade, ground.mV[1] * picture.shade, ground.mV[2] * picture.shade, 1.f);
            image->setThemeFill(light ? &fill : nullptr);
        }
    }

    bool sAccentStale = true;     // the table was repainted: followAccent() lays its colours again
    bool sPainting = false;
    LLColor4 sPaintedAccent, sPaintedGround;    // what the light elements were last made from

    void paintColours()
    {
        LLUIColorTable& table = LLUIColorTable::instance();
        sPainting = true;
        kvtheme::settingsChanged();
        sPaintedAccent = kvtheme::stillColor(kvtheme::R_ACCENT);
        sPaintedGround = kvtheme::stillColor(kvtheme::R_GROUND);
        const std::set<std::string> released = sPainted;
        for (const std::string& name : sPainted) { table.endTransientColor(name); }
        sPainted.clear();
        const LLSD set = gSavedSettings.getLLSD("KVThemeColours");
        for (auto it = set.beginMap(); it != set.endMap(); ++it)
        {
            LLColor4 c;
            std::string lead;
            if (it->second.isString())      // "-> OtherName"
            {
                lead = it->second.asString();
                if (lead.compare(0, 3, "-> ") != 0 || !table.colorExists(lead.substr(3))) { continue; }
                c = table.getColor(lead.substr(3)).get();
            }
            else if (!colourOf(it->second, c)) { continue; }
            if (!references().count(it->first)) { continue; }
            table.setThemeColor(it->first, c);
            sPainted.insert(it->first);
            for (const std::string& follower : kvthemefile::followers(it->first))
            {
                if (set.has(follower)) { continue; }
                table.setThemeColor(follower, c);
                sPainted.insert(follower);
            }
        }
        if (gSavedSettings.getBOOL("KVThemeLight")) { paintLightElements(set); }
        paintPictures();
        for (const std::string& name : released)
        {
            if (!sPainted.count(name)) { LLUIHueShift::retint(name); }
        }
        sAccentStale = true;
        sPainting = false;
    }

    void paintTones()
    {
        kvpalette::setLight(gSavedSettings.getBOOL("KVThemeLight"));
        const LLSD roles = gSavedSettings.getLLSD("KVThemeRoles");
        for (int i = 0; i < kvpalette::T_COUNT; ++i)
        {
            LLColor4 c;
            if (roles.has(kvpalette::toneName(i)) && colourOf(roles[kvpalette::toneName(i)], c)) { kvpalette::setTone(i, c); }
        }
    }

    // +---------------------------------------------------------------------+
    // | FILES                                                               |
    // +---------------------------------------------------------------------+
    std::string userDir() { return gDirUtilp->getExpandedFilename(LL_PATH_USER_SETTINGS, "themes"); }
    std::string builtinDir() { return gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "themes"); }

    // a file name made from a theme name: nothing that could leave the folder
    std::string fileName(const std::string& name)
    {
        std::string out;
        for (const char ch : name)
        {
            const unsigned char u = static_cast<unsigned char>(ch);
            if (u >= 0x80 || isalnum(u) || ch == ' ' || ch == '-' || ch == '_') { out += ch; }
        }
        LLStringUtil::trim(out);
        if (out.size() > 60) { out.resize(60); }
        return out.empty() ? std::string() : out + ".xml";
    }

    void scan(const std::string& dir, bool builtin, std::vector<kvthemefile::Entry>& out)
    {
        if (!LLFile::isdir(dir)) { return; }
        const size_t first = out.size();
        LLDirIterator it(dir, "*.xml");
        std::string file;
        while (it.next(file))
        {
            LLSD theme;
            std::string error;
            kvthemefile::Entry e;
            e.path = gDirUtilp->add(dir, file);
            if (!kvthemefile::load(e.path, theme, error)) { continue; }
            e.name = theme["name"].asString();
            e.builtin = builtin;
            e.light = theme["light"].asBoolean();
            const LLSD& s = theme["settings"];
            e.accent = kvtheme::stillColor(kvtheme::R_ACCENT);
            e.second = kvtheme::stillColor(kvtheme::R_SECOND);
            e.ground = kvtheme::stillColor(kvtheme::R_GROUND);
            colourOf(s["KVThemeAccent"], e.accent);
            colourOf(s["KVThemeSecond"], e.second);
            colourOf(s["KVThemeGround"], e.ground);
            out.push_back(e);
        }
        std::sort(out.begin() + first, out.end(), [](const kvthemefile::Entry& a, const kvthemefile::Entry& b) { return a.name < b.name; });
    }
}

std::vector<kvthemefile::Entry> kvthemefile::list()
{
    std::vector<Entry> out;
    scan(builtinDir(), true, out);
    scan(userDir(), false, out);
    return out;
}

bool kvthemefile::load(const std::string& path, LLSD& theme, std::string& error)
{
    llstat info;
    if (LLFile::stat(path, &info) != 0 || info.st_size <= 0 || info.st_size > MAX_FILE)
    {
        error = "The file is missing, empty or too large.";
        return false;
    }
    llifstream in(path.c_str(), std::ios::binary);
    if (!in.is_open() || LLSDSerialize::fromXML(theme, in) == LLSDParser::PARSE_FAILURE || !theme.isMap())
    {
        error = "The file is not readable theme XML.";
        return false;
    }
    if (!theme["name"].isString() || theme["name"].asString().empty() || theme["version"].asInteger() != 1)
    {
        error = "The file is not an S24 theme, or is from a different version.";
        return false;
    }
    return true;
}

bool kvthemefile::save(const LLSD& theme, const std::string& path)
{
    llofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) { return false; }
    LLSDSerialize::toPrettyXML(theme, out);
    return out.good();
}

namespace { U32 sRevision = 1; }

U32 kvthemefile::revision() { return sRevision; }

bool kvthemefile::importFile(const std::string& path, std::string& name_out, std::string& error)
{
    LLSD theme;
    if (!load(path, theme, error)) { return false; }
    const std::string file = fileName(theme["name"].asString());
    if (file.empty()) { error = "The theme has no usable name."; return false; }
    LLFile::mkdir(userDir());
    if (!save(theme, gDirUtilp->add(userDir(), file))) { error = "The theme could not be saved."; return false; }
    name_out = theme["name"].asString();
    ++sRevision;
    return true;
}

bool kvthemefile::saveUser(const std::string& name, bool all_colours, std::string& error)
{
    const std::string file = fileName(name);
    if (file.empty()) { error = "Give the theme a name first."; return false; }
    LLFile::mkdir(userDir());
    if (!save(capture(name, all_colours), gDirUtilp->add(userDir(), file))) { error = "The theme could not be saved."; return false; }
    gSavedSettings.setString("KVThemeName", name);
    ++sRevision;
    return true;
}

bool kvthemefile::removeUser(const std::string& path)
{
    if (gDirUtilp->getDirName(path) != userDir() || LLFile::remove(path) != 0) { return false; }
    ++sRevision;
    return true;
}

// +-------------------------------------------------------------------------+
// | APPLY                                                                   |
// +-------------------------------------------------------------------------+
LLSD kvthemefile::capture(const std::string& name, bool all_colours)
{
    LLSD theme;
    theme["name"] = name;
    theme["version"] = 1;
    theme["light"] = kvpalette::light();
    for (int i = 0; i < kvpalette::T_COUNT; ++i) { theme["roles"][kvpalette::toneName(i)] = sdOf(kvpalette::tone(i)); }

    LLSD colours = gSavedSettings.getLLSD("KVThemeColours");
    if (!colours.isMap()) { colours = LLSD::emptyMap(); }
    // colours the user chose themselves travel with the theme
    for (const auto& pair : references())
    {
        const LLUIColorTable& table = LLUIColorTable::instance();
        if (!colours.has(pair.first) && !table.isDefault(pair.first) && !table.isTransient(pair.first))
        {
            colours[pair.first] = sdOf(LLUIColorTable::instance().getColor(pair.first).get());
        }
    }
    if (all_colours)
    {
        for (const auto& pair : references())
        {
            if (colours.has(pair.first)) { continue; }
            colours[pair.first] = pair.second.empty() ? sdOf(LLUIColorTable::instance().getColor(pair.first).get())
                                                      : LLSD("-> " + pair.second);
        }
    }
    theme["colours"] = colours;

    theme["settings"] = LLSD::emptyMap();
    for (const char* key : kSettings)
    {
        if (LLControlVariable* control = gSavedSettings.getControl(key)) { theme["settings"][key] = control->getValue(); }
    }
    return theme;
}

bool kvthemefile::apply(const LLSD& theme)
{
    if (!theme.isMap()) { return false; }

    // appearance settings first: what a theme leaves out goes back to the default
    const LLSD& settings = theme["settings"];
    for (const char* key : kSettings)
    {
        LLControlVariable* control = gSavedSettings.getControl(key);
        if (!control) { continue; }
        if (settings.has(key)) { putSetting(key, settings[key]); }
        else { control->resetToDefault(true); }
    }

    gSavedSettings.setString("KVThemeName", theme["name"].asString());
    gSavedSettings.setBOOL("KVThemeLight", theme["light"].asBoolean());
    gSavedSettings.setLLSD("KVThemeRoles", theme["roles"].isMap() ? theme["roles"] : LLSD::emptyMap());
    // a full export lists followers as "-> Lead": those are the skin's own links, not overrides
    LLSD colours = LLSD::emptyMap();
    for (auto it = theme["colours"].beginMap(); it != theme["colours"].endMap(); ++it)
    {
        const auto ref = references().find(it->first);
        if (ref == references().end()) { continue; }
        if (it->second.isString() && it->second.asString() == "-> " + ref->second) { continue; }
        LLColor4 c;
        if (ref->second.empty() && colourOf(it->second, c))
        {
            const LLColor4 skin = LLUIColorTable::instance().getColor(it->first).get();
            if (LLUIColorTable::instance().isDefault(it->first) && dist_vec(LLVector4(c.mV), LLVector4(skin.mV)) < 0.002f
                && fabsf(c.mV[3] - skin.mV[3]) < 0.002f) { continue; }
        }
        colours[it->first] = it->second;
    }
    gSavedSettings.setLLSD("KVThemeColours", colours);
    paintTones();
    paintColours();
    return true;
}

bool kvthemefile::applyFile(const std::string& path, std::string& error)
{
    LLSD theme;
    return load(path, theme, error) && apply(theme);
}

std::string kvthemefile::currentName() { return gSavedSettings.getString("KVThemeName"); }

// +-------------------------------------------------------------------------+
// | LIVE EDITS                                                              |
// +-------------------------------------------------------------------------+
// [S24] links and accent text wear the theme accent, unless a theme or the user has given them a colour of their own.
// Asked every frame: a change of accent has no single place that reports it.
void kvthemefile::followAccent(const LLColor4& accent, const LLColor4& ground)
{
    // a light theme's backgrounds are made from these two: paint again when either moves
    if (!sPainting && kvpalette::light() && (accent != sPaintedAccent || ground != sPaintedGround)) { paintColours(); }

    static LLColor4 sLast;
    LLUIColorTable& table = LLUIColorTable::instance();
    // a dark theme takes the skin emphasis colour, which the theme tint has already turned
    static const LLUIColor emphasis = table.getColor("EmphasisColor");
    const LLColor4 want = kvpalette::light() ? LLColor4(accent.mV[0], accent.mV[1], accent.mV[2], 1.f) : emphasis.get();
    if (!sAccentStale && want == sLast) { return; }
    sAccentStale = false;
    sLast = want;
    const LLSD set = gSavedSettings.getLLSD("KVThemeColours");
    for (const char* name : { "UiLink", "UiTextAccent", "HTMLLinkColor" })
    {
        if (set.has(name) || (!table.isDefault(name) && !table.isTransient(name))) { continue; }
        table.setThemeColor(name, want);
    }
}

void kvthemefile::refreshPictures() { paintPictures(); }

void kvthemefile::setLight(bool light)
{
    gSavedSettings.setBOOL("KVThemeLight", light);
    gSavedSettings.setLLSD("KVThemeRoles", LLSD::emptyMap());
    paintTones();
    paintColours();
}

void kvthemefile::setTone(int tone, const LLColor4& color)
{
    LLSD roles = gSavedSettings.getLLSD("KVThemeRoles");
    if (!roles.isMap()) { roles = LLSD::emptyMap(); }
    roles[kvpalette::toneName(tone)] = sdOf(color);
    gSavedSettings.setLLSD("KVThemeRoles", roles);
    kvpalette::setTone(tone, color);
    if (gSavedSettings.getBOOL("KVThemeLight")) { paintColours(); }     // the menus take their text from the tones
}

void kvthemefile::setColour(const std::string& name, const LLColor4& color)
{
    LLSD set = gSavedSettings.getLLSD("KVThemeColours");
    if (!set.isMap()) { set = LLSD::emptyMap(); }
    set[name] = sdOf(color);
    gSavedSettings.setLLSD("KVThemeColours", set);
    paintColours();
}

void kvthemefile::resetColour(const std::string& name)
{
    LLSD set = gSavedSettings.getLLSD("KVThemeColours");
    set.erase(name);
    gSavedSettings.setLLSD("KVThemeColours", set);
    paintColours();
}

bool kvthemefile::isColourSet(const std::string& name) { return gSavedSettings.getLLSD("KVThemeColours").has(name); }

std::vector<std::string> kvthemefile::colourNames()
{
    std::vector<std::string> out;
    for (const auto& pair : references()) { out.push_back(pair.first); }
    return out;
}

std::vector<std::string> kvthemefile::followers(const std::string& name)
{
    std::vector<std::string> out;
    std::set<std::string> seen = { name };
    std::vector<std::string> todo = { name };
    while (!todo.empty())
    {
        const std::string lead = todo.back();
        todo.pop_back();
        for (const auto& pair : references())
        {
            if (pair.second == lead && seen.insert(pair.first).second)
            {
                out.push_back(pair.first);
                todo.push_back(pair.first);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string kvthemefile::follows(const std::string& name)
{
    const auto it = references().find(name);
    return it == references().end() ? std::string() : it->second;
}

void kvthemefile::restore()
{
    paintTones();
    paintColours();
}
