/**
 * @file llfloaterKVTweaks.cpp
 * @brief KVTweaks - S24 comprehensive settings and features panel
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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
#include "kvlang.h"

#include "llfloaterKVTweaks.h"

#include "DXRender2DUtils.h"
#include "dxpipeline.h"
#include "kvramcache.h"
#include "kvtheme.h"
#include "kvtweaksdata.h"
#include "kvuidraw.h"
#include "llappviewer.h"
#include "llclipboard.h"
#include "lldir.h"
#include "llfeaturemanager.h"
#include "llfile.h"
#include "llfloaterhelpbrowser.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llpresetsmanager.h"
#include "llui.h"
#include "lltimer.h"
#include "lluihueshift.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llviewershadermgr.h"
#include "llviewerwindow.h"

#include <boost/bind.hpp>
#include <map>
#include <set>

namespace kt = kvtweaks;

// +--------------------------------------------------------------------------+
// | ACTIONS - the maintenance buttons                                        |
// |                                                                          |
// | Each asks first. The notifications and what they set are unchanged from  |
// | the old Resets tab.                                                      |
// +--------------------------------------------------------------------------+

namespace
{
    // [S24] purge the disk texture cache on the next start, through the standard viewer flag
    void purgeTextureCache()
    {
        LLNotificationsUtil::add("S24PurgeTextureCache", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    gSavedSettings.setBOOL("PurgeCacheOnNextStartup", TRUE);
                    LLNotificationsUtil::add("S24TextureCacheWillPurge");
                }
                return false;
            });
    }

    // [S24] delete the shader cache now; shaders rebuild on the next start
    void purgeShaderCache()
    {
        LLNotificationsUtil::add("S24PurgeShaderCacheConfirm", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    LL_WARNS() << "S24: User initiated shader cache purge" << LL_ENDL;
                    LLViewerShaderMgr::purgeShaderCache();
                    LLNotificationsUtil::add("S24ShaderCachePurged");
                }
                return false;
            });
    }

    // [S24] delete the CEF cache directory now; it rebuilds when a media plugin is used
    void purgeCefCache()
    {
        LLNotificationsUtil::add("S24PurgeCEFCacheConfirm", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    LL_WARNS() << "S24: User initiated CEF cache purge" << LL_ENDL;
                    const std::string browser_cache_dir = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "cef_cache");
                    if (LLFile::isdir(browser_cache_dir))
                    {
                        gDirUtilp->deleteDirAndContents(browser_cache_dir);
                    }
                    LLNotificationsUtil::add("S24CEFCachePurged");
                }
                return false;
            });
    }

    // [S24] logs are in use while the viewer runs, so the purge is scheduled for the next start
    void purgeLogs()
    {
        LLNotificationsUtil::add("S24PurgeLogsConfirm", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    gSavedSettings.setBOOL("PurgeLogsOnNextStartup", TRUE);
                    LLNotificationsUtil::add("S24LogsWillPurge");
                }
                return false;
            });
    }

    // [S24] clear the KVRAM cache now
    void purgeRamCache()
    {
        LLNotificationsUtil::add("S24PurgeRAMCacheConfirm", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    if (KVRAMCache::instanceExists())
                    {
                        KVRAMCache::getInstance()->clearAll();
                        LLNotificationsUtil::add("S24RAMCachePurged");
                    }
                }
                return false;
            });
    }

    // [S24] deletes everything at the final shutdown, through the Ares sentinel
    void factoryReset()
    {
        LLNotificationsUtil::add("S24FactoryResetConfirm", LLSD(), LLSD(),
            [](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    LL_WARNS() << "S24 FACTORY RESET: User confirmed, quitting" << LL_ENDL;
                    LLNotificationsUtil::add("S24FactoryResetScheduled");
                    LLAppViewer::instance()->userQuit(true);
                }
                return false;
            });
    }
}

// +--------------------------------------------------------------------------+
// | FLOATER - the shell around the view                                      |
// +--------------------------------------------------------------------------+

LLFloaterKVTweaks::LLFloaterKVTweaks(const LLSD& key)
    : LLFloater(key)
{
}

LLFloaterKVTweaks::~LLFloaterKVTweaks()
{
    mPresetConnection.disconnect();
}

bool LLFloaterKVTweaks::postBuild()
{
    mSearch = getChild<LLLineEditor>("tweaks_search");
    mValue = getChild<LLLineEditor>("tweaks_value");
    mValue->setVisible(false);

    // water presets: make sure the shipped ones exist
    LLPresetsManager::getInstance()->createMissingDefault(PRESETS_WATER);
    if (gSavedSettings.getString("PresetWaterActive").empty())
    {
        gSavedSettings.setString("PresetWaterActive", PRESETS_DEFAULT);
    }
    return true;
}

void LLFloaterKVTweaks::runAction(S32 action)
{
    switch (action)
    {
    case kt::A_PURGE_TEXTURE: purgeTextureCache(); break;
    case kt::A_PURGE_SHADER: purgeShaderCache(); break;
    case kt::A_PURGE_CEF: purgeCefCache(); break;
    case kt::A_PURGE_LOGS: purgeLogs(); break;
    case kt::A_PURGE_RAM: purgeRamCache(); break;
    case kt::A_FACTORY: factoryReset(); break;
    case kt::A_RAM_STATS: LLFloaterReg::showInstance("kvram_cache_stats"); break;
    default: break;
    }
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn KVTweaks window                                  |
// |                                                                          |
// | A rail of groups on the left and one scrolling column of sections on the |
// | right. A section is a row of cards sized by what they hold and tinted by |
// | the group's colour. Search and Changed only cut across every group.      |
// | Every row reads and writes its setting directly, so the window has no    |
// | state of its own beyond what is shown.                                   |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.024f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kBar(0.045f, 0.071f, 0.125f, 1.f);
    const kvtheme::Themed kRailBg(0.027f, 0.047f, 0.078f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kGood(0.31f, 0.89f, 0.64f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kCrit(1.f, 0.365f, 0.424f, 1.f);

    constexpr S32 kRailW = 172;
    constexpr S32 kPad = 12;
    constexpr S32 kGap = 10;
    constexpr S32 kMinCard = 285;
    constexpr S32 kValueW = 62;

    // 10 VLC equalizer presets: ten bands and the preamp (the same values the old preset box applied)
    const F32 kVlcPresets[10][11] =
    {
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 5, 3, -3, -4, -2, 2, 4, 5, 5, 5, 7 },
        { 2, 2, 0, 1, 3, 3, 2, 1, 1, 0, 8 },
        { 2, 1, 2, 3, 2, 1, 0, 1, 2, 2, 7 },
        { 0, 0, 1, 2, 2, 1, 0, 0, 1, 2, 7 },
        { 6, 5, 3, 0, 0, 1, 3, 4, 4, 4, 6 },
        { 8, 6, 4, 2, 0, 0, 0, 0, 0, 0, 4 },
        { -1, -2, 0, 3, 5, 5, 3, 1, 0, -1, 9 },
        { 0, 0, 0, 0, 1, 3, 5, 7, 8, 8, 6 },
        { 7, 5, 2, 0, -2, 0, 2, 5, 7, 7, 5 },
    };

    // set when the preset lists change under the view (a preset saved or deleted elsewhere)
    bool sWaterPresetsDirty = true;
    bool sUiProfilesDirty = true;

    LLColor4 fromRgb(U32 rgb, F32 a = 1.f)
    {
        return LLColor4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    }

    LLColor4 fromHsv(F32 h, F32 s, F32 v)
    {
        h = std::fmod(h, 360.f);
        if (h < 0.f) { h += 360.f; }
        const F32 c = v * s;
        const F32 x = c * (1.f - std::fabs(std::fmod(h / 60.f, 2.f) - 1.f));
        const F32 m = v - c;
        F32 r = 0.f, g = 0.f, b = 0.f;
        if (h < 60.f) { r = c; g = x; }
        else if (h < 120.f) { r = x; g = c; }
        else if (h < 180.f) { g = c; b = x; }
        else if (h < 240.f) { g = x; b = c; }
        else if (h < 300.f) { r = x; b = c; }
        else { r = c; b = x; }
        return LLColor4(r + m, g + m, b + m, 1.f);
    }

    std::string lower(std::string s)
    {
        LLStringUtil::toLower(s);
        return s;
    }

    enum HitKind
    {
        H_GROUP, H_CHANGED, H_EXPERT, H_COMPACT, H_DISP, H_GUIDE, H_RESET_ALL,       // the frame around the content
        H_SLIDER, H_VALUE, H_RESET, H_TOGGLE, H_SELECT, H_ACTION, H_TIP, H_HUE,      // rows
        H_VBAND, H_DUAL, H_PRESET, H_PRESET_SAVE, H_PRESET_DEL,                      // widgets
        H_THEME, H_ROLE, H_CHANNEL, H_HEX_COPY, H_HEX_PASTE,                        // the theme card
        H_EFFECT, H_EFFECT_GROUND, H_DESKTOP, H_CLASSIC,
        H_RESET_SECTION, H_SHOW_EXPERT, H_SCROLL
    };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;          // the item (or group, section, preset)
        S32 b = 0;          // the second item of a pair, or which preset list
        F32 lo = 0.f;       // value range of a two-handle bar
        F32 hi = 1.f;
    };

    enum DragKind { D_NONE, D_SLIDER, D_VBAND, D_DUAL, D_SCROLL, D_THEME };

    // per item: its setting, its default, and where it sits
    struct ItemState
    {
        LLControlVariable* ctl = nullptr;
        F64 def = 0.0;
        S32 group = 0;
        S32 section = 0;
        S32 card = 0;
        bool first = true;      // the first row to show this setting (a few settings are shown twice)
    };
}

// [S24] a section another window asked to be shown, until the next draw scrolls to it
static S32 sJumpSection = -1;

class KVTweaksView : public LLView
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

    void closeEditor();
    static void markWaterPresetsDirty() { sWaterPresetsDirty = true; }
    static void markUiProfilesDirty() { sUiProfilesDirty = true; }

protected:
    friend class LLUICtrlFactory;
    KVTweaksView(const Params& p) : LLView(p) {}

private:
    // ---- the settings ----
    void bind();
    F64 val(S32 i) const;
    bool usable(S32 i) const;
    bool isMod(S32 i) const;
    F64 quant(S32 i, F64 v) const;
    void write(S32 i, F64 v, bool user);
    void resetItem(S32 i);
    void resetAll();
    void afterChange(S32 i, bool user);
    void normalizeEq();
    void refreshPresets();
    void commitValue();
    void beginEdit(S32 i, const LLRect& pill);
    std::string labelOf(S32 i) const;
    std::string choiceText(S32 i) const;

    // ---- drawing pieces ----
    void chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint, TextList& text, bool idle_tint = false);
    void resetIcon(S32 cx, S32 cy, bool hover);
    void drawTrack(const LLRect& hit, S32 cy, F64 frac, F64 dfrac, bool on, bool hue);
    void drawSwitch(S32 right, S32 midY, bool state, bool on);
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    LLColor4 dimmed(const LLColor4& c, bool on) const { return on ? c : withAlpha(c, c.mV[3] * 0.4f); }

    // ---- rows ----
    S32 rowItem(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowRange(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact, bool hue);
    S32 rowCheck(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowSelect(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 flowActions(const std::vector<S32>& acts, S32 x0, S32 x1, S32 y, bool paint);
    S32 rowList(const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    void marks(S32 i, S32 x0, S32 midY, S32 icon_x, bool paint);

    // ---- widgets ----
    S32 drawVBand(S32 i, S32 cx, S32 top, S32 h, const std::string& label, bool on, bool paint);
    S32 widgetEq10(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetEq3(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetTint(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetGates(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetRam(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetMove(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetHues(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetTheme(S32 x0, S32 x1, S32 y, bool paint);
    void dragThemeChannel(S32 x);
    S32 mRole = 0;       // the theme colour being edited
    S32 mChannel = 0;    // 0-2 red, green, blue; 3 glass; 4 effect speed; 5 effect strength; 6 tint of older windows
    S32 widgetPresets(S32 which, S32 x0, S32 x1, S32 y, bool paint);
    S32 dualBar(S32 lo_i, S32 hi_i, F32 lo, F32 hi, const char* names[3], const LLColor4 zones[3], bool pct, S32 x0, S32 x1, S32 y, bool paint);

    // ---- layout ----
    S32 cardBody(const kt::Card& c, const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint);
    S32 drawCard(S32 ci, const std::vector<S32>& items, S32 x, S32 y, S32 w, bool paint);
    std::vector<S32> visibleItems(S32 ci, bool& any_hidden) const;
    S32 drawSection(S32 gi, S32 si, S32 x, S32 y, S32 w);
    S32 drawResults(S32 x, S32 y, S32 w);
    S32 sectionHeader(const std::string& title, const LLColor4& col, S32 changed, S32 total, S32 section, const std::string& tag, S32 x, S32 y, S32 w);

    // ---- frame ----
    void drawChrome(LLFloaterKVTweaks* fl, S32 W, S32 H);
    void drawPopup();
    void toast(const std::string& s) { mToast = s; mToastUntil = (F64)LLTimer::getElapsedSeconds() + 1.8; }
    void dragTo(S32 x, S32 y);
    void applyHit(const Hit& h, S32 x, S32 y);

    std::vector<Hit> mHits;         // the rows and widgets, valid inside the content area
    std::vector<Hit> mChromeHits;   // the frame: toolbar, rail, status bar
    std::vector<Hit> mPopHits;      // the open drop-down list
    TextList mText;
    TextList mChromeText;
    TextList mPopText;
    std::vector<ItemState> mItems;
    std::vector<S32> mUnique;       // the items that stand for a setting once
    std::vector<S32> mCardSection;
    std::vector<S32> mCardGroup;
    std::vector<S32> mGroupMod;     // changed settings per group
    std::vector<S32> mSectionMod;
    S32 mModTotal = 0;
    bool mBound = false;
    bool mEditorHooked = false;
    bool mEqNormalized = false;
    bool mForceOff = false;         // set while a card that does not apply (the other engine's equalizer) is drawn
    S32 mGroup = 0;

    LLColor4 mA;
    LLColor4 mB;
    LLColor4 mTint;                 // the colour of the group being drawn
    S32 mLh = 13;
    S32 mBh = 15;
    S32 mToolbarH = 31;
    S32 mStatusH = 25;
    S32 mViewW = 0;
    S32 mViewH = 0;
    LLRect mContent;
    S32 mCols = 1;
    bool mCompact = false;
    bool mExpert = false;
    bool mChangedOnly = false;
    std::string mQuery;

    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;

    S32 mDragKind = D_NONE;
    S32 mDragItem = 0;
    S32 mDragItem2 = 0;
    LLRect mDragRect;
    F32 mDragLo = 0.f;
    F32 mDragHi = 1.f;
    S32 mDragWhich = 0;             // for a two-handle bar: 0 low handle, 1 high handle
    S32 mScrollGrab = 0;

    S32 mEditItem = -1;
    S32 mPopItem = -1;
    LLRect mPopRect;

    std::vector<std::string> mWaterPresets;
    std::vector<std::string> mUiProfiles;
    std::string mUiActive = "Default ( All Skins )";

    F64 mToastUntil = 0.0;
    std::string mToast;
    F64 mResetArmedUntil = 0.0;
};

static LLDefaultChildRegistry::Register<KVTweaksView> r("kv_tweaks_view");

// +--------------------------------------------------------------------------+
// | THE SETTINGS                                                             |
// +--------------------------------------------------------------------------+

// [S24] looks every row's setting up once, and works out where each sits
void KVTweaksView::bind()
{
    if (mBound) { return; }
    mBound = true;
    mItems.assign(kt::kItemCount, ItemState());
    mCardSection.assign(kt::kCardCount, 0);
    mCardGroup.assign(kt::kCardCount, 0);
    std::set<std::string> seen;
    for (S32 g = 0; g < kt::kGroupCount; ++g)
    {
        const kt::Group& gr = kt::kGroups[g];
        for (S32 s = gr.firstSection; s < gr.firstSection + gr.sectionCount; ++s)
        {
            const kt::Section& sec = kt::kSections[s];
            for (S32 c = sec.firstCard; c < sec.firstCard + sec.cardCount; ++c)
            {
                mCardSection[c] = s;
                mCardGroup[c] = g;
                const kt::Card& card = kt::kCards[c];
                for (S32 i = card.firstItem; i < card.firstItem + card.itemCount; ++i)
                {
                    ItemState& st = mItems[i];
                    st.group = g;
                    st.section = s;
                    st.card = c;
                    const kt::Item& it = kt::kItems[i];
                    if (it.kind == kt::K_ACTION) { continue; }
                    st.ctl = gSavedSettings.getControl(it.key);
                    if (st.ctl)
                    {
                        const LLSD d = st.ctl->getDefault();
                        st.def = d.isBoolean() ? (d.asBoolean() ? 1.0 : 0.0) : d.asReal();
                    }
                    st.first = seen.insert(it.key).second;
                    if (st.first && st.ctl) { mUnique.push_back(i); }
                }
            }
        }
    }
    mGroupMod.assign(kt::kGroupCount, 0);
    mSectionMod.assign(kt::kSectionCount, 0);
}

F64 KVTweaksView::val(S32 i) const
{
    LLControlVariable* c = mItems[i].ctl;
    if (!c) { return 0.0; }
    const LLSD v = c->getValue();
    return v.isBoolean() ? (v.asBoolean() ? 1.0 : 0.0) : v.asReal();
}

// a row that depends on a boolean setting is dimmed and does nothing while that setting is off
bool KVTweaksView::usable(S32 i) const
{
    if (mForceOff) { return false; }
    const char* by = kt::kItems[i].enabledBy;
    return !by || !*by || gSavedSettings.getBOOL(by);
}

bool KVTweaksView::isMod(S32 i) const
{
    if (!mItems[i].ctl) { return false; }
    const F64 eps = std::max(1e-6, 0.5 * std::pow(10.0, -(F64)(kt::kItems[i].decimals + 1)));
    return std::fabs(val(i) - mItems[i].def) > eps;
}

F64 KVTweaksView::quant(S32 i, F64 v) const
{
    const kt::Item& it = kt::kItems[i];
    const F64 step = std::pow(10.0, -(F64)it.decimals);
    v = std::round(v / step) * step;
    return std::clamp(v, (F64)it.minVal, (F64)it.maxVal);
}

void KVTweaksView::write(S32 i, F64 v, bool user)
{
    LLControlVariable* c = mItems[i].ctl;
    if (!c) { return; }
    switch (c->type())
    {
    case TYPE_BOOLEAN: c->set(LLSD(v > 0.5)); break;
    case TYPE_S32:
    case TYPE_U32: c->set(LLSD((S32)std::llround(v))); break;
    default: c->set(LLSD((F64)v)); break;
    }
    afterChange(i, user);
}

void KVTweaksView::resetItem(S32 i)
{
    LLControlVariable* c = mItems[i].ctl;
    if (!c) { return; }
    c->resetToDefault(true);
    afterChange(i, false);
}

void KVTweaksView::resetAll()
{
    for (S32 i : mUnique)
    {
        if (isMod(i)) { resetItem(i); }
    }
    toast(kvtr("Every setting is back at its default"));
}

// the side effects a few settings have, as the old window applied them
void KVTweaksView::afterChange(S32 i, bool user)
{
    const std::string key = kt::kItems[i].key;
    if (key.compare(0, 10, "KVRAMCache") == 0 || key == "KVRAMEvictionScheme")
    {
        if (KVRAMCache::instanceExists()) { KVRAMCache::getInstance()->updateFromSettings(); }
    }
    else if (key == "RenderHardwareShaderTier")
    {
        LLViewerShaderMgr::instance()->setShaders();
        DXPipeline::refreshCachedSettings();
    }
    else if (key == "StreamingAudioEngine")
    {
        normalizeEq();
    }
    else if (key == "VLCAudioEQPreset" && user)
    {
        // picking a preset sets the ten bands and the preamp
        const S32 p = std::clamp((S32)std::lround(val(i)), 0, 9);
        gSavedSettings.setF32("VLCAudioEQPreamp", kVlcPresets[p][10]);
        for (S32 b = 0; b < 10; ++b) { gSavedSettings.setF32(llformat("VLCAudioEQBand%d", b), kVlcPresets[p][b]); }
    }
}

// only the equalizer of the engine in use can be on: FMOD (engine 1) has the three bands, the media plugin the ten
void KVTweaksView::normalizeEq()
{
    const bool fmod = gSavedSettings.getS32("StreamingAudioEngine") == 1;
    gSavedSettings.setBOOL(fmod ? "VLCAudioEQEnabled" : "AudioEqualizerEnabled", false);
}

void KVTweaksView::refreshPresets()
{
    if (sWaterPresetsDirty)
    {
        sWaterPresetsDirty = false;
        LLPresetsManager::preset_name_list_t names;
        LLPresetsManager::getInstance()->loadPresetNamesFromDir(PRESETS_WATER, names, DEFAULT_TOP);
        mWaterPresets.assign(names.begin(), names.end());
        const std::string active = gSavedSettings.getString("PresetWaterActive");
        if (!active.empty() && std::find(mWaterPresets.begin(), mWaterPresets.end(), active) == mWaterPresets.end())
        {
            // the active preset was deleted: fall back to Default
            gSavedSettings.setString("PresetWaterActive", PRESETS_DEFAULT);
            LLPresetsManager::getInstance()->loadPreset(PRESETS_WATER, PRESETS_DEFAULT);
        }
    }
    if (sUiProfilesDirty)
    {
        sUiProfilesDirty = false;
        mUiProfiles = LLUIHueShift::getProfileNames();
        if (std::find(mUiProfiles.begin(), mUiProfiles.end(), mUiActive) == mUiProfiles.end() && !mUiProfiles.empty())
        {
            mUiActive = mUiProfiles.front();
        }
    }
}

std::string KVTweaksView::labelOf(S32 i) const
{
    std::string s = kvtr(kt::kItems[i].label);
    if (!strcmp(kt::kItems[i].key, "RenderHardwareShaderTier"))
    {
        s += "  " + kvtrf("(detected: Class [NUMBER])", { { "[NUMBER]", llformat("%d", (S32)LLFeatureManager::getInstance()->getGPUClass()) } });
    }
    return s;
}

std::string KVTweaksView::choiceText(S32 i) const
{
    const kt::Item& it = kt::kItems[i];
    const S32 v = (S32)std::lround(val(i));
    for (S32 k = 0; k < it.choiceCount; ++k)
    {
        if (kt::kChoices[it.choiceFirst + k].value == v) { return kvtr(kt::kChoices[it.choiceFirst + k].label); }
    }
    return "?";
}

// +--------------------------------------------------------------------------+
// | PIECES                                                                   |
// +--------------------------------------------------------------------------+

void KVTweaksView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    (kind <= H_RESET_ALL ? mChromeHits : mHits).push_back(h);
}

// idle_tint keeps the tint on the border and text while the chip is off, for a button that should always stand out
void KVTweaksView::chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint, TextList& text, bool idle_tint)
{
    dx_rect_2d(r, on ? withAlpha(tint, 0.30f) : (hover ? withAlpha(tint, 0.22f) : (idle_tint ? withAlpha(tint, 0.08f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, on || hover ? withAlpha(tint, 0.85f) : (idle_tint ? withAlpha(tint, 0.55f) : LLColor4(1.f, 1.f, 1.f, 0.14f)), false);
    addText(text, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2,
        on || hover ? kText : (idle_tint ? mix(tint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : kDim), LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// a small counter-clockwise arrow: "back to the default"
void KVTweaksView::resetIcon(S32 cx, S32 cy, bool hover)
{
    const LLColor4 c = hover ? kText : kWarn;
    std::vector<LLVector2> arc;
    for (S32 k = 0; k <= 9; ++k)
    {
        const F32 a = 0.6f + 4.6f * (F32)k / 9.f;
        arc.push_back(LLVector2((F32)cx + std::cos(a) * 4.5f, (F32)cy + std::sin(a) * 4.5f));
    }
    ribbon(arc, 0.6f, c);
    const LLVector2& e = arc.back();
    dx_triangle_2d((S32)e.mV[0] - 3, (S32)e.mV[1] + 1, (S32)e.mV[0] + 3, (S32)e.mV[1] + 2, (S32)e.mV[0], (S32)e.mV[1] - 4, c, true);
}

// the dot that says "changed" and the arrow that takes the row back to its default
void KVTweaksView::marks(S32 i, S32 x0, S32 midY, S32 icon_x, bool paint)
{
    if (!paint || !isMod(i)) { return; }
    fillCircle((F32)x0 + 3.f, (F32)midY, 2.8f, kWarn);
    const LLRect ir(icon_x - 8, midY + 8, icon_x + 8, midY - 8);
    resetIcon(icon_x, midY, over(ir));
    addHit(ir, H_RESET, i);
}

void KVTweaksView::drawTrack(const LLRect& hit, S32 cy, F64 frac, F64 dfrac, bool on, bool hue)
{
    const S32 L = hit.mLeft + 5;
    const S32 Rr = hit.mRight - 5;
    const S32 kx = L + (S32)(frac * (F64)(Rr - L));
    if (hue)
    {
        gDX.begin(LLRender::TRIANGLE_STRIP);
        for (S32 k = 0; k <= 6; ++k)
        {
            const LLColor4 c = dimmed(fromHsv(10.f + 60.f * (F32)k, 0.75f, 0.85f), on);
            const F32 x = (F32)L + (F32)(Rr - L) * (F32)k / 6.f;
            gDX.color4fv(c.mV);
            gDX.vertex2f(x, (F32)cy + 3.f);
            gDX.vertex2f(x, (F32)cy - 3.f);
        }
        gDX.end();
    }
    else
    {
        dx_rect_2d(LLRect(L, cy + 1, Rr, cy - 2), dimmed(LLColor4(1.f, 1.f, 1.f, 0.12f), on), true);
        if (kx > L)
        {
            const LLColor4 a = dimmed(mA, on);
            const LLColor4 b = dimmed(mB, on);
            gDX.begin(LLRender::TRIANGLE_STRIP);
            gDX.color4fv(a.mV); gDX.vertex2f((F32)L, (F32)cy + 1.f); gDX.vertex2f((F32)L, (F32)cy - 2.f);
            gDX.color4fv(b.mV); gDX.vertex2f((F32)kx, (F32)cy + 1.f); gDX.vertex2f((F32)kx, (F32)cy - 2.f);
            gDX.end();
        }
        const S32 dx = L + (S32)(dfrac * (F64)(Rr - L));
        dx_line_2d(dx, cy - 5, dx, cy - 8, dimmed(kMute, on));
    }
    const LLRect knob(kx - 5, cy + 5, kx + 5, cy - 5);
    fillChamfer(knob, 3, dimmed(LLColor4(1.f, 1.f, 1.f, 1.f), on), dimmed(LLColor4(0.78f, 0.84f, 0.92f, 1.f), on));
    outlineChamfer(knob, 3, dimmed(withAlpha(mA, 0.9f), on));
}

// a smooth disc: the shared fillCircle is coarse for something this small
static void fillDisc(F32 cx, F32 cy, F32 radius, const LLColor4& color)
{
    constexpr int kSegments = 32;
    gDX.begin(LLRender::TRIANGLES);
    gDX.color4fv(color.mV);
    for (int i = 0; i < kSegments; ++i)
    {
        const F32 a0 = 6.2831853f * (F32)i / (F32)kSegments;
        const F32 a1 = 6.2831853f * (F32)(i + 1) / (F32)kSegments;
        gDX.vertex2f(cx, cy);
        gDX.vertex2f(cx + std::cos(a0) * radius, cy + std::sin(a0) * radius);
        gDX.vertex2f(cx + std::cos(a1) * radius, cy + std::sin(a1) * radius);
    }
    gDX.end();
}

// The track is drawn opaque so the end caps and the bar between them do not blend where they overlap (a translucent
// track showed a ghost half circle there). A rim and a shadow under the knob keep it crisp.
void KVTweaksView::drawSwitch(S32 right, S32 midY, bool state, bool on)
{
    const S32 w = 34;
    const S32 L = right - w;
    const S32 r = 8;
    const LLColor4 track = on ? (state ? mix(kGlass, mA, 0.80f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.17f))
                              : (state ? mix(kGlass, mA, 0.32f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.08f));
    const LLColor4 rim = state ? mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.22f);
    // rim: the same shape a pixel larger, then the track on top
    fillDisc((F32)L + r, (F32)midY, (F32)r + 1.f, rim);
    fillDisc((F32)right - r, (F32)midY, (F32)r + 1.f, rim);
    dx_rect_2d(LLRect(L + r, midY + r + 1, right - r, midY - r - 1), rim, true);
    fillDisc((F32)L + r, (F32)midY, (F32)r, track);
    fillDisc((F32)right - r, (F32)midY, (F32)r, track);
    dx_rect_2d(LLRect(L + r, midY + r, right - r, midY - r), track, true);
    const F32 kx = state ? (F32)right - r : (F32)L + r;
    fillDisc(kx, (F32)midY - 0.5f, 6.6f, withAlpha(LLColor4(0.f, 0.f, 0.f, 1.f), on ? 0.35f : 0.2f));
    fillDisc(kx, (F32)midY, 5.8f, on ? (state ? LLColor4(1.f, 1.f, 1.f, 1.f) : LLColor4(0.80f, 0.85f, 0.92f, 1.f)) : LLColor4(0.55f, 0.6f, 0.68f, 1.f));
}

// +--------------------------------------------------------------------------+
// | ROWS                                                                     |
// +--------------------------------------------------------------------------+

S32 KVTweaksView::rowItem(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    switch (kt::kItems[i].kind)
    {
    case kt::K_CHECK: return rowCheck(i, x0, x1, y, paint, compact);
    case kt::K_RANGE: return rowRange(i, x0, x1, y, paint, compact, false);
    case kt::K_SELECT: return rowSelect(i, x0, x1, y, paint, compact);
    default: return 0;
    }
}

// a number: its name, the value in a box you can click to type in, and a slider with a tick at the default
S32 KVTweaksView::rowRange(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact, bool hue)
{
    const kt::Item& it = kt::kItems[i];
    const S32 lh = mLh;
    const S32 h = compact ? lh + 8 : lh + 26;
    if (!paint) { return h; }

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const bool mod = isMod(i);
    const F64 v = val(i);
    const F64 span = std::max(1e-9, (F64)it.maxVal - (F64)it.minVal);
    const F64 frac = std::clamp((v - it.minVal) / span, 0.0, 1.0);
    const F64 dfrac = std::clamp((mItems[i].def - it.minVal) / span, 0.0, 1.0);
    const S32 midY = y - (lh + 8) / 2;
    const LLRect pill(x1 - kValueW, midY + lh / 2 + 2, x1, midY - lh / 2 - 2);
    LLRect track;
    S32 label_right = 0;
    S32 icon_x = 0;
    S32 cy = 0;
    if (compact)
    {
        const S32 tw = std::clamp((x1 - x0) * 2 / 5, 70, 170);
        track = LLRect(pill.mLeft - 8 - tw, midY + 9, pill.mLeft - 8, midY - 9);
        icon_x = track.mLeft - 12;
        label_right = icon_x - 12;
        cy = midY;
    }
    else
    {
        cy = y - (lh + 8) - 9;
        track = LLRect(x0 + 14, cy + 9, x1, cy - 9);
        icon_x = pill.mLeft - 12;
        label_right = icon_x - 12;
    }

    addHit(LLRect(x0, y, label_right, y - lh - 8), H_TIP, i);
    addText(mText, fitText(sm, labelOf(i), label_right - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    if (mEditItem != i)
    {
        dx_rect_2d(pill, over(pill) && on ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.06f), true);
        addText(mText, llformat("%.*f", (S32)it.decimals, v), sm, pill.mRight - 6, midY, dimmed(mod ? kWarn : kText, on), LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    drawTrack(track, cy, frac, dfrac, on, hue);
    if (on)
    {
        addHit(track, hue ? H_HUE : H_SLIDER, i);
        addHit(pill, H_VALUE, i);
    }
    marks(i, x0, midY, icon_x, true);
    return h;
}

S32 KVTweaksView::rowCheck(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    const S32 h = compact ? mLh + 6 : mLh + 10;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const S32 midY = y - h / 2;
    const bool state = val(i) > 0.5;
    const S32 icon_x = x1 - 32 - 14;
    const LLRect row(x0, y, x1, y - h);
    addHit(row, H_TIP, i);
    if (on) { addHit(row, H_TOGGLE, i); }
    if (over(row) && on) { dx_rect_2d(LLRect(x0, y - 1, x1, y - h + 1), LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
    addText(mText, fitText(sm, labelOf(i), icon_x - 12 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    drawSwitch(x1, midY, state, on);
    marks(i, x0, midY, icon_x, true);
    return h;
}

S32 KVTweaksView::rowSelect(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    const S32 h = compact ? mLh + 6 : mLh + 10;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const S32 midY = y - h / 2;
    const S32 bw = std::min(190, (x1 - x0) * 11 / 20);
    const LLRect box(x1 - bw, midY + (mLh + 6) / 2, x1, midY - (mLh + 6) / 2);
    const S32 icon_x = box.mLeft - 12;
    addHit(LLRect(x0, y, icon_x - 8, y - h), H_TIP, i);
    addText(mText, fitText(sm, labelOf(i), icon_x - 12 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_rect_2d(box, over(box) && on ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.07f), true);
    dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, fitText(sm, choiceText(i), bw - 26), sm, box.mLeft + 8, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_triangle_2d(box.mRight - 15, midY + 2, box.mRight - 7, midY + 2, box.mRight - 11, midY - 3, dimmed(kDim, on), true);
    if (on) { addHit(box, H_SELECT, i); }
    marks(i, x0, midY, icon_x, true);
    return h;
}

// buttons flow left to right and wrap at the card's edge
S32 KVTweaksView::flowActions(const std::vector<S32>& acts, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 ch = mLh + 10;
    S32 x = x0;
    S32 ty = y - 4;
    for (S32 i : acts)
    {
        const kt::Item& it = kt::kItems[i];
        const S32 w = std::min(x1 - x0, sm->getWidth(kvtr(it.label)) + 24);
        if (x > x0 && x + w > x1)
        {
            x = x0;
            ty -= ch + 6;
        }
        if (paint)
        {
            const LLRect r(x, ty, x + w, ty - ch);
            const bool danger = it.action == kt::A_FACTORY || (it.action >= kt::A_PURGE_TEXTURE && it.action <= kt::A_PURGE_RAM);
            chip(r, kvtr(it.label), false, over(r), danger ? kCrit : mA, mText);
            addHit(r, H_ACTION, i);
            addHit(r, H_TIP, i);
        }
        x += w + 6;
    }
    return (y - ty) + ch + 4;
}

// the rows of a card in order, then its buttons
S32 KVTweaksView::rowList(const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    S32 ty = y;
    std::vector<S32> acts;
    for (S32 i : items)
    {
        if (kt::kItems[i].kind == kt::K_ACTION) { acts.push_back(i); continue; }
        if (!mItems[i].ctl) { continue; }
        const S32 h = rowItem(i, x0, x1, ty, paint, compact);
        if (paint) { dx_line_2d(x0, ty - h, x1, ty - h, LLColor4(1.f, 1.f, 1.f, 0.045f)); }
        ty -= h;
    }
    if (!acts.empty()) { ty -= flowActions(acts, x0, x1, ty, paint); }
    return y - ty;
}

// +--------------------------------------------------------------------------+
// | WIDGETS                                                                  |
// |                                                                          |
// | Cards that show their setting rather than list it: the equalizers draw   |
// | their curve, the tint shows its colour, thresholds and gates show their  |
// | zones, movement shows its speed curve, hue shifts show the colour.       |
// +--------------------------------------------------------------------------+

// a vertical slider: the track, a line at zero, the fill from zero to the value, a handle, then the value and a label
S32 KVTweaksView::drawVBand(S32 i, S32 cx, S32 top, S32 h, const std::string& label, bool on, bool paint)
{
    const kt::Item& it = kt::kItems[i];
    const S32 total = h + 2 * mLh + 8;
    if (!paint) { return total; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const F64 v = val(i);
    const F64 span = std::max(1e-9, (F64)it.maxVal - (F64)it.minVal);
    const S32 zero_y = top - (S32)((F64)h * ((F64)it.maxVal / span));
    const S32 vy = top - (S32)((F64)h * (((F64)it.maxVal - v) / span));
    dx_rect_2d(LLRect(cx - 2, top, cx + 2, top - h), dimmed(LLColor4(1.f, 1.f, 1.f, 0.12f), on), true);
    dx_line_2d(cx - 8, zero_y, cx + 8, zero_y, dimmed(kMute, on));
    if (vy != zero_y)
    {
        const LLColor4 a = dimmed(mA, on);
        const LLColor4 b = dimmed(mB, on);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(a.mV); gDX.vertex2f((F32)cx - 2.f, (F32)std::min(vy, zero_y)); gDX.vertex2f((F32)cx + 2.f, (F32)std::min(vy, zero_y));
        gDX.color4fv(b.mV); gDX.vertex2f((F32)cx - 2.f, (F32)std::max(vy, zero_y)); gDX.vertex2f((F32)cx + 2.f, (F32)std::max(vy, zero_y));
        gDX.end();
    }
    const LLRect knob(cx - 9, vy + 4, cx + 9, vy - 4);
    fillChamfer(knob, 2, dimmed(LLColor4(1.f, 1.f, 1.f, 1.f), on), dimmed(LLColor4(0.78f, 0.84f, 0.92f, 1.f), on));
    outlineChamfer(knob, 2, dimmed(withAlpha(mA, 0.9f), on));
    addText(mText, llformat("%+.0f", v), sm, cx, top - h - 4, dimmed(isMod(i) ? kWarn : kDim, on), LLFontDX::HCENTER);
    addText(mText, label, sm, cx, top - h - 4 - mLh, dimmed(kMute, on), LLFontDX::HCENTER);
    if (on)
    {
        addHit(LLRect(cx - 11, top + 4, cx + 11, top - h - 4), H_VBAND, i);
        addHit(LLRect(cx - 14, top + 4, cx + 14, top - total), H_TIP, i);
    }
    return total;
}

// two handles on one bar split it in three zones; the numbers sit under the handles
S32 KVTweaksView::dualBar(S32 lo_i, S32 hi_i, F32 lo, F32 hi, const char* names[3], const LLColor4 zones[3], bool pct, S32 x0, S32 x1, S32 y, bool paint)
{
    const S32 h = mLh + 28;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 L = x0 + 5;
    const S32 Rr = x1 - 5;
    const F32 span = hi - lo;
    const F64 a = val(lo_i);
    const F64 b = val(hi_i);
    auto px = [&](F64 v) { return L + (S32)((std::clamp((F32)v, lo, hi) - lo) / span * (F32)(Rr - L)); };
    const S32 pa = px(a);
    const S32 pb = px(b);
    const S32 top = y - 2;
    const S32 bot = y - 16;
    const S32 edges[4] = { L, pa, pb, Rr };
    for (S32 z = 0; z < 3; ++z)
    {
        const LLRect zr(edges[z], top, edges[z + 1], bot);
        dx_rect_2d(zr, zones[z], true);
        if (zr.getWidth() > sm->getWidth(names[z]) + 8)
        {
            addText(mText, names[z], sm, (zr.mLeft + zr.mRight) / 2, (top + bot) / 2, withAlpha(kText, 0.85f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
    }
    for (S32 hnd = 0; hnd < 2; ++hnd)
    {
        const S32 p = hnd == 0 ? pa : pb;
        const LLRect k(p - 3, top + 3, p + 3, bot - 3);
        fillChamfer(k, 1, LLColor4(1.f, 1.f, 1.f, 1.f), LLColor4(0.8f, 0.85f, 0.92f, 1.f));
        outlineChamfer(k, 1, withAlpha(mA, 0.9f));
    }
    const std::string sa = pct ? llformat("%.0f%%", a * 100.0) : llformat("%.2f", a);
    const std::string sb = pct ? llformat("%.0f%%", b * 100.0) : llformat("%.2f", b);
    const bool close = pb - pa < 56;
    addText(mText, sa, sm, close ? pa - 2 : pa, bot - 7, isMod(lo_i) ? kWarn : kText, close ? LLFontDX::RIGHT : LLFontDX::HCENTER);
    addText(mText, sb, sm, close ? pb + 2 : pb, bot - 7, isMod(hi_i) ? kWarn : kText, close ? LLFontDX::LEFT : LLFontDX::HCENTER);
    Hit hit;
    hit.rect = LLRect(x0, top + 5, x1, bot - 5);
    hit.kind = H_DUAL;
    hit.a = lo_i;
    hit.b = hi_i;
    hit.lo = lo;
    hit.hi = hi;
    mHits.push_back(hit);
    addHit(LLRect(x0, bot - 6, x1, bot - 8 - mLh), H_TIP, lo_i);
    return h;
}

// a filled curve through points, for the equalizer and the movement speed
static void fillCurve(const std::vector<LLVector2>& pts, S32 base_y, const LLColor4& col, F32 top_alpha)
{
    if (pts.size() < 2) { return; }
    gDX.begin(LLRender::TRIANGLE_STRIP);
    for (const LLVector2& p : pts)
    {
        gDX.color4f(col.mV[0], col.mV[1], col.mV[2], top_alpha);
        gDX.vertex2f(p.mV[0], p.mV[1]);
        gDX.color4f(col.mV[0], col.mV[1], col.mV[2], 0.f);
        gDX.vertex2f(p.mV[0], (F32)base_y);
    }
    gDX.end();
}

// [S24] the ten-band equalizer: its on switch, preset and preamp, the response curve, and the ten bands under it. Only the
// engine that uses it can switch it on, so with FMOD selected the card is dimmed.
S32 KVTweaksView::widgetEq10(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    const bool fmod = gSavedSettings.getS32("StreamingAudioEngine") == 1;
    S32 ty = y;
    if (fmod)
    {
        if (paint) { addText(mText, fitText(sm, kvtr("Active with the media plugin engine"), x1 - x0), sm, x0, ty - 2, kMute); }
        ty -= mLh + 6;
    }
    const bool saved = mForceOff;
    mForceOff = fmod;
    ty -= rowCheck(first, x0, x1, ty, paint, mCompact);
    ty -= rowSelect(first + 1, x0, x1, ty, paint, mCompact);
    ty -= rowRange(first + 2, x0, x1, ty, paint, true, false);
    const S32 curve_h = 62;
    const S32 cw = std::max(1, (x1 - x0) / 10);
    if (paint)
    {
        const S32 mid = ty - curve_h / 2;
        dx_line_2d(x0, mid, x1, mid, LLColor4(1.f, 1.f, 1.f, 0.14f));
        std::vector<LLVector2> pts, dense;
        const F64 pre = val(first + 2);
        for (S32 b = 0; b < 10; ++b)
        {
            const F64 g = std::clamp(val(first + 3 + b) + pre, -20.0, 20.0);
            pts.push_back(LLVector2((F32)(x0 + b * cw + cw / 2), (F32)mid + (F32)(g / 20.0) * (F32)(curve_h / 2 - 3)));
        }
        densify(pts, dense, 6);
        const bool on = !mForceOff;
        fillCurve(dense, ty - curve_h, dimmed(mA, on), 0.35f);
        ribbon(dense, 1.3f, dimmed(mA, on));
        for (const LLVector2& p : pts) { fillCircle(p.mV[0], p.mV[1], 3.f, dimmed(LLColor4(1.f, 1.f, 1.f, 1.f), on)); }
    }
    ty -= curve_h + 4;
    static const char* const kFreq[10] = { "60", "170", "310", "600", "1k", "3k", "6k", "12k", "14k", "16k" };
    S32 band_h = 0;
    for (S32 b = 0; b < 10; ++b)
    {
        band_h = drawVBand(first + 3 + b, x0 + b * cw + cw / 2, ty - 4, 90, kFreq[b], !mForceOff, paint);
    }
    ty -= band_h + 4;
    mForceOff = saved;
    return y - ty;
}

S32 KVTweaksView::widgetEq3(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    const bool vlc = gSavedSettings.getS32("StreamingAudioEngine") != 1;
    S32 ty = y;
    if (vlc)
    {
        if (paint) { addText(mText, fitText(sm, kvtr("Active with the FMOD engine"), x1 - x0), sm, x0, ty - 2, kMute); }
        ty -= mLh + 6;
    }
    const bool saved = mForceOff;
    mForceOff = vlc;
    ty -= rowCheck(first, x0, x1, ty, paint, mCompact);
    const S32 cw = std::max(1, (x1 - x0) / 3);
    static const char* const kNames[3] = { KVTR_NOOP("Bass"), KVTR_NOOP("Mid"), KVTR_NOOP("Treble") };
    S32 band_h = 0;
    for (S32 b = 0; b < 3; ++b)
    {
        band_h = drawVBand(first + 1 + b, x0 + b * cw + cw / 2, ty - 8, 90, kvtr(kNames[b]), !mForceOff, paint);
    }
    ty -= band_h + 12;
    mForceOff = saved;
    return y - ty;
}

// the water tint: four sliders and the colour they make, bare and over water
S32 KVTweaksView::widgetTint(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    S32 ty = y;
    for (S32 k = 0; k < 4; ++k) { ty -= rowRange(first + k, x0, x1, ty, paint, mCompact, false); }
    ty -= 4;
    const S32 ph = 34;
    if (paint)
    {
        const F32 tr = (F32)val(first), tg = (F32)val(first + 1), tb = (F32)val(first + 2), ta = (F32)val(first + 3);
        const S32 mid = (x0 + x1) / 2;
        const LLRect left(x0, ty, mid - 3, ty - ph);
        const LLRect right(mid + 3, ty, x1, ty - ph);
        dx_rect_2d(left, LLColor4(std::clamp(tr, 0.f, 1.f), std::clamp(tg, 0.f, 1.f), std::clamp(tb, 0.f, 1.f), 1.f), true);
        const F32 base[3] = { 0.13f, 0.38f, 0.50f };
        const F32 tint[3] = { tr, tg, tb };
        F32 m[3];
        for (S32 k = 0; k < 3; ++k) { m[k] = std::clamp(base[k] * (1.f - ta) + base[k] * tint[k] * ta, 0.f, 1.f); }
        const LLColor4 hi(m[0], m[1], m[2], 1.f);
        const LLColor4 lo(m[0] * 0.55f, m[1] * 0.55f, m[2] * 0.55f, 1.f);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(hi.mV); gDX.vertex2f((F32)right.mLeft, (F32)right.mTop); gDX.vertex2f((F32)right.mRight, (F32)right.mTop);
        gDX.color4fv(lo.mV); gDX.vertex2f((F32)right.mLeft, (F32)right.mBottom); gDX.vertex2f((F32)right.mRight, (F32)right.mBottom);
        gDX.end();
        dx_rect_2d(left, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
        dx_rect_2d(right, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
        addText(mText, kvtr("Tint"), sm, (left.mLeft + left.mRight) / 2, (left.mTop + left.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(mText, kvtr("Over water"), sm, (right.mLeft + right.mRight) / 2, (right.mTop + right.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    ty -= ph + 4;
    return y - ty;
}

S32 KVTweaksView::widgetGates(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    const char* names[3] = { kvtr("rejected").c_str(), kvtr("blended").c_str(), kvtr("accepted").c_str() };
    const LLColor4 zones[3] = { withAlpha(kCrit, 0.38f), withAlpha(kWarn, 0.34f), withAlpha(kGood, 0.38f) };
    S32 ty = y;
    if (paint) { addText(mText, fitText(sm, kvtr("Below the left handle: none. Above the right: all."), x1 - x0), sm, x0, ty - 1, kMute); }
    ty -= mLh + 6;
    if (paint) { addText(mText, kvtr("Gloss"), sm, x0, ty - 1, kDim); }
    ty -= mLh + 4;
    ty -= dualBar(first, first + 1, 0.f, 1.f, names, zones, false, x0, x1, ty, paint);
    if (paint) { addText(mText, kvtr("Metallic"), sm, x0, ty - 1, kDim); }
    ty -= mLh + 4;
    ty -= dualBar(first + 2, first + 3, 0.f, 1.f, names, zones, false, x0, x1, ty, paint);
    return y - ty;
}

// the RAM cache budget and the two thresholds, with what they come to in megabytes
S32 KVTweaksView::widgetRam(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    const char* names[3] = { kvtr("normal").c_str(), kvtr("evicting").c_str(), kvtr("forced").c_str() };
    const LLColor4 zones[3] = { withAlpha(kGood, 0.34f), withAlpha(kWarn, 0.34f), withAlpha(kCrit, 0.40f) };
    S32 ty = y;
    ty -= rowRange(first, x0, x1, ty, paint, mCompact, false);
    if (paint)
    {
        const F64 mb = val(first);
        addText(mText, fitText(sm, kvtrf("Eviction starts at [START] MB and is forced at [FORCE] MB.", { { "[START]", llformat("%.0f", mb * val(first + 1)) }, { "[FORCE]", llformat("%.0f", mb * val(first + 2)) } }), x1 - x0), sm, x0 + 14, ty - 2, kMute);
    }
    ty -= mLh + 8;
    ty -= dualBar(first + 1, first + 2, 0.5f, 0.95f, names, zones, true, x0, x1, ty, paint);
    return y - ty;
}

// ground or flight smoothing: its switch, the speed curve the two times make, and the two times
S32 KVTweaksView::widgetMove(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    const S32 first = c.firstItem;
    S32 ty = y;
    ty -= rowCheck(first, x0, x1, ty, paint, mCompact);
    const S32 ch = 46;
    if (paint)
    {
        const F32 a = (F32)val(first + 1);
        const F32 d = (F32)val(first + 2);
        const F32 hold = 0.6f;
        const F32 T = std::max(0.05f, a + hold + d);
        const F32 L = (F32)x0 + 2.f;
        const F32 W = (F32)(x1 - x0) - 4.f;
        const F32 base = (F32)(ty - ch + 4);
        const F32 peak = (F32)ch - 12.f;
        std::vector<LLVector2> pts;
        auto smooth = [](F32 t) { return t * t * (3.f - 2.f * t); };
        pts.push_back(LLVector2(L, base));
        for (S32 k = 1; k <= 16; ++k) { const F32 t = (F32)k / 16.f; pts.push_back(LLVector2(L + W * (a * t / T), base + peak * smooth(t))); }
        for (S32 k = 1; k <= 16; ++k) { const F32 t = (F32)k / 16.f; pts.push_back(LLVector2(L + W * ((a + hold + d * t) / T), base + peak * (1.f - smooth(t)))); }
        fillCurve(pts, (S32)base, mTint, 0.30f);
        ribbon(pts, 1.2f, mTint);
        dx_line_2d(x0, (S32)base, x1, (S32)base, LLColor4(1.f, 1.f, 1.f, 0.14f));
    }
    ty -= ch + 4;
    ty -= rowRange(first + 1, x0, x1, ty, paint, mCompact, false);
    ty -= rowRange(first + 2, x0, x1, ty, paint, mCompact, false);
    return y - ty;
}

// the eight UI hue shifts on rainbow tracks, and the colours they make side by side
S32 KVTweaksView::widgetHues(const kt::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    S32 ty = y;
    for (S32 k = 0; k < c.itemCount; ++k) { ty -= rowRange(first + k, x0, x1, ty, paint, true, true); }
    ty -= 6;
    const S32 n = c.itemCount;
    const S32 sw = std::max(8, (x1 - x0 - (n - 1) * 4) / std::max(1, n));
    for (S32 k = 0; k < n; ++k)
    {
        const S32 sx = x0 + k * (sw + 4);
        if (paint)
        {
            const LLRect r(sx, ty, sx + sw, ty - 16);
            dx_rect_2d(r, fromHsv(190.f + (F32)val(first + k), 0.75f, 0.60f), true);
            dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
            std::string name = kvtr(kt::kItems[first + k].label);
            const size_t cut = name.find_first_of(",&");
            if (cut != std::string::npos) { name = name.substr(0, cut); }
            while (!name.empty() && name.back() == ' ') { name.pop_back(); }
            addText(mText, fitText(sm, name, sw), sm, sx + sw / 2, ty - 18, kMute, LLFontDX::HCENTER);
        }
    }
    ty -= 16 + 2 + mLh + 4;
    return y - ty;
}

// +--------------------------------------------------------------------------+
// | THE THEME CARD - kvtheme: preset themes, or your own three colours       |
// +--------------------------------------------------------------------------+

namespace
{
    // what is being edited: a custom theme's own stored value, else the colour showing
    LLColor4 themeRaw(S32 role)
    {
        return gSavedSettings.getS32("KVThemePreset") == kvtheme::P_CUSTOM ? gSavedSettings.getColor4(kvtheme::roleSetting(role))
                                                                            : kvtheme::stillColor(role);
    }

    std::string themeHex(const LLColor4& c)
    {
        return llformat("#%02X%02X%02X", (S32)ll_round(c.mV[0] * 255.f), (S32)ll_round(c.mV[1] * 255.f), (S32)ll_round(c.mV[2] * 255.f));
    }
}

S32 KVTweaksView::widgetTheme(S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 row = mLh + 10;
    const S32 preset = llclamp(gSavedSettings.getS32("KVThemePreset"), 0, (S32)kvtheme::P_COUNT - 1);
    S32 ty = y;

    // a row of chips, wrapping
    S32 x = x0;
    auto flow = [&](const std::string& label, bool on, S32 kind, S32 a, const LLColor4* dot)
    {
        const S32 w = sm->getWidth(label) + 18 + (dot ? 14 : 0);
        if (x > x0 && x + w > x1) { x = x0; ty -= row + 4; }
        const LLRect r(x, ty, x + w, ty - row);
        if (paint)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            chip(r, std::string(), on, over(r), mTint, mText);
            if (dot) { fillCircle((F32)r.mLeft + 11.f, (F32)(r.mTop + r.mBottom) / 2.f, 4.5f, *dot, 14); }
            addText(mText, label, sm, r.mLeft + (dot ? 21 : 9), (r.mTop + r.mBottom) / 2, on ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            addHit(r, kind, a);
        }
        x += w + 4;
    };

    for (S32 p = 0; p < kvtheme::P_COUNT; ++p) { flow(kvtr(kvtheme::presetName(p)), p == preset, H_THEME, p, nullptr); }
    ty -= row + 12;

    x = x0;
    const std::string roles[kvtheme::R_COUNT] = { kvtr("Accent"), kvtr("Second accent"), kvtr("Window ground") };
    for (S32 r = 0; r < kvtheme::R_COUNT; ++r)
    {
        const LLColor4 dot = kvtheme::color(r);
        flow(roles[r], r == mRole, H_ROLE, r, &dot);
    }
    ty -= row + 10;

    // swatch, the three channels, glass
    const LLColor4 raw = themeRaw(mRole);
    const S32 swatch = 52;
    const std::string names[4] = { kvtr("Red"), kvtr("Green"), kvtr("Blue"), kvtr("Glass") };
    S32 label_w = 0;
    for (const std::string& name : names) { label_w = std::max(label_w, sm->getWidth(name)); }
    label_w = std::max({ label_w, sm->getWidth(kvtr("Speed")), sm->getWidth(kvtr("Strength")), sm->getWidth(kvtr("Tint")) });
    const S32 track_x = x0 + swatch + 12 + label_w + 8;
    const S32 value_w = sm->getWidth("100%") + 8;
    const S32 track_w = std::min(420, std::max(60, x1 - track_x - value_w));
    const F32 glass = llclamp(gSavedSettings.getF32("KVWindowGlass"), 0.2f, 1.f);
    if (paint)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const LLRect sw(x0, ty, x0 + swatch, ty - swatch);
        dx_rect_2d(sw, kvtheme::color(mRole), true);    // live: effects show here
        dx_rect_2d(sw, LLColor4(1.f, 1.f, 1.f, 0.35f), false);
    }
    // one slider: where it is, its colour, its name and what it reads
    auto slider = [&](S32 channel, F32 frac, const LLColor4& tone, const std::string& name, const std::string& value)
    {
        const S32 mid = ty - row / 2;
        const LLRect track(track_x, ty, track_x + track_w, ty - row);
        if (paint)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(track.mLeft, mid + 2, track.mRight, mid - 2), LLColor4(1.f, 1.f, 1.f, 0.12f), true);
            dx_rect_2d(LLRect(track.mLeft, mid + 2, track.mLeft + (S32)(frac * track_w), mid - 2), tone, true);
            fillCircle((F32)track.mLeft + frac * (F32)track_w, (F32)mid, 6.f, kText, 20);
            addText(mText, name, sm, track_x - 8, mid, kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
            addText(mText, value, sm, track.mRight + 8, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            addHit(LLRect(track.mLeft - 7, track.mTop, track.mRight + 7, track.mBottom), H_CHANNEL, channel);
        }
        ty -= row;
    };

    for (S32 i = 0; i < 4; ++i)
    {
        const F32 frac = i < 3 ? raw.mV[i] : (glass - 0.2f) / 0.8f;
        const LLColor4 tone = i == 0 ? LLColor4(1.f, 0.36f, 0.36f, 1.f) : i == 1 ? LLColor4(0.37f, 0.88f, 0.54f, 1.f)
                            : i == 2 ? LLColor4(0.37f, 0.62f, 1.f, 1.f) : mTint;
        slider(i, frac, tone, names[i], i < 3 ? llformat("%d", (S32)ll_round(raw.mV[i] * 255.f)) : llformat("%d%%", (S32)ll_round(glass * 100.f)));
    }
    ty -= 6;

    // the colour as hex, to copy out or paste in
    x = x0;
    if (paint) { addText(mText, themeHex(raw), sm, x0, ty - row / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER); }
    x = x0 + sm->getWidth("#DDDDDD") + 14;
    flow(kvtr("Copy"), false, H_HEX_COPY, 0, nullptr);
    flow(kvtr("Paste"), false, H_HEX_PASTE, 0, nullptr);
    ty -= row + 8;

    // ---- effects
    const S32 effect = llclamp(gSavedSettings.getS32("KVThemeEffect"), 0, (S32)kvtheme::E_COUNT - 1);
    const std::string effects[kvtheme::E_COUNT] = { kvtr("No effect"), kvtr("Colour cycle"), kvtr("Breathe"), kvtr("Drift") };
    x = x0;
    for (S32 e = 0; e < kvtheme::E_COUNT; ++e) { flow(effects[e], e == effect, H_EFFECT, e, nullptr); }
    ty -= row + 6;
    if (effect != kvtheme::E_NONE)
    {
        const S32 speed = llclamp(gSavedSettings.getS32("KVThemeSpeed"), 1, 10);
        const S32 strength = llclamp(gSavedSettings.getS32("KVThemeStrength"), 1, 10);
        slider(4, (F32)(speed - 1) / 9.f, mTint, kvtr("Speed"), llformat("%d", speed));
        if (effect != kvtheme::E_CYCLE) { slider(5, (F32)(strength - 1) / 9.f, mTint, kvtr("Strength"), llformat("%d", strength)); }
        ty -= 4;
        x = x0;
        flow(kvtr("Tint window grounds too"), gSavedSettings.getBOOL("KVThemeEffectGround"), H_EFFECT_GROUND, 0, nullptr);
        ty -= row + 6;
    }
    x = x0;
    {
        const LLColor4 desktop = kvtheme::desktopAccent();
        flow(kvtr("Follow the Windows accent colour"), gSavedSettings.getBOOL("KVThemeMatchDesktop"), H_DESKTOP, 0, &desktop);
        flow(kvtr("Tint older windows to match"), gSavedSettings.getBOOL("KVThemeClassic"), H_CLASSIC, 0, nullptr);
        ty -= row + 8;
    }
    if (gSavedSettings.getBOOL("KVThemeClassic"))
    {
        const S32 amount = llclamp(gSavedSettings.getS32("KVThemeClassicStrength"), 0, 100);
        slider(6, (F32)amount / 100.f, mTint, kvtr("Tint"), llformat("%d%%", amount));
        ty -= 6;
    }

    const bool limited = kvtheme::groundLimited();
    if (paint)
    {
        addText(mText, fitText(sm, limited ? kvtr("The ground is darkened so that text stays readable.")
                                            : kvtr("Windows set to DISP: Auto follow this theme. Warning colours never change."), x1 - x0),
                sm, x0, ty - mLh / 2, limited ? kWarn : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
    }
    ty -= mLh + 2;
    return y - ty;
}

void KVTweaksView::dragThemeChannel(S32 x)
{
    // the hit is 7 wider than its track at each end
    const F32 frac = llclamp((F32)(x - (mDragRect.mLeft + 7)) / (F32)std::max(1, mDragRect.getWidth() - 14), 0.f, 1.f);
    if (mChannel == 3)
    {
        gSavedSettings.setF32("KVWindowGlass", 0.2f + 0.8f * frac);
        return;
    }
    if (mChannel == 6)
    {
        gSavedSettings.setS32("KVThemeClassicStrength", (S32)ll_round(frac * 100.f));
        return;
    }
    if (mChannel >= 4)
    {
        gSavedSettings.setS32(mChannel == 4 ? "KVThemeSpeed" : "KVThemeStrength", 1 + (S32)ll_round(frac * 9.f));
        return;
    }
    LLColor4 colour = themeRaw(mRole);
    colour.mV[mChannel] = ll_round(frac * 255.f) / 255.f;
    kvtheme::setRole(mRole, colour);
}

// chips for the saved presets or profiles, with Save and Delete after them
S32 KVTweaksView::widgetPresets(S32 which, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const std::vector<std::string>& names = which == 0 ? mWaterPresets : mUiProfiles;
    const std::string active = which == 0 ? gSavedSettings.getString("PresetWaterActive") : mUiActive;
    const S32 ch = mLh + 10;
    S32 x = x0;
    S32 ty = y - 2;
    auto place = [&](const std::string& label, bool on, const LLColor4& tint, S32 kind, S32 a)
    {
        const S32 w = std::min(x1 - x0, sm->getWidth(label) + 22);
        if (x > x0 && x + w > x1) { x = x0; ty -= ch + 6; }
        if (paint)
        {
            const LLRect r(x, ty, x + w, ty - ch);
            chip(r, label, on, over(r), tint, mText);
            addHit(r, kind, a, which);
        }
        x += w + 6;
    };
    for (size_t k = 0; k < names.size(); ++k) { place(names[k], names[k] == active, mA, H_PRESET, (S32)k); }
    place(kvtr("Save"), false, mA, H_PRESET_SAVE, 0);
    place(kvtr("Delete"), false, kCrit, H_PRESET_DEL, 0);
    return (y - ty) + ch + 4;
}

// +--------------------------------------------------------------------------+
// | CARDS, SECTIONS AND SEARCH RESULTS                                       |
// +--------------------------------------------------------------------------+

// the rows of a card that show: advanced ones stay out of sight unless Expert is on
std::vector<S32> KVTweaksView::visibleItems(S32 ci, bool& any_hidden) const
{
    std::vector<S32> out;
    const kt::Card& c = kt::kCards[ci];
    any_hidden = false;
    for (S32 i = c.firstItem; i < c.firstItem + c.itemCount; ++i)
    {
        const kt::Item& it = kt::kItems[i];
        if (it.kind != kt::K_ACTION && !mItems[i].ctl) { continue; }
        if (c.widget == kt::W_NONE && (it.flags & kt::kFlagExpert) && !mExpert) { any_hidden = true; continue; }
        out.push_back(i);
    }
    return out;
}

S32 KVTweaksView::cardBody(const kt::Card& c, const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint)
{
    switch (c.widget)
    {
    case kt::W_EQ10: return widgetEq10(c, x0, x1, y, paint);
    case kt::W_EQ3: return widgetEq3(c, x0, x1, y, paint);
    case kt::W_TINT: return widgetTint(c, x0, x1, y, paint);
    case kt::W_GATES: return widgetGates(c, x0, x1, y, paint);
    case kt::W_RAM: return widgetRam(c, x0, x1, y, paint);
    case kt::W_MOVE: return widgetMove(c, x0, x1, y, paint);
    case kt::W_HUES: return widgetHues(c, x0, x1, y, paint);
    case kt::W_THEME: return widgetTheme(x0, x1, y, paint);
    case kt::W_PRESETS_WATER: return widgetPresets(0, x0, x1, y, paint);
    case kt::W_PRESETS_UI: return widgetPresets(1, x0, x1, y, paint);
    default: return rowList(items, x0, x1, y, paint, mCompact);
    }
}

// a card: the cut-corner panel tinted by the group, its title, and its body. Returns its height.
S32 KVTweaksView::drawCard(S32 ci, const std::vector<S32>& items, S32 x, S32 y, S32 w, bool paint)
{
    const kt::Card& c = kt::kCards[ci];
    const S32 x0 = x + kPad;
    const S32 x1 = x + w - kPad;
    const S32 title_h = mBh + 8;
    const S32 body_h = cardBody(c, items, x0, x1, y - 8 - title_h, false);
    const S32 h = 8 + title_h + body_h + 6;
    if (!paint) { return h; }
    const LLRect r(x, y, x + w, y - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, kvui::glassFill(mix(kGlass, mTint, 0.09f)), kvui::glassFill(mix(kGlass, mTint, 0.04f)));
    outlineChamfer(r, 6, withAlpha(mTint, 0.26f));
    addText(mText, fitText(LLFontDX::getFontSansSerifBold(), kvtr(c.title), w - 2 * kPad), LLFontDX::getFontSansSerifBold(), x0, y - 8, mix(mTint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    cardBody(c, items, x0, x1, y - 8 - title_h, true);
    return h;
}

// the section's heading: its mark, name, how many settings it holds, how many are changed and a Reset for them
S32 KVTweaksView::sectionHeader(const std::string& title, const LLColor4& col, S32 changed, S32 total, S32 section, const std::string& tag, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 h = mBh + 14;
    const S32 mid = y - h / 2;
    std::string up = title;
    LLStringUtil::toUpper(up);
    fillChamfer(LLRect(x + 2, mid + 5, x + 12, mid - 5), 3, col, withAlpha(col, 0.5f));
    addText(mText, up, bold, x + 20, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    S32 right = x + w;
    if (!tag.empty())
    {
        addText(mText, tag, sm, right, mid, mix(col, LLColor4(1.f, 1.f, 1.f, 1.f), 0.4f), LLFontDX::RIGHT, LLFontDX::VCENTER);
        right -= sm->getWidth(tag) + 10;
    }
    if (total > 0)
    {
        addText(mText, llformat("%d", total), sm, right, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        right -= sm->getWidth(llformat("%d", total)) + 12;
    }
    if (changed > 0 && section >= 0)
    {
        const std::string label = kvtr("Reset");
        const S32 cw = sm->getWidth(label) + 18;
        const LLRect r(right - cw, mid + (mLh + 6) / 2, right, mid - (mLh + 6) / 2);
        chip(r, label, false, over(r), kWarn, mText);
        addHit(r, H_RESET_SECTION, section);
        right -= cw + 8;
    }
    if (changed > 0)
    {
        const std::string label = kvtrf("[COUNT] changed", { { "[COUNT]", llformat("%d", changed) } });
        addText(mText, label, sm, right, mid, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER);
        right -= sm->getWidth(label) + 12;
    }
    const S32 title_end = x + 20 + bold->getWidth(up) + 12;
    if (right > title_end) { dx_line_2d(title_end, mid, right, mid, withAlpha(col, 0.28f)); }
    return h;
}

S32 KVTweaksView::drawSection(S32 gi, S32 si, S32 x, S32 y, S32 w)
{
    const kt::Section& sec = kt::kSections[si];
    mTint = fromRgb(kt::kGroups[gi].color);
    S32 total = 0;
    S32 hidden = 0;
    struct Plan { S32 ci; std::vector<S32> items; S32 span; S32 col; S32 h; };
    std::vector<Plan> plans;
    for (S32 ci = sec.firstCard; ci < sec.firstCard + sec.cardCount; ++ci)
    {
        const kt::Card& c = kt::kCards[ci];
        bool hid = false;
        Plan p;
        p.ci = ci;
        p.items = visibleItems(ci, hid);
        if (hid)
        {
            for (S32 i = c.firstItem; i < c.firstItem + c.itemCount; ++i)
            {
                if ((kt::kItems[i].flags & kt::kFlagExpert) && mItems[i].ctl) { ++hidden; }
            }
        }
        for (S32 i = c.firstItem; i < c.firstItem + c.itemCount; ++i) { if (mItems[i].first && mItems[i].ctl) { ++total; } }
        if (c.widget == kt::W_NONE && p.items.empty()) { continue; }
        p.span = c.span >= 3 ? mCols : std::min<S32>(std::max<S32>(c.span, 1), mCols);
        p.col = 0;
        p.h = 0;
        plans.push_back(std::move(p));
    }
    if (plans.empty()) { return 0; }

    const S32 top = y;
    y -= sectionHeader(kvtr(sec.title), mTint, mSectionMod[si], total, si, std::string(), x, y, w) + 2;
    const S32 unit = (w - (mCols - 1) * kGap) / mCols;
    std::vector<size_t> row;
    S32 used = 0;
    S32 row_h = 0;
    auto flush = [&]()
    {
        for (size_t k : row)
        {
            Plan& p = plans[k];
            const S32 cx = x + p.col * (unit + kGap);
            const S32 cw = p.span * unit + (p.span - 1) * kGap;
            const bool visible = y > mContent.mBottom && y - p.h < mContent.mTop;
            drawCard(p.ci, p.items, cx, y, cw, visible);
        }
        y -= row_h + kGap;
        row.clear();
        used = 0;
        row_h = 0;
    };
    for (size_t k = 0; k < plans.size(); ++k)
    {
        Plan& p = plans[k];
        if (used + p.span > mCols) { flush(); }
        p.col = used;
        const S32 cw = p.span * unit + (p.span - 1) * kGap;
        p.h = drawCard(p.ci, p.items, 0, 0, cw, false);
        row.push_back(k);
        row_h = std::max(row_h, p.h);
        used += p.span;
    }
    flush();
    if (!mExpert && hidden > 0)
    {
        const std::string t = hidden > 1 ? kvtrf("[COUNT] advanced settings hidden.  Show with Expert", { { "[COUNT]", llformat("%d", hidden) } })
                                         : kvtr("1 advanced setting hidden.  Show with Expert");
        LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
        const LLRect r(x, y + 2, x + sm->getWidth(t) + 4, y - mLh - 2);
        addText(mText, t, sm, x + 2, y - 1, over(r) ? kText : kMute);
        addHit(r, H_SHOW_EXPERT);
        y -= mLh + 8;
    }
    return top - y;
}

// [S24] search or Changed only: the matching settings across every group, each under the section and card it lives in
S32 KVTweaksView::drawResults(S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    std::string q = mQuery;
    LLStringUtil::trim(q);
    q = lower(q);
    std::map<S32, std::vector<S32>> by_card;
    for (S32 i : mUnique)
    {
        const kt::Item& it = kt::kItems[i];
        if (mChangedOnly && !isMod(i)) { continue; }
        if (q.empty())
        {
            if ((it.flags & kt::kFlagExpert) && !mExpert) { continue; }
        }
        else
        {
            const std::string hay = lower(std::string(kvtr(it.label)) + " " + it.label + " " + it.key + " " + kvtr(kt::kSections[mItems[i].section].title) + " " + kvtr(kt::kCards[mItems[i].card].title));
            if (hay.find(q) == std::string::npos) { continue; }
        }
        by_card[mItems[i].card].push_back(i);
    }
    if (!q.empty() && !mChangedOnly)
    {
        // the maintenance buttons are found by name too
        for (S32 i = 0; i < kt::kItemCount; ++i)
        {
            if (kt::kItems[i].kind == kt::K_ACTION && lower(kvtr(kt::kItems[i].label)).find(q) != std::string::npos) { by_card[mItems[i].card].push_back(i); }
        }
    }
    const S32 top = y;
    if (by_card.empty())
    {
        addText(mText, mChangedOnly && q.empty() ? kvtr("Nothing differs from the defaults.") : kvtr("No setting matches the search."), LLFontDX::getFontSansSerifBig(), x + w / 2, y - 60, kMute, LLFontDX::HCENTER);
        return 90;
    }
    for (auto& entry : by_card)
    {
        const S32 ci = entry.first;
        const S32 gi = mCardGroup[ci];
        mTint = fromRgb(kt::kGroups[gi].color);
        std::string path = std::string(kvtr(kt::kSections[mCardSection[ci]].title)) + "  /  " + kvtr(kt::kCards[ci].title);
        y -= sectionHeader(path, mTint, 0, 0, -1, kvtr(kt::kGroups[gi].title), x, y, w) + 2;
        const S32 body_h = rowList(entry.second, x + kPad, x + w - kPad, y - 6, false, mCompact);
        const S32 h = 6 + body_h + 6;
        const bool visible = y > mContent.mBottom && y - h < mContent.mTop;
        if (visible)
        {
            const LLRect r(x, y, x + w, y - h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 6, kvui::glassFill(mix(kGlass, mTint, 0.09f)), kvui::glassFill(mix(kGlass, mTint, 0.04f)));
            outlineChamfer(r, 6, withAlpha(mTint, 0.26f));
            rowList(entry.second, x + kPad, x + w - kPad, y - 6, true, mCompact);
        }
        y -= h + kGap;
    }
    (void)sm;
    return top - y;
}

// +--------------------------------------------------------------------------+
// | FRAME                                                                    |
// +--------------------------------------------------------------------------+

void KVTweaksView::draw()
{
    LLFloaterKVTweaks* fl = getParentByType<LLFloaterKVTweaks>();
    if (!fl)
    {
        LLView::draw();
        return;
    }
    bind();
    if (!mEditorHooked && fl->valueEditor())
    {
        mEditorHooked = true;
        fl->valueEditor()->setCommitCallback(boost::bind(&KVTweaksView::commitValue, this));
    }
    if (!mEqNormalized)
    {
        mEqNormalized = true;
        normalizeEq();
    }
    refreshPresets();

    themeColors(std::clamp(gSavedSettings.getS32("KVTweaksTheme"), 0, kThemeCount - 1), mA, mB);
    mExpert = gSavedSettings.getBOOL("KVTweaksExpert");
    mCompact = gSavedSettings.getBOOL("KVTweaksCompact");
    mGroup = std::clamp(gSavedSettings.getS32("KVTweaksGroup"), 0, kt::kGroupCount - 1);
    mQuery = fl->searchEditor() ? fl->searchEditor()->getText() : std::string();

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = LLFontDX::getFontSansSerifBold()->getLineHeight();
    mToolbarH = mLh + 18;
    mStatusH = mLh + 12;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mViewW = W;
    mViewH = H;
    mContent = LLRect(kRailW, H - mToolbarH, W, mStatusH);
    mCols = std::clamp((W - kRailW - 2 * kPad - 8 + kGap) / (kMinCard + kGap), 1, 3);
    mHits.clear();
    mChromeHits.clear();
    mPopHits.clear();

    // how many settings differ from their defaults, in total and per group and section
    mModTotal = 0;
    std::fill(mGroupMod.begin(), mGroupMod.end(), 0);
    std::fill(mSectionMod.begin(), mSectionMod.end(), 0);
    for (S32 i : mUnique)
    {
        if (!isMod(i)) { continue; }
        ++mModTotal;
        ++mGroupMod[mItems[i].group];
        ++mSectionMod[mItems[i].section];
    }

    if (mEditItem >= 0 && fl->valueEditor() && !fl->valueEditor()->getVisible()) { mEditItem = -1; }

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    // the scrolling column
    {
        LLLocalClipRect content_clip(mContent);
        std::string trimmed = mQuery;
        LLStringUtil::trim(trimmed);
        if (sJumpSection >= 0)
        {
            // the section itself is wanted, not search results or the changed list
            mChangedOnly = false;
            if (fl->searchEditor()) { fl->searchEditor()->setText(LLStringExplicit("")); }
            trimmed.clear();
        }
        const bool results = !trimmed.empty() || mChangedOnly;
        const S32 x = mContent.mLeft + kPad;
        const S32 w = mContent.getWidth() - 2 * kPad - 8;
        const S32 y0 = mContent.mTop + mScroll - 8;
        S32 y = y0;
        if (results)
        {
            y -= drawResults(x, y, w);
        }
        else
        {
            const kt::Group& g = kt::kGroups[mGroup];
            S32 jump = -1;
            for (S32 s = g.firstSection; s < g.firstSection + g.sectionCount; ++s)
            {
                if (s == sJumpSection) { jump = y0 - y; }
                const S32 used = drawSection(mGroup, s, x, y, w);
                y -= used > 0 ? used + 8 : 0;
            }
            if (jump >= 0) { mScroll = jump; }
            sJumpSection = -1;
        }
        mContentH = (y0 - y) + 12;
        mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - mContent.getHeight()));
        flushText(mText);
    }

    // the scroll bar, when the column is taller than the window
    if (mContentH > mContent.getHeight())
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        const S32 track_h = mContent.getHeight() - 8;
        const S32 thumb_h = std::max(24, track_h * mContent.getHeight() / mContentH);
        const S32 max_scroll = std::max(1, mContentH - mContent.getHeight());
        const S32 thumb_top = mContent.mTop - 4 - (track_h - thumb_h) * mScroll / max_scroll;
        const LLRect track(W - 9, mContent.mTop - 4, W - 1, mContent.mBottom + 4);
        dx_rect_2d(LLRect(W - 6, thumb_top, W - 3, thumb_top - thumb_h), withAlpha(mA, over(track) || mDragKind == D_SCROLL ? 0.8f : 0.5f), true);
        addHit(track, H_SCROLL);
    }

    drawChrome(fl, W, H);
    drawPopup();
    LLView::draw();
}

void KVTweaksView::drawChrome(LLFloaterKVTweaks* fl, S32 W, S32 H)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    std::string trimmed = mQuery;
    LLStringUtil::trim(trimmed);
    const bool results = !trimmed.empty() || mChangedOnly;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    // the rail of groups
    dx_rect_2d(LLRect(0, H - mToolbarH, kRailW, mStatusH), kvui::glassFill(kRailBg), true);
    dx_line_2d(kRailW, H - mToolbarH, kRailW, mStatusH, withAlpha(mA, 0.20f));
    S32 y = H - mToolbarH - 8;
    const S32 bh = mLh + 16;
    for (S32 g = 0; g < kt::kGroupCount; ++g)
    {
        const LLColor4 col = fromRgb(kt::kGroups[g].color);
        const LLRect r(6, y, kRailW - 6, y - bh);
        const S32 mid = y - bh / 2;
        const bool active = !results && g == mGroup;
        if (active)
        {
            dx_rect_2d(r, withAlpha(col, 0.16f), true);
            dx_rect_2d(r, withAlpha(col, 0.50f), false);
        }
        else if (over(r))
        {
            dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        }
        fillChamfer(LLRect(14, mid + 4, 22, mid - 4), 2, withAlpha(col, active ? 1.f : 0.65f), withAlpha(col, 0.4f));
        addText(mChromeText, kvtr(kt::kGroups[g].title), sm, 32, mid, active || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (mGroupMod[g] > 0) { addText(mChromeText, llformat("%d", mGroupMod[g]), sm, kRailW - 14, mid, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER); }
        addHit(r, H_GROUP, g);
        y -= bh + 3;
    }

    // the toolbar
    const LLRect bar(0, H, W, H - mToolbarH);
    dx_rect_2d(bar, kvui::glassFill(kBar), true);
    dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));
    addText(mChromeText, "S24 " + kvtr("Engine"), bold, kPad, H - mToolbarH / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    S32 x = W - kPad;
    auto button = [&](const std::string& label, S32 kind, bool on, const LLColor4& tint, bool idle_tint = false)
    {
        const S32 w = sm->getWidth(label) + 20;
        const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
        chip(r, label, on, over(r), tint, mChromeText, idle_tint);
        addHit(r, kind);
        x -= w + 5;
    };
    button(kvtr("Guide"), H_GUIDE, false, mA);
    button(std::string("DISP: ") + themeName(std::clamp(gSavedSettings.getS32("KVTweaksTheme"), 0, kThemeCount - 1)), H_DISP, false, mA);
    button(kvtr("Compact"), H_COMPACT, mCompact, mA);
    button(kvtr("Expert"), H_EXPERT, mExpert, kCrit, true);
    button(mModTotal > 0 ? kvtrf("Changed only ([COUNT])", { { "[COUNT]", llformat("%d", mModTotal) } }) : kvtr("Changed only"), H_CHANGED, mChangedOnly, mA);
    const S32 title_end = kPad + bold->getWidth("S24 " + kvtr("Engine")) + 14;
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

    // the status bar
    const LLRect status(0, mStatusH, W, 0);
    dx_rect_2d(status, kvui::glassFill(kBar), true);
    dx_line_2d(0, mStatusH, W, mStatusH, withAlpha(mA, 0.25f));
    const S32 smid = mStatusH / 2;
    S32 right = W - kPad;
    if (mModTotal > 0)
    {
        const bool armed = (F64)LLTimer::getElapsedSeconds() < mResetArmedUntil;
        const std::string label = armed ? kvtrf("Click again to reset [COUNT]", { { "[COUNT]", llformat("%d", mModTotal) } }) : kvtr("Reset all changed");
        const S32 w = sm->getWidth(label) + 20;
        const LLRect r(right - w, smid + (mLh + 6) / 2, right, smid - (mLh + 6) / 2);
        chip(r, label, armed, over(r), kWarn, mChromeText);
        addHit(r, H_RESET_ALL);
        right -= w + 8;
    }
    std::string note;
    LLColor4 note_color = kDim;
    if ((F64)LLTimer::getElapsedSeconds() < mToastUntil)
    {
        note = mToast;
        note_color = kGood;
    }
    else if (mModTotal > 0)
    {
        note = mModTotal > 1 ? kvtrf("[COUNT] settings differ from the defaults. Changes apply as you make them.", { { "[COUNT]", llformat("%d", mModTotal) } })
                                 : kvtr("1 setting differs from the defaults. Changes apply as you make them.");
    }
    else
    {
        note = kvtr("Every setting is at its default.");
    }
    addText(mChromeText, fitText(sm, note, right - kPad), sm, kPad, smid, note_color, LLFontDX::LEFT, LLFontDX::VCENTER);
    flushText(mChromeText);
}

// the open drop-down list, over everything
void KVTweaksView::drawPopup()
{
    if (mPopItem < 0) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const kt::Item& it = kt::kItems[mPopItem];
    S32 w = mPopRect.getWidth();
    for (S32 k = 0; k < it.choiceCount; ++k) { w = std::max(w, sm->getWidth(kvtr(kt::kChoices[it.choiceFirst + k].label)) + 30); }
    const S32 rh = mLh + 8;
    const S32 h = it.choiceCount * rh + 4;
    S32 top = mPopRect.mBottom - 1;
    if (top - h < mStatusH) { top = mPopRect.mTop + h + 1; }
    const LLRect box(mPopRect.mRight - w, top, mPopRect.mRight, top - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kBar, true);
    dx_rect_2d(box, withAlpha(mA, 0.65f), false);
    const S32 current = (S32)std::lround(val(mPopItem));
    for (S32 k = 0; k < it.choiceCount; ++k)
    {
        const kt::Choice& ch = kt::kChoices[it.choiceFirst + k];
        const LLRect r(box.mLeft + 2, top - 2 - k * rh, box.mRight - 2, top - 2 - (k + 1) * rh);
        const bool cur = ch.value == current;
        if (over(r)) { dx_rect_2d(r, withAlpha(mA, 0.28f), true); }
        else if (cur) { dx_rect_2d(r, withAlpha(mA, 0.14f), true); }
        addText(mPopText, kvtr(ch.label), sm, r.mLeft + 8, (r.mTop + r.mBottom) / 2, cur || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        Hit hit;
        hit.rect = r;
        hit.kind = H_SELECT;
        hit.a = k;
        mPopHits.push_back(hit);
    }
    flushText(mPopText);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVTweaksView::beginEdit(S32 i, const LLRect& pill)
{
    LLFloaterKVTweaks* fl = getParentByType<LLFloaterKVTweaks>();
    LLLineEditor* ed = fl ? fl->valueEditor() : nullptr;
    if (!ed) { return; }
    mEditItem = i;
    ed->setText(llformat("%.*f", (S32)kt::kItems[i].decimals, val(i)));
    LLRect r(pill.mLeft, pill.mTop + 2, pill.mRight, pill.mBottom - 2);
    r.translate(getRect().mLeft, getRect().mBottom);
    ed->setRect(r);
    ed->setVisible(true);
    ed->setFocus(true);
    ed->selectAll();
}

void KVTweaksView::commitValue()
{
    if (mEditItem < 0) { return; }
    const S32 i = mEditItem;
    mEditItem = -1;
    LLFloaterKVTweaks* fl = getParentByType<LLFloaterKVTweaks>();
    LLLineEditor* ed = fl ? fl->valueEditor() : nullptr;
    if (!ed) { return; }
    const std::string text = ed->getText();
    ed->setVisible(false);
    char* end = nullptr;
    const F64 v = std::strtod(text.c_str(), &end);
    if (end != text.c_str()) { write(i, quant(i, v), true); }
}

void KVTweaksView::closeEditor()
{
    commitValue();
    mPopItem = -1;
}

// a drag in progress sets its value from where the pointer is along the track
void KVTweaksView::dragTo(S32 x, S32 y)
{
    switch (mDragKind)
    {
    case D_SLIDER:
    {
        const kt::Item& it = kt::kItems[mDragItem];
        const F64 frac = std::clamp((F64)(x - (mDragRect.mLeft + 5)) / (F64)std::max(1, mDragRect.getWidth() - 10), 0.0, 1.0);
        write(mDragItem, quant(mDragItem, it.minVal + frac * ((F64)it.maxVal - it.minVal)), true);
        break;
    }
    case D_VBAND:
    {
        const kt::Item& it = kt::kItems[mDragItem];
        const F64 frac = std::clamp((F64)(y - (mDragRect.mBottom + 4)) / (F64)std::max(1, mDragRect.getHeight() - 8), 0.0, 1.0);
        write(mDragItem, quant(mDragItem, it.minVal + frac * ((F64)it.maxVal - it.minVal)), true);
        break;
    }
    case D_DUAL:
    {
        const F64 frac = std::clamp((F64)(x - (mDragRect.mLeft + 5)) / (F64)std::max(1, mDragRect.getWidth() - 10), 0.0, 1.0);
        const F64 v = std::round((mDragLo + frac * (mDragHi - mDragLo)) * 100.0) / 100.0;
        if (mDragWhich == 0)
        {
            const kt::Item& it = kt::kItems[mDragItem];
            write(mDragItem, std::clamp(v, (F64)it.minVal, std::min(val(mDragItem2), (F64)it.maxVal)), true);
        }
        else
        {
            const kt::Item& it = kt::kItems[mDragItem2];
            write(mDragItem2, std::clamp(v, std::max(val(mDragItem), (F64)it.minVal), (F64)it.maxVal), true);
        }
        break;
    }
    case D_THEME:
        dragThemeChannel(x);
        break;
    case D_SCROLL:
    {
        const F64 frac = std::clamp((F64)(mDragRect.mTop - y) / (F64)std::max(1, mDragRect.getHeight()), 0.0, 1.0);
        mScroll = (S32)(frac * (F64)std::max(0, mContentH - mContent.getHeight()));
        break;
    }
    default:
        break;
    }
}

void KVTweaksView::applyHit(const Hit& h, S32 x, S32 y)
{
    LLFloaterKVTweaks* fl = getParentByType<LLFloaterKVTweaks>();
    switch (h.kind)
    {
    case H_GROUP:
        gSavedSettings.setS32("KVTweaksGroup", h.a);
        mChangedOnly = false;
        if (fl && fl->searchEditor()) { fl->searchEditor()->setText(LLStringExplicit("")); }
        mScroll = 0;
        break;
    case H_CHANGED:
        mChangedOnly = !mChangedOnly;
        mScroll = 0;
        break;
    case H_EXPERT: gSavedSettings.setBOOL("KVTweaksExpert", !mExpert); break;
    case H_COMPACT: gSavedSettings.setBOOL("KVTweaksCompact", !mCompact); break;
    case H_DISP: gSavedSettings.setS32("KVTweaksTheme", (gSavedSettings.getS32("KVTweaksTheme") + 1) % kThemeCount); break;
    case H_GUIDE:
    {
        // the guide opens on the group being shown
        LLFloater* f = LLFloaterReg::showInstance("help_browser");
        if (LLFloaterHelpBrowser* guide = dynamic_cast<LLFloaterHelpBrowser*>(f)) { guide->showPage(1 + mGroup); }
        break;
    }
    case H_RESET_ALL:
    {
        const F64 now = (F64)LLTimer::getElapsedSeconds();
        if (now < mResetArmedUntil)
        {
            mResetArmedUntil = 0.0;
            resetAll();
        }
        else
        {
            mResetArmedUntil = now + 3.0;
        }
        break;
    }
    case H_SLIDER:
    case H_HUE:
        mDragKind = D_SLIDER;
        mDragItem = h.a;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_VBAND:
        mDragKind = D_VBAND;
        mDragItem = h.a;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_DUAL:
    {
        // the nearer handle moves
        const F32 span = h.hi - h.lo;
        const S32 L = h.rect.mLeft + 5;
        const S32 W = h.rect.getWidth() - 10;
        const S32 plo = L + (S32)((std::clamp((F32)val(h.a), h.lo, h.hi) - h.lo) / span * (F32)W);
        const S32 phi = L + (S32)((std::clamp((F32)val(h.b), h.lo, h.hi) - h.lo) / span * (F32)W);
        mDragWhich = (std::abs(x - plo) < std::abs(x - phi) || (plo == phi && x < plo)) ? 0 : 1;
        mDragKind = D_DUAL;
        mDragItem = h.a;
        mDragItem2 = h.b;
        mDragLo = h.lo;
        mDragHi = h.hi;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    }
    case H_SCROLL:
        mDragKind = D_SCROLL;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_VALUE: beginEdit(h.a, h.rect); break;
    case H_RESET: resetItem(h.a); break;
    case H_TOGGLE: write(h.a, val(h.a) > 0.5 ? 0.0 : 1.0, true); break;
    case H_SELECT:
        mPopItem = h.a;
        mPopRect = h.rect;
        break;
    case H_ACTION:
    {
        const kt::Item& it = kt::kItems[h.a];
        if (it.action == kt::A_RESET_ALL) { resetAll(); }
        else { LLFloaterKVTweaks::runAction(it.action); }
        break;
    }
    case H_PRESET:
        if (h.b == 0 && h.a >= 0 && h.a < (S32)mWaterPresets.size())
        {
            gSavedSettings.setString("PresetWaterActive", mWaterPresets[h.a]);
            LLPresetsManager::getInstance()->loadPreset(PRESETS_WATER, mWaterPresets[h.a]);
        }
        else if (h.b == 1 && h.a >= 0 && h.a < (S32)mUiProfiles.size())
        {
            mUiActive = mUiProfiles[h.a];
            LLUIHueShift::loadProfile(mUiActive);
        }
        break;
    case H_THEME:
        gSavedSettings.setS32("KVThemePreset", h.a);
        break;
    case H_ROLE:
        mRole = h.a;
        break;
    case H_EFFECT: gSavedSettings.setS32("KVThemeEffect", h.a); break;
    case H_EFFECT_GROUND: gSavedSettings.setBOOL("KVThemeEffectGround", !gSavedSettings.getBOOL("KVThemeEffectGround")); break;
    case H_DESKTOP: gSavedSettings.setBOOL("KVThemeMatchDesktop", !gSavedSettings.getBOOL("KVThemeMatchDesktop")); break;
    case H_CLASSIC: gSavedSettings.setBOOL("KVThemeClassic", !gSavedSettings.getBOOL("KVThemeClassic")); break;
    case H_CHANNEL:
        mChannel = h.a;
        mDragKind = D_THEME;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragThemeChannel(x);
        break;
    case H_HEX_COPY:
    {
        const LLWString text = utf8str_to_wstring(themeHex(themeRaw(mRole)));
        LLClipboard::instance().copyToClipboard(text, 0, static_cast<S32>(text.size()));
        break;
    }
    case H_HEX_PASTE:
    {
        LLWString wide;
        LLClipboard::instance().pasteFromClipboard(wide);
        std::string text = wstring_to_utf8str(wide);
        LLStringUtil::trim(text);
        if (!text.empty() && text[0] == '#') { text.erase(0, 1); }
        if (text.size() == 6 && text.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos)
        {
            const U32 rgb = (U32)std::strtoul(text.c_str(), nullptr, 16);
            kvtheme::setRole(mRole, fromRgb(rgb));
        }
        break;
    }
    case H_PRESET_SAVE:
        if (h.b == 0)
        {
            LLFloaterReg::showInstance("save_pref_preset", PRESETS_WATER);
        }
        else
        {
            LLNotificationsUtil::add("SaveUIHueProfileAs", LLSD(), LLSD(),
                [](const LLSD& notification, const LLSD& response)
                {
                    if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                    {
                        std::string name = response["message"].asString();
                        LLStringUtil::trim(name);
                        if (!name.empty())
                        {
                            LLUIHueShift::saveProfile(name);
                            KVTweaksView::markUiProfilesDirty();
                        }
                    }
                    return false;
                });
        }
        break;
    case H_PRESET_DEL:
        if (h.b == 0)
        {
            const std::string active = gSavedSettings.getString("PresetWaterActive");
            if (active == PRESETS_DEFAULT) { LLNotificationsUtil::add("WLNoEditDefault"); }
            else if (!active.empty()) { LLFloaterReg::showInstance("delete_pref_preset", PRESETS_WATER); }
        }
        else if (!mUiActive.empty())
        {
            const std::string name = mUiActive;
            LLSD args;
            args["MESSAGE"] = kvtrf("Delete UI hue color profile '[NAME]'?", { { "[NAME]", name } });
            LLNotificationsUtil::add("GenericAlertYesCancel", args, LLSD(),
                [name](const LLSD& notification, const LLSD& response)
                {
                    if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                    {
                        LLUIHueShift::deleteProfile(name);
                        KVTweaksView::markUiProfilesDirty();
                    }
                    return false;
                });
        }
        break;
    case H_RESET_SECTION:
        for (S32 i : mUnique)
        {
            if (mItems[i].section == h.a && isMod(i)) { resetItem(i); }
        }
        toast(kvtrf("[NAME] is back at its defaults", { { "[NAME]", kvtr(kt::kSections[h.a].title) } }));
        break;
    case H_SHOW_EXPERT: gSavedSettings.setBOOL("KVTweaksExpert", true); break;
    default:
        break;
    }
}

bool KVTweaksView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mPopItem >= 0)
    {
        // a choice in the open list is taken; a click anywhere else closes it
        for (auto it = mPopHits.rbegin(); it != mPopHits.rend(); ++it)
        {
            if (it->rect.pointInRect(x, y))
            {
                const kt::Item& item = kt::kItems[mPopItem];
                write(mPopItem, (F64)kt::kChoices[item.choiceFirst + it->a].value, true);
                break;
            }
        }
        mPopItem = -1;
        return true;
    }
    const Hit* found = nullptr;
    for (auto it = mChromeHits.rbegin(); it != mChromeHits.rend() && !found; ++it)
    {
        if (it->rect.pointInRect(x, y)) { found = &*it; }
    }
    if (!found && mContent.pointInRect(x, y))
    {
        for (auto it = mHits.rbegin(); it != mHits.rend() && !found; ++it)
        {
            if (it->rect.pointInRect(x, y) && it->kind != H_TIP) { found = &*it; }
        }
    }
    if (!found) { return LLView::handleMouseDown(x, y, mask); }
    commitValue();
    const Hit hit = *found;
    applyHit(hit, x, y);
    return true;
}

bool KVTweaksView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragKind != D_NONE)
    {
        mDragKind = D_NONE;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVTweaksView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragKind != D_NONE)
    {
        dragTo(x, y);
        return true;
    }
    // the tip of the row under the pointer
    std::string tip;
    if (mPopItem < 0 && mContent.pointInRect(x, y))
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (!it->rect.pointInRect(x, y)) { continue; }
            if (it->kind == H_RESET)
            {
                const kt::Item& item = kt::kItems[it->a];
                tip = item.kind == kt::K_RANGE ? kvtrf("Back to the default, [VALUE]", { { "[VALUE]", llformat("%.*f", (S32)item.decimals, mItems[it->a].def) } }) : kvtr("Back to the default");
                break;
            }
            if (it->kind == H_TIP || it->kind == H_SLIDER || it->kind == H_VALUE || it->kind == H_TOGGLE || it->kind == H_SELECT ||
                it->kind == H_HUE || it->kind == H_VBAND || it->kind == H_ACTION)
            {
                tip = kvtr(kt::kItems[it->a].tip);
                break;
            }
        }
    }
    setToolTip(tip);
    return true;
}

void KVTweaksView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVTweaksView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mPopItem >= 0) { return true; }
    commitValue();
    mScroll = std::max(0, mScroll + clicks * 54);
    return true;
}

// +--------------------------------------------------------------------------+
// | FLOATER - opening                                                        |
// +--------------------------------------------------------------------------+

// [S24] opens the window with the named section (its English title) at the top
void LLFloaterKVTweaks::openAt(const std::string& section)
{
    for (S32 g = 0; g < kt::kGroupCount; ++g)
    {
        const kt::Group& group = kt::kGroups[g];
        for (S32 i = group.firstSection; i < group.firstSection + group.sectionCount; ++i)
        {
            if (section == kt::kSections[i].title)
            {
                gSavedSettings.setS32("KVTweaksGroup", g);
                sJumpSection = i;
            }
        }
    }
    LLFloaterReg::showInstance("prefs_kvtweaks");
}

void LLFloaterKVTweaks::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    // a preset saved or deleted anywhere refreshes the water preset chips
    if (!mPresetConnection.connected())
    {
        mPresetConnection = LLPresetsManager::getInstance()->setPresetListChangeCallback([]() { KVTweaksView::markWaterPresetsDirty(); });
    }
    KVTweaksView::markWaterPresetsDirty();
    KVTweaksView::markUiProfilesDirty();
}
