/**
 * @file llfloaterhelpbrowser.cpp
 * @brief S24 Engine Guide
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "llviewerprecompiledheaders.h"

#include "llfloaterhelpbrowser.h"

#include "DXRender2DUtils.h"
#include "kvtweaksdata.h"
#include "kvuidraw.h"
#include "llappviewer.h"
#include "lldir.h"
#include "llfile.h"
#include "llfloaterKVTweaks.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llviewerwindow.h"
#include "llwindow.h"

#include <fstream>
#include <map>
#include <set>

namespace kt = kvtweaks;

// +--------------------------------------------------------------------------+
// | FLOATER - the shell                                                      |
// +--------------------------------------------------------------------------+

LLFloaterHelpBrowser::LLFloaterHelpBrowser(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterHelpBrowser::postBuild()
{
    mSearch = getChild<LLLineEditor>("guide_search");
    return true;
}

void LLFloaterHelpBrowser::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    gSavedSettings.setBOOL("HelpFloaterOpen", true);
}

//virtual
void LLFloaterHelpBrowser::onClose(bool app_quitting)
{
    if (!app_quitting)
    {
        gSavedSettings.setBOOL("HelpFloaterOpen", false);
    }
    // really really destroy the help browser when it's closed, it'll be recreated.
    destroy();
}

// [S24] opens the guide on a group's page (0 is the Home page, 1 the first group), as the Engine window's Guide button does
void LLFloaterHelpBrowser::showPage(S32 page)
{
    gSavedSettings.setS32("KVGuidePage", page);
    if (mSearch) { mSearch->setText(LLStringExplicit("")); }
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn guide                                            |
// |                                                                          |
// | The settings pages are built from the Engine window's own table (names, |
// | defaults, ranges, choices, tooltips), so they cannot go stale. The words |
// | that go with them, the Home text, the console commands and the           |
// | troubleshooting steps live in one plain text file, app_settings/         |
// | kv_guide.txt, which is the only thing to edit to change the guide.       |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.024f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.071f, 0.125f, 1.f);
    const kvtheme::Themed kRailBg(0.027f, 0.047f, 0.078f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.67f, 0.72f, 0.79f, 1.f);
    const LLColor4 kMute(0.42f, 0.47f, 0.54f, 1.f);
    const LLColor4 kGood(0.31f, 0.89f, 0.64f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);

    constexpr S32 kRailW = 170;
    constexpr S32 kPad = 18;
    constexpr S32 kMaxText = 880;

    LLColor4 fromRgb(U32 rgb, F32 a = 1.f)
    {
        return LLColor4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    }

    std::string trim(const std::string& s)
    {
        std::string t = s;
        LLStringUtil::trim(t);
        return t;
    }

    std::string lower(std::string s)
    {
        LLStringUtil::toLower(s);
        return s;
    }

    bool startsWith(const std::string& s, const char* p)
    {
        return s.compare(0, strlen(p), p) == 0;
    }

    std::vector<std::string> wrapText(const LLFontDX* font, const std::string& text, S32 max_w)
    {
        std::vector<std::string> lines;
        std::string line;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find(' ', pos);
            if (end == std::string::npos) { end = text.size(); }
            const std::string word = text.substr(pos, end - pos);
            const std::string trial = line.empty() ? word : line + " " + word;
            if (!line.empty() && font->getWidth(trial) > max_w)
            {
                lines.push_back(line);
                line = word;
            }
            else
            {
                line = trial;
            }
            pos = end + 1;
        }
        if (!line.empty()) { lines.push_back(line); }
        if (lines.empty()) { lines.push_back(std::string()); }
        return lines;
    }

    enum BlockKind { B_HEAD, B_H2, B_PARA, B_BULLET, B_WARN, B_TIP, B_SETTING, B_CMD, B_OTHER, B_CONTENTS };

    // one thing on a page: a heading, a paragraph, a setting, a console command...
    struct Block
    {
        S32 kind = B_PARA;
        std::string text;               // the paragraph, heading, label or command usage
        std::string key;                // a setting's name(s)
        std::string note;               // a setting's note
        std::vector<std::string> desc;  // a command's description lines
        std::vector<std::string> examples;
        S32 item = -1;                  // the Engine table row, for a setting
        S32 group = -1;
        U32 color = 0x36D1FF;
        std::string search;             // lower case, for the search
        std::string defText;
        std::string rangeText;
        std::string optionsText;
        std::string where;              // "Rendering, Core"
        bool expert = false;
        // wrapped lines at wrap_w, kept so a frame does not re-wrap
        S32 wrap_w = -1;
        std::vector<std::string> wrapA;
        std::vector<std::string> wrapB;
        std::vector<std::string> wrapC;
    };

    struct Page
    {
        std::string title;
        S32 group = -1;
        U32 color = 0x36D1FF;
        std::vector<Block> blocks;
    };

    enum HitKind { H_PAGE, H_JUMP, H_ENGINE, H_COPY, H_DISP, H_OPEN_ENGINE, H_SCROLL };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
    };

    struct RawBlock
    {
        std::string kind;
        std::string arg;
        std::vector<std::string> lines;
    };
}

class KVGuideView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVGuideView(const Params& p) : LLView(p) {}

private:
    void build();
    void parseBody(const std::vector<std::string>& lines, std::vector<Block>& out) const;
    void addSettingBlocks(S32 group, S32 section, Page& page);
    std::string defaultText(S32 item) const;
    void prepare(Block& b, S32 width);
    S32 blockPaint(Block& b, S32 index, S32 x, S32 y, S32 w, bool paint);
    S32 contentsPaint(S32 x, S32 y, S32 w, bool paint);
    void chip(const LLRect& r, const std::string& label, bool hover, const LLColor4& tint);
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    void applyHit(const Hit& h, S32 x, S32 y);
    void showInEngine(const Block& b);
    void drawChrome(LLFloaterHelpBrowser* fl, S32 W, S32 H);

    std::vector<Page> mPages;           // Home, the groups, Preferences, Console, Troubleshooting, More settings
    std::map<std::string, std::string> mNotes;
    std::map<std::string, std::string> mNoteOwner;
    std::map<std::string, std::vector<Block>> mIntros;
    std::vector<std::string> mJumps;    // section names the Home contents link to
    std::map<std::string, S32> mAnchors;
    std::string mJumpTo;
    bool mBuilt = false;
    std::string mBuildNote;

    std::vector<Hit> mHits;
    TextList mText;
    TextList mChromeText;
    LLColor4 mA;
    LLColor4 mB;
    S32 mLh = 13;
    S32 mBh = 15;
    S32 mToolbarH = 31;
    LLRect mContent;
    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mLastPage = -2;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;
    bool mDragging = false;
    LLRect mDragRect;
    S32 mWrapW = -1;
    F64 mToastUntil = 0.0;
    std::string mToast;
    std::string mQuery;
};

static LLDefaultChildRegistry::Register<KVGuideView> r("kv_guide_view");

// +--------------------------------------------------------------------------+
// | BUILDING THE PAGES                                                       |
// +--------------------------------------------------------------------------+

// the guide file, split at its [kind arg] lines
static std::vector<RawBlock> readGuideFile(std::string& problem)
{
    std::vector<RawBlock> out;
    const std::string path = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "kv_guide.txt");
    llifstream in(path.c_str(), std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
        problem = "The guide text file (app_settings/kv_guide.txt) is missing.";
        return out;
    }
    std::string line;
    while (std::getline(in, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) { line.pop_back(); }
        if (!line.empty() && line[0] == ';') { continue; }
        if (line.size() > 2 && line[0] == '[' && line.back() == ']')
        {
            RawBlock rb;
            const std::string inner = line.substr(1, line.size() - 2);
            const size_t sp = inner.find(' ');
            rb.kind = sp == std::string::npos ? inner : inner.substr(0, sp);
            rb.arg = sp == std::string::npos ? std::string() : trim(inner.substr(sp + 1));
            out.push_back(std::move(rb));
            continue;
        }
        if (!out.empty()) { out.back().lines.push_back(line); }
    }
    return out;
}

// the lines of a block as paragraphs, bullets, callouts, headings and console commands
void KVGuideView::parseBody(const std::vector<std::string>& lines, std::vector<Block>& out) const
{
    std::string para;
    S32 cmd = -1;
    auto flush = [&]()
    {
        if (!para.empty())
        {
            Block b;
            b.kind = B_PARA;
            b.text = para;
            b.search = lower(para);
            out.push_back(std::move(b));
            para.clear();
        }
    };
    for (const std::string& line : lines)
    {
        const std::string t = trim(line);
        const bool indented = line.size() > 1 && line[0] == ' ' && line[1] == ' ';
        if (cmd >= 0 && indented && !t.empty())
        {
            if (startsWith(t, "e.g.")) { out[cmd].examples.push_back(t); }
            else { out[cmd].desc.push_back(t); }
            out[cmd].search += " " + lower(t);
            continue;
        }
        if (t.empty())
        {
            flush();
            cmd = -1;
            continue;
        }
        cmd = -1;
        auto add = [&](S32 kind, const std::string& text)
        {
            flush();
            Block b;
            b.kind = kind;
            b.text = text;
            b.search = lower(text);
            out.push_back(std::move(b));
        };
        if (startsWith(t, "== ")) { add(B_HEAD, trim(t.substr(3))); }
        else if (startsWith(t, "- ")) { add(B_BULLET, trim(t.substr(2))); }
        else if (startsWith(t, "! ")) { add(B_WARN, trim(t.substr(2))); }
        else if (startsWith(t, "> ")) { add(B_TIP, trim(t.substr(2))); }
        else if (startsWith(t, "cmd: "))
        {
            add(B_CMD, trim(t.substr(5)));
            cmd = (S32)out.size() - 1;
        }
        else if (t.size() > 2 && std::isdigit((unsigned char)t[0]) && (t[1] == '.' || (std::isdigit((unsigned char)t[1]) && t[2] == '.')))
        {
            add(B_BULLET, t);
        }
        else
        {
            para += (para.empty() ? "" : " ") + t;
        }
    }
    flush();
}

// how a setting's default reads: On or Off, the number, or the choice's name
std::string KVGuideView::defaultText(S32 item) const
{
    const kt::Item& it = kt::kItems[item];
    LLControlVariable* c = gSavedSettings.getControl(it.key);
    if (!c) { return std::string(); }
    const LLSD d = c->getDefault();
    const F64 v = d.isBoolean() ? (d.asBoolean() ? 1.0 : 0.0) : d.asReal();
    switch (it.kind)
    {
    case kt::K_CHECK: return v > 0.5 ? "On" : "Off";
    case kt::K_SELECT:
        for (S32 k = 0; k < it.choiceCount; ++k)
        {
            if (kt::kChoices[it.choiceFirst + k].value == (S32)std::lround(v)) { return kt::kChoices[it.choiceFirst + k].label; }
        }
        return llformat("%d", (S32)std::lround(v));
    default: return llformat("%.*f", (S32)it.decimals, v);
    }
}

// the settings of one section of the Engine window, each with its default, range and note
void KVGuideView::addSettingBlocks(S32 group, S32 section, Page& page)
{
    const kt::Section& sec = kt::kSections[section];
    const kt::Group& gr = kt::kGroups[group];
    for (S32 ci = sec.firstCard; ci < sec.firstCard + sec.cardCount; ++ci)
    {
        const kt::Card& card = kt::kCards[ci];
        for (S32 i = card.firstItem; i < card.firstItem + card.itemCount; ++i)
        {
            const kt::Item& it = kt::kItems[i];
            std::string key = it.key;
            std::string label = it.label;
            if (card.widget == kt::W_EQ10 && startsWith(key, "VLCAudioEQBand"))
            {
                // the ten bands read as one entry
                if (key != "VLCAudioEQBand0") { continue; }
                label = "Equalizer bands, 60 Hz to 16 kHz";
                key = "VLCAudioEQBand0 to VLCAudioEQBand9";
            }
            Block b;
            b.kind = B_SETTING;
            b.item = i;
            b.group = group;
            b.color = gr.color;
            b.text = label;
            b.key = key;
            b.where = std::string(gr.title) + ", " + sec.title;
            b.expert = (it.flags & kt::kFlagExpert) != 0;
            if (it.kind == kt::K_ACTION)
            {
                b.note = it.tip;
            }
            else
            {
                b.defText = defaultText(i);
                if (it.kind == kt::K_RANGE)
                {
                    b.rangeText = llformat("%.*f \xE2\x80\x93 %.*f", (S32)it.decimals, it.minVal, (S32)it.decimals, it.maxVal);
                }
                else if (it.kind == kt::K_SELECT)
                {
                    for (S32 k = 0; k < it.choiceCount; ++k)
                    {
                        b.optionsText += (k ? ",  " : "") + std::string(kt::kChoices[it.choiceFirst + k].label);
                    }
                }
                const auto n = mNotes.find(it.key);
                if (n != mNotes.end())
                {
                    const std::string& owner = mNoteOwner[it.key];
                    if (owner == it.key) { b.note = n->second; }
                    else
                    {
                        // a note written for several settings is shown under the first
                        std::string owner_label = owner;
                        for (S32 j = 0; j < kt::kItemCount; ++j)
                        {
                            if (owner == kt::kItems[j].key) { owner_label = kt::kItems[j].label; break; }
                        }
                        b.note = "Covered with " + owner_label + ".";
                    }
                }
                else if (b.item >= 0)
                {
                    b.note = it.tip;
                }
            }
            b.search = lower(label + " " + key + " " + b.note + " " + b.where + " " + b.optionsText);
            page.blocks.push_back(std::move(b));
        }
    }
}

void KVGuideView::build()
{
    mBuilt = true;
    std::string problem;
    const std::vector<RawBlock> raw = readGuideFile(problem);
    mBuildNote = problem;

    std::map<std::string, std::vector<std::string>> pages;
    std::vector<Block> others;
    for (const RawBlock& rb : raw)
    {
        if (rb.kind == "page")
        {
            pages[rb.arg] = rb.lines;
        }
        else if (rb.kind == "intro")
        {
            parseBody(rb.lines, mIntros[rb.arg]);
        }
        else if (rb.kind == "note")
        {
            // the note's paragraphs on one run; several keys share it, shown under the first
            std::string text;
            for (const std::string& l : rb.lines)
            {
                const std::string t = trim(l);
                if (t.empty()) { continue; }
                text += (text.empty() ? "" : " ") + t;
            }
            std::vector<std::string> keys;
            size_t pos = 0;
            while (pos < rb.arg.size())
            {
                size_t end = rb.arg.find(' ', pos);
                if (end == std::string::npos) { end = rb.arg.size(); }
                if (end > pos) { keys.push_back(rb.arg.substr(pos, end - pos)); }
                pos = end + 1;
            }
            for (const std::string& k : keys)
            {
                mNotes[k] = text;
                mNoteOwner[k] = keys.empty() ? k : keys.front();
            }
        }
        else if (rb.kind == "other")
        {
            Block b;
            b.kind = B_OTHER;
            b.text = rb.arg;
            for (const std::string& l : rb.lines)
            {
                const std::string t = trim(l);
                if (!t.empty()) { b.desc.push_back(t); }
            }
            b.search = lower(rb.arg);
            for (const std::string& d : b.desc) { b.search += " " + lower(d); }
            others.push_back(std::move(b));
        }
    }

    // Home: its text, then the contents of every group and section
    {
        Page home;
        home.title = "Home";
        parseBody(pages["Home"], home.blocks);
        Block contents;
        contents.kind = B_CONTENTS;
        home.blocks.push_back(std::move(contents));
        mPages.push_back(std::move(home));
    }
    // the groups, from the Engine window's own table
    for (S32 g = 0; g < kt::kGroupCount; ++g)
    {
        Page page;
        page.title = kt::kGroups[g].title;
        page.group = g;
        page.color = kt::kGroups[g].color;
        const kt::Group& gr = kt::kGroups[g];
        for (S32 s = gr.firstSection; s < gr.firstSection + gr.sectionCount; ++s)
        {
            Block h;
            h.kind = B_H2;
            h.text = kt::kSections[s].title;
            h.color = gr.color;
            h.group = g;
            h.search = lower(h.text);
            page.blocks.push_back(std::move(h));
            mJumps.push_back(kt::kSections[s].title);
            const auto intro = mIntros.find(kt::kSections[s].title);
            if (intro != mIntros.end())
            {
                for (const Block& ib : intro->second) { page.blocks.push_back(ib); }
            }
            addSettingBlocks(g, s, page);
        }
        mPages.push_back(std::move(page));
    }
    for (const char* name : { "Preferences", "Console", "Troubleshooting" })
    {
        Page page;
        page.title = name;
        parseBody(pages[name], page.blocks);
        mPages.push_back(std::move(page));
    }
    if (!others.empty())
    {
        Page page;
        page.title = "More Settings";
        Block intro;
        intro.kind = B_PARA;
        intro.text = "These settings are not in the Engine window. Change them with the S24 Console (set <setting> <value>) or in the settings file.";
        page.blocks.push_back(std::move(intro));
        for (Block& b : others) { page.blocks.push_back(std::move(b)); }
        mPages.push_back(std::move(page));
    }
}

// +--------------------------------------------------------------------------+
// | LAYOUT AND PAINTING OF ONE BLOCK                                         |
// +--------------------------------------------------------------------------+

void KVGuideView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    mHits.push_back(h);
}

void KVGuideView::chip(const LLRect& r, const std::string& label, bool hover, const LLColor4& tint)
{
    dx_rect_2d(r, hover ? withAlpha(tint, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
    dx_rect_2d(r, hover ? withAlpha(tint, 0.8f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    addText(mText, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2,
        hover ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// wraps the block's text for a width once; the lines are reused until the width changes
void KVGuideView::prepare(Block& b, S32 width)
{
    if (b.wrap_w == width) { return; }
    b.wrap_w = width;
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    b.wrapA.clear();
    b.wrapB.clear();
    b.wrapC.clear();
    switch (b.kind)
    {
    case B_PARA: b.wrapA = wrapText(sm, b.text, width); break;
    case B_BULLET: b.wrapA = wrapText(sm, b.text, width - 18); break;
    case B_WARN:
    case B_TIP: b.wrapA = wrapText(sm, b.text, width - 28); break;
    case B_SETTING:
        if (!b.note.empty()) { b.wrapA = wrapText(sm, b.note, width - 28); }
        if (!b.optionsText.empty()) { b.wrapB = wrapText(sm, "Choices:  " + b.optionsText, width - 28); }
        break;
    case B_CMD:
    case B_OTHER:
        for (const std::string& d : b.desc)
        {
            const std::vector<std::string> w = wrapText(sm, d, width - 28);
            b.wrapA.insert(b.wrapA.end(), w.begin(), w.end());
        }
        for (const std::string& e : b.examples)
        {
            const std::vector<std::string> w = wrapText(sm, e, width - 28);
            b.wrapB.insert(b.wrapB.end(), w.begin(), w.end());
        }
        break;
    default: break;
    }
}

// the contents on the Home page: a card for each group, its sections as links
S32 KVGuideView::contentsPaint(S32 x, S32 y, S32 w, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 cols = std::max(1, std::min(4, (w + 10) / 210));
    const S32 cw = (w - (cols - 1) * 10) / cols;
    S32 row_y = y;
    S32 col = 0;
    S32 row_h = 0;
    auto card_h = [&](S32 g)
    {
        const kt::Group& gr = kt::kGroups[g];
        return 10 + mBh + 8 + gr.sectionCount * (mLh + 8) + 6;
    };
    for (S32 g = 0; g < kt::kGroupCount; ++g)
    {
        const kt::Group& gr = kt::kGroups[g];
        const S32 h = card_h(g);
        const S32 cx = x + col * (cw + 10);
        if (paint)
        {
            const LLColor4 tint = fromRgb(gr.color);
            const LLRect r(cx, row_y, cx + cw, row_y - h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 6, kvui::glassFill(mix(kGlass, tint, 0.09f)), kvui::glassFill(mix(kGlass, tint, 0.04f)));
            outlineChamfer(r, 6, withAlpha(tint, 0.28f));
            const LLRect title(cx, row_y, cx + cw, row_y - (mBh + 18));
            addText(mText, gr.title, bold, cx + 12, row_y - 10, mix(tint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
            addHit(title, H_PAGE, 1 + g);
            S32 sy = row_y - 10 - mBh - 8;
            for (S32 s = gr.firstSection; s < gr.firstSection + gr.sectionCount; ++s)
            {
                const LLRect sr(cx + 6, sy, cx + cw - 6, sy - (mLh + 6));
                if (over(sr)) { dx_rect_2d(sr, withAlpha(tint, 0.16f), true); }
                addText(mText, fitText(sm, kt::kSections[s].title, cw - 28), sm, cx + 14, sy - 3, over(sr) ? kText : kDim);
                S32 jump = 0;
                for (S32 k = 0; k < (S32)mJumps.size(); ++k) { if (mJumps[k] == kt::kSections[s].title) { jump = k; break; } }
                addHit(sr, H_JUMP, 1 + g, jump);
                sy -= mLh + 8;
            }
        }
        row_h = std::max(row_h, h);
        if (++col >= cols)
        {
            col = 0;
            row_y -= row_h + 10;
            row_h = 0;
        }
    }
    if (col > 0) { row_y -= row_h + 10; }
    return y - row_y;
}

// one block, drawn or only measured. Returns its height, margin included.
S32 KVGuideView::blockPaint(Block& b, S32 index, S32 x, S32 y, S32 w, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 lh = mLh + 2;
    prepare(b, w);
    switch (b.kind)
    {
    case B_H2:
    {
        const S32 h = mBh + 26;
        if (paint)
        {
            const LLColor4 col = fromRgb(b.color);
            std::string up = b.text;
            LLStringUtil::toUpper(up);
            const S32 mid = y - 18 - mBh / 2;
            fillChamfer(LLRect(x + 2, mid + 5, x + 12, mid - 5), 3, col, withAlpha(col, 0.5f));
            addText(mText, up, bold, x + 20, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            const S32 end = x + 20 + bold->getWidth(up) + 12;
            if (x + w > end) { dx_line_2d(end, mid, x + w, mid, withAlpha(col, 0.3f)); }
            mAnchors[b.text] = mContent.mTop + mScroll - y;
        }
        return h;
    }
    case B_HEAD:
    {
        if (paint) { addText(mText, b.text, bold, x, y - 12, mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f)); }
        return mBh + 18;
    }
    case B_PARA:
    {
        const S32 h = (S32)b.wrapA.size() * lh + 8;
        if (paint)
        {
            S32 ty = y - 1;
            for (const std::string& l : b.wrapA) { addText(mText, l, sm, x, ty, kDim); ty -= lh; }
        }
        return h;
    }
    case B_BULLET:
    {
        const S32 h = (S32)b.wrapA.size() * lh + 3;
        if (paint)
        {
            fillCircle((F32)x + 6.f, (F32)y - 1.f - (F32)mLh / 2.f, 1.8f, withAlpha(mA, 0.9f));
            S32 ty = y - 1;
            for (const std::string& l : b.wrapA) { addText(mText, l, sm, x + 18, ty, kDim); ty -= lh; }
        }
        return h;
    }
    case B_WARN:
    case B_TIP:
    {
        const S32 body = (S32)b.wrapA.size() * lh;
        const S32 h = body + 18;
        if (paint)
        {
            const LLColor4 tint = b.kind == B_WARN ? kWarn : mA;
            const LLRect r(x, y - 2, x + w, y - h + 4);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 5, withAlpha(tint, 0.10f), withAlpha(tint, 0.05f));
            outlineChamfer(r, 5, withAlpha(tint, 0.45f));
            S32 ty = y - 8;
            for (const std::string& l : b.wrapA) { addText(mText, l, sm, x + 14, ty, kText); ty -= lh; }
        }
        return h + 6;
    }
    case B_SETTING:
    {
        const bool chips_row = !b.defText.empty() || !b.rangeText.empty();
        S32 h = 8 + mBh + 3 + mLh + 6;
        if (chips_row) { h += mLh + 8; }
        h += (S32)b.wrapB.size() * lh + (b.wrapB.empty() ? 0 : 4);
        h += (S32)b.wrapA.size() * lh + (b.wrapA.empty() ? 0 : 2);
        h += 8;
        if (paint)
        {
            const LLColor4 tint = fromRgb(b.color);
            const LLRect r(x, y, x + w, y - h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 6, kvui::glassFill(mix(kGlass, tint, 0.08f)), kvui::glassFill(mix(kGlass, tint, 0.035f)));
            outlineChamfer(r, 6, withAlpha(tint, 0.24f));
            S32 ty = y - 8;
            // the label, and on the right the Engine button and the advanced mark
            const std::string eng = "Show in Engine";
            const S32 ew = sm->getWidth(eng) + 20;
            const LLRect er(x + w - 10 - ew, y - 6, x + w - 10, y - 6 - (mLh + 6));
            chip(er, eng, over(er), mA);
            addHit(er, H_ENGINE, index);
            S32 right = er.mLeft - 8;
            if (b.expert)
            {
                const S32 aw = sm->getWidth("advanced") + 14;
                const LLRect ar(right - aw, y - 6, right, y - 6 - (mLh + 6));
                dx_rect_2d(ar, withAlpha(LLColor4(1.f, 0.365f, 0.424f, 1.f), 0.10f), true);
                dx_rect_2d(ar, withAlpha(LLColor4(1.f, 0.365f, 0.424f, 1.f), 0.5f), false);
                addText(mText, "advanced", sm, (ar.mLeft + ar.mRight) / 2, (ar.mTop + ar.mBottom) / 2, LLColor4(1.f, 0.55f, 0.6f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                right = ar.mLeft - 8;
            }
            addText(mText, fitText(bold, b.text, right - (x + 14)), bold, x + 14, ty, kText);
            ty -= mBh + 3;
            addText(mText, fitText(sm, b.key + "     " + b.where, x + w - 14 - (x + 14)), sm, x + 14, ty, kMute);
            ty -= mLh + 6;
            if (chips_row)
            {
                S32 cx = x + 14;
                auto field = [&](const std::string& name, const std::string& value, const LLColor4& vcol)
                {
                    addText(mText, name, sm, cx, ty, kMute);
                    cx += sm->getWidth(name) + 6;
                    addText(mText, value, sm, cx, ty, vcol);
                    cx += sm->getWidth(value) + 22;
                };
                field("Default", b.defText, kGood);
                if (b.item >= 0 && kt::kItems[b.item].kind != kt::K_ACTION)
                {
                    // what it is now, when that is not the default
                    LLControlVariable* c = gSavedSettings.getControl(kt::kItems[b.item].key);
                    if (c)
                    {
                        const LLSD v = c->getValue();
                        const LLSD d = c->getDefault();
                        const F64 nv = v.isBoolean() ? (v.asBoolean() ? 1.0 : 0.0) : v.asReal();
                        const F64 dv = d.isBoolean() ? (d.asBoolean() ? 1.0 : 0.0) : d.asReal();
                        if (std::fabs(nv - dv) > 1e-6)
                        {
                            const kt::Item& it = kt::kItems[b.item];
                            std::string now;
                            if (it.kind == kt::K_CHECK) { now = nv > 0.5 ? "On" : "Off"; }
                            else if (it.kind == kt::K_SELECT)
                            {
                                now = llformat("%d", (S32)std::lround(nv));
                                for (S32 k = 0; k < it.choiceCount; ++k) { if (kt::kChoices[it.choiceFirst + k].value == (S32)std::lround(nv)) { now = kt::kChoices[it.choiceFirst + k].label; } }
                            }
                            else { now = llformat("%.*f", (S32)it.decimals, nv); }
                            field("Now", now, kWarn);
                        }
                    }
                }
                if (!b.rangeText.empty()) { field("Range", b.rangeText, kText); }
                ty -= mLh + 8;
            }
            for (const std::string& l : b.wrapB) { addText(mText, l, sm, x + 14, ty, kMute); ty -= lh; }
            if (!b.wrapB.empty()) { ty -= 4; }
            for (const std::string& l : b.wrapA) { addText(mText, l, sm, x + 14, ty, kDim); ty -= lh; }
        }
        return h + 8;
    }
    case B_CMD:
    case B_OTHER:
    {
        S32 h = 8 + mBh + 4 + (S32)b.wrapA.size() * lh + (b.wrapB.empty() ? 0 : 3 + (S32)b.wrapB.size() * lh) + 8;
        if (paint)
        {
            const LLRect r(x, y, x + w, y - h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 6, kvui::glassFill(mix(kGlass, mA, 0.07f)), kvui::glassFill(mix(kGlass, mA, 0.03f)));
            outlineChamfer(r, 6, withAlpha(mA, 0.22f));
            S32 ty = y - 8;
            S32 right = x + w - 10;
            if (b.kind == B_CMD)
            {
                const std::string label = "Copy";
                const S32 cw = sm->getWidth(label) + 18;
                const LLRect cr(right - cw, y - 6, right, y - 6 - (mLh + 6));
                chip(cr, label, over(cr), mA);
                addHit(cr, H_COPY, index);
                right = cr.mLeft - 8;
            }
            addText(mText, fitText(bold, b.text, right - (x + 14)), bold, x + 14, ty, b.kind == B_CMD ? mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : kText);
            ty -= mBh + 4;
            for (const std::string& l : b.wrapA) { addText(mText, l, sm, x + 14, ty, kDim); ty -= lh; }
            if (!b.wrapB.empty()) { ty -= 3; }
            for (const std::string& l : b.wrapB) { addText(mText, l, sm, x + 14, ty, kMute); ty -= lh; }
        }
        return h + 8;
    }
    case B_CONTENTS:
        return contentsPaint(x, y, w, paint) + 4;
    default:
        return 0;
    }
}

// +--------------------------------------------------------------------------+
// | FRAME                                                                    |
// +--------------------------------------------------------------------------+

void KVGuideView::draw()
{
    LLFloaterHelpBrowser* fl = getParentByType<LLFloaterHelpBrowser>();
    if (!fl)
    {
        LLView::draw();
        return;
    }
    if (!mBuilt) { build(); }
    themeColors(std::clamp(gSavedSettings.getS32("KVGuideTheme"), 0, kThemeCount - 1), mA, mB);
    const S32 page_ix = std::clamp(gSavedSettings.getS32("KVGuidePage"), 0, (S32)mPages.size() - 1);
    mQuery = fl->searchEditor() ? fl->searchEditor()->getText() : std::string();
    std::string query = trim(mQuery);
    query = lower(query);

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = LLFontDX::getFontSansSerifBold()->getLineHeight();
    mToolbarH = mLh + 18;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mContent = LLRect(kRailW, H - mToolbarH, W, 0);
    mHits.clear();

    // a new page starts at the top, or at the section the Home contents sent us to
    if (page_ix != mLastPage)
    {
        mLastPage = page_ix;
        mScroll = 0;
        mAnchors.clear();
    }
    const S32 text_w = std::min(kMaxText, mContent.getWidth() - 2 * kPad - 10);
    if (text_w != mWrapW)
    {
        mWrapW = text_w;
        for (Page& p : mPages) { for (Block& b : p.blocks) { b.wrap_w = -1; } }
    }

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    {
        LLLocalClipRect content_clip(mContent);
        const S32 x = mContent.mLeft + kPad;
        const S32 y0 = mContent.mTop + mScroll - 12;
        S32 y = y0;
        if (!mBuildNote.empty())
        {
            addText(mText, mBuildNote, sm, x, y, kWarn);
            y -= 30;
        }
        if (!query.empty())
        {
            // search: the matching blocks of every page, under the page they are on
            S32 shown = 0;
            for (size_t p = 0; p < mPages.size(); ++p)
            {
                bool header = false;
                for (size_t k = 0; k < mPages[p].blocks.size(); ++k)
                {
                    Block& b = mPages[p].blocks[k];
                    if (b.kind == B_H2 || b.kind == B_HEAD || b.kind == B_CONTENTS || b.search.find(query) == std::string::npos) { continue; }
                    if (!header)
                    {
                        header = true;
                        LLFontDX* bold = LLFontDX::getFontSansSerifBold();
                        const LLColor4 col = fromRgb(mPages[p].color);
                        y -= 6;
                        addText(mText, mPages[p].title, bold, x, y, mix(col, LLColor4(1.f, 1.f, 1.f, 1.f), 0.4f));
                        dx_line_2d(x, y - mBh - 3, x + text_w, y - mBh - 3, withAlpha(col, 0.3f));
                        y -= mBh + 10;
                    }
                    const S32 idx = (S32)(p * 100000 + k);
                    const S32 h = blockPaint(b, idx, x, y, text_w, false);
                    if (y > mContent.mBottom && y - h < mContent.mTop) { blockPaint(b, idx, x, y, text_w, true); }
                    y -= h;
                    ++shown;
                }
            }
            if (!shown) { addText(mText, "Nothing in the guide matches the search.", LLFontDX::getFontSansSerifBig(), x + text_w / 2, y - 60, kMute, LLFontDX::HCENTER); y -= 100; }
        }
        else
        {
            Page& page = mPages[page_ix];
            const LLColor4 col = fromRgb(page.group >= 0 ? page.color : 0x36D1FF);
            std::string title = page_ix == 0 ? std::string("S24 Engine Guide") : page.title;
            if (page.group >= 0) { title += " settings"; }
            addText(mText, title, LLFontDX::getFontSansSerifHuge(), x, y, kText);
            y -= LLFontDX::getFontSansSerifHuge()->getLineHeight() + 4;
            dx_line_2d(x, y, x + text_w, y, withAlpha(col, 0.35f));
            y -= 12;
            for (size_t k = 0; k < page.blocks.size(); ++k)
            {
                Block& b = page.blocks[k];
                // measure first, paint only what shows
                const S32 h = blockPaint(b, (S32)(page_ix * 100000 + k), x, y, text_w, false);
                const bool visible = y > mContent.mBottom && y - h < mContent.mTop;
                if (visible) { blockPaint(b, (S32)(page_ix * 100000 + k), x, y, text_w, true); }
                else if (b.kind == B_H2) { mAnchors[b.text] = mContent.mTop + mScroll - y; }
                y -= h;
            }
        }
        mContentH = (y0 - y) + 20;
        mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - mContent.getHeight()));
        flushText(mText);
    }

    // a jump from the Home contents: scroll to the section once its place is known
    if (!mJumpTo.empty())
    {
        const auto a = mAnchors.find(mJumpTo);
        if (a != mAnchors.end())
        {
            mScroll = std::max(0, a->second - 6);
            mJumpTo.clear();
        }
    }

    if (mContentH > mContent.getHeight())
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const S32 track_h = mContent.getHeight() - 8;
        const S32 thumb_h = std::max(24, track_h * mContent.getHeight() / mContentH);
        const S32 max_scroll = std::max(1, mContentH - mContent.getHeight());
        const S32 thumb_top = mContent.mTop - 4 - (track_h - thumb_h) * mScroll / max_scroll;
        const LLRect track(W - 9, mContent.mTop - 4, W - 1, mContent.mBottom + 4);
        dx_rect_2d(LLRect(W - 6, thumb_top, W - 3, thumb_top - thumb_h), withAlpha(mA, over(track) || mDragging ? 0.8f : 0.5f), true);
        addHit(track, H_SCROLL);
    }

    drawChrome(fl, W, H);
    LLView::draw();
}

void KVGuideView::drawChrome(LLFloaterHelpBrowser* fl, S32 W, S32 H)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 page_ix = std::clamp(gSavedSettings.getS32("KVGuidePage"), 0, (S32)mPages.size() - 1);
    const bool searching = !trim(mQuery).empty();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    // the rail of pages
    dx_rect_2d(LLRect(0, H - mToolbarH, kRailW, 0), kvui::glassFill(kRailBg), true);
    dx_line_2d(kRailW, H - mToolbarH, kRailW, 0, withAlpha(mA, 0.2f));
    S32 y = H - mToolbarH - 8;
    const S32 bh = mLh + 16;
    for (S32 p = 0; p < (S32)mPages.size(); ++p)
    {
        const bool is_group = mPages[p].group >= 0;
        const LLColor4 col = is_group ? fromRgb(mPages[p].color) : mA;
        if (p == 1) { y -= 6; addText(mChromeText, "SETTINGS", sm, 14, y, kMute); y -= mLh + 4; }
        if (p == 1 + kt::kGroupCount) { y -= 6; addText(mChromeText, "REFERENCE", sm, 14, y, kMute); y -= mLh + 4; }
        const LLRect r(6, y, kRailW - 6, y - bh);
        const S32 mid = y - bh / 2;
        const bool active = !searching && p == page_ix;
        if (active)
        {
            dx_rect_2d(r, withAlpha(col, 0.16f), true);
            dx_rect_2d(r, withAlpha(col, 0.5f), false);
        }
        else if (over(r))
        {
            dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        }
        fillChamfer(LLRect(14, mid + 4, 22, mid - 4), 2, withAlpha(col, active ? 1.f : 0.65f), withAlpha(col, 0.4f));
        addText(mChromeText, mPages[p].title, sm, 32, mid, active || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        addHit(r, H_PAGE, p);
        y -= bh + 3;
    }

    // the toolbar
    dx_rect_2d(LLRect(0, H, W, H - mToolbarH), kvui::glassFill(kBar), true);
    dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));
    addText(mChromeText, "S24 Engine Guide", bold, 12, H - mToolbarH / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    S32 x = W - 12;
    auto button = [&](const std::string& label, S32 kind)
    {
        const S32 w = sm->getWidth(label) + 20;
        const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
        chip(r, label, over(r), mA);
        addHit(r, kind);
        x -= w + 5;
    };
    // chip() queues on mText; the toolbar's go on the chrome list instead
    TextList saved;
    saved.swap(mText);
    button(std::string("DISP: ") + themeName(std::clamp(gSavedSettings.getS32("KVGuideTheme"), 0, kThemeCount - 1)), H_DISP);
    button("Open Engine", H_OPEN_ENGINE);
    for (TextCmd& t : mText) { mChromeText.push_back(t); }
    mText.swap(saved);

    const S32 title_end = 12 + bold->getWidth("S24 Engine Guide") + 14;
    if (LLLineEditor* search = fl->searchEditor())
    {
        LLRect sr(title_end, H - 5, x - 6, H - mToolbarH + 5);
        if (sr.getWidth() > 60)
        {
            sr.translate(getRect().mLeft, getRect().mBottom);
            if (!(search->getRect() == sr)) { search->setRect(sr); }
            if (!search->getVisible()) { search->setVisible(true); }
        }
        else if (search->getVisible())
        {
            search->setVisible(false);
        }
    }
    if ((F64)LLTimer::getElapsedSeconds() < mToastUntil)
    {
        const S32 tw = sm->getWidth(mToast) + 24;
        const LLRect tr(kRailW + 20, 34, kRailW + 20 + tw, 10);
        dx_rect_2d(tr, kBar, true);
        dx_rect_2d(tr, withAlpha(kGood, 0.7f), false);
        addText(mChromeText, mToast, sm, (tr.mLeft + tr.mRight) / 2, (tr.mTop + tr.mBottom) / 2, kGood, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    flushText(mChromeText);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

// opens the Engine window on the setting: its group, with the search filled in
void KVGuideView::showInEngine(const Block& b)
{
    if (b.group >= 0) { gSavedSettings.setS32("KVTweaksGroup", b.group); }
    LLFloater* f = LLFloaterReg::showInstance("prefs_kvtweaks");
    if (LLFloaterKVTweaks* eng = dynamic_cast<LLFloaterKVTweaks*>(f))
    {
        if (eng->searchEditor()) { eng->searchEditor()->setText(LLStringExplicit(b.text)); }
    }
}

void KVGuideView::applyHit(const Hit& h, S32 x, S32 y)
{
    LLFloaterHelpBrowser* fl = getParentByType<LLFloaterHelpBrowser>();
    switch (h.kind)
    {
    case H_PAGE:
        gSavedSettings.setS32("KVGuidePage", h.a);
        if (fl && fl->searchEditor()) { fl->searchEditor()->setText(LLStringExplicit("")); }
        break;
    case H_JUMP:
        gSavedSettings.setS32("KVGuidePage", h.a);
        if (fl && fl->searchEditor()) { fl->searchEditor()->setText(LLStringExplicit("")); }
        mLastPage = -2;
        mJumpTo = mJumps[h.b];
        break;
    case H_ENGINE:
    {
        const S32 page = h.a / 100000;
        const S32 k = h.a % 100000;
        if (page >= 0 && page < (S32)mPages.size() && k < (S32)mPages[page].blocks.size()) { showInEngine(mPages[page].blocks[k]); }
        break;
    }
    case H_COPY:
    {
        const S32 page = h.a / 100000;
        const S32 k = h.a % 100000;
        if (page >= 0 && page < (S32)mPages.size() && k < (S32)mPages[page].blocks.size())
        {
            getWindow()->copyTextToClipboard(utf8str_to_wstring(mPages[page].blocks[k].text));
            mToast = "Copied to the clipboard";
            mToastUntil = (F64)LLTimer::getElapsedSeconds() + 1.6;
        }
        break;
    }
    case H_DISP: gSavedSettings.setS32("KVGuideTheme", (gSavedSettings.getS32("KVGuideTheme") + 1) % kThemeCount); break;
    case H_OPEN_ENGINE: LLFloaterReg::showInstance("prefs_kvtweaks"); break;
    case H_SCROLL:
    {
        mDragging = true;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        const F64 frac = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(frac * (F64)std::max(0, mContentH - mContent.getHeight()));
        break;
    }
    default:
        break;
    }
}

bool KVGuideView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    const Hit* found = nullptr;
    for (auto it = mHits.rbegin(); it != mHits.rend() && !found; ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        // rows scrolled under the toolbar do not take clicks
        const bool in_content = it->kind == H_JUMP || it->kind == H_ENGINE || it->kind == H_COPY || (it->kind == H_PAGE && it->rect.mLeft >= kRailW);
        if (in_content && !mContent.pointInRect(x, y)) { continue; }
        found = &*it;
    }
    if (!found) { return LLView::handleMouseDown(x, y, mask); }
    const Hit hit = *found;
    applyHit(hit, x, y);
    return true;
}

bool KVGuideView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragging)
    {
        mDragging = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVGuideView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragging)
    {
        const F64 frac = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(frac * (F64)std::max(0, mContentH - mContent.getHeight()));
    }
    return true;
}

void KVGuideView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVGuideView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::max(0, mScroll + clicks * 54);
    return true;
}
