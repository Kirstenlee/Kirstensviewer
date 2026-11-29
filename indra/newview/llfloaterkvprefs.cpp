/**
 * @file llfloaterkvprefs.cpp
 * @brief S24 Preferences - the redesigned Preferences window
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
#include "kvlang.h"
#include "kvpeople.h"

#include "llfloaterkvprefs.h"
#include "llfloaterKVTweaks.h"

#include "DXRender2DUtils.h"
#include "kvprefsdata.h"
#include "kvprefspage.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llavatarpropertiesprocessor.h"
#include "llcolorswatch.h"
#include "llconversationlog.h"
#include "lldir.h"
#include "llfile.h"
#include "llfavoritesbar.h"
#include "llloginhandler.h"
#include "lllogininstance.h"
#include "llpanellogin.h"
#include "llpresetsmanager.h"
#include "lltrans.h"
#include "llfloaterpopout.h"
#include "llfloaterpreference.h"
#include "llfloaterreg.h"
#include "llfloatersidepanelcontainer.h"
#include "llfocusmgr.h"
#include "llfoldertype.h"
#include "llfontdx.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llstartup.h"
#include "llframetimer.h"
#include "lltimer.h"
#include "lluicolortable.h"
#include "llui.h"
#include "llview.h"
#include "llviewercontrol.h"
#include "llviewercamera.h"
#include "llviewerwindow.h"
#include "llvoiceclient.h"
#include "llxmlnode.h"

#include <boost/bind.hpp>
#include <map>
#include <set>

namespace kp = kvprefs;

namespace
{
    // the pages that are more than a list of settings: the keyboard, the game controller, the pop-up messages
    constexpr S32 kPageCount = 3;
    const char* const kPageViews[kPageCount] = { "keys_view", "pad_view", "popups_view" };

    // a row's range; the view angle is limited by what the camera can show at the shape of the window
    F32 itemMin(const kvprefs::Item& it) { return !strcmp(it.key, "CameraAngle") ? LLViewerCamera::getInstance()->getMinView() : it.minVal; }
    F32 itemMax(const kvprefs::Item& it) { return !strcmp(it.key, "CameraAngle") ? LLViewerCamera::getInstance()->getMaxView() : it.maxVal; }
}

// +--------------------------------------------------------------------------+
// | FLOATER - the shell around the view                                      |
// +--------------------------------------------------------------------------+

LLFloaterKVPrefs::LLFloaterKVPrefs(const LLSD& key)
    : LLFloater(key)
{
}

LLFloaterKVPrefs::~LLFloaterKVPrefs()
{
}

bool LLFloaterKVPrefs::postBuild()
{
    mSearch = getChild<LLLineEditor>("prefs_search");
    mValue = getChild<LLLineEditor>("prefs_value");
    mValue->setVisible(false);
    mSwatch = getChild<LLColorSwatchCtrl>("prefs_color_helper");
    return true;
}

KVPrefsPage* LLFloaterKVPrefs::page(S32 index) const
{
    static_assert((S32)std::extent_v<decltype(mPages)> == kPageCount, "one handle per page");
    if (index < 0 || index >= kPageCount) { return nullptr; }
    // [S24] asked every frame: the name search is done once, and again only if the view has gone
    if (!mPages[index].get())
    {
        if (KVPrefsPage* found = const_cast<LLFloaterKVPrefs*>(this)->findChild<KVPrefsPage>(kPageViews[index])) { mPages[index] = found->getHandle(); }
    }
    return static_cast<KVPrefsPage*>(mPages[index].get());
}

void LLFloaterKVPrefs::applyPages()
{
    for (S32 i = 0; i < kPageCount; ++i) { if (KVPrefsPage* p = page(i)) { p->applyChanges(); } }
}

void LLFloaterKVPrefs::cancelPages()
{
    for (S32 i = 0; i < kPageCount; ++i) { if (KVPrefsPage* p = page(i)) { p->cancelChanges(); } }
}

void LLFloaterKVPrefs::showGroup(S32 group)
{
    gSavedSettings.setS32("KVPrefsGroup", group);
    if (mSearch) { mSearch->setText(LLStringExplicit("")); }
}

// the groups older code asks for by the name of the classic tab
void LLFloaterKVPrefs::showGroup(const std::string& name)
{
    static const std::map<std::string, S32> kNames =
    {
        { "general", 0 }, { "display", 1 }, { "graphic", 1 }, { "audio", 2 }, { "voice", 2 }, { "chat", 3 }, { "msgs", 3 }, { "move", 4 }, { "controls", 4 },
        { "keyboard", 8 }, { "gamecontroller", 9 }, { "popups", 10 }, { "colors", 5 }, { "skins", 5 }, { "privacy", 6 }, { "im", 6 }, { "post", 7 }, { "s24", 7 }
    };
    const auto it = kNames.find(name);
    if (it != kNames.end()) { showGroup(it->second); }
}

void LLFloaterKVPrefs::openGroup(const std::string& name)
{
    if (LLFloaterKVPrefs* fl = dynamic_cast<LLFloaterKVPrefs*>(LLFloaterReg::showInstance("kv_preferences"))) { fl->showGroup(name); }
}

// what OK did in the classic window: the colours and the settings files
void LLFloaterKVPrefs::saveAll(bool app_quitting)
{
    // a new log folder takes the transcripts with it, and the online status goes to the grid
    if (LLFloaterPreference* prefs = LLFloaterReg::findTypedInstance<LLFloaterPreference>("preferences"))
    {
        prefs->applyLogPathChange();
        prefs->applyAccountInfo();
        // [S24] its restart notice is modal and would hold up a quit
        if (!app_quitting) { prefs->applySkinChange(); }
    }
    // a new interface scale takes effect, as it did on OK in the classic window
    if (gViewerWindow) { gViewerWindow->requestResolutionUpdate(); }
    LLUIColorTable::instance().saveUserSettings();
    gSavedSettings.saveToFile(gSavedSettings.getString("ClientSettingsFile"), true);
    if (LLStartUp::getStartupState() >= STATE_STARTED)
    {
        gSavedPerAccountSettings.saveToFile(gSavedSettings.getString("PerAccountSettingsFile"), true);
    }
}

// +--------------------------------------------------------------------------+
// | VIEW - the custom-drawn Preferences window                               |
// |                                                                          |
// | A rail of groups and one scrolling column of sections, as in the Engine  |
// | window. Changes apply as they are made; the window remembers what each   |
// | setting was when it opened, so Revert can put it back.                   |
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

    const char* const kQualityNames[7] = { KVTR_NOOP("Fastest"), KVTR_NOOP("Faster"), KVTR_NOOP("Fast"), KVTR_NOOP("Balanced"), KVTR_NOOP("Good"), KVTR_NOOP("Better"), KVTR_NOOP("Best") };

    LLColor4 fromRgb(U32 rgb, F32 a = 1.f)
    {
        return LLColor4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    }

    std::string lower(std::string s)
    {
        LLStringUtil::toLower(s);
        return s;
    }

    // a number or a boolean or a numeric string as a number
    F64 numberOf(const LLSD& v)
    {
        if (v.isBoolean()) { return v.asBoolean() ? 1.0 : 0.0; }
        if (v.isString()) { return std::atof(v.asString().c_str()); }
        if (v.isArray()) { return 0.0; }
        return v.asReal();
    }

    // a value as the text a choice carries: "1", "0", "21", "en"
    std::string canon(const LLSD& v)
    {
        if (v.isBoolean()) { return v.asBoolean() ? "1" : "0"; }
        if (v.isInteger()) { return llformat("%d", v.asInteger()); }
        if (v.isReal()) { return llformat("%g", v.asReal()); }
        return v.asString();
    }

    bool same(const LLSD& a, const LLSD& b)
    {
        if (a.isArray() && b.isArray())
        {
            for (S32 k = 0; k < std::min(a.size(), b.size()); ++k)
            {
                if (std::fabs(a[k].asReal() - b[k].asReal()) > 2e-3) { return false; }
            }
            return true;
        }
        if (a.isString() || b.isString())
        {
            if (a.isString() && b.isString()) { return a.asString() == b.asString(); }
            return canon(a) == canon(b);
        }
        return std::fabs(numberOf(a) - numberOf(b)) < 1e-5;
    }

    // a value in the type the control holds
    LLSD coerce(eControlType type, const LLSD& v)
    {
        switch (type)
        {
        case TYPE_BOOLEAN:
        {
            if (v.isString()) { return LLSD(v.asString() == "1" || v.asString() == "true"); }
            return LLSD(numberOf(v) > 0.5);
        }
        case TYPE_S32:
        case TYPE_U32: return LLSD((S32)std::llround(numberOf(v)));
        case TYPE_F32: return LLSD((F64)numberOf(v));
        case TYPE_STRING: return LLSD(canon(v));
        default: return v;
        }
    }

    enum HitKind
    {
        H_GROUP, H_CHANGED, H_COMPACT, H_DISP, H_CLASSIC, H_REVERT, H_DONE,                          // the frame
        H_SLIDER, H_VALUE, H_RESET, H_TOGGLE, H_SELECT, H_SEG, H_TEXT, H_COLOR, H_ACTION, H_TIP, H_VOICEON, H_ACCT, H_CLICK,     // rows
        H_VBAND, H_SCROLL
    };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
    };

    enum DragKind { D_NONE, D_SLIDER, D_VBAND, D_SCROLL };

    struct ItemState
    {
        LLControlVariable* ctl = nullptr;
        LLSD open;                  // the value when the window opened
        S32 group = 0;
        S32 section = 0;
        S32 card = 0;
        bool first = true;
    };
}

class KVPrefsView : public LLView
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

    void snapshot();                // remember every value as it is now
    void stopTuning();              // the microphone test stops

protected:
    friend class LLUICtrlFactory;
    KVPrefsView(const Params& p) : LLView(p) {}

private:
    // ---- the settings ----
    void bind();
    LLSD cur(S32 i) const;
    F64 num(S32 i) const { return numberOf(cur(i)); }
    bool usable(S32 i) const;
    bool isMod(S32 i) const;
    F64 quant(S32 i, F64 v) const;
    void write(S32 i, const LLSD& v, bool user);
    void writeNum(S32 i, F64 v) { write(i, LLSD(v), true); }
    void revertItem(S32 i);
    void revertAll();
    void afterChange(S32 i, bool user);
    void runAction(S32 i);
    void commitValue();
    void beginEdit(S32 i, const LLRect& box);
    void colorPicked(LLUICtrl* ctrl, S32 item);
    std::string choiceLabelAt(S32 i, S32 k) const;
    std::string choiceValueAt(S32 i, S32 k) const;
    S32 choiceCountOf(S32 i) const;
    bool choiceEnabled(S32 i, S32 k) const;
    S32 currentChoice(S32 i) const;
    std::string choiceText(S32 i) const;
    LLFloaterPreference* classic() const;

    // ---- drawing pieces ----
    void chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint, TextList& text, bool idle_tint = false);
    void resetIcon(S32 cx, S32 cy, bool hover);
    void drawTrack(const LLRect& hit, S32 cy, F64 frac, F64 dfrac, bool on);
    void drawSwitch(S32 right, S32 midY, bool state, bool on);
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0);
    bool over(const LLRect& r) const { return mMouseInside && r.pointInRect(mMouseX, mMouseY); }
    LLColor4 dimmed(const LLColor4& c, bool on) const { return on ? c : withAlpha(c, c.mV[3] * 0.4f); }
    void marks(S32 i, S32 x0, S32 midY, S32 icon_x);

    // ---- rows ----
    S32 rowItem(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowRange(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowCheck(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowSelect(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowSeg(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowText(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact);
    S32 rowColor(S32 i, S32 x0, S32 x1, S32 y, bool paint);
    S32 flowActions(const std::vector<S32>& acts, S32 x0, S32 x1, S32 y, bool paint);
    S32 rowList(const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint, bool compact);

    // ---- widgets ----
    S32 drawFader(S32 i, S32 cx, S32 top, S32 h, bool on, bool paint);
    S32 widgetQuality(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetMixer(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetMatrix(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetFx(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetBridge(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetFolders(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetVoiceDev(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetAccount(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    S32 widgetClicks(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint);
    void updateDeviceLists();

    // ---- layout ----
    S32 cardBody(const kp::Card& c, const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint);
    S32 drawCard(S32 ci, const std::vector<S32>& items, S32 x, S32 y, S32 w, bool paint);
    std::vector<S32> visibleItems(S32 ci) const;
    S32 drawSection(S32 gi, S32 si, S32 x, S32 y, S32 w);
    S32 drawResults(S32 x, S32 y, S32 w);
    S32 sectionHeader(const std::string& title, const LLColor4& col, S32 changed, S32 total, S32 section, const std::string& tag, S32 x, S32 y, S32 w);

    // ---- frame ----
    void drawChrome(LLFloaterKVPrefs* fl, S32 W, S32 H);
    void drawPopup();
    void toast(const std::string& s) { mToast = s; mToastUntil = (F64)LLTimer::getElapsedSeconds() + 1.8; }
    void dragTo(S32 x, S32 y);
    void applyHit(const Hit& h, S32 x, S32 y);

    std::vector<Hit> mHits;
    std::vector<Hit> mChromeHits;
    std::vector<Hit> mPopHits;
    TextList mText;
    TextList mChromeText;
    TextList mPopText;
    std::vector<ItemState> mItems;
    std::vector<S32> mUnique;
    std::vector<S32> mCardSection;
    std::vector<S32> mCardGroup;
    std::vector<S32> mGroupMod;
    std::vector<S32> mSectionMod;
    std::vector<std::pair<std::string, std::string>> mSkins;
    // the voice devices the voice client reported (label, value), and whether the microphone test is running
    std::vector<std::pair<std::string, std::string>> mInDevices;
    std::vector<std::pair<std::string, std::string>> mOutDevices;
    bool mVoiceTuning = false;
    S32 mClickAction[2] = { 0, 0 };   // what a click and a double click on the ground do
    F64 mClickReadAt = -10.0;
    S32 mBaseMinW = 0;      // the narrowest the window may be when no page is showing
    U64 mVoiceSeen = 0;
    S32 mModTotal = 0;
    S32 mPageMod[kPageCount] = {};     // [S24] each page's change count, taken once per frame in draw()
    bool mBound = false;
    bool mEditorHooked = false;
    bool mForceOff = false;
    bool mLanguageNotified = false;
    S32 mGroup = 0;

    LLColor4 mA;
    LLColor4 mB;
    LLColor4 mTint;
    S32 mLh = 13;
    S32 mBh = 15;
    S32 mToolbarH = 31;
    S32 mStatusH = 25;
    LLRect mContent;
    S32 mCols = 1;
    bool mCompact = false;
    bool mChangedOnly = false;
    std::string mQuery;

    S32 mScroll = 0;
    S32 mContentH = 0;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mMouseInside = false;

    S32 mDragKind = D_NONE;
    S32 mDragItem = 0;
    LLRect mDragRect;

    S32 mEditItem = -1;
    S32 mPopItem = -1;
    LLRect mPopRect;

    F64 mToastUntil = 0.0;
    std::string mToast;
};

static LLDefaultChildRegistry::Register<KVPrefsView> r("kv_prefs_view");

// +--------------------------------------------------------------------------+
// | THE SETTINGS                                                             |
// +--------------------------------------------------------------------------+

LLFloaterPreference* KVPrefsView::classic() const
{
    return LLFloaterReg::getTypedInstance<LLFloaterPreference>("preferences");
}

void KVPrefsView::bind()
{
    if (mBound) { return; }
    mBound = true;

    // the installed skins, for the skin choice
    {
        const std::string registry = gDirUtilp->getExpandedFilename(LL_PATH_SKINS, "skin_registry.xml");
        LLXMLNodePtr root;
        if (LLXMLNode::parseFile(registry, root, NULL) && root->hasName("skin_registry"))
        {
            for (LLXMLNode* node = root->getFirstChild(); node != NULL; node = node->getNextSibling())
            {
                std::string folder, name;
                if (!node->hasName("skin")) { continue; }
                node->getAttributeString("folder", folder);
                node->getAttributeString("name", name);
                if (folder.empty() || name.empty()) { continue; }
                if (LLFile::isdir(gDirUtilp->add(gDirUtilp->getExpandedFilename(LL_PATH_SKINS, ""), folder))) { mSkins.push_back({ name, folder }); }
            }
            std::sort(mSkins.begin(), mSkins.end());
        }
    }

    mItems.assign(kp::kItemCount, ItemState());
    mCardSection.assign(kp::kCardCount, 0);
    mCardGroup.assign(kp::kCardCount, 0);
    std::set<std::string> seen;
    for (S32 g = 0; g < kp::kGroupCount; ++g)
    {
        const kp::Group& gr = kp::kGroups[g];
        for (S32 s = gr.firstSection; s < gr.firstSection + gr.sectionCount; ++s)
        {
            const kp::Section& sec = kp::kSections[s];
            for (S32 c = sec.firstCard; c < sec.firstCard + sec.cardCount; ++c)
            {
                mCardSection[c] = s;
                mCardGroup[c] = g;
                const kp::Card& card = kp::kCards[c];
                for (S32 i = card.firstItem; i < card.firstItem + card.itemCount; ++i)
                {
                    ItemState& st = mItems[i];
                    st.group = g;
                    st.section = s;
                    st.card = c;
                    const kp::Item& it = kp::kItems[i];
                    if (it.kind == kp::K_ACTION) { continue; }
                    if (it.store == kp::S_GLOBAL) { st.ctl = gSavedSettings.getControl(it.key); }
                    else if (it.store == kp::S_ACCOUNT) { st.ctl = gSavedPerAccountSettings.getControl(it.key); }
#ifndef LL_DISCORD
                    // this build has no Discord support, so its settings do nothing and have no rows
                    if (!strcmp(it.key, "EnableDiscord") || !strncmp(it.key, "ShowDiscordActivity", 19)) { st.ctl = nullptr; }
#endif
                    st.first = seen.insert(it.key).second;
                    const bool exists = it.store == kp::S_COLOR || st.ctl != nullptr;
                    if (st.first && exists) { mUnique.push_back(i); }
                }
            }
        }
    }
    mGroupMod.assign(kp::kGroupCount, 0);
    mSectionMod.assign(kp::kSectionCount, 0);
    snapshot();
}

// the window remembers each setting as it is now, so a change can be undone
void KVPrefsView::snapshot()
{
    if (!mBound) { return; }
    for (S32 i : mUnique) { mItems[i].open = cur(i); }
}

LLSD KVPrefsView::cur(S32 i) const
{
    const kp::Item& it = kp::kItems[i];
    if (it.store == kp::S_COLOR) { return LLUIColorTable::instance().getColor(it.key).get().getValue(); }
    return mItems[i].ctl ? mItems[i].ctl->getValue() : LLSD();
}

// a row that depends on another setting is dimmed and does nothing while that one is off
bool KVPrefsView::usable(S32 i) const
{
    if (mForceOff) { return false; }
    if (kp::kItems[i].flags & (kp::kFlagInDevices | kp::kFlagOutDevices))
    {
        LLVoiceClient* vc = LLVoiceClient::getInstance();
        if (!vc || !vc->deviceSettingsAvailable()) { return false; }
    }
    const char* by = kp::kItems[i].enabledBy;
    if (!by || !*by) { return true; }
    LLControlVariable* c = gSavedSettings.getControl(by);
    if (!c) { c = gSavedPerAccountSettings.getControl(by); }
    return !c || c->getValue().asBoolean();
}

bool KVPrefsView::isMod(S32 i) const
{
    const kp::Item& it = kp::kItems[i];
    if (it.store != kp::S_COLOR && !mItems[i].ctl) { return false; }
    return !same(cur(i), mItems[i].open);
}

F64 KVPrefsView::quant(S32 i, F64 v) const
{
    const kp::Item& it = kp::kItems[i];
    const F64 step = std::pow(10.0, -(F64)it.decimals);
    v = std::round(v / step) * step;
    return std::clamp(v, (F64)itemMin(it), (F64)itemMax(it));
}

void KVPrefsView::write(S32 i, const LLSD& v, bool user)
{
    const kp::Item& it = kp::kItems[i];
    if (it.store == kp::S_COLOR)
    {
        LLUIColorTable::instance().setColor(it.key, LLColor4(v));
        return;
    }
    LLControlVariable* c = mItems[i].ctl;
    if (!c) { return; }
    if (!strcmp(it.key, "RenderQualityPerformance"))
    {
        // the quality level changes a whole bundle of graphics settings, which the classic window knows how to apply
        const S32 level = (S32)std::lround(numberOf(v));
        if (level != (S32)std::lround(numberOf(c->getValue())))
        {
            if (LLFloaterPreference* prefs = classic()) { prefs->onChangeQuality(LLSD((F64)level)); }
        }
        return;
    }
    c->set(coerce(c->type(), v));
    afterChange(i, user);
}

void KVPrefsView::revertItem(S32 i)
{
    write(i, mItems[i].open, false);
}

// every changed setting goes back to what it was; the quality level first, as it sets many others
void KVPrefsView::revertAll()
{
    if (LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>()) { fl->cancelPages(); }
    if (LLFloaterPreference* prefs = classic())
    {
        prefs->cancelLogPathChange();
        prefs->cancelAccountInfo();
    }
    for (S32 i : mUnique)
    {
        if (isMod(i) && !strcmp(kp::kItems[i].key, "RenderQualityPerformance")) { revertItem(i); }
    }
    for (S32 i : mUnique)
    {
        if (isMod(i)) { revertItem(i); }
    }
    toast(kvtr("Back to what you opened with"));
}

// the side effects a few settings have, as the classic window applied them
void KVPrefsView::afterChange(S32 i, bool user)
{
    const std::string key = kp::kItems[i].key;
    if (key == "PreferredMaturity")
    {
        if (LLFloaterPreference* prefs = classic()) { prefs->onChangeMaturity(); }
    }
    else if (key == "VoiceInputAudioDevice")
    {
        if (LLVoiceClient* vc = LLVoiceClient::getInstance()) { vc->setCaptureDevice(gSavedSettings.getString("VoiceInputAudioDevice")); }
    }
    else if (key == "VoiceOutputAudioDevice")
    {
        if (LLVoiceClient* vc = LLVoiceClient::getInstance()) { vc->setRenderDevice(gSavedSettings.getString("VoiceOutputAudioDevice")); }
    }
    // what the classic controls did when they were committed
    else if (key == "DoNotDisturbModeResponse")
    {
        // the message is localized only while the user has not changed it
        gSavedPerAccountSettings.setBOOL("DoNotDisturbResponseChanged", LLTrans::getString("DoNotDisturbModeResponseDefault") != gSavedPerAccountSettings.getString("DoNotDisturbModeResponse"));
    }
    else if (key == "IndirectMaxComplexity")
    {
        if (LLFloaterPreference* prefs = classic()) { prefs->updateMaxComplexity(); }
    }
    else if (key == "IndirectMaxNonImpostors")
    {
        if (LLFloaterPreference* prefs = classic()) { prefs->updateMaxNonImpostors(); }
    }
    else if (user && key == "ConnectionPortEnabled")
    {
        LLNotificationsUtil::add("ChangeConnectionPort");
    }
    else if (user && key == "AllowMultipleViewers" && mItems[i].ctl && mItems[i].ctl->getValue().asBoolean())
    {
        LLNotificationsUtil::add("AllowMultipleViewers");
    }
    else if (user && key == "VoiceCallsFriendsOnly" && mItems[i].ctl && mItems[i].ctl->getValue().asBoolean())
    {
        LLNotificationsUtil::add("FriendsAndGroupsOnly");
    }
    else if (user && key == "ShowFavoritesOnLogin" && mItems[i].ctl)
    {
        const bool show = mItems[i].ctl->getValue().asBoolean();
        LLFavoritesOrderStorage::instance().showFavoritesOnLoginChanged(show);
        if (show) { LLNotificationsUtil::add("FavoritesOnLogin"); }
    }
    else if (user)
    {
        // moving a volume slider takes the mute off that channel, as it did in the classic window
        static const std::map<std::string, const char*> kMute =
        {
            { "AudioLevelMaster", "MuteAudio" }, { "AudioLevelUI", "MuteUI" }, { "AudioLevelAmbient", "MuteAmbient" }, { "AudioLevelSFX", "MuteSounds" },
            { "AudioLevelMusic", "MuteMusic" }, { "AudioLevelMedia", "MuteMedia" }, { "AudioLevelVoice", "MuteVoice" }
        };
        const auto m = kMute.find(key);
        if (m != kMute.end()) { gSavedSettings.setBOOL(m->second, false); }
    }
    else if ((key == "Language" || key == "Use24HourClock") && user && !mLanguageNotified)
    {
        mLanguageNotified = true;
        LLNotificationsUtil::add("ChangeLanguage");
    }
}

void KVPrefsView::runAction(S32 i)
{
    const kp::Item& it = kp::kItems[i];
    switch (it.action)
    {
    case kp::A_FLOATER:
    {
        const std::string arg = it.arg;
        const size_t bar = arg.find('|');
        // these need an account, as they did in the classic window
        const std::string floater_name = bar == std::string::npos ? arg : arg.substr(0, bar);
        if ((floater_name == "perms_default" || floater_name == "save_pref_preset" || floater_name == "load_pref_preset" || floater_name == "delete_pref_preset" || floater_name == "avatar_render_settings")
            && LLStartUp::getStartupState() < STATE_STARTED)
        {
            toast(kvtr("Available once you are logged in"));
            break;
        }
        if (bar == std::string::npos) { LLFloaterReg::showInstance(arg); }
        else { LLFloaterReg::showInstance(arg.substr(0, bar), LLSD(arg.substr(bar + 1))); }
        break;
    }
    case kp::A_ENGINE:
        // a group number, or the name of a section to land on
        if (it.arg[0] >= '0' && it.arg[0] <= '9')
        {
            gSavedSettings.setS32("KVTweaksGroup", std::atoi(it.arg));
            LLFloaterReg::showInstance("prefs_kvtweaks");
        }
        else
        {
            LLFloaterKVTweaks::openAt(it.arg);
        }
        break;
    case kp::A_HWDEFAULTS:
        if (LLFloaterPreference* prefs = classic()) { prefs->setHardwareDefaults(); }
        break;
    case kp::A_AUTOADJUST:
        if (LLStartUp::getStartupState() < STATE_STARTED) { toast(kvtr("Available once you are logged in")); break; }
        LLFloaterReg::showInstance("performance");
        break;
    case kp::A_PAGE:
        if (LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>())
        {
            const S32 page = std::atoi(it.arg);
            if (page < kp::kGroupCount || fl->page(page - kp::kGroupCount)) { gSavedSettings.setS32("KVPrefsGroup", page); }
        }
        break;
    case kp::A_BLOCKLIST:
        if (!LLLoginInstance::getInstance()->authSuccess()) { toast(kvtr("Available once you are logged in")); break; }
        LLFloaterKVPeople::showTab("blocked_panel");
        break;
    case kp::A_CLEARCACHE:
        if (LLFloaterPreference* prefs = classic()) { prefs->onClickClearCache(); }
        break;
    case kp::A_MOVECACHE:
        if (LLFloaterPreference* prefs = classic()) { prefs->onClickSetCache(); }
        break;
    case kp::A_RESETCACHE:
        if (LLFloaterPreference* prefs = classic()) { prefs->onClickResetCache(); }
        break;
    case kp::A_CLEARWEB:
        if (LLFloaterPreference* prefs = classic()) { prefs->onClickBrowserClearCache(); }
        break;
    case kp::A_LOGFOLDER:
        if (LLFloaterPreference* prefs = classic()) { prefs->onClickLogPath(); }
        break;
    case kp::A_CLEARLOG:
        LLConversationLog::instance().onClearLog();
        break;
    case kp::A_DELTRANSCRIPTS:
        if (LLFloaterPreference* prefs = classic()) { prefs->onDeleteTranscripts(); }
        break;
    default:
        break;
    }
}

S32 KVPrefsView::choiceCountOf(S32 i) const
{
    const kp::Item& it = kp::kItems[i];
    if (it.flags & kp::kFlagInDevices) { return (S32)mInDevices.size(); }
    if (it.flags & kp::kFlagOutDevices) { return (S32)mOutDevices.size(); }
    return (it.flags & kp::kFlagSkins) ? (S32)mSkins.size() : it.choiceCount;
}

std::string KVPrefsView::choiceLabelAt(S32 i, S32 k) const
{
    const kp::Item& it = kp::kItems[i];
    if (it.flags & kp::kFlagInDevices) { return mInDevices[k].first; }
    if (it.flags & kp::kFlagOutDevices) { return mOutDevices[k].first; }
    return (it.flags & kp::kFlagSkins) ? mSkins[k].first : std::string(kvtr(kp::kChoices[it.choiceFirst + k].label));
}

std::string KVPrefsView::choiceValueAt(S32 i, S32 k) const
{
    const kp::Item& it = kp::kItems[i];
    if (it.flags & kp::kFlagInDevices) { return mInDevices[k].second; }
    if (it.flags & kp::kFlagOutDevices) { return mOutDevices[k].second; }
    return (it.flags & kp::kFlagSkins) ? mSkins[k].second : std::string(kp::kChoices[it.choiceFirst + k].value);
}

// content a choice stands for can be out of reach for the account (Moderate and Adult)
bool KVPrefsView::choiceEnabled(S32 i, S32 k) const
{
    if (strcmp(kp::kItems[i].key, "PreferredMaturity")) { return true; }
    const std::string v = choiceValueAt(i, k);
    if (v == "21") { return gAgent.canAccessMature(); }
    if (v == "42") { return gAgent.canAccessAdult(); }
    return true;
}

S32 KVPrefsView::currentChoice(S32 i) const
{
    const std::string now = canon(cur(i));
    for (S32 k = 0; k < choiceCountOf(i); ++k)
    {
        if (choiceValueAt(i, k) == now) { return k; }
    }
    return -1;
}

std::string KVPrefsView::choiceText(S32 i) const
{
    const S32 k = currentChoice(i);
    if (k < 0 && (kp::kItems[i].flags & (kp::kFlagInDevices | kp::kFlagOutDevices))) { return kvtr("Not loaded yet"); }
    return k >= 0 ? choiceLabelAt(i, k) : std::string("?");
}

// +--------------------------------------------------------------------------+
// | PIECES                                                                   |
// +--------------------------------------------------------------------------+

void KVPrefsView::addHit(const LLRect& r, S32 kind, S32 a, S32 b)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    (kind <= H_DONE ? mChromeHits : mHits).push_back(h);
}

// idle_tint keeps the tint on the border and text while the chip is off, for a button that should always stand out
void KVPrefsView::chip(const LLRect& r, const std::string& label, bool on, bool hover, const LLColor4& tint, TextList& text, bool idle_tint)
{
    dx_rect_2d(r, on ? withAlpha(tint, 0.30f) : (hover ? withAlpha(tint, 0.22f) : (idle_tint ? withAlpha(tint, 0.08f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, on || hover ? withAlpha(tint, 0.85f) : (idle_tint ? withAlpha(tint, 0.55f) : LLColor4(1.f, 1.f, 1.f, 0.14f)), false);
    addText(text, label, LLFontDX::getFontSansSerifSmall(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2,
        on || hover ? kText : (idle_tint ? mix(tint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : kDim), LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// a small counter-clockwise arrow: "back to what it was"
void KVPrefsView::resetIcon(S32 cx, S32 cy, bool hover)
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

// the dot that says "changed" and the arrow that takes the row back
void KVPrefsView::marks(S32 i, S32 x0, S32 midY, S32 icon_x)
{
    if (!isMod(i)) { return; }
    fillCircle((F32)x0 + 3.f, (F32)midY, 2.8f, kWarn);
    const LLRect ir(icon_x - 8, midY + 8, icon_x + 8, midY - 8);
    resetIcon(icon_x, midY, over(ir));
    addHit(ir, H_RESET, i);
}

void KVPrefsView::drawTrack(const LLRect& hit, S32 cy, F64 frac, F64 dfrac, bool on)
{
    const S32 L = hit.mLeft + 5;
    const S32 Rr = hit.mRight - 5;
    const S32 kx = L + (S32)(frac * (F64)(Rr - L));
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

// opaque track, so the end caps and the bar do not blend where they overlap; a rim and a shadow keep it crisp
void KVPrefsView::drawSwitch(S32 right, S32 midY, bool state, bool on)
{
    const S32 w = 34;
    const S32 L = right - w;
    const S32 r = 8;
    const LLColor4 track = on ? (state ? mix(kGlass, mA, 0.80f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.17f))
                              : (state ? mix(kGlass, mA, 0.32f) : mix(kGlass, LLColor4(1.f, 1.f, 1.f, 1.f), 0.08f));
    const LLColor4 rim = state ? mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f) : mix(track, LLColor4(1.f, 1.f, 1.f, 1.f), 0.22f);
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

static std::vector<std::string> wrapWords(const LLFontDX* font, const std::string& text, S32 max_w)
{
    return kvui::wrapUtf8(font, text, max_w);
}

S32 KVPrefsView::rowItem(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    switch (kp::kItems[i].kind)
    {
    case kp::K_CHECK: return rowCheck(i, x0, x1, y, paint, compact);
    case kp::K_RANGE: return rowRange(i, x0, x1, y, paint, compact);
    case kp::K_SELECT: return rowSelect(i, x0, x1, y, paint, compact);
    case kp::K_SEG: return rowSeg(i, x0, x1, y, paint, compact);
    case kp::K_TEXT: return rowText(i, x0, x1, y, paint, compact);
    case kp::K_COLOR: return rowColor(i, x0, x1, y, paint);
    default: return 0;
    }
}

// a number: its name, the value in a box you can click to type in, and a slider with a tick where it was when you opened
S32 KVPrefsView::rowRange(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    const kp::Item& it = kp::kItems[i];
    const S32 lh = mLh;
    const S32 h = compact ? lh + 8 : lh + 26;
    if (!paint) { return h; }

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const bool mod = isMod(i);
    const F64 v = num(i);
    const F64 span = std::max(1e-9, (F64)itemMax(it) - (F64)itemMin(it));
    const F64 frac = std::clamp((v - itemMin(it)) / span, 0.0, 1.0);
    const F64 dfrac = std::clamp((numberOf(mItems[i].open) - itemMin(it)) / span, 0.0, 1.0);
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
    addText(mText, fitText(sm, kvtr(it.label), label_right - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    if (mEditItem != i)
    {
        dx_rect_2d(pill, over(pill) && on ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.06f), true);
        addText(mText, llformat("%.*f", (S32)it.decimals, v), sm, pill.mRight - 6, midY, dimmed(mod ? kWarn : kText, on), LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    drawTrack(track, cy, frac, dfrac, on);
    if (on)
    {
        addHit(track, H_SLIDER, i);
        addHit(pill, H_VALUE, i);
    }
    marks(i, x0, midY, icon_x);
    return h;
}

S32 KVPrefsView::rowCheck(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    const S32 h = compact ? mLh + 6 : mLh + 10;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const S32 midY = y - h / 2;
    const bool state = num(i) > 0.5;
    const S32 icon_x = x1 - 32 - 14;
    const LLRect row(x0, y, x1, y - h);
    addHit(row, H_TIP, i);
    if (on) { addHit(row, H_TOGGLE, i); }
    if (over(row) && on) { dx_rect_2d(LLRect(x0, y - 1, x1, y - h + 1), LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
    addText(mText, fitText(sm, kvtr(kp::kItems[i].label), icon_x - 12 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    drawSwitch(x1, midY, state, on);
    marks(i, x0, midY, icon_x);
    return h;
}

S32 KVPrefsView::rowSelect(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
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
    addText(mText, fitText(sm, kvtr(kp::kItems[i].label), icon_x - 12 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_rect_2d(box, over(box) && on ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.07f), true);
    dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
    addText(mText, fitText(sm, choiceText(i), bw - 26), sm, box.mLeft + 8, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_triangle_2d(box.mRight - 15, midY + 2, box.mRight - 7, midY + 2, box.mRight - 11, midY - 3, dimmed(kDim, on), true);
    if (on) { addHit(box, H_SELECT, i); }
    marks(i, x0, midY, icon_x);
    return h;
}

// a few choices side by side; they sit on the label's line when there is room, otherwise under it
S32 KVPrefsView::rowSeg(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 n = choiceCountOf(i);
    S32 seg_w = 0;
    for (S32 k = 0; k < n; ++k) { seg_w += sm->getWidth(choiceLabelAt(i, k)) + 18; }
    const S32 label_w = sm->getWidth(kvtr(kp::kItems[i].label));
    const bool inline_seg = label_w + seg_w + 70 <= x1 - x0;
    const S32 line_h = compact ? mLh + 6 : mLh + 10;
    // choices too wide for the card for one line stack under the label, one to a line
    const S32 seg_h = mLh + 6;
    const bool stacked = !inline_seg && seg_w > x1 - (x0 + 14);
    const S32 h = inline_seg ? line_h : (stacked ? line_h / 2 + mLh + 8 + (n - 1) * (seg_h + 2) + seg_h / 2 + 4 : line_h + mLh + 8);
    if (!paint) { return h; }
    const bool on = usable(i);
    const S32 midY = y - line_h / 2;
    const S32 sx0 = inline_seg ? x1 - seg_w : x0 + 14;
    const S32 sy = inline_seg ? midY : midY - (mLh + 8);
    const S32 icon_x = inline_seg ? sx0 - 14 : x1 - 10;
    addHit(LLRect(x0, y, inline_seg ? icon_x - 8 : x1, y - line_h), H_TIP, i);
    addText(mText, fitText(sm, kvtr(kp::kItems[i].label), icon_x - 12 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    const S32 now = currentChoice(i);
    S32 sx = sx0;
    S32 sy_k = sy;
    for (S32 k = 0; k < n; ++k)
    {
        const std::string label = choiceLabelAt(i, k);
        const S32 w = stacked ? x1 - (x0 + 14) : sm->getWidth(label) + 18;
        const LLRect r(sx, sy_k + seg_h / 2, sx + w, sy_k - seg_h / 2);
        const bool ok = on && choiceEnabled(i, k);
        const bool sel = k == now;
        dx_rect_2d(r, sel ? dimmed(withAlpha(mA, 0.32f), ok) : (over(r) && ok ? withAlpha(mA, 0.18f) : dimmed(LLColor4(1.f, 1.f, 1.f, 0.05f), ok)), true);
        dx_rect_2d(r, sel ? dimmed(withAlpha(mA, 0.85f), ok) : dimmed(LLColor4(1.f, 1.f, 1.f, 0.16f), ok), false);
        if (stacked) { addText(mText, fitText(sm, label, w - 16), sm, r.mLeft + 8, (r.mTop + r.mBottom) / 2, dimmed(sel || over(r) ? kText : kDim, ok), LLFontDX::LEFT, LLFontDX::VCENTER); }
        else { addText(mText, label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, dimmed(sel || over(r) ? kText : kDim, ok), LLFontDX::HCENTER, LLFontDX::VCENTER); }
        if (ok) { addHit(r, H_SEG, i, k); }
        if (stacked) { sy_k -= seg_h + 2; }
        else { sx += w; }
    }
    marks(i, x0, midY, icon_x);
    return h;
}

// a line of text in a box: click it to type, unless it is only shown
S32 KVPrefsView::rowText(S32 i, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    const kp::Item& it = kp::kItems[i];
    const S32 h = mLh + 8 + mLh + 12;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool on = usable(i);
    const bool readonly = (it.flags & kp::kFlagReadOnly) != 0;
    const S32 midY = y - (mLh + 8) / 2;
    const LLRect box(x0 + 14, y - (mLh + 8), x1, y - (mLh + 8) - (mLh + 8));
    addHit(LLRect(x0, y, x1 - 24, y - mLh - 8), H_TIP, i);
    addText(mText, fitText(sm, kvtr(it.label), x1 - 24 - (x0 + 14)), sm, x0 + 14, midY, dimmed(kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    dx_rect_2d(box, readonly ? LLColor4(1.f, 1.f, 1.f, 0.03f) : (over(box) && on ? withAlpha(mA, 0.16f) : LLColor4(1.f, 1.f, 1.f, 0.06f)), true);
    dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.12f), false);
    if (mEditItem != i)
    {
        // the cache location is shown in full, as the classic window did
        const std::string shown = !strcmp(it.key, "CacheLocationTopFolder") ? gDirUtilp->getExpandedFilename(LL_PATH_CACHE, "") : cur(i).asString();
        addText(mText, fitText(sm, shown, box.getWidth() - 14), sm, box.mLeft + 7, (box.mTop + box.mBottom) / 2, dimmed(readonly ? kDim : kText, on), LLFontDX::LEFT, LLFontDX::VCENTER);
    }
    if (on && !readonly) { addHit(box, H_TEXT, i); }
    marks(i, x0, midY, x1 - 10);
    return h;
}

// a colour: its name and a swatch; a click opens the colour picker
S32 KVPrefsView::rowColor(S32 i, S32 x0, S32 x1, S32 y, bool paint)
{
    const S32 h = mLh + 8;
    if (!paint) { return h; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 midY = y - h / 2;
    const LLRect sw(x0 + 14, midY + 8, x0 + 40, midY - 8);
    const LLRect row(x0, y, x1, y - h);
    addHit(row, H_TIP, i);
    addHit(row, H_COLOR, i);
    if (over(row)) { dx_rect_2d(LLRect(x0, y - 1, x1, y - h + 1), LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
    const LLColor4 c(cur(i));
    dx_rect_2d(sw, LLColor4(c.mV[0], c.mV[1], c.mV[2], 1.f), true);
    dx_rect_2d(sw, LLColor4(1.f, 1.f, 1.f, 0.35f), false);
    addText(mText, fitText(sm, kvtr(kp::kItems[i].label), x1 - 26 - (x0 + 50)), sm, x0 + 50, midY, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    marks(i, x0, midY, x1 - 10);
    return h;
}

// buttons flow left to right and wrap at the card's edge
S32 KVPrefsView::flowActions(const std::vector<S32>& acts, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 ch = mLh + 10;
    S32 x = x0;
    S32 ty = y - 4;
    for (S32 i : acts)
    {
        const kp::Item& it = kp::kItems[i];
        const S32 w = std::min(x1 - x0, sm->getWidth(kvtr(it.label)) + 24);
        if (x > x0 && x + w > x1)
        {
            x = x0;
            ty -= ch + 6;
        }
        if (paint)
        {
            const LLRect r(x, ty, x + w, ty - ch);
            chip(r, kvtr(it.label), false, over(r), mA, mText);
            addHit(r, H_ACTION, i);
        }
        x += w + 6;
    }
    return (y - ty) + ch + 4;
}

// the rows of a card in order, then its buttons; a card of colours lays them out in columns
S32 KVPrefsView::rowList(const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint, bool compact)
{
    S32 ty = y;
    std::vector<S32> acts;
    bool all_color = !items.empty();
    for (S32 i : items) { if (kp::kItems[i].kind != kp::K_COLOR) { all_color = false; } }
    if (all_color)
    {
        const S32 cols = std::clamp((x1 - x0) / 220, 1, 3);
        const S32 cw = (x1 - x0 - (cols - 1) * 14) / cols;
        S32 col = 0;
        S32 row_y = y;
        for (S32 i : items)
        {
            const S32 cx0 = x0 + col * (cw + 14);
            const S32 h = rowColor(i, cx0, cx0 + cw, row_y, paint);
            if (++col >= cols) { col = 0; row_y -= h; }
        }
        if (col > 0) { row_y -= mLh + 8; }
        return y - row_y;
    }
    for (S32 i : items)
    {
        if (kp::kItems[i].kind == kp::K_ACTION) { acts.push_back(i); continue; }
        const S32 h = rowItem(i, x0, x1, ty, paint, compact);
        if (paint) { dx_line_2d(x0, ty - h, x1, ty - h, LLColor4(1.f, 1.f, 1.f, 0.045f)); }
        ty -= h;
    }
    if (!acts.empty()) { ty -= flowActions(acts, x0, x1, ty, paint); }
    return y - ty;
}

// +--------------------------------------------------------------------------+
// | WIDGETS                                                                  |
// +--------------------------------------------------------------------------+

// a volume fader: the track, the fill, a knob, and the percentage under it
S32 KVPrefsView::drawFader(S32 i, S32 cx, S32 top, S32 h, bool on, bool paint)
{
    const kp::Item& it = kp::kItems[i];
    const S32 total = h + mLh + 4;
    if (!paint) { return total; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const F64 v = num(i);
    const F64 span = std::max(1e-9, (F64)itemMax(it) - (F64)itemMin(it));
    const F64 frac = std::clamp((v - itemMin(it)) / span, 0.0, 1.0);
    const S32 vy = top - h + (S32)((F64)h * frac);
    dx_rect_2d(LLRect(cx - 2, top, cx + 2, top - h), dimmed(LLColor4(1.f, 1.f, 1.f, 0.12f), on), true);
    if (frac > 0.0)
    {
        const LLColor4 a = dimmed(mA, on);
        const LLColor4 b = dimmed(mB, on);
        gDX.begin(LLRender::TRIANGLE_STRIP);
        gDX.color4fv(b.mV); gDX.vertex2f((F32)cx - 2.f, (F32)vy); gDX.vertex2f((F32)cx + 2.f, (F32)vy);
        gDX.color4fv(a.mV); gDX.vertex2f((F32)cx - 2.f, (F32)(top - h)); gDX.vertex2f((F32)cx + 2.f, (F32)(top - h));
        gDX.end();
    }
    const LLRect knob(cx - 9, vy + 4, cx + 9, vy - 4);
    fillChamfer(knob, 2, dimmed(LLColor4(1.f, 1.f, 1.f, 1.f), on), dimmed(LLColor4(0.78f, 0.84f, 0.92f, 1.f), on));
    outlineChamfer(knob, 2, dimmed(withAlpha(mA, 0.9f), on));
    addText(mText, llformat("%.0f%%", v * 100.0), sm, cx, top - h - 4, dimmed(isMod(i) ? kWarn : kDim, on), LLFontDX::HCENTER);
    if (on)
    {
        addHit(LLRect(cx - 11, top + 4, cx + 11, top - h - 4), H_VBAND, i);
        addHit(LLRect(cx - 14, top + 4, cx + 14, top - total), H_TIP, i);
    }
    return total;
}

// the quality level: a slider that says what it does, with the preset buttons above it
S32 KVPrefsView::widgetQuality(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 first = c.firstItem;
    std::vector<S32> acts;
    for (S32 k = 1; k < c.itemCount; ++k) { acts.push_back(first + k); }
    S32 ty = y;
    ty -= flowActions(acts, x0, x1, ty, paint);
    ty -= 4;
    const S32 q = std::clamp((S32)std::lround(num(first)), 0, 6);
    const S32 midY = ty - (mLh + 8) / 2;
    if (paint)
    {
        addText(mText, kvtr(kp::kItems[first].label), sm, x0 + 14, midY, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(mText, kvtr(kQualityNames[q]), bold, x1 - 6, midY, isMod(first) ? kWarn : mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.35f), LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
    ty -= mLh + 8;
    const S32 cy = ty - 9;
    const LLRect track(x0 + 14, cy + 9, x1, cy - 9);
    if (paint)
    {
        drawTrack(track, cy, (F64)q / 6.0, numberOf(mItems[first].open) / 6.0, true);
        for (S32 k = 0; k <= 6; ++k)
        {
            const S32 tx = track.mLeft + 5 + (track.getWidth() - 10) * k / 6;
            dx_line_2d(tx, cy + 7, tx, cy + 10, withAlpha(kMute, 0.8f));
        }
        addHit(track, H_SLIDER, first);
    }
    ty -= 18;
    if (paint)
    {
        addText(mText, kvtr("Fastest"), sm, track.mLeft + 5, ty, kMute, LLFontDX::LEFT);
        addText(mText, kvtr("Balanced"), sm, (track.mLeft + track.mRight) / 2, ty, kMute, LLFontDX::HCENTER);
        addText(mText, kvtr("Best"), sm, track.mRight - 5, ty, kMute, LLFontDX::RIGHT);
    }
    ty -= mLh + 4;
    if (paint)
    {
        static const char* const kShadows[3] = { KVTR_NOOP("no shadows"), KVTR_NOOP("shadows from the sun and moon"), KVTR_NOOP("shadows from every light") };
        const S32 shadow = std::clamp(gSavedSettings.getS32("RenderShadowDetail"), 0, 2);
        const std::string summary = kvtrf("Draw distance [DISTANCE] m, [SHADOWS], up to [LIGHTS] lights.", { { "[DISTANCE]", llformat("%.0f", gSavedSettings.getF32("RenderFarClip")) }, { "[SHADOWS]", kvtr(kShadows[shadow]) }, { "[LIGHTS]", llformat("%d", gSavedSettings.getS32("RenderLocalLightCount")) } });
        addText(mText, fitText(sm, summary, x1 - x0 - 14), sm, x0 + 14, ty, kDim);
    }
    ty -= mLh + 6;
    return y - ty;
}

// the volume mixer: a fader and a mute button for each of seven channels, and the on switches for music, media and voice
S32 KVPrefsView::widgetMixer(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 first = c.firstItem;
    const S32 cw = std::max(1, (x1 - x0) / 7);
    S32 ty = y;
    S32 strip_h = 0;
    for (S32 s = 0; s < 7; ++s)
    {
        const S32 cx = x0 + s * cw + cw / 2;
        const S32 mute_i = first + 7 + s;
        const bool muted = num(mute_i) > 0.5;
        S32 yy = ty;
        if (paint) { addText(mText, fitText(sm, kvtr(kp::kItems[first + s].label), cw - 4), sm, cx, yy - 2, muted ? kMute : kDim, LLFontDX::HCENTER); }
        yy -= mLh + 8;
        yy -= drawFader(first + s, cx, yy, 96, !muted, paint) + 6;
        if (paint)
        {
            const LLRect mr(cx - 22, yy, cx + 22, yy - (mLh + 6));
            chip(mr, kvtr("Mute"), muted, over(mr), kCrit, mText);
            addHit(mr, H_TOGGLE, mute_i);
        }
        yy -= mLh + 10;
        if (s >= 4)
        {
            const S32 en_i = first + 14 + (s - 4);
            if (paint)
            {
                const bool state = num(en_i) > 0.5;
                const LLRect er(cx - 19, yy + 2, cx + 19, yy - 18);
                if (over(er)) { dx_rect_2d(er, LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
                drawSwitch(cx + 17, yy - 8, state, true);
                addHit(er, H_TOGGLE, en_i);
            }
            yy -= 22;
        }
        strip_h = std::max(strip_h, ty - yy);
    }
    ty -= strip_h + 4;
    if (paint) { addText(mText, kvtr("The switches under Music, Media and Voice turn each one on or off."), sm, x0 + 14, ty, kMute); }
    ty -= mLh + 8;
    ty -= rowCheck(first + 17, x0, x1, ty, paint, mCompact);
    return y - ty;
}

// the chat notification grid: how each kind of message tells you, and whether it also makes a sound
S32 KVPrefsView::widgetMatrix(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    static const char* const kNames[6] = { KVTR_NOOP("Friend IMs"), KVTR_NOOP("Non-friend IMs"), KVTR_NOOP("Conference IMs"), KVTR_NOOP("Group chat"), KVTR_NOOP("Nearby chat"), KVTR_NOOP("Object IMs") };
    const S32 first = c.firstItem;
    const S32 row_h = mLh + 12;
    const S32 sel_x0 = x0 + (x1 - x0) * 40 / 100;
    const S32 sel_x1 = x1 - 56;
    S32 ty = y;
    if (paint)
    {
        addText(mText, kvtr("TELL ME WITH"), sm, sel_x0, ty - 2, kMute);
        addText(mText, kvtr("SOUND"), sm, x1 - 2, ty - 2, kMute, LLFontDX::RIGHT);
    }
    ty -= mLh + 8;
    for (S32 r = 0; r < 6; ++r)
    {
        const S32 sel_i = first + r;
        const S32 snd_i = first + 6 + r;
        const S32 midY = ty - row_h / 2;
        if (paint)
        {
            const bool mod = isMod(sel_i) || isMod(snd_i);
            if (mod) { fillCircle((F32)x0 + 3.f, (F32)midY, 2.8f, kWarn); }
            addText(mText, kvtr(kNames[r]), sm, x0 + 14, midY, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            const LLRect box(sel_x0, midY + (mLh + 6) / 2, sel_x1, midY - (mLh + 6) / 2);
            dx_rect_2d(box, over(box) ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.07f), true);
            dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.14f), false);
            addText(mText, fitText(sm, choiceText(sel_i), box.getWidth() - 26), sm, box.mLeft + 8, midY, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            dx_triangle_2d(box.mRight - 15, midY + 2, box.mRight - 7, midY + 2, box.mRight - 11, midY - 3, kDim, true);
            addHit(box, H_SELECT, sel_i);
            drawSwitch(x1, midY, num(snd_i) > 0.5, true);
            addHit(LLRect(x1 - 38, midY + 10, x1 + 2, midY - 10), H_TOGGLE, snd_i);
        }
        ty -= row_h;
    }
    return y - ty;
}

// an effect: its name with a switch, and its settings, which show only while it is on
S32 KVPrefsView::widgetFx(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 first = c.firstItem;
    const S32 h = mLh + 14;
    const bool state = num(first) > 0.5;
    S32 ty = y;
    if (paint)
    {
        const S32 midY = y - h / 2;
        const LLRect row(x0, y, x1, y - h);
        addHit(row, H_TOGGLE, first);
        addHit(row, H_TIP, first);
        addText(mText, fitText(bold, kvtr(c.title), x1 - 70 - (x0 + 14)), bold, x0 + 14, midY, state ? mix(mTint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f) : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        drawSwitch(x1, midY, state, true);
        marks(first, x0, midY, x1 - 32 - 14);
    }
    ty -= h;
    if (state)
    {
        for (S32 k = 1; k < c.itemCount; ++k)
        {
            const S32 i = first + k;
            if (!mItems[i].ctl) { continue; }
            const S32 rh = rowItem(i, x0, x1, ty, paint, mCompact);
            ty -= rh;
        }
    }
    return y - ty;
}

// a short text and buttons that lead to another part of the viewer
S32 KVPrefsView::widgetBridge(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 ty = y;
    const std::vector<std::string> lines = wrapWords(sm, kvtr(c.text), x1 - x0 - 6);
    for (const std::string& l : lines)
    {
        if (paint) { addText(mText, l, sm, x0 + 2, ty - 1, kDim); }
        ty -= mLh + 2;
    }
    ty -= 4;
    std::vector<S32> acts;
    for (S32 k = 0; k < c.itemCount; ++k) { acts.push_back(c.firstItem + k); }
    ty -= flowActions(acts, x0, x1, ty, paint);
    return y - ty;
}

// reads the devices the voice client found; a saved device that is not among them goes back to Default
void KVPrefsView::updateDeviceLists()
{
    LLVoiceClient* vc = LLVoiceClient::getInstance();
    if (!vc || !vc->deviceSettingsAvailable()) { return; }
    if (!mInDevices.empty() && !mOutDevices.empty() && !vc->deviceSettingsUpdated()) { return; }
    static const std::map<std::string, std::string> kNames =
    {
        { "Default", KVTR_NOOP("Default") }, { "No Device", KVTR_NOOP("No device") }, { "Default System Device", KVTR_NOOP("Default system device") }
    };
    auto label = [&](const std::string& n) { const auto it = kNames.find(n); return it != kNames.end() ? kvtr(it->second.c_str()) : n; };
    auto fill = [&](std::vector<std::pair<std::string, std::string>>& out, const LLVoiceDeviceList& devices, const char* setting)
    {
        if (devices.empty()) { return; }
        out.clear();
        out.push_back({ label("Default"), "Default" });
        for (const auto& d : devices) { out.push_back({ label(d.display_name), d.full_name }); }
        const std::string now = gSavedSettings.getString(setting);
        bool found = false;
        for (const auto& e : out) { if (e.second == now) { found = true; } }
        if (!found) { gSavedSettings.setString(setting, "Default"); }
    };
    fill(mInDevices, vc->getCaptureDevices(), "VoiceInputAudioDevice");
    fill(mOutDevices, vc->getRenderDevices(), "VoiceOutputAudioDevice");
}

void KVPrefsView::stopTuning()
{
    if (!mVoiceTuning) { return; }
    mVoiceTuning = false;
    if (LLVoiceClient* vc = LLVoiceClient::getInstance()) { vc->tuningStop(); }
}

// the two device lists and the microphone level as rows, then the live level and what the test is doing
S32 KVPrefsView::widgetVoiceDev(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLVoiceClient* vc = LLVoiceClient::getInstance();
    const bool voice_on = gSavedSettings.getBOOL("EnableVoiceChat");
    if (paint && vc)
    {
        // the microphone test runs only while this card is on screen
        mVoiceSeen = LLFrameTimer::getFrameCount();
        if (voice_on && !mVoiceTuning)
        {
            vc->refreshDeviceLists();
            vc->tuningStart();
            mVoiceTuning = true;
        }
        if (mVoiceTuning) { vc->tuningSetMicVolume((F32)gSavedSettings.getF32("AudioLevelMic")); }
        updateDeviceLists();
    }
    S32 ty = y;
    for (S32 k = 0; k < c.itemCount; ++k)
    {
        const S32 h = rowItem(c.firstItem + k, x0, x1, ty, paint, mCompact);
        if (paint) { dx_line_2d(x0, ty - h, x1, ty - h, LLColor4(1.f, 1.f, 1.f, 0.045f)); }
        ty -= h;
    }
    ty -= 6;
    const S32 seg_h = mLh;
    if (paint)
    {
        constexpr S32 kSegs = 24;
        const S32 mx0 = x0 + 14;
        const S32 gap = 2;
        const S32 seg_w = std::max(2, ((x1 - mx0) - (kSegs - 1) * gap) / kSegs);
        const bool live = mVoiceTuning && vc && vc->inTuningMode();
        const F32 power = live ? std::clamp(vc->tuningGetEnergy() / LLVoiceClient::OVERDRIVEN_POWER_LEVEL, 0.f, 1.f) : 0.f;
        const S32 lit = (S32)std::lround(power * kSegs);
        for (S32 k = 0; k < kSegs; ++k)
        {
            const LLColor4 on = k > 20 ? kCrit : (k > 15 ? kWarn : kGood);
            const LLRect r(mx0 + k * (seg_w + gap), ty, mx0 + k * (seg_w + gap) + seg_w, ty - seg_h);
            dx_rect_2d(r, k < lit ? on : LLColor4(1.f, 1.f, 1.f, 0.08f), true);
        }
    }
    ty -= seg_h + 6;
    if (paint)
    {
        const std::string state = !voice_on ? kvtr("Voice chat is off") : (mVoiceTuning && vc && vc->inTuningMode() ? "Listening. Speak to see the level move." : "Waiting for the microphone...");
        addText(mText, state, sm, x0 + 14, ty - mLh / 2, !voice_on ? kMute : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (!voice_on)
        {
            const std::string label = kvtr("Turn on voice chat");
            const S32 w = sm->getWidth(label) + 24;
            const LLRect r(x1 - w, ty + 2, x1, ty - mLh - 6);
            chip(r, label, false, over(r), mA, mText);
            addHit(r, H_VOICEON);
        }
    }
    ty -= mLh + 8;
    return y - ty;
}

// what a click and a double click on the ground do: they are key bindings, shown here as two plain choices
S32 KVPrefsView::widgetClicks(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    static const struct { const char* label; S32 count; const char* choices[3]; } kRows[2] =
    {
        { "Click on the ground", 2, { "Nothing", "Walk to", "" } },
        { "Double click on the ground", 3, { "Nothing", "Walk to", "Teleport to" } }
    };
    LLFloaterPreference* prefs = classic();
    if (paint && prefs && LLTimer::getElapsedSeconds() - mClickReadAt > 0.5)
    {
        prefs->getClickActions(mClickAction[0], mClickAction[1]);
        mClickReadAt = LLTimer::getElapsedSeconds();
    }
    const S32 row_h = 2 * mLh + 18;
    S32 ty = y;
    for (S32 k = 0; k < 2; ++k)
    {
        if (paint)
        {
            addText(mText, kvtr(kRows[k].label), sm, x0 + 14, ty - 4 - mLh / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            S32 sx = x0 + 14;
            const S32 cy = ty - 8 - mLh - (mLh + 6) / 2;
            for (S32 v = 0; v < kRows[k].count; ++v)
            {
                const S32 w = sm->getWidth(kRows[k].choices[v]) + 22;
                const LLRect r(sx, cy + (mLh + 6) / 2, sx + w, cy - (mLh + 6) / 2);
                const bool sel = mClickAction[k] == v;
                dx_rect_2d(r, sel ? withAlpha(mA, 0.32f) : (over(r) ? withAlpha(mA, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
                dx_rect_2d(r, sel ? withAlpha(mA, 0.85f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
                addText(mText, kRows[k].choices[v], sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, sel || over(r) ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
                addHit(r, H_CLICK, k, v);
                sx += w;
            }
            dx_line_2d(x0, ty - row_h, x1, ty - row_h, LLColor4(1.f, 1.f, 1.f, 0.045f));
        }
        ty -= row_h;
    }
    ty -= 2;
    if (paint) { addText(mText, kvtr("These are key bindings. The Keyboard page shows them all."), sm, x0 + 14, ty - mLh / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER); }
    ty -= mLh + 6;
    return y - ty;
}

// the account's online status and search visibility: two switches that the grid is told about on Done
S32 KVPrefsView::widgetAccount(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFloaterPreference* prefs = classic();
    const bool started = LLStartUp::getStartupState() >= STATE_STARTED;
    static const struct { const char* label; const char* hint; } kRows[2] =
    {
        { "Only friends and groups know I am online", "Everyone else sees you as offline" },
        { "Show my profile in search results", "People can find you in Search" }
    };
    const S32 row_h = 2 * mLh + 14;
    const bool editable[2] = { prefs && started && prefs->hideOnlineEditable(), prefs && started && prefs->searchEditable() };
    S32 ty = y;
    for (S32 k = 0; k < 2; ++k)
    {
        if (paint)
        {
            const bool ok = editable[k];
            const bool state = prefs && (k == 0 ? prefs->hideOnlineStatus() : prefs->allowSearchPublish());
            const LLRect row(x0, ty, x1, ty - row_h);
            const S32 mid = ty - row_h / 2;
            if (ok && over(row)) { dx_rect_2d(LLRect(x0, ty - 1, x1, ty - row_h + 1), LLColor4(1.f, 1.f, 1.f, 0.035f), true); }
            addText(mText, fitText(sm, kvtr(kRows[k].label), x1 - x0 - 80), sm, x0 + 14, ty - 7 - mLh / 2, dimmed(kText, ok), LLFontDX::LEFT, LLFontDX::VCENTER);
            addText(mText, fitText(sm, kRows[k].hint, x1 - x0 - 80), sm, x0 + 14, ty - 9 - mLh - mLh / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
            kvui::drawSwitch(x1 - 10, mid, state, kBar, dimmed(mA, ok));
            if (ok) { addHit(row, H_ACCT, k); }
            dx_line_2d(x0, ty - row_h, x1, ty - row_h, LLColor4(1.f, 1.f, 1.f, 0.045f));
        }
        ty -= row_h;
    }
    ty -= 4;
    if (paint)
    {
        const std::string state = !started ? kvtr("Available once you are logged in.") : ((editable[0] && editable[1]) ? kvtr("Up to date with your account.") : kvtr("Waiting for your account details..."));
        addText(mText, state, sm, x0 + 14, ty - mLh / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
    }
    ty -= mLh + 8;
    return y - ty;
}

// the inventory folders uploads go to; they are changed in the inventory, so they are only shown here
S32 KVPrefsView::widgetFolders(const kp::Card& c, S32 x0, S32 x1, S32 y, bool paint)
{
    static const struct { const char* label; LLFolderType::EType type; } kFolders[] =
    {
        { KVTR_NOOP("Images"), LLFolderType::FT_TEXTURE }, { KVTR_NOOP("Sounds"), LLFolderType::FT_SOUND }, { KVTR_NOOP("Animations"), LLFolderType::FT_ANIMATION },
        { KVTR_NOOP("Models"), LLFolderType::FT_OBJECT }, { KVTR_NOOP("PBR materials"), LLFolderType::FT_MATERIAL }
    };
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool ready = gInventory.isInventoryUsable();
    const S32 row_h = mLh + 10;
    const S32 label_w = 110;
    S32 ty = y;
    for (const auto& f : kFolders)
    {
        if (paint)
        {
            const S32 mid = ty - row_h / 2;
            addText(mText, fitText(sm, kvtr(f.label), label_w - 6), sm, x0 + 14, mid, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            const LLRect box(x0 + 14 + label_w, ty - 2, x1, ty - row_h + 2);
            dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.03f), true);
            dx_rect_2d(box, LLColor4(1.f, 1.f, 1.f, 0.12f), false);
            const std::string path = ready ? get_category_path(gInventory.findUserDefinedCategoryUUIDForType(f.type)) : std::string("Shown once you are logged in");
            addText(mText, fitText(sm, path, box.getWidth() - 14), sm, box.mLeft + 7, mid, ready ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        }
        ty -= row_h;
    }
    const std::vector<std::string> lines = wrapWords(sm, "To change a folder, right click it in your inventory and choose \"Use as default for\".", x1 - x0 - 6);
    ty -= 2;
    for (const std::string& l : lines)
    {
        if (paint) { addText(mText, l, sm, x0 + 2, ty - 1, kMute); }
        ty -= mLh + 2;
    }
    return y - ty;
}

// +--------------------------------------------------------------------------+
// | CARDS, SECTIONS AND SEARCH RESULTS                                       |
// +--------------------------------------------------------------------------+

// the rows of a card that exist: a setting that is not there (a per-account one before login) leaves no row
std::vector<S32> KVPrefsView::visibleItems(S32 ci) const
{
    std::vector<S32> out;
    const kp::Card& c = kp::kCards[ci];
    for (S32 i = c.firstItem; i < c.firstItem + c.itemCount; ++i)
    {
        const kp::Item& it = kp::kItems[i];
        if (it.kind != kp::K_ACTION && it.store != kp::S_COLOR && !mItems[i].ctl) { continue; }
        out.push_back(i);
    }
    return out;
}

S32 KVPrefsView::cardBody(const kp::Card& c, const std::vector<S32>& items, S32 x0, S32 x1, S32 y, bool paint)
{
    switch (c.widget)
    {
    case kp::W_QUALITY: return widgetQuality(c, x0, x1, y, paint);
    case kp::W_MIXER: return widgetMixer(c, x0, x1, y, paint);
    case kp::W_MATRIX: return widgetMatrix(c, x0, x1, y, paint);
    case kp::W_FX: return widgetFx(c, x0, x1, y, paint);
    case kp::W_BRIDGE: return widgetBridge(c, x0, x1, y, paint);
    case kp::W_FOLDERS: return widgetFolders(c, x0, x1, y, paint);
    case kp::W_VOICEDEV: return widgetVoiceDev(c, x0, x1, y, paint);
    case kp::W_ACCOUNT: return widgetAccount(c, x0, x1, y, paint);
    case kp::W_CLICKS: return widgetClicks(c, x0, x1, y, paint);
    default: return rowList(items, x0, x1, y, paint, mCompact);
    }
}

// a card: the cut-corner panel tinted by the group, its title, and its body. Returns its height.
S32 KVPrefsView::drawCard(S32 ci, const std::vector<S32>& items, S32 x, S32 y, S32 w, bool paint)
{
    const kp::Card& c = kp::kCards[ci];
    const S32 x0 = x + kPad;
    const S32 x1 = x + w - kPad;
    const S32 title_h = c.widget == kp::W_FX ? 0 : mBh + 8;
    const S32 body_h = cardBody(c, items, x0, x1, y - 8 - title_h, false);
    const S32 h = 8 + title_h + body_h + 6;
    if (!paint) { return h; }
    const LLRect r(x, y, x + w, y - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, kvui::glassFill(mix(kGlass, mTint, 0.09f)), kvui::glassFill(mix(kGlass, mTint, 0.04f)));
    outlineChamfer(r, 6, withAlpha(mTint, 0.26f));
    if (title_h > 0)
    {
        addText(mText, fitText(LLFontDX::getFontSansSerifBold(), kvtr(c.title), w - 2 * kPad), LLFontDX::getFontSansSerifBold(), x0, y - 8, mix(mTint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    }
    cardBody(c, items, x0, x1, y - 8 - title_h, true);
    return h;
}

// the section's heading: its mark, name, how many settings it holds and how many are changed
S32 KVPrefsView::sectionHeader(const std::string& title, const LLColor4& col, S32 changed, S32 total, S32 section, const std::string& tag, S32 x, S32 y, S32 w)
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

S32 KVPrefsView::drawSection(S32 gi, S32 si, S32 x, S32 y, S32 w)
{
    const kp::Section& sec = kp::kSections[si];
    mTint = fromRgb(kp::kGroups[gi].color);
    S32 total = 0;
    struct Plan { S32 ci; std::vector<S32> items; S32 span; S32 col; S32 h; };
    std::vector<Plan> plans;
    for (S32 ci = sec.firstCard; ci < sec.firstCard + sec.cardCount; ++ci)
    {
        const kp::Card& c = kp::kCards[ci];
        Plan p;
        p.ci = ci;
        p.items = visibleItems(ci);
        for (S32 i = c.firstItem; i < c.firstItem + c.itemCount; ++i) { if (mItems[i].first && (mItems[i].ctl || kp::kItems[i].store == kp::S_COLOR)) { ++total; } }
        if (p.items.empty() && kp::kCards[ci].widget != kp::W_FOLDERS && kp::kCards[ci].widget != kp::W_ACCOUNT && kp::kCards[ci].widget != kp::W_CLICKS) { continue; }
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
    return top - y;
}

// search or Changed: the matching settings across every group, each under the section and card it lives in
S32 KVPrefsView::drawResults(S32 x, S32 y, S32 w)
{
    std::string q = mQuery;
    LLStringUtil::trim(q);
    q = lower(q);
    std::map<S32, std::vector<S32>> by_card;
    for (S32 i : mUnique)
    {
        const kp::Item& it = kp::kItems[i];
        if (mChangedOnly && !isMod(i)) { continue; }
        if (!q.empty())
        {
            const std::string hay = lower(std::string(kvtr(it.label)) + " " + it.label + " " + it.key + " " + kvtr(it.tip) + " " + kvtr(kp::kSections[mItems[i].section].title) + " " + kvtr(kp::kCards[mItems[i].card].title));
            if (hay.find(q) == std::string::npos) { continue; }
        }
        by_card[mItems[i].card].push_back(i);
    }
    if (!q.empty() && !mChangedOnly)
    {
        // the buttons that lead elsewhere are found by name too
        for (S32 i = 0; i < kp::kItemCount; ++i)
        {
            if (kp::kItems[i].kind == kp::K_ACTION && lower(kvtr(kp::kItems[i].label)).find(q) != std::string::npos) { by_card[mItems[i].card].push_back(i); }
        }
    }
    const S32 top = y;
    if (by_card.empty())
    {
        addText(mText, mChangedOnly && q.empty() ? kvtr("Nothing has changed since you opened Preferences.") : kvtr("No preference matches the search."), LLFontDX::getFontSansSerifBig(), x + w / 2, y - 60, kMute, LLFontDX::HCENTER);
        return 90;
    }
    for (auto& entry : by_card)
    {
        const S32 ci = entry.first;
        const S32 gi = mCardGroup[ci];
        mTint = fromRgb(kp::kGroups[gi].color);
        const std::string path = std::string(kvtr(kp::kSections[mCardSection[ci]].title)) + "  /  " + kvtr(kp::kCards[ci].title);
        y -= sectionHeader(path, mTint, 0, 0, -1, kvtr(kp::kGroups[gi].title), x, y, w) + 2;
        const S32 body_h = rowList(entry.second, x + kPad, x + w - kPad, y - 6, false, mCompact);
        const S32 h = 6 + body_h + 6;
        if (y > mContent.mBottom && y - h < mContent.mTop)
        {
            const LLRect r(x, y, x + w, y - h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(r, 6, kvui::glassFill(mix(kGlass, mTint, 0.09f)), kvui::glassFill(mix(kGlass, mTint, 0.04f)));
            outlineChamfer(r, 6, withAlpha(mTint, 0.26f));
            rowList(entry.second, x + kPad, x + w - kPad, y - 6, true, mCompact);
        }
        y -= h + kGap;
    }
    return top - y;
}

// +--------------------------------------------------------------------------+
// | FRAME                                                                    |
// +--------------------------------------------------------------------------+

void KVPrefsView::draw()
{
    LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>();
    if (!fl)
    {
        LLView::draw();
        return;
    }
    bind();
    if (!mEditorHooked && fl->valueEditor())
    {
        mEditorHooked = true;
        fl->valueEditor()->setCommitCallback(boost::bind(&KVPrefsView::commitValue, this));
    }

    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    mCompact = gSavedSettings.getBOOL("KVPrefsCompact");
    mGroup = std::clamp(gSavedSettings.getS32("KVPrefsGroup"), 0, kp::kGroupCount + kPageCount - 1);
    const bool on_page = mGroup >= kp::kGroupCount;
    mQuery = fl->searchEditor() ? fl->searchEditor()->getText() : std::string();

    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = LLFontDX::getFontSansSerifBold()->getLineHeight();
    mToolbarH = mLh + 18;
    mStatusH = mLh + 14;

    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth();
    const S32 H = rect.getHeight();
    mContent = LLRect(kRailW, H - mToolbarH, W, mStatusH);
    mCols = std::clamp((W - kRailW - 2 * kPad - 8 + kGap) / (kMinCard + kGap), 1, 3);
    mHits.clear();
    mChromeHits.clear();
    mPopHits.clear();

    // how many settings differ from what the window opened with, in total and per group and section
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
    for (S32 p = 0; p < kPageCount; ++p)
    {
        const KVPrefsPage* pg = fl->page(p);
        mPageMod[p] = pg ? pg->changeCount() : 0;
        mModTotal += mPageMod[p];
    }
    if (mEditItem >= 0 && fl->valueEditor() && !fl->valueEditor()->getVisible()) { mEditItem = -1; }

    LLLocalClipRect clip(rect);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);

    if (!on_page)
    {
        LLLocalClipRect content_clip(mContent);
        std::string trimmed = mQuery;
        LLStringUtil::trim(trimmed);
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
            const kp::Group& g = kp::kGroups[mGroup];
            for (S32 s = g.firstSection; s < g.firstSection + g.sectionCount; ++s)
            {
                const S32 used = drawSection(mGroup, s, x, y, w);
                y -= used > 0 ? used + 8 : 0;
            }
        }
        mContentH = (y0 - y) + 12;
        mScroll = std::clamp(mScroll, 0, std::max(0, mContentH - mContent.getHeight()));
        flushText(mText);
    }

    // a page of its own (the keyboard, the game controller, the pop-up messages) fills the content area
    S32 shown_page_min = 0;
    for (S32 p = 0; p < kPageCount; ++p)
    {
        KVPrefsPage* pg = fl->page(p);
        if (!pg) { continue; }
        const bool show = on_page && mGroup == kp::kGroupCount + p;
        if (show)
        {
            LLRect r = mContent;
            r.translate(getRect().mLeft, getRect().mBottom);
            if (!(pg->getRect() == r)) { pg->setRect(r); }
            pg->setQuery(mQuery);
        }
        if (pg->getVisible() != show) { pg->setVisible(show); }
        if (show) { shown_page_min = kRailW + pg->minWidth(); }
    }

    // the window does not get narrower than the page that is showing can be drawn
    if (mBaseMinW <= 0) { mBaseMinW = fl->getMinWidth(); }
    const S32 want_min = std::max(mBaseMinW, shown_page_min);
    if (fl->getMinWidth() != want_min) { fl->setResizeLimits(want_min, fl->getMinHeight()); }
    if (getRect().getWidth() < want_min && !LLFloaterPopoutManager::isPoppedOut("kv_preferences"))
    {
        LLRect r = fl->getRect();
        r.mRight = r.mLeft + want_min + (r.getWidth() - getRect().getWidth());
        fl->setShape(r);
    }

    if (!on_page && mContentH > mContent.getHeight())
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
    if (mVoiceTuning && mVoiceSeen != LLFrameTimer::getFrameCount()) { stopTuning(); }
    LLView::draw();
}

void KVPrefsView::drawChrome(LLFloaterKVPrefs* fl, S32 W, S32 H)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    std::string trimmed = mQuery;
    LLStringUtil::trim(trimmed);
    const bool results = (!trimmed.empty() || mChangedOnly) && mGroup < kp::kGroupCount;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    // the rail of groups
    dx_rect_2d(LLRect(0, H - mToolbarH, kRailW, mStatusH), kvui::glassFill(kRailBg), true);
    dx_line_2d(kRailW, H - mToolbarH, kRailW, mStatusH, withAlpha(mA, 0.20f));
    S32 y = H - mToolbarH - 8;
    const S32 bh = mLh + 16;
    for (S32 g = 0; g < kp::kGroupCount; ++g)
    {
        const LLColor4 col = fromRgb(kp::kGroups[g].color);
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
        addText(mChromeText, kvtr(kp::kGroups[g].title), sm, 32, mid, active || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (mGroupMod[g] > 0) { addText(mChromeText, llformat("%d", mGroupMod[g]), sm, kRailW - 14, mid, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER); }
        addHit(r, H_GROUP, g);
        y -= bh + 3;
    }
    // the pages that are more than a list of settings
    {
        static const char* const kPageNames[kPageCount] = { KVTR_NOOP("Keyboard"), KVTR_NOOP("Game Controller"), KVTR_NOOP("Pop-up Messages") };
        static const U32 kPageColors[kPageCount] = { 0xFFB454, 0xFF8A4C, 0x4FE3A4 };
        static const char* const kPageHeads[kPageCount] = { KVTR_NOOP("CONTROLS"), nullptr, KVTR_NOOP("MESSAGES") };
        for (S32 p = 0; p < kPageCount; ++p)
        {
            if (!fl->page(p)) { continue; }
            if (kPageHeads[p])
            {
                y -= 4;
                addText(mChromeText, kPageHeads[p], sm, 14, y - 2, kMute);
                y -= mLh + 8;
            }
            const S32 g = kp::kGroupCount + p;
            const LLColor4 col = fromRgb(kPageColors[p]);
            const LLRect r(6, y, kRailW - 6, y - bh);
            const S32 mid = y - bh / 2;
            const bool active = g == mGroup;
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
            addText(mChromeText, kvtr(kPageNames[p]), sm, 32, mid, active || over(r) ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
            const S32 n = mPageMod[p];
            if (n > 0) { addText(mChromeText, llformat("%d", n), sm, kRailW - 14, mid, kWarn, LLFontDX::RIGHT, LLFontDX::VCENTER); }
            addHit(r, H_GROUP, g);
            y -= bh + 3;
        }
    }

    // the toolbar
    dx_rect_2d(LLRect(0, H, W, H - mToolbarH), kvui::glassFill(kBar), true);
    dx_line_2d(0, H - mToolbarH, W, H - mToolbarH, withAlpha(mA, 0.35f));
    addText(mChromeText, "S24 " + kvtr("Preferences"), bold, kPad, H - mToolbarH / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
    S32 x = W - kPad;
    auto button = [&](const std::string& label, S32 kind, bool on)
    {
        const S32 w = sm->getWidth(label) + 20;
        const LLRect r(x - w, H - 5, x, H - mToolbarH + 5);
        chip(r, label, on, over(r), mA, mChromeText);
        addHit(r, kind);
        x -= w + 5;
    };
    button(std::string("DISP: ") + themeName(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1)), H_DISP, false);
    button(kvtr("Compact"), H_COMPACT, mCompact);
    button(mModTotal > 0 ? kvtrf("Changed ([COUNT])", { { "[COUNT]", llformat("%d", mModTotal) } }) : kvtr("Changed"), H_CHANGED, mChangedOnly);
    const S32 title_end = kPad + bold->getWidth("S24 " + kvtr("Preferences")) + 14;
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
    dx_rect_2d(LLRect(0, mStatusH, W, 0), kvui::glassFill(kBar), true);
    dx_line_2d(0, mStatusH, W, mStatusH, withAlpha(mA, 0.25f));
    const S32 smid = mStatusH / 2;
    S32 right = W - kPad;
    {
        const std::string label = kvtr("Done");
        const S32 w = sm->getWidth(label) + 26;
        const LLRect r(right - w, smid + (mLh + 6) / 2, right, smid - (mLh + 6) / 2);
        chip(r, label, true, over(r), mA, mChromeText);
        addHit(r, H_DONE);
        right -= w + 6;
    }
    if (mModTotal > 0)
    {
        const std::string label = kvtr("Revert changes");
        const S32 w = sm->getWidth(label) + 20;
        const LLRect r(right - w, smid + (mLh + 6) / 2, right, smid - (mLh + 6) / 2);
        chip(r, label, false, over(r), kWarn, mChromeText);
        addHit(r, H_REVERT);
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
        note = mModTotal > 1 ? kvtrf("[COUNT] settings changed since you opened Preferences. They are live now.", { { "[COUNT]", llformat("%d", mModTotal) } })
                                 : kvtr("1 setting changed since you opened Preferences. It is live now.");
    }
    else
    {
        note = kvtr("No changes since you opened Preferences.");
    }
    addText(mChromeText, fitText(sm, note, right - kPad), sm, kPad, smid, note_color, LLFontDX::LEFT, LLFontDX::VCENTER);
    flushText(mChromeText);
}

// the open drop-down list, over everything
void KVPrefsView::drawPopup()
{
    if (mPopItem < 0) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 n = choiceCountOf(mPopItem);
    S32 w = mPopRect.getWidth();
    for (S32 k = 0; k < n; ++k) { w = std::max(w, sm->getWidth(choiceLabelAt(mPopItem, k)) + 30); }
    const S32 rh = mLh + 8;
    const S32 h = n * rh + 4;
    S32 top = mPopRect.mBottom - 1;
    if (top - h < mStatusH) { top = mPopRect.mTop + h + 1; }
    const LLRect box(mPopRect.mRight - w, top, mPopRect.mRight, top - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kBar, true);
    dx_rect_2d(box, withAlpha(mA, 0.65f), false);
    const S32 current = currentChoice(mPopItem);
    for (S32 k = 0; k < n; ++k)
    {
        const LLRect r(box.mLeft + 2, top - 2 - k * rh, box.mRight - 2, top - 2 - (k + 1) * rh);
        const bool ok = choiceEnabled(mPopItem, k);
        const bool cur_k = k == current;
        if (ok && over(r)) { dx_rect_2d(r, withAlpha(mA, 0.28f), true); }
        else if (cur_k) { dx_rect_2d(r, withAlpha(mA, 0.14f), true); }
        addText(mPopText, choiceLabelAt(mPopItem, k), sm, r.mLeft + 8, (r.mTop + r.mBottom) / 2, dimmed(cur_k || (ok && over(r)) ? kText : kDim, ok), LLFontDX::LEFT, LLFontDX::VCENTER);
        if (ok)
        {
            Hit hit;
            hit.rect = r;
            hit.kind = H_SELECT;
            hit.a = k;
            mPopHits.push_back(hit);
        }
    }
    flushText(mPopText);
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVPrefsView::beginEdit(S32 i, const LLRect& box)
{
    LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>();
    LLLineEditor* ed = fl ? fl->valueEditor() : nullptr;
    if (!ed) { return; }
    mEditItem = i;
    const kp::Item& it = kp::kItems[i];
    ed->setText(it.kind == kp::K_RANGE ? llformat("%.*f", (S32)it.decimals, num(i)) : cur(i).asString());
    LLRect r(box.mLeft, box.mTop + 2, box.mRight, box.mBottom - 2);
    r.translate(getRect().mLeft, getRect().mBottom);
    ed->setRect(r);
    ed->setVisible(true);
    ed->setFocus(true);
    ed->selectAll();
}

void KVPrefsView::commitValue()
{
    if (mEditItem < 0) { return; }
    const S32 i = mEditItem;
    mEditItem = -1;
    LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>();
    LLLineEditor* ed = fl ? fl->valueEditor() : nullptr;
    if (!ed) { return; }
    const std::string text = ed->getText();
    ed->setVisible(false);
    if (kp::kItems[i].kind == kp::K_RANGE)
    {
        char* end = nullptr;
        const F64 v = std::strtod(text.c_str(), &end);
        if (end != text.c_str()) { writeNum(i, quant(i, v)); }
    }
    else
    {
        write(i, LLSD(text), true);
    }
}

// the colour picker closed or changed: the colour goes to the setting it was opened for
void KVPrefsView::colorPicked(LLUICtrl* ctrl, S32 item)
{
    if (ctrl) { write(item, ctrl->getValue(), true); }
}

void KVPrefsView::dragTo(S32 x, S32 y)
{
    switch (mDragKind)
    {
    case D_SLIDER:
    {
        const kp::Item& it = kp::kItems[mDragItem];
        const F64 frac = std::clamp((F64)(x - (mDragRect.mLeft + 5)) / (F64)std::max(1, mDragRect.getWidth() - 10), 0.0, 1.0);
        writeNum(mDragItem, quant(mDragItem, itemMin(it) + frac * ((F64)itemMax(it) - (F64)itemMin(it))));
        break;
    }
    case D_VBAND:
    {
        const kp::Item& it = kp::kItems[mDragItem];
        const F64 frac = std::clamp((F64)(y - (mDragRect.mBottom + 4)) / (F64)std::max(1, mDragRect.getHeight() - 8), 0.0, 1.0);
        writeNum(mDragItem, quant(mDragItem, itemMin(it) + frac * ((F64)itemMax(it) - (F64)itemMin(it))));
        break;
    }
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

void KVPrefsView::applyHit(const Hit& h, S32 x, S32 y)
{
    LLFloaterKVPrefs* fl = getParentByType<LLFloaterKVPrefs>();
    switch (h.kind)
    {
    case H_GROUP:
        gSavedSettings.setS32("KVPrefsGroup", h.a);
        mChangedOnly = false;
        if (fl && fl->searchEditor()) { fl->searchEditor()->setText(LLStringExplicit("")); }
        mScroll = 0;
        break;
    case H_CHANGED:
        mChangedOnly = !mChangedOnly;
        if (mChangedOnly && mGroup >= kp::kGroupCount) { gSavedSettings.setS32("KVPrefsGroup", 0); }
        mScroll = 0;
        break;
    case H_COMPACT: gSavedSettings.setBOOL("KVPrefsCompact", !mCompact); break;
    case H_DISP: gSavedSettings.setS32("KVPrefsTheme", (gSavedSettings.getS32("KVPrefsTheme") + 1) % kThemeCount); break;
    case H_REVERT: revertAll(); break;
    case H_DONE:
        if (fl) { fl->closeFloater(); }     // [S24] onClose() keeps the changes
        break;
    case H_SLIDER:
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
    case H_SCROLL:
        mDragKind = D_SCROLL;
        mDragRect = h.rect;
        gFocusMgr.setMouseCapture(this);
        dragTo(x, y);
        break;
    case H_VALUE:
    case H_TEXT: beginEdit(h.a, h.rect); break;
    case H_RESET: revertItem(h.a); break;
    case H_TOGGLE: write(h.a, LLSD(num(h.a) > 0.5 ? false : true), true); break;
    case H_SELECT:
        mPopItem = h.a;
        mPopRect = h.rect;
        break;
    case H_SEG: write(h.a, LLSD(choiceValueAt(h.a, h.b)), true); break;
    case H_COLOR:
        if (fl && fl->swatch())
        {
            LLColorSwatchCtrl* sw = fl->swatch();
            const LLColor4 c(cur(h.a));
            sw->setValue(c.getValue());
            sw->setOriginal(c);
            sw->setCanApplyImmediately(true);
            sw->setCommitCallback(boost::bind(&KVPrefsView::colorPicked, this, _1, h.a));
            sw->showPicker(true);
        }
        break;
    case H_ACTION: runAction(h.a); break;
    case H_VOICEON: gSavedSettings.setBOOL("EnableVoiceChat", true); break;
    case H_CLICK:
        if (LLFloaterPreference* prefs = classic())
        {
            S32 want[2] = { mClickAction[0], mClickAction[1] };
            want[h.a] = h.b;
            prefs->setClickActions(want[0], want[1]);
            mClickAction[0] = want[0];
            mClickAction[1] = want[1];
            mClickReadAt = LLTimer::getElapsedSeconds();
        }
        break;
    case H_ACCT:
        if (LLFloaterPreference* prefs = classic())
        {
            if (h.a == 0) { prefs->setHideOnlineStatus(!prefs->hideOnlineStatus()); }
            else { prefs->setAllowSearchPublish(!prefs->allowSearchPublish()); }
        }
        break;
    default:
        break;
    }
}

bool KVPrefsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mPopItem >= 0)
    {
        // a choice in the open list is taken; a click anywhere else closes it
        for (auto it = mPopHits.rbegin(); it != mPopHits.rend(); ++it)
        {
            if (it->rect.pointInRect(x, y))
            {
                write(mPopItem, LLSD(choiceValueAt(mPopItem, it->a)), true);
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

bool KVPrefsView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mDragKind != D_NONE)
    {
        mDragKind = D_NONE;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVPrefsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mMouseInside = true;
    if (mDragKind != D_NONE)
    {
        dragTo(x, y);
        return true;
    }
    std::string tip;
    if (mPopItem < 0 && mContent.pointInRect(x, y))
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (!it->rect.pointInRect(x, y)) { continue; }
            if (it->kind == H_RESET) { tip = kvtr("Back to what it was when you opened Preferences"); break; }
            if (it->kind == H_TIP || it->kind == H_SLIDER || it->kind == H_VALUE || it->kind == H_TOGGLE || it->kind == H_SELECT ||
                it->kind == H_SEG || it->kind == H_TEXT || it->kind == H_COLOR || it->kind == H_VBAND || it->kind == H_ACTION)
            {
                tip = kvtr(kp::kItems[it->a].tip);
                break;
            }
        }
    }
    setToolTip(tip);
    return true;
}

void KVPrefsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mMouseInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVPrefsView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mPopItem >= 0) { return true; }
    commitValue();
    mScroll = std::max(0, mScroll + clicks * 54);
    return true;
}

// +--------------------------------------------------------------------------+
// | FLOATER - opening                                                        |
// +--------------------------------------------------------------------------+

void LLFloaterKVPrefs::onClose(bool app_quitting)
{
    if (KVPrefsView* view = findChild<KVPrefsView>("prefs_view")) { view->stopTuning(); }
    LLPanelLogin::setAlwaysRefresh(false);
    // [S24] changes are live, so every way of closing keeps them. A closed window is only hidden and is closed again
    // at quit: once for each opening
    if (mApplyPending)
    {
        mApplyPending = false;
        applyPages();
        saveAll(app_quitting);
    }
    LLFloater::onClose(app_quitting);
}

// the classic window keeps its settings listeners (name tags, chat font, maturity...) and the graphics preset windows
// talk to it, so one is always built behind this one, hidden
void LLFloaterKVPrefs::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    mApplyPending = true;
    LLFloaterReg::getTypedInstance<LLFloaterPreference>("preferences");
    if (KVPrefsView* view = findChild<KVPrefsView>("prefs_view")) { view->snapshot(); }
    for (S32 i = 0; i < kPageCount; ++i) { if (KVPrefsPage* p = page(i)) { p->snapshot(); } }
    // make sure there is a default preference file, and let the login screen follow the settings while this is open
    LLPresetsManager::getInstance()->createMissingDefault(PRESETS_CAMERA);
    LLPresetsManager::getInstance()->createMissingDefault(PRESETS_GRAPHIC);
    LLPanelLogin::setAlwaysRefresh(true);
    if (LLStartUp::getStartupState() == STATE_STARTED)
    {
        // the online status and the search visibility come from the grid; the classic window asked for them on opening
        gAgent.sendAgentUserInfoRequest();
        LLAvatarPropertiesProcessor::getInstance()->sendAvatarLegacyPropertiesRequest(gAgent.getID());
    }
    if (key.isString()) { showGroup(key.asString()); }
}
