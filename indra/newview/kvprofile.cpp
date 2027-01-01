/**
 * @file kvprofile.cpp
 * @brief S24 Profile: a compact, tabbed avatar profile that can hold many people in one window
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
#include "kvpalette.h"

#include "kvprofile.h"

#include "DXDraw2D.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llcachename.h"
#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llavatarpropertiesprocessor.h"
#include "llfloaterworldmap.h"
#include "llgroupactions.h"
#include "llnotificationsutil.h"
#include "llslurl.h"
#include "llviewerwindow.h"
#include "llweb.h"
#include "llcoros.h"
#include "llcorehttputil.h"
#include "lltexturectrl.h"
#include "lltexteditor.h"
#include "llmediactrl.h"
#include "lllineeditor.h"
#include "llagentpicksinfo.h"
#include "llnotificationsutil.h"
#include "llviewerparcelmgr.h"
#include "llparcel.h"
#include "llviewerregion.h"
#include "llfloaterreg.h"
#include "llfloaterpopout.h"
#include "llwindow.h"
#include "llcallingcard.h"
#include "llfloaterreg.h"
#include "llfloaterreporter.h"
#include "llfocusmgr.h"
#include "DXFont.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <set>

// +--------------------------------------------------------------------------+
// | S24 Profile                                                              |
// |                                                                          |
// | One window for every profile you open: a tab for each person, and for    |
// | each person a row of icon tabs (Bio, Feed, Picks, Classifieds, Real      |
// | Life, Notes, Data). It lays itself out to the size of the window: a      |
// | side rail and a large picture when there is room, and a slim header and  |
// | a strip of icons when there is not. The data comes from the same         |
// | avatar properties processor as the classic profile.                      |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kGood = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);

    constexpr S32 kPad = 12;
    constexpr S32 kRailW = 168;
    constexpr S32 kFullW = 760;     // a window this wide or wider gets the side rail and the big header
    constexpr S32 kStdW = 460;      // narrower than this is the mini layout
    constexpr S32 kLabelsW = 600;   // wide enough for every icon tab to say its name

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    enum Tab { T_BIO = 0, T_FEED, T_PICKS, T_ADS, T_RL, T_NOTES, T_DATA, T_COUNT };
    const char* const kTabNames[T_COUNT] = { KVTR_NOOP("Bio"), KVTR_NOOP("Feed"), KVTR_NOOP("Picks"), KVTR_NOOP("Classifieds"), KVTR_NOOP("Real Life"), KVTR_NOOP("Notes"), KVTR_NOOP("Data") };
    const U32 kTabColors[T_COUNT] = { 0x5AD1FF, 0x46F0C8, 0xFFB454, 0xFF8A4C, 0x3DDC97, 0xA78BFF, 0xFF6AC8 };

    enum Layout { L_MINI = 0, L_STD, L_FULL };
    enum EditKind { E_NONE = 0, E_ABOUT, E_RL, E_NOTES, E_PICK };

    // a group as the window shows it: the ones the person lists, and for yourself the ones you hide as well
    struct GroupItem { LLUUID id; std::string name; LLUUID insignia; bool listed = true; U64 powers = 0; std::string title; };

    enum HitKind
    {
        H_PERSON, H_PERSON_CLOSE, H_PERSON_MORE, H_TAB, H_PHOTO, H_COPY, H_ACTION, H_MORE, H_COPYMENU, H_RIGHT, H_GROUP, H_PARTNER,
        H_PICK, H_AD, H_RLPHOTO, H_DATAROW, H_DATASEC, H_DATAALL, H_VIEWER, H_SCROLL, H_MENUITEM, H_EXPAND, H_OPENWEB,
        H_EDIT, H_EDITSAVE, H_EDITDISC, H_CHANGEPIC, H_REMOVEPIC, H_TOGGLE, H_SIZE, H_THEME,
        H_LINK, H_ADNEW, H_ADEDIT, H_PICKNEW, H_PICKEDIT, H_PICKDEL, H_PICKLOC, H_PICKPIC
    };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        S32 b = 0;
        std::string text;       // what a copy puts on the clipboard, or a tip
    };

    // a picture that is fetched when it is first wanted and drawn once it has arrived
    struct Img
    {
        LLUUID id;
        LLPointer<LLViewerFetchedTexture> tex;

        void set(const LLUUID& new_id)
        {
            if (new_id == id) { return; }
            id = new_id;
            tex = nullptr;
            if (id.notNull())
            {
                tex = LLViewerTextureManager::getFetchedTexture(id, FTT_DEFAULT, MIPMAP_YES, DXTextureBase::BOOST_NONE, LLViewerTexture::LOD_TEXTURE);
            }
        }
        bool ready() const { return tex.notNull() && tex->hasGLTexture(); }

        // fills the rect, cropping the picture to its shape; a placeholder tint while it loads
        void draw(const LLRect& r, const LLColor4& placeholder)
        {
            if (tex.notNull())
            {
                tex->addTextureStats((F32)(r.getWidth() * r.getHeight()));
                tex->setKnownDrawSize(r.getWidth(), r.getHeight());
            }
            if (!ready())
            {
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                fillChamfer(r, 0, placeholder, mix(placeholder, LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f));
                return;
            }
            const F32 rw = (F32)std::max(1, r.getWidth());
            const F32 rh = (F32)std::max(1, r.getHeight());
            const F32 iw = (F32)std::max(1, tex->getFullWidth());
            const F32 ih = (F32)std::max(1, tex->getFullHeight());
            LLRectf uv(0.f, 1.f, 1.f, 0.f);
            const F32 ra = rw / rh;
            const F32 ia = iw / ih;
            if (ia > ra)
            {
                const F32 f = ra / ia;
                uv.mLeft = (1.f - f) * 0.5f;
                uv.mRight = 1.f - uv.mLeft;
            }
            else
            {
                const F32 f = ia / ra;
                uv.mTop = 1.f - (1.f - f) * 0.5f;
                uv.mBottom = (1.f - f) * 0.5f;
            }
            dx_draw_scaled_image(r.mLeft, r.mBottom, r.getWidth(), r.getHeight(), tex, LLColor4(1.f, 1.f, 1.f, 1.f), uv);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        }
    };

    struct Pick
    {
        LLUUID id;
        std::string name;
        bool have = false;
        LLPickData d;
        Img img;
    };

    struct Ad
    {
        LLUUID id;
        std::string name;
        bool have = false;
        LLAvatarClassifiedInfo d;
        Img img;
    };

    struct Person
    {
        LLUUID id;
        std::string display;
        std::string user;
        std::string legacy;
        std::string account;   // the name the web profile address uses
        bool nameReady = false;
        LLAvatarNameCache::callback_connection_t nameConn;

        bool haveProps = false;
        LLAvatarData data;
        Img photo;
        Img flPhoto;
        std::vector<Img> insignia;
        std::vector<Pick> picks;
        std::vector<Ad> ads;
        bool adsAsked = false;

        std::string partnerName;
        bool partnerAsked = false;
        LLAvatarNameCache::callback_connection_t partnerConn;

        S32 scroll[T_COUNT] = { 0, 0, 0, 0, 0, 0, 0 };
        S32 contentH[T_COUNT] = { 0, 0, 0, 0, 0, 0, 0 };
    };

    // the shortest words for an account type and the like
    std::string yesNo(bool v) { return v ? "Yes" : "No"; }

    // capitals by character, not by byte, so translated headings stay whole
    std::string upperText(const std::string& s)
    {
        LLWString wide = utf8str_to_wstring(s);
        LLWStringUtil::toUpper(wide);
        return wstring_to_utf8str(wide);
    }

    std::string formatDate(const LLDate& d)
    {
        if (d.secondsSinceEpoch() <= 0.0) { return std::string(); }
        std::string s = d.asString();     // 2009-03-14T10:00:00Z
        return s.size() >= 10 ? s.substr(0, 10) : s;
    }

    // whole years and months between a birth date and now, and the days to the next anniversary
    void accountAge(const LLDate& born, S32& years, S32& months, S32& days_to_next)
    {
        years = months = days_to_next = 0;
        const F64 born_s = born.secondsSinceEpoch();
        if (born_s <= 0.0) { return; }
        const F64 now_s = LLDate::now().secondsSinceEpoch();
        const F64 total_days = std::max(0.0, (now_s - born_s) / 86400.0);
        years = (S32)(total_days / 365.25);
        months = (S32)((total_days - years * 365.25) / 30.4375);
        const F64 into_year = total_days - years * 365.25;
        days_to_next = std::max(0, (S32)(365.25 - into_year));
    }

    std::vector<std::string> wrapWords(const DXFont* font, const std::string& text, S32 max_w)
    {
        std::vector<std::string> lines = kvui::wrapUtf8(font, text, max_w);
        if (lines.empty()) { lines.push_back(std::string()); }
        return lines;
    }

    std::string initials(const std::string& name)
    {
        std::string out;
        bool take = true;
        for (char c : name)
        {
            if (c == ' ' || c == '.') { take = true; continue; }
            if (take && out.size() < 2) { out += (char)std::toupper((unsigned char)c); }
            take = false;
        }
        return out.empty() ? std::string("?") : out;
    }

    // a stable colour for a name or an id, for faces that have no picture yet
    LLColor4 tintFor(const std::string& s)
    {
        U32 h = 2166136261u;
        for (char c : s) { h = (h ^ (U8)c) * 16777619u; }
        static const U32 kPalette[] = { 0x1F6FB2, 0x7A3FD1, 0xD1417A, 0x2F8F5C, 0xB8741A, 0x2A8F9F, 0x8F3F4C, 0x4A5FB8 };
        return fromRgb(kPalette[h % (sizeof(kPalette) / sizeof(kPalette[0]))]);
    }
}

namespace
{
    // the special tags of an account, in the colours the classic profile uses for them:
    // internal accounts yellow-green, beta, complimentary and trial accounts cyan, the rest in the account's own tint
    std::vector<std::pair<std::string, LLColor4>> accountTags(const Person& p)
    {
        std::vector<std::pair<std::string, LLColor4>> tags;
        if (!p.haveProps) { return tags; }
        const LLColor4 internal(0.6f, 0.9f, 0.2f, 1.f);
        const LLColor4 special(0.35f, 0.9f, 1.f, 1.f);
        const LLColor4 member(1.f, 0.75f, 0.33f, 1.f);
        const LLAvatarData& d = p.data;
        std::string kind = d.customer_type;
        LLStringUtil::toLower(kind);
        if (d.caption_index == 3) { tags.push_back({ "Linden Lab", internal }); }
        if (!d.caption_text.empty()) { tags.push_back({ d.caption_text, special }); }
        if (d.caption_index == 2) { tags.push_back({ kvtr("Charter Member"), member }); }
        LLDate sl_release;
        sl_release.fromYMDHMS(2003, 6, 23, 0, 0, 0);
        if (d.born_on.secondsSinceEpoch() > 0.0 && d.born_on < sl_release) { tags.push_back({ kvtr("Beta Tester"), special }); }
        if (kind.find("internal") != std::string::npos) { tags.push_back({ kvtr("Internal"), internal }); }
        else if (kind.find("complimentary") != std::string::npos) { tags.push_back({ kvtr("Complimentary"), special }); }
        else if (kind == "beta_lifetime") { tags.push_back({ kvtr("Beta Lifetime"), special }); }
        else if (kind == "secondlifetime_premium_plus") { tags.push_back({ "Premium Plus Lifetime", member }); }
        else if (kind == "secondlifetime_premium") { tags.push_back({ "Premium Lifetime", member }); }
        else if (kind == "lifetime") { tags.push_back({ kvtr("Lifetime"), member }); }
        else if (kind.find("beta") != std::string::npos) { tags.push_back({ kvtr("Beta"), special }); }
        else if (kind.find("trial") != std::string::npos) { tags.push_back({ kvtr("Trial"), special }); }
        else if (kind.find("premium_plus") != std::string::npos || kind.find("premium plus") != std::string::npos) { tags.push_back({ "Premium Plus", member }); }
        else if (kind.find("premium") != std::string::npos) { tags.push_back({ "Premium", member }); }
        return tags;
    }
}

namespace
{
    // the address of a person's web feed, the same one the classic profile's feed tab loads
    std::string feedUrlOf(const Person& p)
    {
        return p.account.empty() ? std::string() : getProfileURL(p.account, true);
    }
}

namespace
{
    // the same request the classic profile makes to change a field of the profile
    void putProfileCoro(std::string cap_url, LLUUID agent_id, LLSD data, std::function<void(bool)> done)
    {
        LLCore::HttpRequest::policy_t httpPolicy(LLCore::HttpRequest::DEFAULT_POLICY_ID);
        LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t httpAdapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("kvPutProfileCoro", httpPolicy);
        LLCore::HttpRequest::ptr_t httpRequest = std::make_shared<LLCore::HttpRequest>();
        LLCore::HttpHeaders::ptr_t httpHeaders;
        LLCore::HttpOptions::ptr_t httpOpts = std::make_shared<LLCore::HttpOptions>();
        httpOpts->setFollowRedirects(true);

        const std::string url = cap_url + "/" + agent_id.asString();
        LLSD result = httpAdapter->putAndSuspend(httpRequest, url, data, httpOpts, httpHeaders);
        LLSD httpResults = result[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS];
        LLCore::HttpStatus status = LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(httpResults);
        if (!status) { LL_WARNS("AvatarProperties") << "Failed to put profile data " << data << " for id " << agent_id << LL_ENDL; }
        if (done) { done((bool)status); }
    }
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVProfileView : public LLView, public LLAvatarPropertiesObserver, public KVProfileHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    ~KVProfileView() override;

    // KVProfileHost
    void openPerson(const LLUUID& id) override;
    void createPick(const LLPickData& data) override;
    S32 personCount() const override { return (S32)mPeople.size(); }
    void showTab(const LLUUID& id, S32 tab) override { openPerson(id); mTab = tab; }
    bool tabShown(const LLUUID& id, S32 tab) const override
    {
        return mCurrent >= 0 && mCurrent < (S32)mPeople.size() && mPeople[mCurrent]->id == id && (tab < 0 || mTab == tab);
    }

    // LLAvatarPropertiesObserver
    void processProperties(void* data, EAvatarProcessorType type) override;

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    bool handleKeyHere(KEY key, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVProfileView(const Params& p) : LLView(p) {}

private:
    // ---- people and data ----
    Person* find(const LLUUID& id);
    Person* cur() { return (mCurrent >= 0 && mCurrent < (S32)mPeople.size()) ? mPeople[mCurrent].get() : nullptr; }
    void closePerson(S32 index);
    void onName(const LLUUID& id, const LLAvatarName& name);
    void onPartnerName(const LLUUID& id, const LLAvatarName& name);
    bool isSelf(const Person& p) const { return p.id == gAgentID; }
    bool isOnline(const Person& p) const;
    std::string accountTypeOf(const Person& p) const;

    // ---- pieces of drawing ----
    void addHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0, const std::string& text = std::string());
    void paneHit(const LLRect& r, S32 kind, S32 a = 0, S32 b = 0, const std::string& text = std::string());
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    void icon(S32 tab, S32 cx, S32 cy, S32 size, const LLColor4& color, bool glow);
    S32 chip(const LLRect& r, const std::string& label, bool on, const LLColor4& tint, bool hover);
    LLRect button(S32 x, S32 y, const std::string& label, bool main, S32 kind, S32 a = 0, const std::string& text = std::string());
    void card(const LLRect& r, const LLColor4& tint);
    void cardTitle(S32 x, S32 y, const std::string& title, const std::string& note, S32 right, const LLColor4& tint);
    void toast(const std::string& text);
    void copy(const std::string& text, const std::string& done);

    // ---- editing, and what is saved to the profile ----
    LLTextEditor* editor();
    void startEdit(S32 kind);
    void endEdit(bool save);
    void syncEditor();
    void syncWeb();
    LLLineEditor* titleEditor();
    void startPickEdit(S32 index);
    void savePick(Person& p);
    void removePick(const LLUUID& person, const LLUUID& pick_id);
    S32 pickEditor(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 drawLinked(const LinkLayout& lay, DXFont* font, S32 x, S32 y, const LLColor4& base, bool in_pane, S32 max_lines = 100000);
    friend void removePickFor(const LLUUID& person, const LLUUID& pick_id);
    bool putProfile(const LLUUID& id, const std::string& key, const LLSD& value, bool refresh = false);
    void pickPicture(S32 which);
    void applySize(S32 which);
    std::vector<GroupItem> groupItems(const Person& p) const;
    void ensureInsignia(Person& p, const std::vector<GroupItem>& items);

    // ---- the window ----
    S32 drawPeopleTabs(S32 y);
    S32 drawHero(Person& p, S32 y);
    S32 heroHeight() const;
    void drawTabs(Person& p, const LLRect& area, bool rail);
    void drawPane(Person& p, const LLRect& area);
    void drawMenu();
    void drawViewer();
    void drawToast();

    // ---- the panes; each returns its height and draws only when paint is true ----
    S32 paneBio(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 paneFeed(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 panePicks(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 paneAds(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 paneRL(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 paneNotes(Person& p, S32 x, S32 y, S32 w, bool paint);
    S32 paneData(Person& p, S32 x, S32 y, S32 w, bool paint);

    // ---- the data tab ----
    // label, value and title are what gets copied (English); the shown ones are set where the window words them differently
    struct DataRow
    {
        std::string label; std::string value; bool mono = false; bool flags = false; bool text = false; U32 flagBits = 0; const Img* img = nullptr;
        std::string shownLabel; std::string shownValue;
        const std::string& seenLabel() const { return shownLabel.empty() ? label : shownLabel; }
        const std::string& seenValue() const { return shownValue.empty() ? value : shownValue; }
    };
    struct DataSection { std::string title; std::vector<DataRow> rows; std::string shownTitle; };
    std::vector<DataSection> dataSections(const Person& p) const;
    std::string sectionText(const DataSection& s) const;
    std::string allText(const std::vector<DataSection>& secs, S32 format) const;

    // ---- input ----
    void activate(const Hit& h, S32 x, S32 y);
    void openMenu(const LLRect& anchor, const std::vector<std::pair<std::string, S32>>& items, S32 owner);
    void openViewer(const Img& img, const std::string& title, const std::string& sub, const std::string& copy_id, bool place, const LLVector3d& pos, const std::string& sim);

    // ---- state ----
    std::vector<std::unique_ptr<Person>> mPeople;
    S32 mCurrent = 0;
    S32 mTab = T_BIO;
    Layout mLayout = L_STD;

    TextList mText;
    LLColor4 mA, mB;
    S32 mLh = 12;
    S32 mBh = 14;
    S32 mW = 0;
    S32 mH = 0;

    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;

    // the scrolled content: where it is on screen, so a drag on its bar can map back
    LLRect mPane;
    LLRect mTrack;
    bool mDragScroll = false;
    S32 mScrollMax = 0; // of the tab last drawn
    bool mPressed = false;        // the left button is down
    F64 mPressAt = -10.0;         // when it went down, so a quick click still shows lit
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }

    // hovering a pick or a classified
    S32 mHoverPick = -1;
    std::vector<S32> mHiddenPeople;     // the people tabs that did not fit, for the +N menu

    // editing a text of the profile in place
    S32 mEditKind = E_NONE;
    LLUUID mEditId;
    LLRect mEditRect;
    bool mEditWanted = false;
    bool mEditFresh = false;
    LLHandle<LLFloater> mPickerHandle;
    // [S24] the floater's real controls, kept once found
    LLHandle<LLView> mEditorBox;
    LLHandle<LLView> mTitleBox;
    LLHandle<LLView> mWebBox;

    // the web profile, shown in the window
    LLRect mWebRect;
    LLRect mTitleRect;

    // the pick that is being written
    struct PickEdit
    {
        LLUUID pick_id;
        LLUUID parcel;
        LLUUID snapshot;
        LLVector3d pos;
        std::string name;
        std::string desc;
        std::string sim;
        bool isNew = false;
        Img img;
    } mPE;
    bool mWebWanted = false;
    std::string mWebUrl;

    // overlays
    struct Viewer
    {
        bool open = false;
        Img img;
        std::string title;
        std::string sub;
        std::string copyId;
        bool place = false;
        LLVector3d pos;
        std::string sim;
        bool zoom = false;
        S32 pickIndex = -1;   // one of your own picks, which can be edited from here
        S32 adIndex = -1;     // the same for one of your own classifieds
    } mViewer;
    struct MenuState
    {
        bool open = false;
        LLRect anchor;
        std::vector<std::pair<std::string, S32>> items;
        S32 owner = 0;
    } mMenu;
    std::string mToast;
    F64 mToastUntil = 0.0;

    // the data tab: which long texts are open, and the filter
    std::set<std::string> mOpenRows;
    std::string mFilter;
};

KVProfileView::~KVProfileView()
{
    for (auto& p : mPeople)
    {
        p->nameConn.disconnect();
        p->partnerConn.disconnect();
        if (LLAvatarPropertiesProcessor::instanceExists()) { LLAvatarPropertiesProcessor::getInstance()->removeObserver(p->id, this); }
    }
}

static LLDefaultChildRegistry::Register<KVProfileView> r("kv_profile_view");

// +--------------------------------------------------------------------------+
// | PEOPLE AND DATA                                                          |
// +--------------------------------------------------------------------------+

Person* KVProfileView::find(const LLUUID& id)
{
    for (auto& p : mPeople) { if (p->id == id) { return p.get(); } }
    return nullptr;
}

void KVProfileView::openPerson(const LLUUID& id)
{
    if (id.isNull()) { return; }
    for (S32 i = 0; i < (S32)mPeople.size(); ++i)
    {
        if (mPeople[i]->id == id)
        {
            mCurrent = i;
            return;
        }
    }
    std::unique_ptr<Person> p(new Person());
    p->id = id;
    p->adsAsked = true;
    mPeople.push_back(std::move(p));
    mCurrent = (S32)mPeople.size() - 1;
    mTab = T_BIO;
    // the person is in the list before any answer can arrive: a name that is cached answers at once
    Person* person = mPeople.back().get();
    LLAvatarName cached;
    if (LLAvatarNameCache::get(id, &cached)) { onName(id, cached); }
    else { person->nameConn = LLAvatarNameCache::get(id, boost::bind(&KVProfileView::onName, this, _1, _2)); }
    LLAvatarPropertiesProcessor* proc = LLAvatarPropertiesProcessor::getInstance();
    proc->addObserver(id, this);
    proc->sendAvatarPropertiesRequest(id);
    proc->sendAvatarClassifiedsRequest(id);
}

// a new pick of yours at a place chosen elsewhere (the Place Profile, a landmark), filled in from what is known of it
void KVProfileView::createPick(const LLPickData& d)
{
    openPerson(gAgentID);
    Person* p = cur();
    if (!p || !isSelf(*p)) { return; }
    mPE = PickEdit();
    mPE.isNew = true;
    mPE.pos = d.pos_global;
    mPE.parcel = d.parcel_id;
    mPE.name = d.name.empty() ? d.sim_name : d.name;
    mPE.desc = d.desc;
    mPE.snapshot = d.snapshot_id;
    mPE.sim = d.sim_name;
    mPE.img.set(mPE.snapshot);
    mTab = T_PICKS;
    startEdit(E_PICK);
}

void KVProfileView::closePerson(S32 index)
{
    if (index < 0 || index >= (S32)mPeople.size()) { return; }
    Person& p = *mPeople[index];
    p.nameConn.disconnect();
    p.partnerConn.disconnect();
    if (LLAvatarPropertiesProcessor::instanceExists()) { LLAvatarPropertiesProcessor::getInstance()->removeObserver(p.id, this); }
    mPeople.erase(mPeople.begin() + index);
    if (mPeople.empty())
    {
        if (LLFloater* fl = getParentByType<LLFloater>()) { fl->closeFloater(); }
        return;
    }
    if (mCurrent > index || mCurrent >= (S32)mPeople.size()) { mCurrent = std::max(0, mCurrent - 1); }
}

void KVProfileView::onName(const LLUUID& id, const LLAvatarName& name)
{
    if (Person* p = find(id))
    {
        p->display = name.getDisplayName();
        p->user = name.getUserName();
        p->legacy = name.getLegacyName();
        p->account = name.getAccountName();
        if (p->account.empty()) { p->account = LLCacheName::buildUsername(name.getDisplayName()); }
        else { LLStringUtil::replaceChar(p->account, ' ', '.'); }
        p->nameReady = true;
    }
}

void KVProfileView::onPartnerName(const LLUUID& id, const LLAvatarName& name)
{
    for (auto& p : mPeople)
    {
        if (p->data.partner_id == id) { p->partnerName = name.getDisplayName(); }
    }
}

bool KVProfileView::isOnline(const Person& p) const
{
    if (isSelf(p)) { return true; }
    return LLAvatarTracker::instance().isBuddyOnline(p.id) || (p.haveProps && (p.data.flags & AVATAR_ONLINE));
}

std::string KVProfileView::accountTypeOf(const Person& p) const
{
    return p.haveProps ? LLAvatarPropertiesProcessor::accountType(&p.data) : std::string();
}

void KVProfileView::processProperties(void* data, EAvatarProcessorType type)
{
    if (!data) { return; }
    switch (type)
    {
    case APT_PROPERTIES:
    {
        const LLAvatarData* d = static_cast<const LLAvatarData*>(data);
        Person* p = find(d->avatar_id);
        if (!p) { break; }
        p->data = *d;
        p->haveProps = true;
        p->photo.set(d->image_id);
        p->flPhoto.set(d->fl_image_id);
        p->insignia.assign(d->group_list.size(), Img());
        S32 i = 0;
        for (const LLAvatarData::LLGroupData& g : d->group_list) { p->insignia[i++].set(g.group_insignia_id); }
        // the picks: what is known now keeps its details
        std::vector<Pick> picks;
        for (const LLAvatarData::pick_data_t& pd : d->picks_list)
        {
            Pick pk;
            for (const Pick& old : p->picks) { if (old.id == pd.first) { pk = old; } }
            pk.id = pd.first;
            pk.name = pd.second;
            picks.push_back(pk);
            if (!pk.have) { LLAvatarPropertiesProcessor::getInstance()->sendPickInfoRequest(p->id, pd.first); }
        }
        p->picks = picks;
        if (d->partner_id.notNull() && !p->partnerAsked)
        {
            p->partnerAsked = true;
            p->partnerConn = LLAvatarNameCache::get(d->partner_id, boost::bind(&KVProfileView::onPartnerName, this, _1, _2));
        }
        break;
    }
    case APT_PICK_INFO:
    {
        const LLPickData* d = static_cast<const LLPickData*>(data);
        Person* p = find(d->creator_id);
        if (!p) { break; }
        for (Pick& pk : p->picks)
        {
            if (pk.id == d->pick_id)
            {
                pk.d = *d;
                pk.have = true;
                pk.name = d->name;
                pk.img.set(d->snapshot_id);
            }
        }
        break;
    }
    case APT_CLASSIFIEDS:
    {
        const LLAvatarClassifieds* c = static_cast<const LLAvatarClassifieds*>(data);
        Person* p = find(c->target_id);
        if (!p) { break; }
        std::vector<Ad> ads;
        for (const LLAvatarClassifieds::classified_data& cd : c->classifieds_list)
        {
            Ad ad;
            for (const Ad& old : p->ads) { if (old.id == cd.classified_id) { ad = old; } }
            ad.id = cd.classified_id;
            ad.name = cd.name;
            ads.push_back(ad);
            if (!ad.have) { LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(cd.classified_id); }
        }
        p->ads = ads;
        break;
    }
    case APT_CLASSIFIED_INFO:
    {
        const LLAvatarClassifiedInfo* c = static_cast<const LLAvatarClassifiedInfo*>(data);
        Person* p = find(c->creator_id);
        if (!p) { break; }
        for (Ad& ad : p->ads)
        {
            if (ad.id == c->classified_id)
            {
                ad.d = *c;
                ad.have = true;
                ad.name = c->name;
                ad.img.set(c->snapshot_id);
            }
        }
        break;
    }
    default:
        break;
    }
}

std::vector<GroupItem> KVProfileView::groupItems(const Person& p) const
{
    std::vector<GroupItem> items;
    if (isSelf(p))
    {
        // you know every group you are in, including the ones you keep off your profile
        for (const LLGroupData& g : gAgent.mGroups)
        {
            GroupItem it;
            it.id = g.mID;
            it.name = g.mName;
            it.insignia = g.mInsigniaID;
            it.listed = g.mListInProfile;
            it.powers = g.mPowers;
            items.push_back(it);
        }
    }
    else
    {
        for (const LLAvatarData::LLGroupData& g : p.data.group_list)
        {
            GroupItem it;
            it.id = g.group_id;
            it.name = g.group_name;
            it.insignia = g.group_insignia_id;
            it.powers = g.group_powers;
            it.title = g.group_title;
            items.push_back(it);
        }
    }
    return items;
}

void KVProfileView::ensureInsignia(Person& p, const std::vector<GroupItem>& items)
{
    p.insignia.resize(items.size());
    for (size_t i = 0; i < items.size(); ++i) { p.insignia[i].set(items[i].insignia); }
}

// +--------------------------------------------------------------------------+
// | EDITING                                                                  |
// +--------------------------------------------------------------------------+

// [S24] searched for by name until found, then reached by handle
template <class T> static T* keptProfileChild(LLHandle<LLView>& kept, const LLView* root, const char* name)
{
    if (!root) { return nullptr; }
    if (LLView* v = kept.get()) { return static_cast<T*>(v); }
    T* found = root->findChild<T>(name);
    if (found) { kept = static_cast<LLView*>(found)->getHandle(); }
    return found;
}

LLLineEditor* KVProfileView::titleEditor()
{
    return keptProfileChild<LLLineEditor>(mTitleBox, getParentByType<LLFloater>(), "edit_title");
}

LLTextEditor* KVProfileView::editor()
{
    return keptProfileChild<LLTextEditor>(mEditorBox, getParentByType<LLFloater>(), "edit_text");
}

void KVProfileView::startEdit(S32 kind)
{
    Person* p = cur();
    if (!p || kind == E_NONE) { return; }
    mEditKind = kind;
    mEditId = p->id;
    mEditFresh = true;
    p->scroll[mTab] = 0;
}

// the text goes to the profile service when kept, and into what is shown at once
void KVProfileView::endEdit(bool save)
{
    LLTextEditor* ed = editor();
    Person* p = find(mEditId);
    if (save && ed && p)
    {
        const std::string text = ed->getValue().asString();
        if (mEditKind == E_ABOUT)
        {
            if (putProfile(p->id, "sl_about_text", text)) { p->data.about_text = text; toast(kvtr("Saved your about text")); }
        }
        else if (mEditKind == E_RL)
        {
            if (putProfile(p->id, "fl_about_text", text)) { p->data.fl_about_text = text; toast(kvtr("Saved your real life text")); }
        }
        else if (mEditKind == E_NOTES)
        {
            if (putProfile(p->id, "notes", text)) { p->data.notes = text; toast(kvtr("Saved your notes")); }
        }
        else if (mEditKind == E_PICK)
        {
            savePick(*p);
        }
    }
    mEditKind = E_NONE;
    mEditWanted = false;
    if (ed) { ed->setVisible(false); }
    if (LLLineEditor* te = titleEditor()) { te->setVisible(false); }
}

// lays text with its web addresses coloured, underlined and clickable; returns the height used
S32 KVProfileView::drawLinked(const LinkLayout& lay, DXFont* font, S32 x, S32 y, const LLColor4& base, bool in_pane, S32 max_lines)
{
    const S32 step = mLh + 2;
    // links outside a pane lie on the picture viewer's black dimming
    const LLColor4 toward = in_pane ? kvpalette::veil(1.f) : LLColor4::white;
    const LLColor4 link = mix(mA, toward, 0.25f);
    S32 shown = 0;
    for (const LinkSeg& sg : lay.segs)
    {
        if (sg.line >= max_lines) { break; }
        shown = std::max(shown, sg.line + 1);
        const S32 sy = y - sg.line * step;
        const S32 sw = font->getWidth(sg.text);
        if (sg.url.empty())
        {
            addText(mText, sg.text, font, x + sg.x, sy, base);
            continue;
        }
        const LLRect r(x + sg.x, sy, x + sg.x + sw, sy - mLh);
        const bool hov = over(r);
        const LLColor4 c = hov ? toward : link;
        addText(mText, sg.text, font, x + sg.x, sy, c);
        dx_line_2d(r.mLeft, r.mBottom - 1, r.mRight, r.mBottom - 1, withAlpha(c, 0.7f));
        if (in_pane) { paneHit(r, H_LINK, 0, 0, sg.url); }
        else { addHit(r, H_LINK, 0, 0, sg.url); }
        if (hov) { setToolTip(LLStringExplicit(sg.url)); }
    }
    return std::max(1, std::min(lay.lines, max_lines)) * step;
}

// puts the real text box over the card that is being edited, or hides it
void KVProfileView::syncEditor()
{
    LLTextEditor* ed = editor();
    if (!ed) { return; }
    LLLineEditor* te = titleEditor();
    if (mEditKind == E_NONE || !mEditWanted)
    {
        if (ed->getVisible()) { ed->setVisible(false); }
        if (te && te->getVisible()) { te->setVisible(false); }
        return;
    }
    if (mEditKind == E_PICK && te)
    {
        LLRect tr = mTitleRect;
        tr.translate(getRect().mLeft, getRect().mBottom);
        if (!(te->getRect() == tr)) { te->setShape(tr); }
        if (mEditFresh) { te->setText(LLStringExplicit(mPE.name)); }
        if (!te->getVisible()) { te->setVisible(true); }
    }
    LLRect r = mEditRect;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(ed->getRect() == r)) { ed->setShape(r); }
    if (mEditFresh)
    {
        Person* p = find(mEditId);
        std::string text;
        if (p) { text = mEditKind == E_ABOUT ? p->data.about_text : (mEditKind == E_RL ? p->data.fl_about_text : p->data.notes); }
        if (mEditKind == E_PICK) { text = mPE.desc; }
        ed->setText(LLStringExplicit(text));
        ed->setVisible(true);
        ed->setFocus(true);
        mEditFresh = false;
    }
    else if (!ed->getVisible())
    {
        ed->setVisible(true);
    }
    mEditWanted = false;
}

// puts the browser over the web profile card, or hides it
void KVProfileView::syncWeb()
{
    LLMediaCtrl* web = keptProfileChild<LLMediaCtrl>(mWebBox, getParentByType<LLFloater>(), "profile_html");
    if (!web) { return; }
    Person* p = cur();
    const std::string url = p ? feedUrlOf(*p) : std::string();
    const bool show = mWebWanted && !url.empty() && !mViewer.open && !mMenu.open;
    if (!show)
    {
        if (web->getVisible()) { web->setVisible(false); }
        return;
    }
    LLRect r = mWebRect;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(web->getRect() == r)) { web->setShape(r); }
    if (!web->getVisible()) { web->setVisible(true); }
    if (mWebUrl != url)
    {
        mWebUrl = url;
        web->navigateTo(mWebUrl, "text/html");
    }
}

// a text for where a pick is
static std::string placeText(const std::string& sim, const LLVector3d& pos)
{
    return llformat("%s (%d, %d, %d)", sim.c_str(), (S32)std::fmod(pos.mdV[0], 256.0), (S32)std::fmod(pos.mdV[1], 256.0), (S32)pos.mdV[2]);
}

// an existing pick of yours, or a new one at the place you stand
void KVProfileView::startPickEdit(S32 index)
{
    Person* p = cur();
    if (!p || !isSelf(*p)) { return; }
    mPE = PickEdit();
    if (index >= 0 && index < (S32)p->picks.size())
    {
        const Pick& pk = p->picks[index];
        if (!pk.have) { toast(kvtr("This pick is still loading")); return; }
        mPE.pick_id = pk.id;
        mPE.parcel = pk.d.parcel_id;
        mPE.snapshot = pk.d.snapshot_id;
        mPE.pos = pk.d.pos_global;
        mPE.name = pk.d.name;
        mPE.desc = pk.d.desc;
        mPE.sim = pk.d.sim_name;
    }
    else
    {
        mPE.isNew = true;
        mPE.pos = gAgent.getPositionGlobal();
        std::string region;
        if (LLViewerRegion* r = gAgent.getRegion()) { region = r->getName(); }
        if (LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel())
        {
            mPE.parcel = parcel->getID();
            mPE.name = parcel->getName();
            mPE.desc = parcel->getDesc();
            mPE.snapshot = parcel->getSnapshotID();
        }
        if (mPE.name.empty()) { mPE.name = region; }
        mPE.sim = region;
    }
    mPE.img.set(mPE.snapshot);
    mTab = T_PICKS;
    startEdit(E_PICK);
}

void KVProfileView::savePick(Person& p)
{
    LLLineEditor* te = titleEditor();
    LLTextEditor* ed = editor();
    if (!te || !ed) { return; }
    if (mPE.pick_id.isNull()) { mPE.pick_id.generate(); }
    LLPickData d;
    d.agent_id = gAgentID;
    d.session_id = gAgent.getSessionID();
    d.pick_id = mPE.pick_id;
    d.creator_id = gAgentID;
    d.top_pick = false;
    d.parcel_id = mPE.parcel;
    d.name = te->getText();
    d.desc = ed->getValue().asString();
    d.snapshot_id = mPE.snapshot;
    d.pos_global = mPE.pos;
    d.sort_order = 0;
    d.enabled = true;
    d.sim_name = mPE.sim;
    LLAvatarPropertiesProcessor::getInstance()->sendPickInfoUpdate(&d);
    if (mPE.isNew) { LLAgentPicksInfo::getInstance()->incrementNumberOfPicks(); }
    // what is shown follows at once; the answer from the server confirms it
    Pick* target = nullptr;
    for (Pick& pk : p.picks) { if (pk.id == d.pick_id) { target = &pk; } }
    if (!target)
    {
        p.picks.push_back(Pick());
        target = &p.picks.back();
        target->id = d.pick_id;
    }
    target->name = d.name;
    target->d = d;
    target->have = true;
    target->img.set(d.snapshot_id);
    toast(mPE.isNew ? kvtr("Pick created") : kvtr("Pick saved"));
}

void KVProfileView::removePick(const LLUUID& person, const LLUUID& pick_id)
{
    Person* p = find(person);
    if (!p) { return; }
    for (size_t i = 0; i < p->picks.size(); ++i)
    {
        if (p->picks[i].id == pick_id) { p->picks.erase(p->picks.begin() + i); break; }
    }
    LLAvatarPropertiesProcessor::getInstance()->sendPickDelete(pick_id);
    LLAgentPicksInfo::getInstance()->decrementNumberOfPicks();
    toast(kvtr("Pick deleted"));
}

// the notification answer cannot hold the view, so it asks the window for it
void removePickFor(const LLUUID& person, const LLUUID& pick_id)
{
    if (LLFloater* fl = LLFloaterReg::findInstance("kv_profile"))
    {
        if (KVProfileView* v = fl->findChild<KVProfileView>("profile_view")) { v->removePick(person, pick_id); }
    }
}

// a change to one field of the profile; the reply to a picture change asks for the profile again
bool KVProfileView::putProfile(const LLUUID& id, const std::string& key, const LLSD& value, bool refresh)
{
    const std::string cap_url = gAgent.getRegionCapability("AgentProfile");
    if (cap_url.empty())
    {
        toast(kvtr("Cannot save: the profile service is not available yet"));
        return false;
    }
    std::function<void(bool)> done;
    if (refresh)
    {
        done = [id](bool ok) { if (ok && LLAvatarPropertiesProcessor::instanceExists()) { LLAvatarPropertiesProcessor::getInstance()->sendAvatarPropertiesRequest(id); } };
    }
    LLCoros::instance().launch("kvPutProfileCoro", boost::bind(putProfileCoro, cap_url, id, LLSD().with(key, value), done));
    return true;
}

// the inventory texture picker, as the classic profile uses it, for the profile picture or the real life one
void KVProfileView::pickPicture(S32 which)
{
    Person* p = cur();
    LLFloater* parent = getParentByType<LLFloater>();
    if (!p || !parent || !isSelf(*p)) { return; }
    if (LLFloater* open = mPickerHandle.get())
    {
        open->setMinimized(false);
        open->setVisibleAndFrontmost(true);
        return;
    }
    const LLUUID current = which == 0 ? p->data.image_id : (which == 1 ? p->data.fl_image_id : mPE.snapshot);
    getWindow()->setCursor(UI_CURSOR_WAIT);
    LLFloaterTexturePicker* picker = new LLFloaterTexturePicker(this, current, LLUUID::null, current, false, false, which == 0 ? kvtr("SELECT PHOTO") : (which == 1 ? kvtr("SELECT REAL LIFE PHOTO") : kvtr("SELECT PICK PICTURE")), PERM_NONE, PERM_NONE, false, NULL, PICK_TEXTURE);
    mPickerHandle = picker->getHandle();
    const LLUUID self = p->id;
    picker->setOnFloaterCommitCallback([this, which, self](LLTextureCtrl::ETexturePickOp op, LLPickerSource, const LLUUID& asset_id, const LLUUID&, const LLUUID&)
    {
        if (op != LLTextureCtrl::TEXTURE_SELECT) { return; }
        Person* q = find(self);
        if (!q) { return; }
        if (which == 2) { mPE.snapshot = asset_id; mPE.img.set(asset_id); return; }
        if (putProfile(self, which == 0 ? "sl_image_id" : "fl_image_id", asset_id, true))
        {
            if (which == 0) { q->data.image_id = asset_id; q->photo.set(asset_id); }
            else { q->data.fl_image_id = asset_id; q->flPhoto.set(asset_id); }
            toast(kvtr("Picture changed"));
        }
    });
    picker->setLocalTextureEnabled(false);
    picker->setBakeTextureEnabled(false);
    picker->setCanApply(false, true, false);
    parent->addDependentFloater(mPickerHandle);
    picker->openFloater();
    picker->setFocus(true);
}

// the three window sizes
void KVProfileView::applySize(S32 which)
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    const bool popped = LLFloaterPopoutManager::isPoppedOut("kv_profile");
    static const S32 kW[3] = { 380, 520, 880 };
    static const S32 kH[3] = { 360, 470, 720 };
    LLRect r = fl->getRect();
    r.mRight = r.mLeft + kW[which];
    r.mBottom = r.mTop - kH[which];
    fl->setShape(r, true);
    if (!popped && gFloaterView) { gFloaterView->adjustToFitScreen(fl, false); }
}

// +--------------------------------------------------------------------------+
// | SMALL PIECES                                                             |
// +--------------------------------------------------------------------------+

void KVProfileView::addHit(const LLRect& r, S32 kind, S32 a, S32 b, const std::string& text)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.b = b;
    h.text = text;
    mHits.push_back(std::move(h));
}

void KVProfileView::toast(const std::string& text)
{
    mToast = text;
    mToastUntil = LLTimer::getElapsedSeconds() + 1.8;
}

// done is the whole message to show once the text is on the clipboard
void KVProfileView::copy(const std::string& text, const std::string& done)
{
    if (LLWindow* w = getWindow()) { w->copyTextToClipboard(utf8str_to_wstring(text)); }
    toast(done);
}

S32 KVProfileView::chip(const LLRect& r, const std::string& label, bool on, const LLColor4& tint, bool hover)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const bool down = hover && lit(r);
    if (!kvui::plate(r, tint, true, hover, down, on, false))
    {
        dx_rect_2d(r, down ? withAlpha(tint, 0.8f) : (on ? withAlpha(tint, 0.34f) : (hover ? withAlpha(tint, 0.22f) : kvpalette::veil(0.05f))), true);
        dx_rect_2d(r, down ? withAlpha(tint, 1.f) : (on || hover ? withAlpha(tint, 0.9f) : kvpalette::veil(0.16f)), false);
    }
    addText(mText, label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, on || hover ? kText : kDim, DXFont::HCENTER, DXFont::VCENTER);
    return r.getWidth();
}

// a button at (x, top y); returns where it ended up so the next can follow
LLRect KVProfileView::button(S32 x, S32 y, const std::string& label, bool main, S32 kind, S32 a, const std::string& text)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 w = sm->getWidth(label) + 22;
    const S32 h = mLh + 10;
    const LLRect r(x, y, x + w, y - h);
    const bool hov = over(r);
    const bool down = hov && lit(r);
    // lit only under the pointer, and fully lit while pressed; a main button differs by its brighter text only
    if (!kvui::plate(r, mA, true, hov, down, false, main))
    {
        dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : kvpalette::veil(0.07f)), true);
        dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : kvpalette::veil(main ? 0.3f : 0.16f)), false);
    }
    addText(mText, label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, kText, DXFont::HCENTER, DXFont::VCENTER);
    addHit(r, kind, a, 0, text);
    return r;
}

void KVProfileView::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.07f), mix(kGlass, tint, 0.03f));
    outlineChamfer(r, 6, withAlpha(tint, 0.22f));
}

void KVProfileView::cardTitle(S32 x, S32 y, const std::string& title, const std::string& note, S32 right, const LLColor4& tint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const std::string up = upperText(title);
    addText(mText, up, bold, x, y, mix(tint, kvpalette::veil(1.f), 0.45f));
    if (!note.empty()) { addText(mText, note, sm, right, y, kMute, DXFont::RIGHT); }
}

// the stylised tab icons, drawn from short thick lines; they sit on a 24 unit grid scaled to 'size'
void KVProfileView::icon(S32 tab, S32 cx, S32 cy, S32 size, const LLColor4& color, bool glow)
{
    const F32 k = (F32)size / 24.f;
    auto P = [&](F32 x, F32 y) { return LLVector2((F32)cx + (x - 12.f) * k, (F32)cy - (y - 12.f) * k); };
    auto stroke = [&](const std::vector<LLVector2>& pts, bool closed)
    {
        std::vector<LLVector2> q = pts;
        if (closed && !q.empty()) { q.push_back(q.front()); }
        if (glow) { ribbon(q, 1.9f * k, withAlpha(color, 0.18f)); }
        ribbon(q, 0.85f * k, color);
    };
    auto circle = [&](F32 x, F32 y, F32 r)
    {
        std::vector<LLVector2> pts;
        for (int i = 0; i <= 24; ++i) { const F32 a = 6.2831853f * (F32)i / 24.f; pts.push_back(P(x + r * std::cos(a), y + r * std::sin(a))); }
        stroke(pts, false);
    };
    switch (tab)
    {
    case T_BIO:
    {
        circle(12.f, 8.f, 3.6f);
        std::vector<LLVector2> body;
        for (int i = 0; i <= 12; ++i) { const F32 t = 3.14159265f * (F32)i / 12.f; body.push_back(P(12.f - 7.5f * std::cos(t), 20.f - 6.f * std::sin(t))); }
        stroke(body, false);
        break;
    }
    case T_FEED:
    {
        for (F32 R : { 14.f, 8.f })
        {
            std::vector<LLVector2> arc;
            for (int i = 0; i <= 10; ++i) { const F32 a = 1.5707963f * (F32)i / 10.f; arc.push_back(P(5.f + R * std::sin(a), 19.f - R * std::cos(a))); }
            stroke(arc, false);
        }
        fillCircle((F32)cx + (6.f - 12.f) * k, (F32)cy - (18.f - 12.f) * k, 1.6f * k, color);
        break;
    }
    case T_PICKS:
    {
        std::vector<LLVector2> pin;
        for (int i = 0; i <= 14; ++i) { const F32 t = 3.14159265f * (1.f - (F32)i / 14.f); pin.push_back(P(12.f + 6.f * std::cos(t), 10.5f - 6.f * std::sin(t))); }
        pin.push_back(P(12.f, 21.f));
        stroke(pin, true);
        circle(12.f, 10.5f, 2.2f);
        break;
    }
    case T_ADS:
    {
        stroke({ P(4.f, 4.5f), P(11.5f, 4.5f), P(20.5f, 13.5f), P(13.5f, 20.5f), P(4.f, 11.f) }, true);
        circle(8.f, 9.f, 1.3f);
        break;
    }
    case T_RL:
    {
        stroke({ P(5.f, 7.f), P(19.f, 7.f), P(21.f, 9.f), P(21.f, 17.f), P(19.f, 19.f), P(5.f, 19.f), P(3.f, 17.f), P(3.f, 9.f) }, true);
        stroke({ P(8.5f, 7.f), P(9.9f, 4.8f), P(14.1f, 4.8f), P(15.5f, 7.f) }, false);
        circle(12.f, 13.f, 3.2f);
        break;
    }
    case T_NOTES:
    {
        stroke({ P(5.f, 19.f), P(6.f, 15.f), P(16.5f, 4.5f), P(19.2f, 7.2f), P(8.8f, 17.7f) }, true);
        stroke({ P(13.8f, 7.2f), P(16.7f, 10.1f) }, false);
        break;
    }
    default:
    {
        stroke({ P(9.f, 4.f), P(7.f, 5.f), P(7.f, 9.f), P(5.f, 12.f), P(7.f, 15.f), P(7.f, 19.f), P(9.f, 20.f) }, false);
        stroke({ P(15.f, 4.f), P(17.f, 5.f), P(17.f, 9.f), P(19.f, 12.f), P(17.f, 15.f), P(17.f, 19.f), P(15.f, 20.f) }, false);
        break;
    }
    }
}

// +--------------------------------------------------------------------------+
// | THE WINDOW                                                               |
// +--------------------------------------------------------------------------+

namespace
{
    enum Act { A_IM = 1, A_CALL, A_OFFERTP, A_TPREQ, A_PAY, A_FRIEND, A_UNFRIEND, A_EDIT, A_SHARE, A_MAP, A_BLOCK, A_REPORT, A_INVITE, A_WEB, A_OPENCLASSIC };
    enum CopyItem { C_DISPLAY = 1, C_USER, C_KEY, C_LINK, C_ALL };
}

void KVProfileView::draw()
{
    themeColors(kvui::windowTheme(this), mA, mB);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    mLayout = mW >= kFullW ? L_FULL : (mW >= kStdW ? L_STD : L_MINI);
    mHits.clear();
    mHoverPick = -1;
    mEditWanted = false;
    mWebWanted = false;
    setToolTip(LLStringExplicit(std::string()));   // a hover sets its own again below
    // an edit ends when its tab or its person is left
    if (mEditKind != E_NONE)
    {
        const S32 tab_of_edit = mEditKind == E_ABOUT ? T_BIO : (mEditKind == E_RL ? T_RL : (mEditKind == E_PICK ? T_PICKS : T_NOTES));
        if (!cur() || cur()->id != mEditId || mTab != tab_of_edit) { endEdit(false); }
    }

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, kvui::glassFill(kBg), true);
    LLLocalClipRect clip(rect);

    Person* p = cur();
    if (!p)
    {
        LLView::draw();
        return;
    }

    // where everything goes
    const S32 people_h = mPeople.size() > 1 ? mLh + 14 : 0;
    const S32 hero_top = mH - people_h;
    const S32 hero_h = heroHeight();
    const S32 body_top = hero_top - hero_h;
    const S32 strip_h = mLayout == L_FULL ? 0 : 38;
    const LLRect pane_area(mLayout == L_FULL ? kRailW : 0, body_top - strip_h, mW, 0);

    // the content first, so the header and the tabs sit over whatever is scrolled under them
    drawPane(*p, pane_area);

    // the header, the tabs and the people
    drawHero(*p, hero_top);
    if (mLayout == L_FULL) { drawTabs(*p, LLRect(0, body_top, kRailW, 0), true); }
    else { drawTabs(*p, LLRect(0, body_top, mW, body_top - strip_h), false); }
    drawPeopleTabs(mH);
    flushText(mText);

    syncEditor();
    syncWeb();
    drawMenu();
    drawViewer();
    drawToast();
    LLView::draw();
}

// the header is as tall as the names, the facts and the buttons need, and never shorter than the picture
S32 KVProfileView::heroHeight() const
{
    if (mLayout == L_FULL) { return 168 + 2 * kPad; }
    const S32 photo = mLayout == L_STD ? 92 : 52;
    DXFont* nf = mLayout == L_MINI ? DXFont::getFontSansSerifBold() : DXFont::getFontSansSerifBig();
    S32 col = (kPad - 2) + nf->getLineHeight() + 2 + (mLh + 6);
    if (mLayout != L_MINI) { col += (mLh + 6) + 6; }
    col += (mLh + 10) + kPad;
    return std::max(photo + 2 * kPad - 4, col);
}

// one tab for each profile that is open; what does not fit goes behind a +N
S32 KVProfileView::drawPeopleTabs(S32 top)
{
    if (mPeople.size() < 2) { return 0; }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 h = mLh + 14;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), kBar, true);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(mA, 0.35f));

    const S32 n = (S32)mPeople.size();
    std::vector<S32> widths(n);
    for (S32 i = 0; i < n; ++i)
    {
        const Person& q = *mPeople[i];
        const std::string name = q.nameReady ? q.display : std::string("...");
        const bool active = i == mCurrent;
        if (active) { widths[i] = 26 + 6 + std::min(110, sm->getWidth(name)) + 10 + 18; }
        else if (mLayout == L_MINI) { widths[i] = 26 + 10; }
        else { widths[i] = 26 + 6 + std::min(84, sm->getWidth(name)) + 12; }
    }
    const S32 avail = mW - 12;
    const S32 more_w = 36;
    std::vector<S32> shown;
    S32 used = 0;
    for (S32 i = 0; i < n; ++i)
    {
        const bool remain_after = i + 1 < n;
        if (used + widths[i] + 2 + (remain_after ? more_w : 0) > avail && !shown.empty()) { break; }
        shown.push_back(i);
        used += widths[i] + 2;
    }
    if (std::find(shown.begin(), shown.end(), mCurrent) == shown.end() && !shown.empty()) { shown.back() = mCurrent; }
    mHiddenPeople.clear();
    for (S32 i = 0; i < n; ++i) { if (std::find(shown.begin(), shown.end(), i) == shown.end()) { mHiddenPeople.push_back(i); } }
    S32 x = 6;
    for (S32 i : shown)
    {
        const Person& q = *mPeople[i];
        const bool active = i == mCurrent;
        const LLRect r(x, top - 4, x + widths[i], top - h + (active ? -1 : 0));
        const bool hov = over(r);
        if (active)
        {
            dx_rect_2d(r, kBg, true);
            dx_line_2d(r.mLeft, r.mBottom, r.mLeft, r.mTop, withAlpha(mA, 0.4f));
            dx_line_2d(r.mRight, r.mBottom, r.mRight, r.mTop, withAlpha(mA, 0.4f));
            dx_line_2d(r.mLeft, r.mTop, r.mRight, r.mTop, withAlpha(mA, 0.4f));
        }
        else if (hov) { dx_rect_2d(r, kvpalette::veil(0.07f), true); }
        else { dx_rect_2d(r, kvpalette::veil(0.035f), true); }
        const S32 cx = r.mLeft + 6 + 11;
        const S32 cy = (r.mTop + r.mBottom) / 2 + (active ? 0 : 0);
        fillCircle((F32)cx, (F32)cy, 11.f, tintFor(q.id.asString()), 24);
        addText(mText, initials(q.nameReady ? q.display : std::string("?")), DXFont::getFontSansSerifSmall(), cx, cy, LLColor4(1.f, 1.f, 1.f, 0.92f), DXFont::HCENTER, DXFont::VCENTER);
        fillCircle((F32)cx + 8.f, (F32)cy - 8.f, 5.f, kBar, 16);
        fillCircle((F32)cx + 8.f, (F32)cy - 8.f, 3.5f, isOnline(q) ? kGood : kMute, 16);
        if (active || mLayout != L_MINI)
        {
            const std::string name = q.nameReady ? q.display : std::string("...");
            addText(mText, fitText(sm, name, active ? 110 : 84), sm, cx + 17, cy, active ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
        }
        addHit(r, H_PERSON, i);   // before the close box: a later hit wins
        if (active || hov)
        {
            const LLRect xr(r.mRight - 18, r.mTop - 3, r.mRight - 3, r.mBottom + 3);
            addText(mText, "x", sm, (xr.mLeft + xr.mRight) / 2, (xr.mTop + xr.mBottom) / 2, over(xr) ? kBad : kMute, DXFont::HCENTER, DXFont::VCENTER);
            addHit(xr, H_PERSON_CLOSE, i);
        }
        x += widths[i] + 2;
    }
    if ((S32)shown.size() < n)
    {
        const LLRect r(x, top - 4, x + more_w, top - h);
        chip(r, llformat("+%d", n - (S32)shown.size()), false, mA, over(r));
        addHit(r, H_PERSON_MORE);
    }
    return h;
}

// the header: the picture, the names, a few facts and the buttons
S32 KVProfileView::drawHero(Person& p, S32 top)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* big = DXFont::getFontSansSerifBig();
    const S32 photo = mLayout == L_FULL ? 168 : (mLayout == L_STD ? 92 : 52);
    const S32 hero_h = heroHeight();
    const LLColor4 tint = tintFor(p.id.asString());
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    fillChamfer(LLRect(0, top, mW, top - hero_h), 0, mix(kBg, tint, 0.30f), kBg);

    const LLRect pr(kPad, top - kPad, kPad + photo, top - kPad - photo);
    p.photo.draw(pr, tint);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    outlineChamfer(pr, mLayout == L_MINI ? 3 : 8, kvpalette::veil(over(pr) ? 0.8f : 0.3f));
    if (mLayout == L_FULL)
    {
        const std::string type = accountTypeOf(p);
        if (!type.empty())
        {
            const S32 bw = sm->getWidth(type) + 14;
            const LLRect br(pr.mLeft + 6, pr.mTop - 6, pr.mLeft + 6 + bw, pr.mTop - 6 - (mLh + 4));
            dx_rect_2d(br, withAlpha(kWarn, 0.9f), true);
            addText(mText, type, sm, (br.mLeft + br.mRight) / 2, (br.mTop + br.mBottom) / 2, kvpalette::light() ? kvpalette::tone(kvpalette::T_INK) : LLColor4(0.1f, 0.06f, 0.02f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
        }
    }
    addHit(pr, H_PHOTO);
    // your own picture can be changed from here
    if (isSelf(p) && mLayout != L_MINI)
    {
        const std::string label = kvtr("Change");
        const S32 cw = sm->getWidth(label) + 16;
        const LLRect cr(pr.mLeft + 4, pr.mBottom + 4 + (mLh + 6), pr.mLeft + 4 + cw, pr.mBottom + 4);
        chip(cr, label, false, mA, over(cr));
        addHit(cr, H_CHANGEPIC, 0);
    }

    // the size and the colours, top right
    const S32 right_edge = mW - kPad;
    S32 cluster_left = right_edge;
    {
        const S32 ch = mLh + 8;
        const S32 cy = top - 6;
        const bool popped = false;
        const S32 now = mLayout == L_FULL ? 2 : (mLayout == L_STD ? 1 : 0);
        static const char* const kSizeTips[3] = { KVTR_NOOP("Compact size"), KVTR_NOOP("Normal size"), KVTR_NOOP("Full size") };
        S32 sx = right_edge;
        for (S32 s = 2; s >= 0; --s)
        {
            const LLRect r(sx - 26, cy, sx, cy - ch);
            const bool on = s == now;
            const bool hov = over(r) && !popped;
            if (!kvui::plate(r, mA, true, hov, false, on, false))
            {
                dx_rect_2d(r, on ? withAlpha(mA, 0.38f) : (hov ? withAlpha(mA, 0.22f) : kvpalette::veil(0.06f)), true);
                dx_rect_2d(r, on ? withAlpha(mA, 0.9f) : kvpalette::veil(0.18f), false);
            }
            const S32 g = 5 + s * 3;
            const S32 mx = (r.mLeft + r.mRight) / 2;
            const S32 my = (r.mTop + r.mBottom) / 2;
            dx_rect_2d(LLRect(mx - g / 2, my + g / 2 - 1, mx + g / 2 + 1, my - g / 2), on || hov ? kText : (popped ? kMute : kDim), false);
            if (!popped) { addHit(r, H_SIZE, s); }
            if (hov) { setToolTip(LLStringExplicit(kvtr(kSizeTips[s]))); }
            sx -= 27;
        }
        // the colour scheme, the same as the other S24 windows
        const S32 theme = kvui::windowTheme(this);
        const std::string label = mLayout == L_MINI ? std::string("DISP") : std::string("DISP: ") + themeName(theme);
        const S32 tw = sm->getWidth(label) + 18;
        const LLRect tr(sx - 6 - tw, cy, sx - 6, cy - ch);
        chip(tr, label, false, mA, over(tr));
        addHit(tr, H_THEME);
        if (over(tr)) { setToolTip(LLStringExplicit(kvtr("Change the colour scheme"))); }
        cluster_left = tr.mLeft;
    }

    const S32 x0 = pr.mRight + 14;
    const S32 x1 = mW - kPad;
    S32 y = top - kPad - 2;

    // the names
    const std::string name = p.nameReady ? p.display : kvtr("Loading...");
    DXFont* nf = mLayout == L_MINI ? bold : big;
    const S32 nh = nf->getLineHeight();
    const S32 name_right = std::max(x0 + 60, cluster_left - 10);
    addText(mText, fitText(nf, name, name_right - x0), nf, x0, y, p.nameReady ? kText : kMute);
    if (p.nameReady) { addHit(LLRect(x0, y, std::min(name_right, x0 + nf->getWidth(name)), y - nh), H_COPY, 0, 0, p.display); }
    y -= nh + 2;
    {
        std::string line = p.user;
        S32 lx = x0;
        if (!line.empty())
        {
            addText(mText, fitText(sm, line, x1 - x0), sm, lx, y, kDim);
            addHit(LLRect(lx, y, std::min(x1, lx + sm->getWidth(line)), y - mLh), H_COPY, 1, 0, p.user);
            lx += sm->getWidth(line) + 14;
        }
        if (mLayout == L_FULL)
        {
            const std::string key = p.id.asString();
            addText(mText, key.substr(0, 8) + "...", sm, lx, y, kMute);
            const std::string label = kvtr("copy key");
            const LLRect kr(lx + sm->getWidth(key.substr(0, 8) + "...") + 8, y, lx + sm->getWidth(key.substr(0, 8) + "...") + 8 + sm->getWidth(label), y - mLh);
            addText(mText, label, sm, kr.mLeft, y, over(kr) ? mA : kMute);
            addHit(kr, H_COPY, 2, 0, key);
        }
    }
    y -= mLh + 6;

    // a few facts
    if (mLayout != L_MINI)
    {
        S32 fx = x0;
        const S32 fh = mLh + 6;
        auto fact = [&](const std::string& label, const LLColor4& dot, bool pulse, S32 hit_kind = -1)
        {
            const S32 w = sm->getWidth(label) + 26;
            if (fx + w > x1) { return; }
            const LLRect r(fx, y, fx + w, y - fh);
            dx_rect_2d(r, kvpalette::veil(0.07f), true);
            // a chip that leads somewhere lights under the pointer
            const bool lit = hit_kind >= 0 && over(r);
            dx_rect_2d(r, lit ? mA : kvpalette::veil(0.14f), false);
            if (hit_kind >= 0) { addHit(r, hit_kind); }
            const F32 beat = pulse ? 0.5f + 0.5f * std::sin((F32)LLTimer::getElapsedSeconds() * 3.f) : 0.f;
            if (pulse) { fillCircle((F32)r.mLeft + 10.f, (F32)(r.mTop + r.mBottom) / 2.f, 4.f + 3.f * beat, withAlpha(dot, 0.25f * (1.f - beat)), 16); }
            fillCircle((F32)r.mLeft + 10.f, (F32)(r.mTop + r.mBottom) / 2.f, 3.2f, dot, 16);
            addText(mText, label, sm, r.mLeft + 20, (r.mTop + r.mBottom) / 2, lit ? mA : kDim, DXFont::LEFT, DXFont::VCENTER);
            fx += w + 6;
        };
        fact(isOnline(p) ? kvtr("Online now") : kvtr("Offline"), isOnline(p) ? kGood : kMute, isOnline(p));
        if (p.haveProps && p.data.born_on.secondsSinceEpoch() > 0.0 && !p.data.hide_age) { fact(kvtrf("Born [DATE]", { { "[DATE]", formatDate(p.data.born_on) } }), fromRgb(0x5AD1FF), false); }
        if (mLayout == L_FULL && !p.partnerName.empty()) { fact(kvtrf("With [NAME]", { { "[NAME]", p.partnerName } }), fromRgb(0xFF6AC8), false, H_PARTNER); }
        for (const auto& tag : accountTags(p)) { fact(tag.first, tag.second, false); }
        y -= fh + 6;
    }

    // the buttons; the last of them sit at the bottom of the header
    const S32 bh = mLh + 10;
    const S32 by = mLayout == L_FULL ? top - hero_h + kPad + bh + 2 : y;
    S32 bx = x0;
    const bool self = isSelf(p);
    auto place = [&](const LLRect& r) { bx = r.mRight + 6; };
    if (self)
    {
        place(button(bx, by, kvtr("Edit profile"), true, H_ACTION, A_EDIT));
    }
    else
    {
        place(button(bx, by, kvtr("Message"), true, H_ACTION, A_IM));
        if (mLayout != L_MINI) { place(button(bx, by, kvtr("Call"), false, H_ACTION, A_CALL)); }
        if (mLayout == L_FULL) { place(button(bx, by, kvtr("Teleport"), false, H_ACTION, A_OFFERTP)); }
        if (mLayout != L_MINI) { place(button(bx, by, kvtr("Pay"), false, H_ACTION, A_PAY)); }
        if (mLayout != L_MINI && !LLAvatarActions::isFriend(p.id)) { place(button(bx, by, kvtr("Add friend"), false, H_ACTION, A_FRIEND)); }
    }
    {
        const LLRect mr = button(bx, by, kvtr("More"), false, H_MORE);
        place(mr);
        if (mLayout != L_MINI) { button(bx, by, kvtr("Copy"), false, H_COPYMENU); }
    }
    return hero_h;
}

// the icon tabs: a row under the header when the window is narrow, a rail down the side when it is wide
void KVProfileView::drawTabs(Person& p, const LLRect& area, bool rail)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(area, kBar, true);
    if (rail) { dx_line_2d(area.mRight, area.mTop, area.mRight, area.mBottom, withAlpha(mA, 0.25f)); }
    else { dx_line_2d(area.mLeft, area.mBottom, area.mRight, area.mBottom, withAlpha(mA, 0.25f)); }

    auto count_of = [&](S32 t) -> S32
    {
        if (t == T_PICKS) { return (S32)p.picks.size(); }
        if (t == T_ADS) { return (S32)p.ads.size(); }
        return 0;
    };
    if (rail)
    {
        S32 y = area.mTop - 8;
        for (S32 t = 0; t < T_COUNT; ++t)
        {
            const LLColor4 col = fromRgb(kTabColors[t]);
            const LLRect r(6, y, area.mRight - 6, y - 32);
            const bool sel = t == mTab;
            const bool hov = over(r);
            if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
            else if (hov) { dx_rect_2d(r, kvpalette::veil(0.05f), true); }
            icon(t, r.mLeft + 18, (r.mTop + r.mBottom) / 2, 20, sel || hov ? col : mix(col, kDim, 0.45f), sel);
            addText(mText, fitText(sm, kvtr(kTabNames[t]), r.getWidth() - 36 - (count_of(t) > 0 ? 28 : 6)), sm, r.mLeft + 36, (r.mTop + r.mBottom) / 2, sel || hov ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
            if (count_of(t) > 0) { addText(mText, llformat("%d", count_of(t)), sm, r.mRight - 8, (r.mTop + r.mBottom) / 2, kMute, DXFont::RIGHT, DXFont::VCENTER); }
            addHit(r, H_TAB, t);
            y -= 34;
        }
        return;
    }
    // the strip: icons only, except the open tab, or every name when the window is wide enough
    bool all_labels = mW >= kLabelsW;
    S32 widths[T_COUNT];
    S32 total = 0;
    auto measure = [&]()
    {
        total = 0;
        for (S32 t = 0; t < T_COUNT; ++t)
        {
            widths[t] = 34 + ((all_labels || t == mTab) ? sm->getWidth(kvtr(kTabNames[t])) + 6 : 0) + ((t == mTab || all_labels) && count_of(t) > 0 ? 18 : 0);
            total += widths[t];
        }
    };
    measure();
    // some languages have names too long to all fit at once
    if (all_labels && total > area.getWidth() - 12) { all_labels = false; measure(); }
    const S32 spare = std::max(0, area.getWidth() - 12 - total);
    const S32 gap = spare / (T_COUNT - 1);
    S32 x = area.mLeft + 6;
    const S32 top = area.mTop - 3;
    const S32 bottom = area.mBottom + 4;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        const LLColor4 col = fromRgb(kTabColors[t]);
        const LLRect r(x, top, x + widths[t], bottom);
        const bool sel = t == mTab;
        const bool hov = over(r);
        if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
        else if (hov) { dx_rect_2d(r, kvpalette::veil(0.06f), true); }
        icon(t, r.mLeft + 17, (r.mTop + r.mBottom) / 2, 20, sel || hov ? col : mix(col, kDim, 0.4f), sel);
        S32 tx = r.mLeft + 32;
        if (all_labels || sel)
        {
            addText(mText, kvtr(kTabNames[t]), sm, tx, (r.mTop + r.mBottom) / 2, kText, DXFont::LEFT, DXFont::VCENTER);
            tx += sm->getWidth(kvtr(kTabNames[t])) + 6;
            if (count_of(t) > 0) { addText(mText, llformat("%d", count_of(t)), sm, tx, (r.mTop + r.mBottom) / 2, kMute, DXFont::LEFT, DXFont::VCENTER); }
        }
        else if (count_of(t) > 0)
        {
            const std::string c = llformat("%d", count_of(t));
            const LLRect bd(r.mRight - 4 - (sm->getWidth(c) + 6), r.mTop - 1, r.mRight - 4, r.mTop - 1 - (mLh - 1));
            dx_rect_2d(bd, col, true);
            addText(mText, c, sm, (bd.mLeft + bd.mRight) / 2, (bd.mTop + bd.mBottom) / 2, LLColor4(0.02f, 0.03f, 0.05f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
        }
        addHit(r, H_TAB, t);
        x += widths[t] + gap;
    }
}

// the content of the open tab, scrolled and clipped to its own area
void KVProfileView::drawPane(Person& p, const LLRect& area)
{
    mPane = area;
    if (area.getHeight() <= 4) { return; }
    // measure first, so the scroll can be clamped
    const S32 w = area.getWidth() - 2 * kPad - 8;
    auto run = [&](bool paint, S32 y) -> S32
    {
        switch (mTab)
        {
        case T_BIO: return paneBio(p, area.mLeft + kPad, y, w, paint);
        case T_FEED: return paneFeed(p, area.mLeft + kPad, y, w, paint);
        case T_PICKS: return panePicks(p, area.mLeft + kPad, y, w, paint);
        case T_ADS: return paneAds(p, area.mLeft + kPad, y, w, paint);
        case T_RL: return paneRL(p, area.mLeft + kPad, y, w, paint);
        case T_NOTES: return paneNotes(p, area.mLeft + kPad, y, w, paint);
        default: return paneData(p, area.mLeft + kPad, y, w, paint);
        }
    };
    const S32 total = run(false, area.mTop) + 2 * kPad;
    p.contentH[mTab] = total;
    mScrollMax = std::max(0, total - area.getHeight());
    p.scroll[mTab] = std::clamp(p.scroll[mTab], 0, mScrollMax);
    {
        LLLocalClipRect clip(area);
        run(true, area.mTop + p.scroll[mTab] - kPad);
        flushText(mText);
    }
    if (total > area.getHeight())
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        const S32 track_h = area.getHeight() - 8;
        const S32 thumb_h = std::max(24, track_h * area.getHeight() / total);
        const S32 max_scroll = std::max(1, total - area.getHeight());
        const S32 thumb_top = area.mTop - 4 - (track_h - thumb_h) * p.scroll[mTab] / max_scroll;
        mTrack = LLRect(area.mRight - 9, area.mTop - 4, area.mRight - 1, area.mBottom + 4);
        kvui::scrollThumb(LLRect(area.mRight - 6, thumb_top, area.mRight - 3, thumb_top - thumb_h), mA, over(mTrack) || mDragScroll);
        addHit(mTrack, H_SCROLL);
    }
    else
    {
        mTrack = LLRect();
    }
}

// +--------------------------------------------------------------------------+
// | OVERLAYS                                                                 |
// +--------------------------------------------------------------------------+

void KVProfileView::drawMenu()
{
    if (!mMenu.open) { return; }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    S32 w = 150;
    for (const auto& it : mMenu.items) { w = std::max(w, sm->getWidth(it.first) + 30); }
    const S32 rh = mLh + 10;
    const S32 h = (S32)mMenu.items.size() * rh + 6;
    S32 left = std::clamp(mMenu.anchor.mLeft, 6, std::max(6, mW - w - 6));
    S32 top = mMenu.anchor.mBottom - 3;
    if (top - h < 4) { top = std::min(mH - 4, mMenu.anchor.mTop + h + 3); }
    const LLRect box(left, top, left + w, top - h);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(box, kBar, true);
    dx_rect_2d(box, withAlpha(mA, 0.7f), false);
    addHit(box, H_MENUITEM, -1, -1);   // a click inside the menu but off an item does nothing
    S32 y = top - 3;
    for (size_t i = 0; i < mMenu.items.size(); ++i)
    {
        const LLRect r(box.mLeft + 3, y, box.mRight - 3, y - rh);
        const bool hov = over(r);
        if (hov) { dx_rect_2d(r, withAlpha(mA, 0.26f), true); }
        addText(mText, mMenu.items[i].first, sm, r.mLeft + 9, (r.mTop + r.mBottom) / 2, hov ? kText : kDim, DXFont::LEFT, DXFont::VCENTER);
        addHit(r, H_MENUITEM, mMenu.items[i].second, (S32)i);
        y -= rh;
    }
    flushText(mText);
}

void KVProfileView::drawViewer()
{
    if (!mViewer.open) { return; }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(getLocalRect(), LLColor4(0.f, 0.f, 0.f, 0.86f), true);
    addHit(getLocalRect(), H_VIEWER, 0);
    // from the bottom: the buttons, then what it is, then the title, then the picture
    const S32 btn_h = mLh + 10;
    const LinkLayout sub_lay = layoutLinked(sm, mViewer.sub, mW - 2 * kPad);
    const S32 max_lines = std::max(1, (mH / 3) / (mLh + 2));
    const S32 sub_h = std::min(sub_lay.lines, max_lines) * (mLh + 2);
    const S32 sub_top = kPad + btn_h + 10 + sub_h - 2;
    const S32 title_top = sub_top + 3 + mBh;
    const S32 foot = title_top + 8 - kPad;
    LLRect area(kPad, mH - kPad, mW - kPad, kPad + foot);
    if (area.getWidth() < 40 || area.getHeight() < 40) { return; }
    // the picture keeps its shape: fit it into the area, or fill the area when zoomed
    F32 iw = 4.f, ih = 3.f;
    if (mViewer.img.tex.notNull() && mViewer.img.tex->getFullWidth() > 0) { iw = (F32)mViewer.img.tex->getFullWidth(); ih = (F32)mViewer.img.tex->getFullHeight(); }
    const F32 aw = (F32)area.getWidth();
    const F32 ah = (F32)area.getHeight();
    F32 scale = std::min(aw / iw, ah / ih);
    if (mViewer.zoom) { scale = std::max(aw / iw, ah / ih); }
    const S32 dw = (S32)(iw * scale);
    const S32 dh = (S32)(ih * scale);
    const LLRect pic((area.mLeft + area.mRight - dw) / 2, (area.mTop + area.mBottom + dh) / 2, (area.mLeft + area.mRight + dw) / 2, (area.mTop + area.mBottom - dh) / 2);
    {
        LLLocalClipRect clip(area);
        mViewer.img.draw(pic, fromRgb(0x20304A));
    }
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    outlineChamfer(LLRect(std::max(area.mLeft, pic.mLeft), std::min(area.mTop, pic.mTop), std::min(area.mRight, pic.mRight), std::max(area.mBottom, pic.mBottom)), 0, withAlpha(mA, 0.8f));
    addHit(area, H_VIEWER, 1);   // a click on the picture zooms it

    // the title and what it is, above the buttons
    addText(mText, fitText(bold, mViewer.title, mW - 2 * kPad), bold, kPad, title_top, kvpalette::tone(kvpalette::T_TEXT));
    drawLinked(sub_lay, sm, kPad, sub_top, kvpalette::tone(kvpalette::T_DIM), false, max_lines);
    S32 bx = kPad;
    const S32 by = kPad + btn_h;
    auto btn = [&](const std::string& label, S32 code)
    {
        const S32 w = sm->getWidth(label) + 22;
        const LLRect r(bx, by, bx + w, by - btn_h);
        chip(r, label, false, mA, over(r));
        addHit(r, H_VIEWER, code);
        bx += w + 6;
    };
    if (mViewer.place) { btn(kvtr("Teleport"), 10); btn(kvtr("Map"), 11); btn(kvtr("Copy SLurl"), 12); }
    else { btn(kvtr("Copy texture ID"), 13); }
    if (mViewer.pickIndex >= 0) { btn(kvtr("Edit pick"), 14); }
    if (mViewer.adIndex >= 0) { btn(kvtr("Edit classified"), 15); }
    btn(kvtr("Close"), 99);
    flushText(mText);
}

void KVProfileView::drawToast()
{
    if (LLTimer::getElapsedSeconds() >= mToastUntil || mToast.empty()) { return; }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const S32 w = sm->getWidth(mToast) + 28;
    const LLRect r((mW - w) / 2, 34, (mW + w) / 2, 34 - (mLh + 14));
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    dx_rect_2d(r, kBar, true);
    dx_rect_2d(r, withAlpha(kGood, 0.8f), false);
    addText(mText, mToast, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, kvpalette::light() ? kText : LLColor4(0.84f, 1.f, 0.95f, 1.f), DXFont::HCENTER, DXFont::VCENTER);
    flushText(mText);
}

// +--------------------------------------------------------------------------+
// | THE PANES                                                                |
// +--------------------------------------------------------------------------+

// a hit inside the scrolled content is only live where the content is visible
void KVProfileView::paneHit(const LLRect& r, S32 kind, S32 a, S32 b, const std::string& text)
{
    LLRect c = r;
    c.mTop = std::min(c.mTop, mPane.mTop);
    c.mBottom = std::max(c.mBottom, mPane.mBottom);
    c.mLeft = std::max(c.mLeft, mPane.mLeft);
    c.mRight = std::min(c.mRight, mPane.mRight - 10);
    addHit(c, kind, a, b, text);
}

namespace
{
    // a card with a title, wrapped text under it, and how tall that is
    struct TextCard { std::vector<std::string> lines; S32 height = 0; };
}

S32 KVProfileView::paneBio(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_BIO]);
    S32 ty = y;
    if (!p.haveProps)
    {
        const S32 h = 10 + mBh + 14 + mLh + 12;
        if (paint)
        {
            card(LLRect(x, ty, x + w, ty - h), tint);
            cardTitle(x + 12, ty - 8, kvtr("Profile"), "", x + w - 12, tint);
            addText(mText, kvtr("Loading the profile..."), sm, x + 12, ty - 10 - mBh - 10, kMute);
        }
        return h;
    }
    const bool self = isSelf(p);

    // about me; for your own profile it can be written here
    {
        const bool editing = mEditKind == E_ABOUT && mEditId == p.id;
        const S32 eh = std::max(100, mPane.getHeight() - 2 * kPad - mBh - mLh - 46);
        const std::string about = p.data.about_text.empty() ? kvtr("No about text.") : p.data.about_text;
        const LinkLayout lay = layoutLinked(sm, about, w - 28);
        const S32 h = editing ? 10 + mBh + 8 + eh + 8 + (mLh + 10) + 10 : 10 + mBh + 8 + lay.lines * (mLh + 2) + 12;
        if (paint)
        {
            card(LLRect(x, ty, x + w, ty - h), tint);
            S32 note_right = x + w - 12;
            if (!editing)
            {
                const std::string label = self ? kvtr("Edit") : kvtr("Copy");
                const S32 ew = sm->getWidth(label) + 18;
                const LLRect er(x + w - 12 - ew, ty - 6, x + w - 12, ty - 6 - (mLh + 6));
                chip(er, label, false, tint, over(er));
                if (self) { paneHit(er, H_EDIT, E_ABOUT); }
                else { paneHit(er, H_COPY, 3, 0, p.data.about_text); }
                note_right = er.mLeft - 10;
            }
            const S32 chars = (S32)p.data.about_text.length();
            const std::string num = llformat("%d", chars);
            cardTitle(x + 12, ty - 8, kvtr("About me"), chars == 1 ? kvtrf("[COUNT] character", { { "[COUNT]", num } }) : kvtrf("[COUNT] characters", { { "[COUNT]", num } }), note_right, tint);
            if (editing)
            {
                mEditRect = LLRect(x + 10, ty - 10 - mBh - 8, x + w - 10, ty - 10 - mBh - 8 - eh);
                mEditWanted = true;
                S32 bx = x + 12;
                const S32 by = ty - 10 - mBh - 8 - eh - 8;
                bx = button(bx, by, kvtr("Save"), true, H_EDITSAVE).mRight + 6;
                button(bx, by, kvtr("Discard"), false, H_EDITDISC);
            }
            else
            {
                drawLinked(lay, sm, x + 14, ty - 10 - mBh - 8, p.data.about_text.empty() ? kMute : kText, true);
            }
        }
        ty -= h + 10;
    }

    // the account and, for a friend, what is shared with them
    const LLRelationship* rel = self ? nullptr : LLAvatarTracker::instance().getBuddyInfo(p.id);
    const bool side = w >= 640 && rel;
    const S32 cw = side ? (w - 12) / 2 : w;
    {
        const S32 ring = 70;
        const bool hide_age_ok = self && LLAvatarPropertiesProcessor::getInstance()->isHideAgeSupportedByServer();
        const S32 toggles = self ? (hide_age_ok ? 2 : 1) : 0;
        const S32 rows = p.data.partner_id.notNull() ? 4 : 3;
        const S32 top_block = std::max(ring, rows * (mLh + 6));
        const S32 h = 10 + mBh + 8 + top_block + (toggles ? 8 + toggles * (mLh + 16) : 0) + 10;
        S32 years, months, days;
        accountAge(p.data.born_on, years, months, days);
        if (paint)
        {
            const LLRect r(x, ty, x + cw, ty - h);
            card(r, tint);
            cardTitle(x + 12, ty - 8, kvtr("Account"), "", x + cw - 12, tint);
            const S32 rcx = x + 14 + ring / 2;
            const S32 rcy = ty - 10 - mBh - 8 - ring / 2;
            std::vector<LLVector2> full;
            for (int i = 0; i <= 40; ++i) { const F32 a = 6.2831853f * (F32)i / 40.f; full.push_back(LLVector2((F32)rcx + 29.f * std::cos(a), (F32)rcy + 29.f * std::sin(a))); }
            ribbon(full, 2.6f, kvpalette::veil(0.12f));
            if (!p.data.hide_age && p.data.born_on.secondsSinceEpoch() > 0.0)
            {
                const F32 frac = std::clamp((F32)(365 - days) / 365.f, 0.02f, 1.f);
                std::vector<LLVector2> arc;
                const int steps = std::max(2, (int)(40.f * frac));
                for (int i = 0; i <= steps; ++i) { const F32 a = 1.5707963f - 6.2831853f * frac * (F32)i / (F32)steps; arc.push_back(LLVector2((F32)rcx + 29.f * std::cos(a), (F32)rcy + 29.f * std::sin(a))); }
                ribbon(arc, 2.6f, mA);
                addText(mText, llformat("%d", years), DXFont::getFontSansSerifBig(), rcx, rcy + 3, kText, DXFont::HCENTER, DXFont::VCENTER);
                addText(mText, kvtr("YEARS"), sm, rcx, rcy - 12, kMute, DXFont::HCENTER, DXFont::VCENTER);
            }
            else
            {
                addText(mText, "?", DXFont::getFontSansSerifBig(), rcx, rcy, kMute, DXFont::HCENTER, DXFont::VCENTER);
            }
            // the labels take what they need, and the values the rest
            const char* const kLabels[4] = { KVTR_NOOP("Born"), KVTR_NOOP("Age"), KVTR_NOOP("SL birthday"), KVTR_NOOP("Partner") };
            S32 label_w = 0;
            for (S32 k = 0; k < rows; ++k) { label_w = std::max(label_w, sm->getWidth(kvtr(kLabels[k]))); }
            label_w += 12;
            S32 ly = ty - 10 - mBh - 8;
            const S32 lx = x + 14 + ring + 14;
            const S32 vx = lx + label_w;
            const S32 vmax = x + cw - 10;
            auto kv = [&](const std::string& k, const std::string& v, S32 hit_kind = -1)
            {
                addText(mText, k, sm, lx, ly, kMute);
                const LLRect vr(vx, ly, vmax, ly - mLh);
                addText(mText, fitText(sm, v, vmax - vx), sm, vx, ly, hit_kind >= 0 && over(vr) ? mA : kText);
                if (hit_kind >= 0) { paneHit(vr, hit_kind); }
                ly -= mLh + 6;
            };
            kv(kvtr(kLabels[0]), p.data.born_on.secondsSinceEpoch() > 0.0 ? formatDate(p.data.born_on) : kvtr("Not shown"));
            kv(kvtr(kLabels[1]), p.data.hide_age ? kvtr("Hidden") : kvtrf("[YEARS] years, [MONTHS] months", { { "[YEARS]", llformat("%d", years) }, { "[MONTHS]", llformat("%d", months) } }));
            const std::string in_days = llformat("%d", days);
            kv(kvtr(kLabels[2]), p.data.hide_age || p.data.born_on.secondsSinceEpoch() <= 0.0 ? kvtr("Hidden") : (days <= 0 ? kvtr("today")
                : (days == 1 ? kvtrf("in [COUNT] day", { { "[COUNT]", in_days } }) : kvtrf("in [COUNT] days", { { "[COUNT]", in_days } }))));
            if (p.data.partner_id.notNull()) { kv(kvtr(kLabels[3]), p.partnerName.empty() ? std::string("...") : p.partnerName, H_PARTNER); }
            // your own account settings
            if (toggles)
            {
                S32 ry = ty - 10 - mBh - 8 - top_block - 8;
                const S32 rh = mLh + 16;
                auto toggle = [&](const std::string& label, bool on, S32 which)
                {
                    const LLRect row(x + 8, ry, x + cw - 8, ry - rh);
                    addText(mText, fitText(sm, label, cw - 70), sm, x + 14, ry - rh / 2, kText, DXFont::LEFT, DXFont::VCENTER);
                    drawSwitch(x + cw - 14, ry - rh / 2, on, kGlass, mA);
                    paneHit(row, H_TOGGLE, which);
                    ry -= rh;
                };
                toggle(kvtr("Show my profile in search results"), (p.data.flags & AVATAR_ALLOW_PUBLISH) != 0, 0);
                if (hide_age_ok) { toggle(kvtr("Hide my age"), p.data.hide_age, 1); }
            }
        }
        S32 account_h = h;
        // the rights card beside it, or under it
        if (rel)
        {
            const S32 rh = mLh + 16;
            const S32 rights_h = 10 + mBh + 8 + 3 * rh + 6;
            const S32 rx = side ? x + cw + 12 : x;
            const S32 ry = side ? ty : ty - h - 10;
            if (paint)
            {
                const LLRect r(rx, ry, rx + cw, ry - rights_h);
                card(r, tint);
                cardTitle(rx + 12, ry - 8, kvtr("What you share"), kvtr("friend rights"), rx + cw - 12, tint);
                const S32 rights = rel->getRightsGrantedTo();
                static const struct { S32 bit; const char* label; } kRights[3] =
                {
                    { LLRelationship::GRANT_ONLINE_STATUS, KVTR_NOOP("They can see when I am online") },
                    { LLRelationship::GRANT_MAP_LOCATION, KVTR_NOOP("They can see me on the map") },
                    { LLRelationship::GRANT_MODIFY_OBJECTS, KVTR_NOOP("They can edit my objects") }
                };
                S32 ly = ry - 10 - mBh - 8;
                for (const auto& kr : kRights)
                {
                    const bool on = (rights & kr.bit) != 0;
                    const bool enabled = kr.bit != LLRelationship::GRANT_MAP_LOCATION || (rights & LLRelationship::GRANT_ONLINE_STATUS);
                    const LLRect row(rx + 8, ly, rx + cw - 8, ly - rh);
                    addText(mText, fitText(sm, kvtr(kr.label), cw - 80), sm, rx + 14, ly - rh / 2, enabled ? kText : kMute, DXFont::LEFT, DXFont::VCENTER);
                    drawSwitch(rx + cw - 14, ly - rh / 2, on && enabled, kGlass, enabled ? mA : kMute);
                    if (enabled) { paneHit(row, H_RIGHT, kr.bit); }
                    ly -= rh;
                }
            }
            account_h = side ? std::max(h, rights_h) : h + 10 + rights_h;
        }
        ty -= account_h + 10;
    }

    // the groups: in common first, then every one; your own include the ones you keep off your profile
    const std::vector<GroupItem> items = groupItems(p);
    ensureInsignia(p, items);
    S32 hidden = 0;
    for (const GroupItem& g : items) { if (!g.listed) { ++hidden; } }
    if (!self && !items.empty())
    {
        std::vector<std::string> names;
        for (const GroupItem& g : items) { if (gAgent.isInGroup(g.id)) { names.push_back(g.name); } }
        S32 rows = 1;
        S32 fx = 0;
        for (const std::string& n : names)
        {
            const S32 tw = sm->getWidth(n) + 18;
            if (fx > 0 && fx + tw > w - 24) { ++rows; fx = 0; }
            fx += tw + 6;
        }
        const S32 h = 10 + mBh + 8 + (names.empty() ? mLh : rows * (mLh + 10)) + 10;
        if (paint)
        {
            const LLRect r(x, ty, x + w, ty - h);
            card(r, fromRgb(0x46F0C8));
            cardTitle(x + 12, ty - 8, kvtr("Groups in common"), kvtrf("[COUNT] of [TOTAL]", { { "[COUNT]", llformat("%d", (S32)names.size()) }, { "[TOTAL]", llformat("%d", (S32)items.size()) } }), x + w - 12, fromRgb(0x46F0C8));
            S32 fy = ty - 10 - mBh - 8;
            S32 cx = x + 12;
            if (names.empty()) { addText(mText, kvtr("None."), sm, cx, fy, kMute); }
            for (const std::string& n : names)
            {
                const S32 tw = sm->getWidth(n) + 18;
                if (cx > x + 12 && cx + tw > x + w - 12) { cx = x + 12; fy -= mLh + 10; }
                const LLRect tr(cx, fy, cx + tw, fy - (mLh + 6));
                dx_rect_2d(tr, withAlpha(fromRgb(0x46F0C8), 0.16f), true);
                dx_rect_2d(tr, withAlpha(fromRgb(0x46F0C8), 0.5f), false);
                addText(mText, n, sm, cx + 9, (tr.mTop + tr.mBottom) / 2, kvpalette::light() ? kText : LLColor4(0.84f, 1.f, 0.95f, 1.f), DXFont::LEFT, DXFont::VCENTER);
                cx += tw + 6;
            }
        }
        ty -= h + 10;
    }
    {
        const S32 tile = 76;
        const S32 cols = std::max(1, (w - 24 + 8) / (tile + 8));
        const S32 n = (S32)items.size();
        const S32 rows = std::max(1, (n + cols - 1) / cols);
        const S32 th = tile + mLh + 8;
        const S32 h = 10 + mBh + 8 + (n == 0 ? mLh : rows * (th + 6)) + 8;
        if (paint)
        {
            const LLRect r(x, ty, x + w, ty - h);
            card(r, tint);
            cardTitle(x + 12, ty - 8, kvtr("Groups"), hidden > 0 ? kvtrf("[COUNT], [HIDDEN] hidden from your profile", { { "[COUNT]", llformat("%d", n) }, { "[HIDDEN]", llformat("%d", hidden) } }) : llformat("%d", n), x + w - 12, tint);
            if (n == 0) { addText(mText, self ? kvtr("You are not in any groups.") : kvtr("Not in any groups, or they are hidden."), sm, x + 14, ty - 10 - mBh - 8, kMute); }
            for (S32 i = 0; i < n; ++i)
            {
                const GroupItem& g = items[i];
                const S32 col = i % cols;
                const S32 row = i / cols;
                const S32 gx = x + 12 + col * (tile + 8);
                const S32 gy = ty - 10 - mBh - 8 - row * (th + 6);
                const LLRect ir(gx, gy, gx + tile, gy - tile);
                const LLColor4 gt = tintFor(g.name);
                const bool have_img = i < (S32)p.insignia.size() && p.insignia[i].tex.notNull();
                if (have_img) { p.insignia[i].draw(ir, gt); }
                else { gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE); fillChamfer(ir, 0, gt, mix(gt, LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f)); }
                if (!(have_img && p.insignia[i].ready()))
                {
                    addText(mText, initials(g.name), DXFont::getFontSansSerifBig(), (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 0.85f), DXFont::HCENTER, DXFont::VCENTER);
                }
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                if (!g.listed)
                {
                    // a group you keep off your profile is greyed and says so
                    dx_rect_2d(ir, kvtheme::themed(LLColor4(0.02f, 0.03f, 0.05f, 0.62f)), true);
                    addText(mText, fitText(sm, kvtr("Hidden"), tile), sm, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2 - 14, kWarn, DXFont::HCENTER, DXFont::VCENTER);
                }
                dx_rect_2d(ir, over(ir) ? withAlpha(mA, 0.9f) : kvpalette::veil(0.18f), false);
                addText(mText, fitText(sm, g.name, tile), sm, gx, gy - tile - 3, g.listed ? kDim : kMute);
                paneHit(LLRect(gx, gy, gx + tile, gy - th), H_GROUP, i, 0, g.id.asString());
            }
        }
        ty -= h;
    }
    return y - ty;
}

S32 KVProfileView::paneFeed(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_FEED]);
    const std::string feed = feedUrlOf(p);
    if (feed.empty())
    {
        const S32 h = 10 + mBh + 10 + mLh + 14;
        if (paint)
        {
            card(LLRect(x, y, x + w, y - h), tint);
            cardTitle(x + 12, y - 8, kvtr("Web feed"), "", x + w - 12, tint);
            addText(mText, kvtr("Loading..."), sm, x + 14, y - 10 - mBh - 10, kMute);
        }
        return h;
    }
    // the page itself fills the card; the browser sits over it
    const S32 h = std::max(160, mPane.getHeight() - 2 * kPad);
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint);
        const std::string label = kvtr("Open externally");
        const S32 ew = sm->getWidth(label) + 18;
        const LLRect er(x + w - 12 - ew, y - 6, x + w - 12, y - 6 - (mLh + 6));
        chip(er, label, false, tint, over(er));
        paneHit(er, H_OPENWEB, 0, 0, feed);
        const S32 title_w = std::max<S32>(110, DXFont::getFontSansSerifBold()->getWidth(upperText(kvtr("Web feed"))) + 36);
        cardTitle(x + 12, y - 8, kvtr("Web feed"), fitText(sm, feed, std::max<S32>(40, er.mLeft - x - title_w)), er.mLeft - 10, tint);
        const S32 top = y - 10 - mBh - 8;
        mWebRect = LLRect(x + 8, top, x + w - 8, y - h + 8);
        mWebWanted = mWebRect.getHeight() > 20 && mWebRect.getWidth() > 20;
    }
    return h;
}

S32 KVProfileView::pickEditor(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_PICKS]);
    const S32 ih = 90;
    const S32 iw = 120;
    const S32 fixed = 10 + mBh + 8 + (mLh + 4) + (mLh + 10) + 8 + ih + 8 + (mLh + 4) + 8 + (mLh + 10) + 10;
    const S32 eh = std::max(70, mPane.getHeight() - 2 * kPad - fixed);
    const S32 h = fixed + eh;
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint);
        cardTitle(x + 12, y - 8, mPE.isNew ? kvtr("New pick") : kvtr("Edit pick"), "", x + w - 12, tint);
        S32 ly = y - 10 - mBh - 8;
        addText(mText, kvtr("Title"), sm, x + 14, ly, kMute);
        ly -= mLh + 4;
        mTitleRect = LLRect(x + 10, ly, x + w - 10, ly - (mLh + 10));
        ly -= mLh + 10 + 8;
        // the picture, and the place it is at
        const LLRect ir(x + 12, ly, x + 12 + iw, ly - ih);
        flushText(mText);
        mPE.img.draw(ir, tintFor(mPE.name));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(ir, kvpalette::veil(0.2f), false);
        const S32 rx = ir.mRight + 12;
        const std::vector<std::string> where = wrapWords(sm, mPE.sim.empty() ? kvtr("No place") : placeText(mPE.sim, mPE.pos), std::max(60, x + w - 12 - rx));
        S32 wy = ly;
        for (size_t i = 0; i < where.size() && i < 2; ++i) { addText(mText, where[i], sm, rx, wy, kText); wy -= mLh + 2; }
        wy -= 4;
        const LLRect lr = button(rx, wy, kvtr("Set to my location"), false, H_PICKLOC);
        const LLRect pr = button(rx, lr.mBottom - 6, kvtr("Change picture"), false, H_PICKPIC, 2);
        (void)pr;
        ly -= ih + 8;
        addText(mText, kvtr("Description"), sm, x + 14, ly, kMute);
        ly -= mLh + 4;
        mEditRect = LLRect(x + 10, ly, x + w - 10, ly - eh);
        mEditWanted = true;
        ly -= eh + 8;
        S32 bx = x + 12;
        bx = button(bx, ly, kvtr("Save"), true, H_EDITSAVE).mRight + 6;
        bx = button(bx, ly, kvtr("Discard"), false, H_EDITDISC).mRight + 6;
        if (!mPE.isNew) { button(bx, ly, kvtr("Delete pick"), false, H_PICKDEL); }
    }
    return h;
}

S32 KVProfileView::panePicks(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_PICKS]);
    const bool self = isSelf(p);
    if (self && mEditKind == E_PICK && mEditId == p.id) { return pickEditor(p, x, y, w, paint); }
    const S32 off = self && p.haveProps ? mLh + 18 : 0;
    if (off)
    {
        if (paint) { button(x, y, kvtr("New pick"), true, H_PICKNEW); }
        y -= off;
    }
    if (p.picks.empty())
    {
        const S32 h = 10 + mBh + 14 + mLh + 12;
        if (paint)
        {
            card(LLRect(x, y, x + w, y - h), tint);
            cardTitle(x + 12, y - 8, kvtr("Picks"), "", x + w - 12, tint);
            addText(mText, p.haveProps ? kvtr("No picks.") : kvtr("Loading..."), sm, x + 14, y - 10 - mBh - 10, kMute);
        }
        return h + off;
    }
    const S32 tw = mLayout == L_MINI ? 100 : 150;
    const S32 cols = std::max(1, (w + 10) / (tw + 10));
    const S32 cw = (w - (cols - 1) * 10) / cols;
    const S32 ih = cw * 3 / 4;
    const S32 th = ih + (mLh + 3) * 2 + 4;
    const S32 rows = ((S32)p.picks.size() + cols - 1) / cols;
    if (paint)
    {
        flushText(mText);
        LLRect peek_tile;
        S32 peek_i = -1;
        for (S32 i = 0; i < (S32)p.picks.size(); ++i)
        {
            Pick& pk = p.picks[i];
            const S32 col = i % cols;
            const S32 row = i / cols;
            const S32 gx = x + col * (cw + 10);
            const S32 gy = y - row * (th + 8);
            const LLRect ir(gx, gy, gx + cw, gy - ih);
            pk.img.draw(ir, tintFor(pk.name));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            const LLRect hr(gx, gy, gx + cw, gy - th);
            const bool hov = over(hr) && mPane.pointInRect(mMouseX, mMouseY);
            dx_rect_2d(ir, hov ? withAlpha(mA, 0.95f) : kvpalette::veil(0.16f), false);
            fillChamfer(LLRect(gx, gy - ih + 22, gx + cw, gy - ih), 0, LLColor4(0.f, 0.f, 0.f, 0.f), LLColor4(0.f, 0.f, 0.f, 0.65f));
            addText(mText, fitText(sm, pk.name.empty() ? std::string("...") : pk.name, cw), sm, gx, gy - ih - 3, kText);
            if (pk.have) { addText(mText, fitText(sm, pk.d.sim_name, cw), sm, gx, gy - ih - 3 - (mLh + 1), kMute); }
            paneHit(hr, H_PICK, i);
            if (hov) { peek_i = i; peek_tile = hr; }
            if (self && pk.have)
            {
                const S32 ew = sm->getWidth(kvtr("Edit")) + 16;
                const LLRect er(gx + cw - 4 - ew, gy - 4, gx + cw - 4, gy - 4 - (mLh + 6));
                chip(er, kvtr("Edit"), false, mA, over(er));
                paneHit(er, H_PICKEDIT, i);
            }
        }
        flushText(mText);
        // a large preview of the one under the pointer
        if (peek_i >= 0 && mLayout != L_MINI)
        {
            const Pick& pk = p.picks[peek_i];
            const S32 pw = std::min(300, std::max(200, w / 2));
            const S32 pih = pw * 10 / 16;
            const std::vector<std::string> desc = wrapWords(sm, pk.have ? pk.d.desc : std::string(), pw - 20);
            const S32 lines = std::min<S32>(4, (S32)desc.size());
            const S32 ph = pih + 10 + mBh + 4 + lines * (mLh + 2) + 12;
            S32 px = peek_tile.mRight + 8;
            if (px + pw > mPane.mRight - 4) { px = peek_tile.mLeft - pw - 8; }
            px = std::max(mPane.mLeft + 4, px);
            S32 py = std::min(mPane.mTop - 4, peek_tile.mTop);
            py = std::max(mPane.mBottom + ph + 4, py);
            const LLRect pr(px, py, px + pw, py - ph);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(pr, kBar, true);
            const LLRect pic(px + 1, py - 1, px + pw - 1, py - 1 - pih);
            p.picks[peek_i].img.draw(pic, tintFor(pk.name));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(pr, withAlpha(mA, 0.8f), false);
            addText(mText, fitText(DXFont::getFontSansSerifBold(), pk.name, pw - 20), DXFont::getFontSansSerifBold(), px + 10, py - pih - 8, kText);
            S32 ly = py - pih - 8 - mBh - 4;
            for (S32 k = 0; k < lines; ++k) { addText(mText, k == 3 && (S32)desc.size() > 4 ? fitText(sm, desc[k] + " ...", pw - 20) : desc[k], sm, px + 10, ly, kDim); ly -= mLh + 2; }
            flushText(mText);
        }
    }
    return rows * (th + 8) + 4 + off;
}

S32 KVProfileView::paneAds(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const LLColor4 tint = fromRgb(kTabColors[T_ADS]);
    // creating one goes through the classic classified editor, which takes the payment
    const bool self = isSelf(p);
    const S32 off = self && p.haveProps ? mLh + 18 : 0;
    if (off)
    {
        if (paint) { button(x, y, kvtr("New classified"), true, H_ADNEW); }
        y -= off;
    }
    if (p.ads.empty())
    {
        const S32 h = 10 + mBh + 14 + mLh + 12;
        if (paint)
        {
            card(LLRect(x, y, x + w, y - h), tint);
            cardTitle(x + 12, y - 8, kvtr("Classifieds"), "", x + w - 12, tint);
            addText(mText, p.haveProps || p.adsAsked ? kvtr("No classifieds.") : kvtr("Loading..."), sm, x + 14, y - 10 - mBh - 10, kMute);
        }
        return h + off;
    }
    const S32 iw = mLayout == L_MINI ? 70 : 104;
    const S32 ih = iw * 3 / 4;
    const S32 rh = ih + 14;
    const S32 h = 10 + mBh + 8 + (S32)p.ads.size() * rh + 6;
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint);
        cardTitle(x + 12, y - 8, kvtr("Classifieds"), llformat("%d", (S32)p.ads.size()), x + w - 12, tint);
        flushText(mText);
        for (S32 i = 0; i < (S32)p.ads.size(); ++i)
        {
            Ad& ad = p.ads[i];
            const S32 ry = y - 10 - mBh - 8 - i * rh;
            const LLRect ir(x + 12, ry, x + 12 + iw, ry - ih);
            ad.img.draw(ir, tintFor(ad.name));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            const LLRect row(x + 8, ry + 4, x + w - 8, ry - rh + 4);
            const bool hov = over(row) && mPane.pointInRect(mMouseX, mMouseY);
            dx_rect_2d(ir, hov ? withAlpha(mA, 0.95f) : kvpalette::veil(0.16f), false);
            const S32 tx = ir.mRight + 12;
            addText(mText, fitText(bold, ad.name.empty() ? std::string("...") : ad.name, x + w - 12 - tx), bold, tx, ry - 1, kText);
            if (ad.have)
            {
                addText(mText, fitText(sm, ad.d.parcel_name.empty() ? ad.d.sim_name : ad.d.parcel_name + ", " + ad.d.sim_name, x + w - 12 - tx), sm, tx, ry - 1 - mBh - 2, kMute);
                addText(mText, llformat("L$ %d", ad.d.price_for_listing), bold, tx, ry - 1 - (mBh + 2) - (mLh + 4), kWarn);
            }
            paneHit(row, H_AD, i);
            if (self && ad.have)
            {
                const S32 ew = sm->getWidth(kvtr("Edit")) + 16;
                const LLRect er(x + w - 12 - ew, ry, x + w - 12, ry - (mLh + 6));
                chip(er, kvtr("Edit"), false, mA, over(er));
                paneHit(er, H_ADEDIT, i);
            }
        }
        flushText(mText);
    }
    return h + off;
}

S32 KVProfileView::paneRL(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_RL]);
    const bool self = isSelf(p);
    const bool editing = mEditKind == E_RL && mEditId == p.id;
    const S32 pic = std::min(w - 24, mLayout == L_MINI ? 120 : 200);
    const std::string text = p.data.fl_about_text.empty() ? (p.haveProps ? kvtr("No real life text.") : kvtr("Loading...")) : p.data.fl_about_text;
    const LinkLayout lay = layoutLinked(sm, text, w - 28);
    if (editing)
    {
        const S32 full_eh = std::max(100, mPane.getHeight() - 2 * kPad - mBh - mLh - 46);
        const S32 eh_h = 10 + mBh + 8 + full_eh + 8 + (mLh + 10) + 10;
        if (paint)
        {
            card(LLRect(x, y, x + w, y - eh_h), tint);
            const S32 chars = (S32)p.data.fl_about_text.length();
            const std::string num = llformat("%d", chars);
            cardTitle(x + 12, y - 8, kvtr("Real life"), chars == 1 ? kvtrf("[COUNT] character", { { "[COUNT]", num } }) : kvtrf("[COUNT] characters", { { "[COUNT]", num } }), x + w - 12, tint);
            mEditRect = LLRect(x + 10, y - 10 - mBh - 8, x + w - 10, y - 10 - mBh - 8 - full_eh);
            mEditWanted = true;
            S32 bx = x + 12;
            const S32 by = y - 10 - mBh - 8 - full_eh - 8;
            bx = button(bx, by, kvtr("Save"), true, H_EDITSAVE).mRight + 6;
            button(bx, by, kvtr("Discard"), false, H_EDITDISC);
        }
        return eh_h;
    }
    const S32 chips_h = self ? mLh + 16 : 0;
    const S32 text_h = lay.lines * (mLh + 2);
    const S32 h = 10 + mBh + 8 + pic + 8 + chips_h + 10 + text_h + 12;
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint);
        S32 note_right = x + w - 12;
        if (self)
        {
            const std::string label = kvtr("Edit text");
            const S32 ew = sm->getWidth(label) + 18;
            const LLRect er(x + w - 12 - ew, y - 6, x + w - 12, y - 6 - (mLh + 6));
            chip(er, label, false, tint, over(er));
            paneHit(er, H_EDIT, E_RL);
            note_right = er.mLeft - 10;
        }
        const S32 chars = (S32)p.data.fl_about_text.length();
        const std::string num = llformat("%d", chars);
        cardTitle(x + 12, y - 8, kvtr("Real life"), chars == 1 ? kvtrf("[COUNT] character", { { "[COUNT]", num } }) : kvtrf("[COUNT] characters", { { "[COUNT]", num } }), note_right, tint);
        const LLRect ir(x + 12, y - 10 - mBh - 8, x + 12 + pic, y - 10 - mBh - 8 - pic);
        flushText(mText);
        if (p.data.fl_image_id.notNull()) { p.flPhoto.draw(ir, tintFor("fl" + p.id.asString())); }
        else { gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE); fillChamfer(ir, 0, withAlpha(kGlass, 1.f), kBg); }
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(ir, over(ir) && p.data.fl_image_id.notNull() ? withAlpha(mA, 0.95f) : kvpalette::veil(0.18f), false);
        if (p.data.fl_image_id.isNull()) { addText(mText, kvtr("No picture"), sm, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2, kMute, DXFont::HCENTER, DXFont::VCENTER); }
        else { paneHit(ir, H_RLPHOTO); }
        S32 ly = ir.mBottom - 8;
        if (self)
        {
            S32 bx = x + 12;
            bx = button(bx, ly, kvtr("Change picture"), false, H_CHANGEPIC, 1).mRight + 6;
            if (p.data.fl_image_id.notNull()) { button(bx, ly, kvtr("Remove"), false, H_REMOVEPIC); }
            ly -= chips_h;
        }
        ly -= 10;
        drawLinked(lay, sm, x + 14, ly, p.data.fl_about_text.empty() ? kMute : kText, true);
    }
    return h;
}

S32 KVProfileView::paneNotes(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_NOTES]);
    const bool editing = mEditKind == E_NOTES && mEditId == p.id;
    const S32 eh = std::max(100, mPane.getHeight() - 2 * kPad - mBh - mLh - 46);
    const std::string text = p.data.notes.empty() ? (p.haveProps ? kvtr("You have not written any notes about this person.") : kvtr("Loading...")) : p.data.notes;
    const LinkLayout lay = layoutLinked(sm, text, w - 28);
    const S32 h = editing ? 10 + mBh + 8 + eh + 8 + (mLh + 10) + 10 : 10 + mBh + 8 + lay.lines * (mLh + 2) + 12;
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint);
        S32 note_right = x + w - 12;
        if (p.haveProps && !editing)
        {
            const std::string label = kvtr("Edit");
            const S32 ew = sm->getWidth(label) + 18;
            const LLRect er(x + w - 12 - ew, y - 6, x + w - 12, y - 6 - (mLh + 6));
            chip(er, label, false, tint, over(er));
            paneHit(er, H_EDIT, E_NOTES);
            note_right = er.mLeft - 10;
        }
        cardTitle(x + 12, y - 8, kvtr("My notes"), kvtr("only you can see these"), note_right, tint);
        if (editing)
        {
            mEditRect = LLRect(x + 10, y - 10 - mBh - 8, x + w - 10, y - 10 - mBh - 8 - eh);
            mEditWanted = true;
            S32 bx = x + 12;
            const S32 by = y - 10 - mBh - 8 - eh - 8;
            bx = button(bx, by, kvtr("Save"), true, H_EDITSAVE).mRight + 6;
            button(bx, by, kvtr("Discard"), false, H_EDITDISC);
        }
        else
        {
            drawLinked(lay, sm, x + 14, y - 10 - mBh - 8, p.data.notes.empty() ? kMute : kText, true);
        }
    }
    return h;
}

// +--------------------------------------------------------------------------+
// | THE DATA TAB: everything the server sent, ready to copy                  |
// +--------------------------------------------------------------------------+

namespace
{
    std::string jsonEscape(const std::string& s)
    {
        std::string o;
        for (char c : s)
        {
            switch (c)
            {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': break;
            case '\t': o += "\\t"; break;
            default: o += c; break;
            }
        }
        return o;
    }

    const char* const kFlagNames[6] = { KVTR_NOOP("Allow Publish"), KVTR_NOOP("Mature Publish"), KVTR_NOOP("Payment Identified"), KVTR_NOOP("Payment Transacted"), KVTR_NOOP("Online"), KVTR_NOOP("Age Verified") };

    std::string flagsText(U32 flags)
    {
        std::string s;
        for (int i = 0; i < 6; ++i) { if (flags & (1u << i)) { s += (s.empty() ? "" : ", ") + std::string(kFlagNames[i]); } }
        return s.empty() ? std::string("none") : s;
    }
}

std::vector<KVProfileView::DataSection> KVProfileView::dataSections(const Person& p) const
{
    std::vector<DataSection> secs;
    const LLAvatarData& d = p.data;
    // row: a label made of somebody's own words; word and sub: a label of ours, copied in English and shown translated
    auto row = [](const std::string& k, const std::string& v, bool mono = false) { DataRow r; r.label = k; r.value = v; r.mono = mono; return r; };
    auto word = [&row](const char* k, const std::string& v, bool mono = false) { DataRow r = row(k, v, mono); r.shownLabel = kvtr(k); return r; };
    auto sub = [&row](const char* k, const std::string& v, bool mono = false) { DataRow r = row(std::string("   ") + k, v, mono); r.shownLabel = "   " + kvtr(k); return r; };
    {
        DataSection s;
        s.title = "Basic information";
        s.shownTitle = kvtr("Basic information");
        s.rows.push_back(word(KVTR_NOOP("Avatar ID"), p.id.asString(), true));
        s.rows.push_back(word(KVTR_NOOP("Display name"), p.display));
        s.rows.push_back(word(KVTR_NOOP("User name"), p.user));
        s.rows.push_back(word(KVTR_NOOP("Legacy name"), p.legacy));
        s.rows.push_back(word(KVTR_NOOP("Born on"), formatDate(d.born_on)));
        S32 y, m, dd;
        accountAge(d.born_on, y, m, dd);
        DataRow age = word(KVTR_NOOP("Account age"), llformat("%d years, %d months", y, m));
        age.shownValue = kvtrf("[YEARS] years, [MONTHS] months", { { "[YEARS]", llformat("%d", y) }, { "[MONTHS]", llformat("%d", m) } });
        s.rows.push_back(age);
        DataRow hidden = word(KVTR_NOOP("Age hidden"), yesNo(d.hide_age));
        hidden.shownValue = d.hide_age ? kvtr("Yes") : kvtr("No");
        s.rows.push_back(hidden);
        s.rows.push_back(word(KVTR_NOOP("Account type"), d.customer_type));
        if (!d.caption_text.empty()) { s.rows.push_back(word(KVTR_NOOP("Caption"), d.caption_text)); }
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = "Flags";
        s.shownTitle = kvtr("Flags");
        s.rows.push_back(word(KVTR_NOOP("Raw flags"), llformat("0x%08X", d.flags), true));
        DataRow f;
        f.label = "Decoded";
        f.shownLabel = kvtr("Decoded");
        f.flags = true;
        f.flagBits = d.flags;
        f.value = flagsText(d.flags);
        s.rows.push_back(f);
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = "Profile content";
        s.shownTitle = kvtr("Profile content");
        DataRow i1 = word(KVTR_NOOP("Second Life image"), d.image_id.asString(), true);
        i1.img = &p.photo;
        s.rows.push_back(i1);
        DataRow a = word(KVTR_NOOP("About text"), d.about_text.empty() ? std::string("(empty)") : d.about_text);
        if (d.about_text.empty()) { a.shownValue = kvtr("(empty)"); }
        a.text = d.about_text.length() > 120;
        s.rows.push_back(a);
        DataRow i2 = word(KVTR_NOOP("Real life image"), d.fl_image_id.asString(), true);
        i2.img = &p.flPhoto;
        s.rows.push_back(i2);
        DataRow fl = word(KVTR_NOOP("Real life text"), d.fl_about_text.empty() ? std::string("(empty)") : d.fl_about_text);
        if (d.fl_about_text.empty()) { fl.shownValue = kvtr("(empty)"); }
        fl.text = d.fl_about_text.length() > 120;
        s.rows.push_back(fl);
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = "Partner";
        s.shownTitle = kvtr("Partner");
        s.rows.push_back(word(KVTR_NOOP("Partner ID"), d.partner_id.asString(), true));
        s.rows.push_back(word(KVTR_NOOP("Partner name"), p.partnerName));
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = "Web and notes";
        s.shownTitle = kvtr("Web and notes");
        DataRow url = word(KVTR_NOOP("Profile URL"), d.profile_url.empty() ? std::string("(none)") : d.profile_url);
        if (d.profile_url.empty()) { url.shownValue = kvtr("(none)"); }
        s.rows.push_back(url);
        DataRow n = word(KVTR_NOOP("Your notes"), d.notes.empty() ? std::string("(empty)") : d.notes);
        if (d.notes.empty()) { n.shownValue = kvtr("(empty)"); }
        n.text = d.notes.length() > 120;
        s.rows.push_back(n);
        secs.push_back(s);
    }
    {
        const std::vector<GroupItem> items = groupItems(p);
        DataSection s;
        s.title = llformat("Groups (%d)", (S32)items.size());
        s.shownTitle = kvtrf("Groups ([COUNT])", { { "[COUNT]", llformat("%d", (S32)items.size()) } });
        S32 i = 0;
        for (const GroupItem& g : items)
        {
            DataRow gr = row(g.name + (g.listed ? "" : " (hidden)"), g.id.asString(), true);
            if (!g.listed) { gr.shownLabel = kvtrf("[NAME] (hidden)", { { "[NAME]", g.name } }); }
            if (i < (S32)p.insignia.size()) { gr.img = &p.insignia[i]; }
            s.rows.push_back(gr);
            if (!g.title.empty())
            {
                DataRow rank = sub("Title", g.title);
                rank.shownLabel = "   " + kvtr("Title", "member title");
                s.rows.push_back(rank);
            }
            s.rows.push_back(sub(KVTR_NOOP("Powers"), llformat("0x%016llX", (unsigned long long)g.powers), true));
            ++i;
        }
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = llformat("Picks (%d)", (S32)p.picks.size());
        s.shownTitle = kvtrf("Picks ([COUNT])", { { "[COUNT]", llformat("%d", (S32)p.picks.size()) } });
        for (const Pick& pk : p.picks)
        {
            DataRow r = row(pk.name.empty() ? std::string("Pick") : pk.name, pk.id.asString(), true);
            if (pk.name.empty()) { r.shownLabel = kvtr("Pick"); }
            r.img = &pk.img;
            s.rows.push_back(r);
            if (pk.have)
            {
                s.rows.push_back(sub(KVTR_NOOP("Location"), pk.d.sim_name));
                s.rows.push_back(sub(KVTR_NOOP("Snapshot ID"), pk.d.snapshot_id.asString(), true));
            }
        }
        secs.push_back(s);
    }
    {
        DataSection s;
        s.title = llformat("Classifieds (%d)", (S32)p.ads.size());
        s.shownTitle = kvtrf("Classifieds ([COUNT])", { { "[COUNT]", llformat("%d", (S32)p.ads.size()) } });
        for (const Ad& ad : p.ads)
        {
            DataRow r = row(ad.name.empty() ? std::string("Classified") : ad.name, ad.id.asString(), true);
            if (ad.name.empty()) { r.shownLabel = kvtr("Classified"); }
            r.img = &ad.img;
            s.rows.push_back(r);
            if (ad.have) { s.rows.push_back(sub(KVTR_NOOP("Price"), llformat("L$ %d", ad.d.price_for_listing))); }
        }
        secs.push_back(s);
    }
    return secs;
}

std::string KVProfileView::sectionText(const DataSection& s) const
{
    std::string out = "== " + s.title + " ==\n";
    for (const DataRow& r : s.rows) { out += r.label + ": " + r.value + "\n"; }
    return out;
}

// 0 plain text, 1 JSON, 2 Markdown
std::string KVProfileView::allText(const std::vector<DataSection>& secs, S32 format) const
{
    std::string out;
    if (format == 1)
    {
        out = "{\n";
        for (size_t i = 0; i < secs.size(); ++i)
        {
            out += "  \"" + jsonEscape(secs[i].title) + "\": {\n";
            for (size_t k = 0; k < secs[i].rows.size(); ++k)
            {
                out += "    \"" + jsonEscape(secs[i].rows[k].label) + "\": \"" + jsonEscape(secs[i].rows[k].value) + "\"" + (k + 1 < secs[i].rows.size() ? "," : "") + "\n";
            }
            out += std::string("  }") + (i + 1 < secs.size() ? "," : "") + "\n";
        }
        out += "}\n";
    }
    else if (format == 2)
    {
        for (const DataSection& s : secs)
        {
            out += "### " + s.title + "\n\n| Field | Value |\n|---|---|\n";
            for (const DataRow& r : s.rows)
            {
                std::string v = r.value;
                std::replace(v.begin(), v.end(), '\n', ' ');
                size_t pos = 0;
                while ((pos = v.find('|', pos)) != std::string::npos) { v.insert(pos, "\\"); pos += 2; }
                out += "| " + r.label + " | " + v + " |\n";
            }
            out += "\n";
        }
    }
    else
    {
        for (const DataSection& s : secs) { out += sectionText(s) + "\n"; }
    }
    return out;
}

S32 KVProfileView::paneData(Person& p, S32 x, S32 y, S32 w, bool paint)
{
    DXFont* sm = DXFont::getFontSansSerifSmall();
    const LLColor4 tint = fromRgb(kTabColors[T_DATA]);
    S32 ty = y;
    if (!p.haveProps)
    {
        const S32 h = 10 + mBh + 14 + mLh + 12;
        if (paint)
        {
            card(LLRect(x, ty, x + w, ty - h), tint);
            cardTitle(x + 12, ty - 8, kvtr("Data"), "", x + w - 12, tint);
            addText(mText, kvtr("Loading..."), sm, x + 14, ty - 10 - mBh - 10, kMute);
        }
        return h;
    }
    const std::vector<DataSection> secs = dataSections(p);
    // the copy bar
    {
        const S32 h = 10 + mBh + 8 + (mLh + 10) + 20 + mLh;
        if (paint)
        {
            card(LLRect(x, ty, x + w, ty - h), tint);
            cardTitle(x + 12, ty - 8, kvtr("Everything the server sends"), "", x + w - 12, tint);
            S32 bx = x + 12;
            const S32 by = ty - 10 - mBh - 8;
            static const char* const kFormats[3] = { KVTR_NOOP("Copy all as text"), KVTR_NOOP("Copy as JSON"), KVTR_NOOP("Copy as Markdown") };
            for (S32 f = 0; f < 3; ++f)
            {
                const S32 bw = sm->getWidth(kvtr(kFormats[f])) + 22;
                const LLRect r(bx, by, bx + bw, by - (mLh + 10));
                chip(r, kvtr(kFormats[f]), false, tint, over(r));
                paneHit(r, H_DATAALL, f);
                bx += bw + 6;
            }
            addText(mText, kvtr("Click any row to copy its value."), sm, x + 14, by - (mLh + 10) - 8, kMute);
        }
        ty -= h + 10;
    }
    const S32 label_w = std::clamp(w * 30 / 100, 78, 150);
    for (S32 si = 0; si < (S32)secs.size(); ++si)
    {
        const DataSection& s = secs[si];
        // measure the rows
        std::vector<S32> heights;
        std::vector<std::vector<std::string>> wrapped;
        S32 body = 0;
        for (size_t ri = 0; ri < s.rows.size(); ++ri)
        {
            const DataRow& r = s.rows[ri];
            const std::string key = llformat("%d:%d", si, (S32)ri);
            std::vector<std::string> lines;
            S32 rh = mLh + 10;
            if (r.flags) { rh = mLh + 12; }
            else
            {
                lines = wrapWords(sm, r.seenValue(), w - 24 - label_w - 24 - (r.img ? 42 : 0));
                const S32 shown = (r.text && !mOpenRows.count(key)) ? std::min<S32>(3, (S32)lines.size()) : (S32)lines.size();
                rh = std::max(r.img ? 30 : 0, std::max<S32>(1, shown) * (mLh + 2) + 8);
            }
            heights.push_back(rh);
            wrapped.push_back(lines);
            body += rh;
        }
        const S32 h = 10 + mBh + 10 + body + 8;
        if (paint)
        {
            card(LLRect(x, ty, x + w, ty - h), tint);
            cardTitle(x + 12, ty - 8, s.shownTitle, "", x + w - 12, tint);
            const std::string label = kvtr("Copy section");
            const S32 cw = sm->getWidth(label) + 18;
            const LLRect cr(x + w - 12 - cw, ty - 6, x + w - 12, ty - 6 - (mLh + 6));
            chip(cr, label, false, tint, over(cr));
            paneHit(cr, H_DATASEC, si);
            S32 ry = ty - 10 - mBh - 10;
            for (size_t ri = 0; ri < s.rows.size(); ++ri)
            {
                const DataRow& r = s.rows[ri];
                const S32 rh = heights[ri];
                const LLRect rr(x + 6, ry, x + w - 6, ry - rh);
                const bool hov = over(rr) && mPane.pointInRect(mMouseX, mMouseY);
                if (hov) { dx_rect_2d(rr, kvpalette::veil(0.05f), true); }
                addText(mText, fitText(sm, r.seenLabel(), label_w - 6), sm, x + 14, ry - 4, kMute);
                S32 vx = x + 14 + label_w;
                if (r.img)
                {
                    // a small picture of a texture row
                    flushText(mText);
                    const LLRect tr(vx, ry - 3, vx + 34, ry - 3 - 26);
                    const_cast<Img*>(r.img)->draw(tr, tintFor(r.value));
                    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                    dx_rect_2d(tr, kvpalette::veil(0.2f), false);
                    vx += 42;
                }
                if (r.flags)
                {
                    S32 fx = vx;
                    for (int i = 0; i < 6; ++i)
                    {
                        const S32 fw = sm->getWidth(kvtr(kFlagNames[i])) + 14;
                        if (fx + fw > x + w - 14) { break; }
                        const bool on = (r.flagBits & (1u << i)) != 0;
                        const LLRect fr(fx, ry - 3, fx + fw, ry - 3 - (mLh + 4));
                        dx_rect_2d(fr, on ? withAlpha(fromRgb(0x46F0C8), 0.18f) : kvpalette::veil(0.03f), true);
                        dx_rect_2d(fr, on ? withAlpha(fromRgb(0x46F0C8), 0.6f) : kvpalette::veil(0.14f), false);
                        addText(mText, kvtr(kFlagNames[i]), sm, fx + 7, (fr.mTop + fr.mBottom) / 2, on ? (kvpalette::light() ? kText : LLColor4(0.84f, 1.f, 0.95f, 1.f)) : kMute, DXFont::LEFT, DXFont::VCENTER);
                        fx += fw + 4;
                    }
                }
                else
                {
                    const std::string key = llformat("%d:%d", si, (S32)ri);
                    const std::vector<std::string>& lines = wrapped[ri];
                    const S32 shown = (r.text && !mOpenRows.count(key)) ? std::min<S32>(3, (S32)lines.size()) : (S32)lines.size();
                    S32 ly = ry - 4;
                    for (S32 k = 0; k < std::max<S32>(1, shown); ++k)
                    {
                        std::string line = k < (S32)lines.size() ? lines[k] : std::string();
                        if (r.text && !mOpenRows.count(key) && k == 2 && (S32)lines.size() > 3) { line += " ..."; }
                        addText(mText, line, sm, vx, ly, r.mono ? kDim : kText);
                        ly -= mLh + 2;
                    }
                    if (r.text && (S32)lines.size() > 3)
                    {
                        const std::string more = mOpenRows.count(key) ? kvtr("less") : kvtr("more");
                        const LLRect mr(x + w - 14 - sm->getWidth(more) - 6, ry - 3, x + w - 14, ry - 3 - mLh);
                        addText(mText, more, sm, mr.mLeft + 3, ry - 4, over(mr) ? mA : kMute);
                        paneHit(mr, H_EXPAND, 0, 0, key);
                    }
                }
                paneHit(rr, H_DATAROW, si, (S32)ri);
                ry -= rh;
            }
        }
        ty -= h + 10;
    }
    return y - ty;
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVProfileView::openMenu(const LLRect& anchor, const std::vector<std::pair<std::string, S32>>& items, S32 owner)
{
    mMenu.open = true;
    mMenu.anchor = anchor;
    mMenu.items = items;
    mMenu.owner = owner;
}

void KVProfileView::openViewer(const Img& img, const std::string& title, const std::string& sub, const std::string& copy_id, bool place, const LLVector3d& pos, const std::string& sim)
{
    mViewer.open = true;
    mViewer.img = img;
    mViewer.title = title;
    mViewer.sub = sub;
    mViewer.copyId = copy_id;
    mViewer.place = place;
    mViewer.pos = pos;
    mViewer.sim = sim;
    mViewer.zoom = false;
    mViewer.pickIndex = -1;
    mViewer.adIndex = -1;
    mMenu.open = false;
}

void KVProfileView::activate(const Hit& h, S32 x, S32 y)
{
    Person* p = cur();
    if (!p) { return; }
    switch (h.kind)
    {
    case H_PERSON:
        mCurrent = std::clamp(h.a, 0, (S32)mPeople.size() - 1);
        break;
    case H_PERSON_CLOSE:
        closePerson(h.a);
        break;
    case H_PERSON_MORE:
    {
        std::vector<std::pair<std::string, S32>> items;
        for (S32 i : mHiddenPeople) { items.push_back({ mPeople[i]->nameReady ? mPeople[i]->display : std::string("..."), i }); }
        openMenu(h.rect, items, 1);
        break;
    }
    case H_TAB:
        mTab = h.a;
        break;
    case H_PHOTO:
        openViewer(p->photo, kvtrf("[NAME] - profile picture", { { "[NAME]", p->nameReady ? p->display : kvtr("Profile") } }), p->id.asString(), p->data.image_id.asString(), false, LLVector3d(), std::string());
        break;
    case H_RLPHOTO:
        openViewer(p->flPhoto, kvtrf("[NAME] - real life picture", { { "[NAME]", p->nameReady ? p->display : kvtr("Profile") } }), p->id.asString(), p->data.fl_image_id.asString(), false, LLVector3d(), std::string());
        break;
    case H_COPY:
    {
        static const char* const kDone[4] = { KVTR_NOOP("Copied display name"), KVTR_NOOP("Copied user name"), KVTR_NOOP("Copied avatar key"), KVTR_NOOP("Copied about text") };
        copy(h.text, kvtr(kDone[std::clamp(h.a, 0, 3)]));
        break;
    }
    case H_ACTION:
        switch (h.a)
        {
        case A_IM: LLAvatarActions::startIM(p->id); break;
        case A_CALL: LLAvatarActions::startCall(p->id); break;
        case A_OFFERTP: LLAvatarActions::offerTeleport(p->id); break;
        case A_TPREQ: LLAvatarActions::teleportRequest(p->id); break;
        case A_PAY: LLAvatarActions::pay(p->id); break;
        case A_FRIEND: LLAvatarActions::requestFriendshipDialog(p->id, p->legacy.empty() ? p->display : p->legacy); break;
        case A_UNFRIEND: LLAvatarActions::removeFriendDialog(p->id); break;
        case A_EDIT:
            // write your own profile here, starting with the about text
            if (p->haveProps) { mTab = T_BIO; startEdit(E_ABOUT); }
            break;
        case A_OPENCLASSIC: LLFloaterReg::showInstance("profile", LLSD().with("id", p->id)); break;
        case A_SHARE: LLAvatarActions::share(p->id); break;
        case A_MAP: LLAvatarActions::showOnMap(p->id); break;
        case A_BLOCK: LLAvatarActions::toggleBlock(p->id); break;
        case A_REPORT: LLFloaterReporter::showFromAvatar(p->id, p->legacy.empty() ? p->display : p->legacy); break;
        case A_INVITE: LLAvatarActions::inviteToGroup(p->id); break;
        default: break;
        }
        break;
    case H_MORE:
    {
        std::vector<std::pair<std::string, S32>> items;
        if (isSelf(*p))
        {
            items.push_back({ kvtr("Open in the classic profile"), A_OPENCLASSIC });
        }
        else
        {
            items.push_back({ kvtr("Call"), A_CALL });
            items.push_back({ kvtr("Offer teleport"), A_OFFERTP });
            items.push_back({ kvtr("Request teleport"), A_TPREQ });
            items.push_back({ kvtr("Pay"), A_PAY });
            items.push_back({ LLAvatarActions::isFriend(p->id) ? kvtr("Remove friend") : kvtr("Add friend"), LLAvatarActions::isFriend(p->id) ? A_UNFRIEND : A_FRIEND });
            items.push_back({ kvtr("Invite to a group"), A_INVITE });
            items.push_back({ kvtr("Share"), A_SHARE });
            items.push_back({ kvtr("Show on the map"), A_MAP });
            items.push_back({ LLAvatarActions::isBlocked(p->id) ? kvtr("Unblock") : kvtr("Block"), A_BLOCK });
            items.push_back({ kvtr("Report"), A_REPORT });
            items.push_back({ kvtr("Open in the classic profile"), A_OPENCLASSIC });
        }
        openMenu(h.rect, items, 2);
        break;
    }
    case H_COPYMENU:
        openMenu(h.rect, { { kvtr("Display name"), C_DISPLAY }, { kvtr("User name"), C_USER }, { kvtr("Avatar key"), C_KEY }, { kvtr("Profile link"), C_LINK }, { kvtr("Name and key"), C_ALL } }, 3);
        break;
    case H_RIGHT:
    {
        const LLRelationship* rel = LLAvatarTracker::instance().getBuddyInfo(p->id);
        if (!rel) { break; }
        S32 rights = rel->getRightsGrantedTo();
        const S32 bit = h.a;
        if (bit == LLRelationship::GRANT_MODIFY_OBJECTS)
        {
            const bool grant = (rights & bit) == 0;
            LLSD args;
            args["NAME"] = LLSLURL("agent", p->id, "completename").getSLURLString();
            const LLUUID id = p->id;
            LLNotificationsUtil::add(grant ? "GrantModifyRights" : "RevokeModifyRights", args, LLSD(), [id, bit, grant](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) != 0) { return false; }
                if (const LLRelationship* r = LLAvatarTracker::instance().getBuddyInfo(id))
                {
                    S32 now = r->getRightsGrantedTo();
                    now = grant ? (now | bit) : (now & ~bit);
                    LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(id, now);
                }
                return false;
            });
            break;
        }
        rights ^= bit;
        if (bit == LLRelationship::GRANT_ONLINE_STATUS && !(rights & bit)) { rights &= ~LLRelationship::GRANT_MAP_LOCATION; }
        LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(p->id, rights);
        break;
    }
    case H_GROUP:
    {
        const LLUUID gid(h.text);
        if (gid.notNull()) { LLGroupActions::show(gid); }
        break;
    }
    case H_EDIT:
        startEdit(h.a);
        break;
    case H_LINK:
        LLWeb::loadURLExternal(h.text);
        break;
    case H_ADNEW:
        LLAvatarActions::createClassified();
        break;
    case H_ADEDIT:
        if (h.a >= 0 && h.a < (S32)p->ads.size()) { LLAvatarActions::showClassified(p->id, p->ads[h.a].id, true); }
        break;
    case H_PICKNEW:
        startPickEdit(-1);
        break;
    case H_PICKEDIT:
        startPickEdit(h.a);
        break;
    case H_PICKLOC:
    {
        mPE.pos = gAgent.getPositionGlobal();
        if (LLViewerRegion* r = gAgent.getRegion()) { mPE.sim = r->getName(); }
        if (LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel()) { mPE.parcel = parcel->getID(); }
        break;
    }
    case H_PICKPIC:
        pickPicture(2);
        break;
    case H_PICKDEL:
    {
        const LLUUID person = p->id;
        const LLUUID pick_id = mPE.pick_id;
        LLSD args;
        args["PICK"] = mPE.name;
        LLSD payload;
        payload["pick_id"] = pick_id;
        LLNotificationsUtil::add("ProfileDeletePick", args, payload, [person, pick_id](const LLSD& notification, const LLSD& response)
        {
            if (LLNotificationsUtil::getSelectedOption(notification, response) == 0) { removePickFor(person, pick_id); }
        });
        endEdit(false);
        break;
    }
    case H_EDITSAVE:
        endEdit(true);
        break;
    case H_EDITDISC:
        endEdit(false);
        break;
    case H_CHANGEPIC:
        pickPicture(h.a);
        break;
    case H_REMOVEPIC:
        if (isSelf(*p) && putProfile(p->id, "fl_image_id", LLUUID::null, true))
        {
            p->data.fl_image_id = LLUUID::null;
            p->flPhoto.set(LLUUID::null);
            toast(kvtr("Real life picture removed"));
        }
        break;
    case H_TOGGLE:
        if (isSelf(*p))
        {
            if (h.a == 0)
            {
                const bool now = !(p->data.flags & AVATAR_ALLOW_PUBLISH);
                if (putProfile(p->id, "allow_publish", now)) { p->data.flags = now ? (p->data.flags | AVATAR_ALLOW_PUBLISH) : (p->data.flags & ~AVATAR_ALLOW_PUBLISH); }
            }
            else
            {
                const bool now = !p->data.hide_age;
                if (putProfile(p->id, "hide_age", now)) { p->data.hide_age = now; }
            }
        }
        break;
    case H_SIZE:
        applySize(h.a);
        break;
    case H_THEME:
        kvui::nextWindowTheme(this);
        break;
    case H_PARTNER:
        if (p->data.partner_id.notNull()) { openPerson(p->data.partner_id); }
        break;
    case H_PICK:
    {
        if (h.a < 0 || h.a >= (S32)p->picks.size()) { break; }
        const Pick& pk = p->picks[h.a];
        const std::string where = pk.have ? llformat("%s (%d, %d, %d)", pk.d.sim_name.c_str(), (S32)std::fmod(pk.d.pos_global.mdV[0], 256.0), (S32)std::fmod(pk.d.pos_global.mdV[1], 256.0), (S32)pk.d.pos_global.mdV[2]) : std::string();
        openViewer(pk.img, pk.name, where + (pk.have && !pk.d.desc.empty() ? "\n" + pk.d.desc : std::string()), pk.d.snapshot_id.asString(), pk.have && pk.d.pos_global.mdV[0] != 0.0, pk.d.pos_global, pk.d.sim_name);
        if (isSelf(*p) && pk.have) { mViewer.pickIndex = h.a; }
        break;
    }
    case H_AD:
    {
        if (h.a < 0 || h.a >= (S32)p->ads.size()) { break; }
        const Ad& ad = p->ads[h.a];
        const std::string where = ad.have ? llformat("%s (%d, %d, %d)", ad.d.sim_name.c_str(), (S32)std::fmod(ad.d.pos_global.mdV[0], 256.0), (S32)std::fmod(ad.d.pos_global.mdV[1], 256.0), (S32)ad.d.pos_global.mdV[2]) : std::string();
        openViewer(ad.img, ad.name + (ad.have ? llformat("  -  L$ %d", ad.d.price_for_listing) : std::string()), where + (ad.have && !ad.d.description.empty() ? "\n" + ad.d.description : std::string()), ad.d.snapshot_id.asString(), ad.have && ad.d.pos_global.mdV[0] != 0.0, ad.d.pos_global, ad.d.sim_name);
        if (isSelf(*p) && ad.have) { mViewer.adIndex = h.a; }
        break;
    }
    case H_DATAROW:
    {
        const std::vector<DataSection> secs = dataSections(*p);
        if (h.a >= 0 && h.a < (S32)secs.size() && h.b >= 0 && h.b < (S32)secs[h.a].rows.size())
        {
            const DataRow& r = secs[h.a].rows[h.b];
            copy(r.value, kvtrf("Copied [WHAT]", { { "[WHAT]", r.seenLabel() } }));
        }
        break;
    }
    case H_DATASEC:
    {
        const std::vector<DataSection> secs = dataSections(*p);
        if (h.a >= 0 && h.a < (S32)secs.size()) { copy(sectionText(secs[h.a]), kvtrf("Copied [WHAT]", { { "[WHAT]", secs[h.a].shownTitle } })); }
        break;
    }
    case H_DATAALL:
    {
        static const char* const kDone[3] = { KVTR_NOOP("Copied all fields as text"), KVTR_NOOP("Copied all fields as JSON"), KVTR_NOOP("Copied all fields as Markdown") };
        copy(allText(dataSections(*p), h.a), kvtr(kDone[std::clamp(h.a, 0, 2)]));
        break;
    }
    case H_EXPAND:
        if (mOpenRows.count(h.text)) { mOpenRows.erase(h.text); } else { mOpenRows.insert(h.text); }
        break;
    case H_OPENWEB:
        LLWeb::loadURLExternal(h.text);
        break;
    case H_SCROLL:
    {
        mDragScroll = true;
        gFocusMgr.setMouseCapture(this);
        const S32 span = std::max(1, mTrack.getHeight());
        const F64 f = std::clamp((F64)(mTrack.mTop - y) / (F64)span, 0.0, 1.0);
        p->scroll[mTab] = (S32)(f * (F64)std::max(0, p->contentH[mTab] - mPane.getHeight()));
        break;
    }
    default:
        break;
    }
}

bool KVProfileView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    // a picture being viewed takes every click
    if (mViewer.open)
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (it->kind == H_LINK && it->rect.pointInRect(x, y)) { LLWeb::loadURLExternal(it->text); return true; }
            if (it->kind != H_VIEWER || !it->rect.pointInRect(x, y)) { continue; }
            switch (it->a)
            {
            case 0: mViewer.open = false; break;
            case 1: mViewer.zoom = !mViewer.zoom; break;
            case 10: gAgent.teleportViaLocation(mViewer.pos); mViewer.open = false; break;
            case 11:
                LLFloaterWorldMap::getInstance()->trackLocation(mViewer.pos);
                LLFloaterReg::showInstance("world_map", "center");
                break;
            case 12: copy(LLSLURL(mViewer.sim, mViewer.pos).getSLURLString(), kvtr("Copied SLurl")); break;
            case 13: copy(mViewer.copyId, kvtr("Copied texture ID")); break;
            case 15:
            {
                const S32 idx = mViewer.adIndex;
                mViewer.open = false;
                Person* q = cur();
                if (q && idx >= 0 && idx < (S32)q->ads.size()) { LLAvatarActions::showClassified(q->id, q->ads[idx].id, true); }
                break;
            }
            case 14:
            {
                const S32 idx = mViewer.pickIndex;
                mViewer.open = false;
                startPickEdit(idx);
                break;
            }
            default: mViewer.open = false; break;
            }
            return true;
        }
        return true;
    }
    // a menu takes a click on one of its items, and any other click closes it
    if (mMenu.open)
    {
        for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
        {
            if (it->kind != H_MENUITEM || !it->rect.pointInRect(x, y)) { continue; }
            if (it->a < 0) { return true; }
            const S32 code = it->a;
            const S32 owner = mMenu.owner;
            mMenu.open = false;
            Person* p = cur();
            if (owner == 1) { mCurrent = std::clamp(code, 0, (S32)mPeople.size() - 1); }
            else if (owner == 2)
            {
                Hit act;
                act.kind = H_ACTION;
                act.a = code;
                activate(act, x, y);
            }
            else if (owner == 3 && p)
            {
                switch (code)
                {
                case C_DISPLAY: copy(p->display, kvtr("Copied display name")); break;
                case C_USER: copy(p->user, kvtr("Copied user name")); break;
                case C_KEY: copy(p->id.asString(), kvtr("Copied avatar key")); break;
                case C_LINK: copy("secondlife:///app/agent/" + p->id.asString() + "/about", kvtr("Copied profile link")); break;
                default: copy(p->display + " (" + p->user + ")\n" + p->id.asString(), kvtr("Copied name and key")); break;
                }
            }
            return true;
        }
        mMenu.open = false;
        return true;
    }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        activate(h, x, y);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVProfileView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    if (mDragScroll)
    {
        mDragScroll = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVProfileView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (mDragScroll)
    {
        if (Person* p = cur())
        {
            const S32 span = std::max(1, mTrack.getHeight());
            const F64 f = std::clamp((F64)(mTrack.mTop - y) / (F64)span, 0.0, 1.0);
            p->scroll[mTab] = (S32)(f * (F64)std::max(0, p->contentH[mTab] - mPane.getHeight()));
        }
    }
    return true;
}

void KVProfileView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVProfileView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mViewer.open || mMenu.open || mEditKind != E_NONE || (mTab == T_FEED && mWebWanted)) { return true; }
    if (Person* p = cur()) { p->scroll[mTab] = std::clamp(p->scroll[mTab] + clicks * 54, 0, mScrollMax); }
    return true;
}

bool KVProfileView::handleKeyHere(KEY key, MASK mask)
{
    if (key == KEY_ESCAPE && (mViewer.open || mMenu.open))
    {
        mViewer.open = false;
        mMenu.open = false;
        return true;
    }
    return LLView::handleKeyHere(key, mask);
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVProfile::LLFloaterKVProfile(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVProfile::postBuild()
{
    return true;
}

void LLFloaterKVProfile::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

// every profile that is asked for joins the tabs of this one window
void LLFloaterKVProfile::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    // a saved place off the screen would open the window where it cannot be seen
    if (gFloaterView && !LLFloaterPopoutManager::isPoppedOut("kv_profile")) { gFloaterView->adjustToFitScreen(this, false); }
    LLUUID id;
    if (key.isMap() && key.has("id")) { id = key["id"].asUUID(); }
    else if (key.isUUID()) { id = key.asUUID(); }
    if (KVProfileHost* host = dynamic_cast<KVProfileHost*>(findChild<LLView>("profile_view"))) { host->openPerson(id); }
}

// static
// static
void LLFloaterKVProfile::createPick(const LLPickData& data)
{
    showFor(gAgentID);
    if (LLFloater* fl = LLFloaterReg::findInstance("kv_profile"))
    {
        if (KVProfileHost* host = dynamic_cast<KVProfileHost*>(fl->findChild<LLView>("profile_view"))) { host->createPick(data); }
    }
}

void LLFloaterKVProfile::showPicks(const LLUUID& avatar_id)
{
    if (avatar_id.isNull()) { return; }
    showFor(avatar_id);
    if (LLFloater* fl = LLFloaterReg::findInstance("kv_profile"))
    {
        if (KVProfileHost* host = dynamic_cast<KVProfileHost*>(fl->findChild<LLView>("profile_view"))) { host->showTab(avatar_id, 2); }
    }
}

LLFloater* LLFloaterKVProfile::floaterFor(const LLUUID& avatar_id)
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_profile");
    if (!fl) { return nullptr; }
    KVProfileHost* host = dynamic_cast<KVProfileHost*>(fl->findChild<LLView>("profile_view"));
    return host && host->tabShown(avatar_id, -1) ? fl : nullptr;
}

bool LLFloaterKVProfile::isShowing(const LLUUID& avatar_id, S32 tab)
{
    LLFloater* fl = floaterFor(avatar_id);
    if (!fl || !fl->isInVisibleChain()) { return false; }
    KVProfileHost* host = dynamic_cast<KVProfileHost*>(fl->findChild<LLView>("profile_view"));
    return host && host->tabShown(avatar_id, tab);
}

void LLFloaterKVProfile::showFor(const LLUUID& avatar_id)
{
    if (avatar_id.isNull()) { return; }
    // a popped-out window must not be shown again in the main window: add the person to it where it is
    if (LLFloaterPopoutManager::isPoppedOut("kv_profile"))
    {
        if (LLFloater* fl = LLFloaterReg::findInstance("kv_profile"))
        {
            if (KVProfileHost* host = dynamic_cast<KVProfileHost*>(fl->findChild<LLView>("profile_view")))
            {
                host->openPerson(avatar_id);
                return;
            }
        }
    }
    LLFloaterReg::showInstance("kv_profile", LLSD().with("id", avatar_id));
}
