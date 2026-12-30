/**
 * @file kvstudio_items.cpp
 * @brief S24 Theme Studio - items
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
#include "llcallbacklist.h"
#include "lluicolortable.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// All colours: the chat colours for quick access, then a searchable list of the colors.xml names and, for the one
// picked, what it follows, what follows it, an editor, Reset and Flash.
// In a list an entry "#Title" is a heading and "name\tLabel" shows its label.
// Sections: COLOURS, LIST, DETAIL, PAGE.
namespace
{
    constexpr S32 ROW = 20;
    const LLColor4 FLASH(1.f, 0.f, 1.f, 1.f);

    // +---------------------------------------------------------------------+
    // | COLOURS                                                             |
    // +---------------------------------------------------------------------+
    const std::vector<std::string>& names()
    {
        static std::vector<std::string> sNames;
        if (sNames.empty()) { sNames = kvthemefile::colourNames(); }
        return sNames;
    }

    LLColor4 colourNow(const std::string& name) { return LLUIColorTable::instance().getColor(name).get(); }

    // the theme paints this name, itself or through one it follows
    bool painted(std::string name)
    {
        for (S32 depth = 0; depth < 16 && !name.empty(); ++depth)
        {
            if (kvthemefile::isColourSet(name)) { return true; }
            name = kvthemefile::follows(name);
        }
        return false;
    }

    // [S24] only a colour that is the skin's or the theme's: a session colour is never saved, so one the user
    // saved in colors.xml would be lost if it were flashed
    bool canFlash(const std::string& name)
    {
        return colourNow(name) != FLASH && (LLUIColorTable::instance().isDefault(name) || painted(name));
    }

    // [S24] a name the theme holds ignores a session colour, so it is written through the theme layer
    void showColour(const std::string& name, const LLColor4& colour)
    {
        LLUIColorTable& table = LLUIColorTable::instance();
        if (table.isThemed(name)) { table.setThemeColor(name, colour); }
        else { table.setTransientColor(name, colour); }
    }

    // session-only colours, so nothing is stored; put back only if nothing repainted it meanwhile
    void flash(const std::string& name)
    {
        std::vector<std::string> all = kvthemefile::followers(name);
        all.insert(all.begin(), name);
        std::vector<std::pair<std::string, LLColor4>> old;
        for (const std::string& n : all)
        {
            if (n != name && kvthemefile::isColourSet(n)) { continue; }
            if (!canFlash(n)) { continue; }
            old.emplace_back(n, colourNow(n));
            showColour(n, FLASH);
        }
        doAfterInterval([old]()
        {
            for (const auto& was : old)
            {
                if (colourNow(was.first) == FLASH) { showColour(was.first, was.second); }
            }
        }, 0.7f);
    }

    // the chat colours, as Preferences names them
    const struct { const char* name; const char* label; } kChat[] =
    {
        { "UserChatColor", KVTR_NOOP("My chat") }, { "AgentChatColor", KVTR_NOOP("Other avatars") },
        { "ObjectChatColor", KVTR_NOOP("Objects") }, { "SystemChatColor", KVTR_NOOP("System") },
        { "ScriptErrorColor", KVTR_NOOP("Script errors") }, { "DirectChatColor", KVTR_NOOP("Direct chat") },
        { "llOwnerSayChatColor", KVTR_NOOP("Owner say") }, { "HTMLLinkColor", KVTR_NOOP("Links") },
        { "ChatMentionFont", KVTR_NOOP("Mentions") }, { "ChatSelfMentionHighlight", KVTR_NOOP("Mentions of me") },
        { "ChatMentionHighlight", KVTR_NOOP("Mentions of others") }, { "EffectColor", KVTR_NOOP("My selection beam") },
        { "NameTagFriend", KVTR_NOOP("Friend name highlight") }, { "NameTagBackground", KVTR_NOOP("Name tag background") },
    };

    // notes only for names whose use is certain
    const char* noteFor(const std::string& name)
    {
        static const struct { const char* name; const char* note; } kNotes[] =
        {
            { "EmphasisColor", KVTR_NOOP("The skin's accent colour.") },
            { "White", KVTR_NOOP("Many names follow this one, so a change here spreads widely.") },
            { "LtGray", KVTR_NOOP("Many names follow this one, so a change here spreads widely.") },
            { "Black", KVTR_NOOP("Many names follow this one, so a change here spreads widely.") },
            { "EffectColor", KVTR_NOOP("My selection beam") },
            { "UserChatColor", KVTR_NOOP("My chat") },
            { "AgentChatColor", KVTR_NOOP("Other avatars") },
            { "HTMLLinkColor", KVTR_NOOP("Links") },
            { "NameTagFriend", KVTR_NOOP("Friend name highlight") },
            { "NameTagBackground", KVTR_NOOP("Name tag background") },
        };
        for (const auto& n : kNotes)
        {
            if (name == n.name) { return n.note; }
        }
        return nullptr;
    }

    // +---------------------------------------------------------------------+
    // | LIST - only rows wholly inside the region are drawn or clickable    |
    // +---------------------------------------------------------------------+
    void nameList(kvstudio::Canvas& c, const std::string& key, const LLRect& r, const std::vector<std::string>& list, const std::string& selected)
    {
        kvstudio::State* state = &c.state;
        const S32 count = (S32)list.size();
        const S32 offset = c.scrollRegion(key, r, count * ROW);
        for (S32 i = (offset + ROW - 1) / ROW; i < count; ++i)
        {
            const S32 top = r.mTop - (i * ROW - offset);
            if (top - ROW < r.mBottom) { break; }
            const std::string& entry = list[i];
            if (!entry.empty() && entry[0] == '#')
            {
                c.heading(r.mLeft + 3, top - 3, entry.substr(1));
                continue;
            }
            const size_t tab = entry.find('\t');
            const std::string name = entry.substr(0, tab);
            const std::string shown = tab == std::string::npos ? name : entry.substr(tab + 1);
            const LLRect row(r.mLeft, top, r.mRight - 8, top - ROW);
            if (name == selected) { c.fill(row, kvpalette::veil(0.14f)); }
            else if (c.hovered(row)) { c.fill(row, kvpalette::veil(0.07f)); }
            c.swatch(LLRect(row.mLeft + 3, top - 3, row.mLeft + 25, top - ROW + 3), colourNow(name), false, kvstudio::Click());
            c.text(row.mLeft + 32, top - 3, shown, kvpalette::tone(kvpalette::T_TEXT), false, row.getWidth() - 48);
            if (kvthemefile::isColourSet(name)) { c.fill(LLRect(row.mRight - 10, top - 7, row.mRight - 4, top - 13), c.accent); }
            c.clickable(row, [state, name]() { state->notes["items_sel"] = name; });
        }
    }

    // +---------------------------------------------------------------------+
    // | DETAIL                                                              |
    // +---------------------------------------------------------------------+
    void detail(kvstudio::Canvas& c, const LLRect& r, const std::string& name)
    {
        kvstudio::State* state = &c.state;
        const S32 x = r.mLeft + 10;
        const S32 w = r.getWidth() - 20;
        S32 y = r.mTop - 8;

        c.text(x, y, name, c.accent, true, w);
        y -= 20;
        if (const char* note = noteFor(name)) { y -= c.wrapped(x, y, w, kvtr(note), kvpalette::tone(kvpalette::T_DIM)) + 4; }

        const std::string lead = kvthemefile::follows(name);
        const std::string follows_label = kvtr("Follows");
        c.text(x, y - 5, follows_label, kvpalette::tone(kvpalette::T_DIM));
        const S32 lx = x + c.font()->getWidth(follows_label) + 10;
        if (lead.empty()) { c.text(lx, y - 5, kvtr("Nothing"), kvpalette::tone(kvpalette::T_TEXT)); }
        else
        {
            const S32 bw = llmin((S32)c.font()->getWidth(lead) + 22, r.mRight - 10 - lx);
            c.button(LLRect(lx, y, lx + bw, y - 23), lead, false, [state, lead]() { state->notes["items_sel"] = lead; });
        }
        y -= 28;

        const bool set = kvthemefile::isColourSet(name);
        c.text(x, y, set ? kvtr("Set by this theme") : kvtr("Not set by this theme"),
               kvpalette::tone(set ? kvpalette::T_GOOD : kvpalette::T_MUTE), false, w);
        y -= 20;

        y -= c.colourEditor(x, y, llmin(w, 420), colourNow(name), true,
                            [name](const LLColor4& colour) { kvthemefile::setColour(name, colour); }) + 6;

        c.button(LLRect(x, y, x + 96, y - 23), kvtr("Reset"), false, [name]() { kvthemefile::resetColour(name); }, false, set);
        c.button(LLRect(x + 102, y, x + 198, y - 23), kvtr("Flash"), false, [name]() { flash(name); }, false, canFlash(name));
        y -= 32;

        const std::vector<std::string> after = kvthemefile::followers(name);
        c.heading(x, y, kvtrf("Followed by [COUNT]", { { "[COUNT]", llformat("%d", (S32)after.size()) } }));
        y -= 20;
        if (y - r.mBottom - 6 >= ROW) { nameList(c, "items_followers", LLRect(x, y, r.mRight - 4, r.mBottom + 6), after, std::string()); }
    }
}

// +-------------------------------------------------------------------------+
// | PAGE                                                                    |
// +-------------------------------------------------------------------------+
void kvstudio::drawItemsPage(Canvas& c, const LLRect& r)
{
    const S32 list_w = llclamp(r.getWidth() * 45 / 100, 260, 380);
    const LLRect left(r.mLeft, r.mTop, r.mLeft + list_w, r.mBottom);
    const LLRect right(left.mRight + 8, r.mTop, r.mRight, r.mBottom);
    c.card(left);
    c.card(right);

    std::string wanted = c.searchBox(LLRect(left.mLeft + 8, left.mTop - 8, left.mRight - 8, left.mTop - 30));
    LLStringUtil::toLower(wanted);
    std::vector<std::string> found;
    for (const std::string& name : names())
    {
        std::string lower = name;
        LLStringUtil::toLower(lower);
        if (wanted.empty() || lower.find(wanted) != std::string::npos) { found.push_back(name); }
    }
    if (c.state.notes["items_search"] != wanted)
    {
        c.state.notes["items_search"] = wanted;
        c.state.scrolls["items_list"].offset = 0;
    }

    std::vector<std::string> rows;
    for (const auto& item : kChat)
    {
        const std::string label = kvtr(item.label);
        std::string hay = std::string(item.name) + " " + label;
        LLStringUtil::toLower(hay);
        if (!wanted.empty() && hay.find(wanted) == std::string::npos) { continue; }
        if (rows.empty()) { rows.push_back("#" + kvtr("Chat colours")); }
        rows.push_back(std::string(item.name) + "\t" + label);
    }
    std::vector<std::string> elements;
    for (const std::string& name : found) { if (name.compare(0, 2, "Ui") == 0) { elements.push_back(name); } }
    if (!elements.empty())
    {
        rows.push_back("#" + kvtr("Elements"));
        rows.insert(rows.end(), elements.begin(), elements.end());
    }
    if (!found.empty())
    {
        rows.push_back("#" + kvtr("All colours"));
        rows.insert(rows.end(), found.begin(), found.end());
    }

    std::string selected = c.state.notes["items_sel"];
    if (selected.empty()) { selected = kChat[0].name; }

    c.text(left.mLeft + 10, left.mTop - 34, kvtrf("[COUNT] colours", { { "[COUNT]", llformat("%d", (S32)found.size()) } }),
           kvpalette::tone(kvpalette::T_DIM), false, list_w - 20);
    nameList(c, "items_list", LLRect(left.mLeft + 6, left.mTop - 52, left.mRight - 4, left.mBottom + 6), rows, selected);

    if (!selected.empty()) { detail(c, right, selected); }
}
