/**
 * @file kvpeople.cpp
 * @brief S24 People: nearby, friends, groups, recent and blocked in one narrow window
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

#include "kvpeople.h"

#include "DXRender2DUtils.h"
#include "kvavatarinfocache.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llagentbenefits.h"
#include "llavataractions.h"
#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llavatarpropertiesprocessor.h"
#include "llcallingcard.h"
#include "llfloateravatarpicker.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llgroupactions.h"
#include "llgroupchatmute.h"
#include "llgroupmgr.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llmutelist.h"
#include "llnetmap.h"
#include "llnotificationsutil.h"
#include "llfloatergetblockedobjectname.h"
#include "llrecentpeople.h"
#include "lltrans.h"
#include "llslurl.h"
#include "llspeakers.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "llwindow.h"
#include "llworld.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>

// +--------------------------------------------------------------------------+
// | S24 People                                                               |
// |                                                                          |
// | Nearby, Friends, Groups, Recent and Blocked in one narrow window. The    |
// | person, group or block you pick opens in place with its actions and      |
// | settings under it. Nearby has a radar whose dots and list rows light up  |
// | together. The data comes from the same places as the classic panel: the  |
// | world's avatar list, the calling-card tracker, your group list, the      |
// | recent-people list and the mute list.                                    |
// +--------------------------------------------------------------------------+

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kBar(0.020f, 0.039f, 0.063f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kGood(0.24f, 0.86f, 0.59f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);
    const LLColor4 kBad(1.f, 0.42f, 0.506f, 1.f);

    constexpr S32 kPad = 8;
    constexpr F32 kMinRange = 8.f;
    constexpr F32 kMaxRange = 4096.f;

    enum Tab { T_NEARBY = 0, T_FRIENDS, T_GROUPS, T_RECENT, T_BLOCKED, T_COUNT };
    const char* const kTabPanel[T_COUNT] = { "nearby_panel", "friends_panel", "groups_panel", "recent_panel", "blocked_panel" };
    const char* const kTabName[T_COUNT] = { KVTR_NOOP("Nearby"), KVTR_NOOP("Friends"), KVTR_NOOP("Groups"), KVTR_NOOP("Recent"), KVTR_NOOP("Blocked") };
    // each tab has its own colour, in the family the Profile tabs use
    const U32 kTabColors[T_COUNT] = { 0x5AD1FF, 0xFF6AC8, 0x46F0C8, 0xFFB454, 0xFF6B7F };

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    // the numbers the sort settings have always used
    enum Sort { SORT_NAME = 0, SORT_STATUS = 1, SORT_RECENT = 2, SORT_DISTANCE = 3, SORT_SPEAKERS = 4, SORT_ARRIVAL = 5, SORT_AGE = 6, SORT_TYPE = 1 };

    enum RowKind { K_PERSON = 0, K_GROUP, K_MUTE };

    enum HitKind { H_TAB, H_VIEW, H_SORT, H_TOGGLE, H_RANGE, H_ROW, H_ACT, H_SWITCH, H_FOOT, H_THEME, H_COPY, H_LOG, H_SCROLL, H_MAPCTL };

    enum Act
    {
        A_IM = 1, A_CALL, A_PROFILE, A_PAY, A_OFFERTP, A_TPREQ, A_SHARE, A_MAP, A_ADDFRIEND, A_REMOVEFRIEND, A_INVITE, A_BLOCK,
        A_UNBLOCK, A_G_INFO, A_G_CHAT, A_G_CALL, A_G_ACTIVATE, A_G_LEAVE
    };

    enum Sw { SW_RIGHT = 1000, SW_G_NOTICES = 2000, SW_G_CHAT, SW_G_LIST, SW_M_VOICE = 3000, SW_M_TEXT, SW_M_PARTICLES, SW_M_SOUNDS };

    enum Foot { F_ADDFRIEND = 1, F_JOIN, F_CREATE, F_BLOCKRES, F_BLOCKOBJ, F_GROUPINFO };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        std::string text;
    };

    struct Row
    {
        S32 kind = K_PERSON;
        LLUUID id;
        std::string key;
        std::string title;
        std::string sub;
        bool nameReady = true;
        bool online = false;
        bool speaking = false;
        bool isFriend = false;
        bool active = false;
        F32 dist = 0.f;
        F64 arrivedAt = 0.0;
        F64 lastSpoke = 0.0;
        F64 born = 0.0;
        F64 when = 0.0;
        LLVector3d pos;
        S32 rights = 0;
        LLMute mute = LLMute(LLUUID::null);
        LLGroupData group;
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

        void draw(const LLRect& r, const LLColor4& placeholder)
        {
            if (tex.notNull())
            {
                tex->addTextureStats((F32)(r.getWidth() * r.getHeight()));
                tex->setKnownDrawSize(r.getWidth(), r.getHeight());
            }
            if (!ready())
            {
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                fillChamfer(r, 0, placeholder, mix(placeholder, LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f));
                return;
            }
            dx_draw_scaled_image(r.mLeft, r.mBottom, r.getWidth(), r.getHeight(), tex, LLColor4(1.f, 1.f, 1.f, 1.f), LLRectf(0.f, 1.f, 1.f, 0.f));
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        }
    };

    LLColor4 tintFor(const std::string& s)
    {
        U32 h = 2166136261u;
        for (char c : s) { h = (h ^ (U8)c) * 16777619u; }
        static const U32 kPalette[] = { 0x1F6FB2, 0x7A3FD1, 0xD1417A, 0x2F8F5C, 0xB8741A, 0x2A8F9F, 0x8F3F4C, 0x4A5FB8 };
        const U32 rgb = kPalette[h % (sizeof(kPalette) / sizeof(kPalette[0]))];
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    std::string initials(const std::string& name)
    {
        std::string out;
        bool start = true;
        for (char c : name)
        {
            if (c == ' ' || c == '.' || c == '_') { start = true; continue; }
            if (start && out.size() < 2 && std::isalnum((unsigned char)c)) { out += (char)std::toupper((unsigned char)c); }
            start = false;
        }
        return out.empty() ? std::string("?") : out;
    }

    std::string lower(std::string s)
    {
        for (char& c : s) { c = (char)std::tolower((unsigned char)c); }
        return s;
    }

    std::string agoText(F64 seconds)
    {
        if (seconds < 0.0) { seconds = 0.0; }
        if (seconds < 90.0) { return llformat("%d s", (S32)seconds); }
        if (seconds < 5400.0) { return llformat("%d min", (S32)(seconds / 60.0 + 0.5)); }
        if (seconds < 172800.0) { return llformat("%d h", (S32)(seconds / 3600.0 + 0.5)); }
        return kvtrf("[COUNT] days", { { "[COUNT]", llformat("%d", (S32)(seconds / 86400.0 + 0.5)) } });
    }

    std::string ageText(F64 born)
    {
        if (born <= 0.0) { return std::string(); }
        const F64 days = (LLDate::now().secondsSinceEpoch() - born) / 86400.0;
        if (days < 0.0) { return std::string(); }
        return days >= 365.0 ? llformat("%.1f y", days / 365.25) : llformat("%d d", (S32)days);
    }

    F32 rangeFromSlider(F32 t) { return kMinRange * std::pow(kMaxRange / kMinRange, std::clamp(t, 0.f, 1.f)); }
    F32 sliderFromRange(F32 r) { return std::log(std::clamp(r, kMinRange, kMaxRange) / kMinRange) / std::log(kMaxRange / kMinRange); }

    void onAvatarPicked(const uuid_vec_t& ids, const std::vector<LLAvatarName>& names)
    {
        if (!names.empty() && !ids.empty()) { LLAvatarActions::requestFriendshipDialog(ids[0], names[0].getCompleteName()); }
    }

    void onBlockPicked(const uuid_vec_t& ids, const std::vector<LLAvatarName>& names)
    {
        if (names.empty() || ids.empty()) { return; }
        LLMute mute(ids[0], names[0].getUserName(), LLMute::AGENT);
        LLMuteList::getInstance()->add(mute);
        LLFloaterKVPeople::showTab("blocked_panel", mute.mID);
    }

    void onBlockByName(const std::string& text)
    {
        if (text.empty()) { return; }
        LLMute mute(LLUUID::null, text, LLMute::BY_NAME);
        if (!LLMuteList::getInstance()->add(mute)) { LLNotificationsUtil::add("MuteByNameFailed"); }
    }
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVPeopleView : public LLView, public KVPeopleHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // KVPeopleHost
    void showTab(const std::string& tab, const LLUUID& select) override;
    std::string currentTab() const override { return kTabPanel[mTab]; }

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVPeopleView(const Params& p) : LLView(p) {}

private:
    // ---- data ----
    std::vector<Row> buildRows();
    void setTab(S32 tab);
    S32 sortOf() const;
    void setSort(S32 value);
    static const char* sortSetting(S32 tab);
    bool iconsOn() const;
    bool usernamesOn() const;
    bool permsOn() const;
    bool radarOn() const;
    void toggleSetting(S32 which);
    S32 friendCount(S32& online);

    // ---- drawing pieces ----
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void listHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled);
    LLRect button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a, const std::string& text, bool in_list = true);
    LLColor4 tabTint() const { return fromRgb(kTabColors[mTab]); }
    LLColor4 heading() const { return mix(tabTint(), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f); }
    void card(const LLRect& r, const LLColor4& tint);
    void switchRow(S32 x, S32 top, S32 w, const std::string& label, bool on, bool enabled, S32 a, const std::string& id, S32 icon = -1);
    void permIcon(S32 which, F32 cx, F32 cy, const LLColor4& color);
    void strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color);
    void tabIcon(S32 tab, S32 cx, S32 cy, const LLColor4& color, bool glow);
    S32 tabCount(S32 tab, S32 friends_online);
    void drawTabs(S32 top, S32 h);
    S32 drawViewPanel(S32 top, bool paint);
    void drawMapControls(S32 top, S32 h);
    void syncMap(bool show);
    void drawList(const LLRect& area, std::vector<Row>& rows);
    S32 drawExpanded(const Row& row, S32 x, S32 top, S32 w, bool paint);
    void drawFooter(S32 h, std::vector<Row>& rows);
    void drawToast();
    void syncFilter(const LLRect& bar_rect, S32 view_w);
    void toast(const std::string& text);
    void copy(const std::string& text, const std::string& done);
    void activate(const Hit& h);
    const Row* findRow(const std::string& key) const;

    // ---- state ----
    S32 mTab = T_NEARBY;
    std::string mFilter;
    std::string mSel[T_COUNT];
    S32 mScroll[T_COUNT] = { 0, 0, 0, 0, 0 };
    S32 mContentH = 0;
    bool mViewOpen = false;
    std::string mReveal;
    std::string mHover;
    std::vector<std::pair<LLRect, std::string>> mHoverRects;
    std::vector<Row> mRows;
    std::set<LLUUID> mAskedGroups;
    std::map<LLUUID, Img> mInsignia;
    LLRect mList;
    LLRect mTrack;
    LLRect mRangeTrack;
    bool mDragRange = false;
    bool mDragScroll = false;
    F64 mLastSpeakerUpdate = 0.0;
    LLRect mMapRect;
    LLUUID mMapHover;
    F32 mMapPixelsPerMeter = 0.f;

    TextList mText;
    LLColor4 mA, mB;
    S32 mLh = 12;
    S32 mBh = 14;
    S32 mW = 0;
    S32 mH = 0;
    S32 mRowH = 36;
    std::vector<Hit> mHits;
    S32 mMouseX = -1;
    S32 mMouseY = -1;
    bool mInside = false;
    bool mPressed = false;
    F64 mPressAt = -10.0;
    std::string mToast;
    F64 mToastUntil = 0.0;
};

static LLDefaultChildRegistry::Register<KVPeopleView> r("kv_people_view");

// +--------------------------------------------------------------------------+
// | SETTINGS                                                                 |
// +--------------------------------------------------------------------------+

const char* KVPeopleView::sortSetting(S32 tab)
{
    switch (tab)
    {
    case T_NEARBY: return "NearbyPeopleSortOrder";
    case T_FRIENDS: return "FriendsSortOrder";
    case T_RECENT: return "RecentPeopleSortOrder";
    case T_BLOCKED: return "BlockPeopleSortOrder";
    default: return nullptr;
    }
}

S32 KVPeopleView::sortOf() const
{
    const char* s = sortSetting(mTab);
    return s ? (S32)gSavedSettings.getU32(s) : SORT_NAME;
}

void KVPeopleView::setSort(S32 value)
{
    if (const char* s = sortSetting(mTab)) { gSavedSettings.setU32(s, (U32)value); }
}

bool KVPeopleView::iconsOn() const
{
    switch (mTab)
    {
    case T_NEARBY: return gSavedSettings.getBOOL("NearbyListShowIcons");
    case T_FRIENDS: return gSavedSettings.getBOOL("FriendsListShowIcons");
    case T_GROUPS: return gSavedSettings.getBOOL("GroupListShowIcons");
    case T_RECENT: return gSavedSettings.getBOOL("RecentListShowIcons");
    default: return true;
    }
}

bool KVPeopleView::usernamesOn() const
{
    if (mTab == T_NEARBY) { return !gSavedSettings.getBOOL("NearbyListHideUsernames"); }
    if (mTab == T_FRIENDS) { return !gSavedSettings.getBOOL("FriendsListHideUsernames"); }
    return true;
}

bool KVPeopleView::permsOn() const { return gSavedSettings.getBOOL("FriendsListShowPermissions"); }
bool KVPeopleView::radarOn() const { return gSavedSettings.getBOOL("NearbyListShowMap"); }

// 0 icons, 1 usernames, 2 permissions, 3 radar
void KVPeopleView::toggleSetting(S32 which)
{
    auto flip = [](const char* name) { gSavedSettings.setBOOL(name, !gSavedSettings.getBOOL(name)); };
    if (which == 0)
    {
        switch (mTab)
        {
        case T_NEARBY: flip("NearbyListShowIcons"); break;
        case T_FRIENDS: flip("FriendsListShowIcons"); break;
        case T_GROUPS: flip("GroupListShowIcons"); break;
        case T_RECENT: flip("RecentListShowIcons"); break;
        default: break;
        }
    }
    else if (which == 1) { flip(mTab == T_NEARBY ? "NearbyListHideUsernames" : "FriendsListHideUsernames"); }
    else if (which == 2) { flip("FriendsListShowPermissions"); }
    else if (which == 3) { flip("NearbyListShowMap"); }
}

// +--------------------------------------------------------------------------+
// | DATA                                                                     |
// +--------------------------------------------------------------------------+

void KVPeopleView::setTab(S32 tab)
{
    if (tab < 0 || tab >= T_COUNT || tab == mTab) { return; }
    mTab = tab;
    mFilter.clear();
    mHover.clear();
    if (LLFloater* fl = getParentByType<LLFloater>())
    {
        if (LLLineEditor* te = fl->findChild<LLLineEditor>("filter")) { te->setText(LLStringExplicit(std::string())); }
    }
}

void KVPeopleView::showTab(const std::string& tab, const LLUUID& select)
{
    for (S32 i = 0; i < T_COUNT; ++i)
    {
        if (tab == kTabPanel[i])
        {
            setTab(i);
            if (select.notNull())
            {
                mSel[i] = select.asString();
                mReveal = mSel[i];
            }
            return;
        }
    }
}

S32 KVPeopleView::friendCount(S32& online)
{
    LLAvatarTracker::buddy_map_t buddies;
    LLAvatarTracker::instance().copyBuddyList(buddies);
    online = 0;
    for (const auto& b : buddies) { if (b.second && b.second->isOnline()) { ++online; } }
    return (S32)buddies.size();
}

std::vector<Row> KVPeopleView::buildRows()
{
    std::vector<Row> rows;
    const std::string filter = lower(mFilter);
    const bool names = usernamesOn();
    const S32 sort = sortOf();

    auto personName = [&](Row& r)
    {
        LLAvatarName an;
        if (LLAvatarNameCache::get(r.id, &an))
        {
            r.title = an.getDisplayName();
            r.sub = names ? an.getUserName() : std::string();
            r.nameReady = true;
            if (r.sub == r.title) { r.sub.clear(); }
        }
        else
        {
            r.title = "...";
            r.nameReady = false;
        }
    };
    auto matches = [&](const Row& r)
    {
        if (filter.empty()) { return true; }
        return lower(r.title + " " + r.sub).find(filter) != std::string::npos;
    };

    const F64 now = LLDate::now().secondsSinceEpoch();

    if (mTab == T_NEARBY)
    {
        uuid_vec_t ids;
        std::vector<LLVector3d> positions;
        const LLVector3d me = gAgent.getPositionGlobal();
        LLWorld::getInstance()->getAvatars(&ids, &positions, me, gSavedSettings.getF32("NearMeRange"));
        for (size_t i = 0; i < ids.size() && i < positions.size(); ++i)
        {
            if (ids[i] == gAgentID) { continue; }
            Row r;
            r.kind = K_PERSON;
            r.id = ids[i];
            r.key = r.id.asString();
            r.pos = positions[i];
            r.dist = (F32)dist_vec(positions[i], me);
            r.isFriend = LLAvatarTracker::instance().getBuddyInfo(r.id) != nullptr;
            r.online = true;
            if (LLPointer<LLSpeaker> sp = LLActiveSpeakerMgr::instance().findSpeaker(r.id))
            {
                r.speaking = sp->mStatus == LLSpeaker::STATUS_SPEAKING;
                r.lastSpoke = sp->mLastSpokeTime;
            }
            r.arrivedAt = LLRecentPeople::instance().getArrivalTimeByID(r.id);
            if (sort == SORT_AGE || mSel[T_NEARBY] == r.key)
            {
                const KVAvatarInfoCache::Entry& e = KVAvatarInfoCache::instance().get(r.id);
                if (e.valid) { r.born = e.born_on.secondsSinceEpoch(); }
            }
            personName(r);
            if (matches(r)) { rows.push_back(r); }
        }
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b)
        {
            if (sort == SORT_NAME) { return lower(a.title) < lower(b.title); }
            if (sort == SORT_SPEAKERS)
            {
                if (a.speaking != b.speaking) { return a.speaking; }
                if (a.lastSpoke != b.lastSpoke) { return a.lastSpoke > b.lastSpoke; }
                return lower(a.title) < lower(b.title);
            }
            if (sort == SORT_ARRIVAL) { return a.arrivedAt > b.arrivedAt; }
            if (sort == SORT_AGE)
            {
                if ((a.born > 0.0) != (b.born > 0.0)) { return a.born > 0.0; }
                if (a.born != b.born) { return a.born < b.born; }
                return lower(a.title) < lower(b.title);
            }
            return a.dist < b.dist;
        });
    }
    else if (mTab == T_FRIENDS)
    {
        LLAvatarTracker::buddy_map_t buddies;
        LLAvatarTracker::instance().copyBuddyList(buddies);
        for (const auto& b : buddies)
        {
            if (!b.second) { continue; }
            Row r;
            r.kind = K_PERSON;
            r.id = b.first;
            r.key = r.id.asString();
            r.isFriend = true;
            r.online = b.second->isOnline();
            r.rights = b.second->getRightsGrantedTo();
            personName(r);
            if (matches(r)) { rows.push_back(r); }
        }
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b)
        {
            if (sort == SORT_STATUS && a.online != b.online) { return a.online; }
            return lower(a.title) < lower(b.title);
        });
    }
    else if (mTab == T_GROUPS)
    {
        for (const LLGroupData& g : gAgent.mGroups)
        {
            Row r;
            r.kind = K_GROUP;
            r.id = g.mID;
            r.key = r.id.asString();
            r.title = g.mName;
            r.group = g;
            r.active = gAgent.getGroupID() == g.mID;
            if (matches(r)) { rows.push_back(r); }
        }
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return lower(a.title) < lower(b.title); });
        if (filter.empty() && !rows.empty())
        {
            Row none;
            none.kind = K_GROUP;
            none.id = LLUUID::null;
            none.key = "none";
            none.title = LLTrans::getString("GroupsNone");
            none.active = gAgent.getGroupID().isNull();
            rows.insert(rows.begin(), none);
        }
    }
    else if (mTab == T_RECENT)
    {
        uuid_vec_t ids;
        LLRecentPeople::instance().get(ids);
        for (const LLUUID& id : ids)
        {
            Row r;
            r.kind = K_PERSON;
            r.id = id;
            r.key = id.asString();
            r.when = LLRecentPeople::instance().getDate(id).secondsSinceEpoch();
            r.isFriend = LLAvatarTracker::instance().getBuddyInfo(id) != nullptr;
            r.online = r.isFriend && LLAvatarTracker::instance().isBuddyOnline(id);
            personName(r);
            if (matches(r)) { rows.push_back(r); }
        }
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b)
        {
            if (sort == SORT_NAME) { return lower(a.title) < lower(b.title); }
            return a.when > b.when;
        });
    }
    else
    {
        for (const LLMute& m : LLMuteList::getInstance()->getMutes())
        {
            Row r;
            r.kind = K_MUTE;
            r.id = m.mID;
            r.key = m.mID.notNull() ? m.mID.asString() : "n:" + m.mName;
            r.title = m.mName;
            r.mute = m;
            if (m.mType == LLMute::AGENT)
            {
                LLAvatarName an;
                if (LLAvatarNameCache::get(m.mID, &an)) { r.title = an.getDisplayName(); r.sub = an.getUserName(); }
            }
            if (matches(r)) { rows.push_back(r); }
        }
        std::stable_sort(rows.begin(), rows.end(), [&](const Row& a, const Row& b)
        {
            if (sort == SORT_TYPE && a.mute.mType != b.mute.mType) { return a.mute.mType < b.mute.mType; }
            return lower(a.title) < lower(b.title);
        });
    }
    (void)now;
    return rows;
}

const Row* KVPeopleView::findRow(const std::string& key) const
{
    for (const Row& r : mRows) { if (r.key == key) { return &r; } }
    return nullptr;
}

void KVPeopleView::toast(const std::string& text)
{
    mToast = text;
    mToastUntil = LLTimer::getElapsedSeconds() + 2.0;
}

void KVPeopleView::copy(const std::string& text, const std::string& done)
{
    if (LLWindow* w = getWindow()) { w->copyTextToClipboard(utf8str_to_wstring(text)); }
    toast(done);
}

// +--------------------------------------------------------------------------+
// | SMALL PIECES                                                             |
// +--------------------------------------------------------------------------+

void KVPeopleView::addHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.text = text;
    mHits.push_back(h);
}

// a hit inside the list only counts where the list is showing
void KVPeopleView::listHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    LLRect c = r;
    c.mTop = std::min(c.mTop, mList.mTop);
    c.mBottom = std::max(c.mBottom, mList.mBottom);
    c.mLeft = std::max(c.mLeft, mList.mLeft);
    c.mRight = std::min(c.mRight, mList.mRight - 8);
    addHit(c, kind, a, text);
}

void KVPeopleView::chip(const LLRect& r, const std::string& label, bool on, bool enabled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (on || hover ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 8), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// an action button: idle faint, lit under the pointer, fully lit while pressed
LLRect KVPeopleView::button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a, const std::string& text, bool in_list)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : LLColor4(1.f, 1.f, 1.f, 0.07f)), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, main ? 0.32f : 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { if (in_list) { listHit(r, kind, a, text); } else { addHit(r, kind, a, text); } }
    return r;
}

// a section's backdrop: the colour of the tab it belongs to, with a faint highlight along the top edge, as on the Profile
void KVPeopleView::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.035f));
    outlineChamfer(r, 6, withAlpha(tint, 0.26f));
    dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, LLColor4(1.f, 1.f, 1.f, 0.07f));
}

void KVPeopleView::switchRow(S32 x, S32 top, S32 w, const std::string& label, bool on, bool enabled, S32 a, const std::string& id, S32 icon)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 h = mLh + 14;
    const S32 mid = top - h / 2;
    S32 text_x = x + 6;
    if (icon >= 0)
    {
        permIcon(icon, (F32)(x + 16), (F32)mid, on && enabled ? mA : withAlpha(kMute, 0.6f));
        text_x = x + 32;
    }
    addText(mText, label, sm, text_x, mid, enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
    drawSwitch(x + w - 6, mid, on && enabled, kGlass, enabled ? mA : kMute);
    if (enabled) { listHit(LLRect(x, top, x + w, top - h), H_SWITCH, a, id); }
}

void KVPeopleView::strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    const int n = std::max(16, (int)(r * 1.2f));
    for (int i = 0; i <= n; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / (F32)n;
        pts.push_back(LLVector2(cx + std::cos(a) * r, cy + std::sin(a) * r));
    }
    ribbon(pts, half, color);
}

// the permission icons, drawn from thin lines on a 14 unit square around the point
void KVPeopleView::permIcon(S32 which, F32 cx, F32 cy, const LLColor4& color)
{
    if (which == 0)
    {
        std::vector<LLVector2> top;
        std::vector<LLVector2> bottom;
        for (int i = 0; i <= 14; ++i)
        {
            const F32 t = (F32)i / 14.f;
            const F32 x = cx - 6.5f + 13.f * t;
            const F32 y = std::sin(3.14159f * t) * 3.8f;
            top.push_back(LLVector2(x, cy + y));
            bottom.push_back(LLVector2(x, cy - y));
        }
        ribbon(top, 0.75f, color);
        ribbon(bottom, 0.75f, color);
        strokeCircle(cx, cy, 1.9f, 0.75f, color);
    }
    else if (which == 1)
    {
        std::vector<LLVector2> pin;
        const F32 ox = cx;
        const F32 oy = cy + 1.8f;
        for (int a = 205; a >= -25; a -= 15)
        {
            const F32 r = (F32)a * 0.0174533f;
            pin.push_back(LLVector2(ox + std::cos(r) * 4.4f, oy + std::sin(r) * 4.4f));
        }
        pin.push_back(LLVector2(cx, cy - 6.8f));
        pin.push_back(pin.front());
        ribbon(pin, 0.75f, color);
        strokeCircle(ox, oy, 1.5f, 0.7f, color);
    }
    else
    {
        std::vector<LLVector2> hex;
        for (int i = 0; i <= 6; ++i)
        {
            const F32 r = (90.f + 60.f * (F32)i) * 0.0174533f;
            hex.push_back(LLVector2(cx + std::cos(r) * 6.4f, cy + std::sin(r) * 6.4f));
        }
        ribbon(hex, 0.75f, color);
        for (int k = 0; k < 3; ++k)
        {
            const F32 r = (30.f + 120.f * (F32)k) * 0.0174533f;
            std::vector<LLVector2> spoke;
            spoke.push_back(LLVector2(cx, cy));
            spoke.push_back(LLVector2(cx + std::cos(r) * 6.4f, cy + std::sin(r) * 6.4f));
            ribbon(spoke, 0.7f, color);
        }
    }
}

// the tab icons, drawn from thin lines
void KVPeopleView::tabIcon(S32 tab, S32 cx, S32 cy, const LLColor4& color, bool glow)
{
    const F32 x = (F32)cx;
    const F32 y = (F32)cy;
    // a soft halo under every line takes the stair-steps off the edges; the open tab's is wider
    auto stroke = [&](const std::vector<LLVector2>& pts, F32 half, const LLColor4& c)
    {
        ribbon(pts, half * (glow ? 2.8f : 2.0f), withAlpha(c, glow ? 0.20f : 0.24f));
        ribbon(pts, half * 1.15f, c);
    };
    auto circle = [&](F32 ox, F32 oy, F32 r, F32 half, const LLColor4& c)
    {
        std::vector<LLVector2> pts;
        const int n = 48;
        for (int i = 0; i <= n; ++i)
        {
            const F32 a = 6.2831853f * (F32)i / (F32)n;
            pts.push_back(LLVector2(ox + std::cos(a) * r, oy + std::sin(a) * r));
        }
        stroke(pts, half, c);
    };
    switch (tab)
    {
    case T_NEARBY:
        circle(x, y, 3.f, 0.8f, color);
        circle(x, y, 6.5f, 0.8f, withAlpha(color, 0.85f));
        circle(x, y, 10.f, 0.8f, withAlpha(color, 0.55f));
        break;
    case T_FRIENDS:
    {
        circle(x - 3.f, y + 3.f, 3.4f, 0.9f, color);
        std::vector<LLVector2> sh;
        for (int i = 0; i <= 10; ++i) { const F32 a = 3.14159f * (F32)i / 10.f; sh.push_back(LLVector2(x - 3.f + std::cos(a) * 6.8f, y - 6.f + std::sin(a) * 6.f)); }
        stroke(sh, 0.9f, color);
        circle(x + 6.f, y + 4.f, 2.5f, 0.8f, withAlpha(color, 0.8f));
        break;
    }
    case T_GROUPS:
    {
        std::vector<LLVector2> sh;
        sh.push_back(LLVector2(x, y + 9.f));
        sh.push_back(LLVector2(x + 8.f, y + 5.f));
        sh.push_back(LLVector2(x + 8.f, y - 1.f));
        sh.push_back(LLVector2(x + 4.f, y - 6.f));
        sh.push_back(LLVector2(x, y - 9.f));
        sh.push_back(LLVector2(x - 4.f, y - 6.f));
        sh.push_back(LLVector2(x - 8.f, y - 1.f));
        sh.push_back(LLVector2(x - 8.f, y + 5.f));
        sh.push_back(LLVector2(x, y + 9.f));
        stroke(sh, 0.9f, color);
        break;
    }
    case T_RECENT:
    {
        circle(x, y, 8.f, 0.9f, color);
        std::vector<LLVector2> hands;
        hands.push_back(LLVector2(x, y + 4.5f));
        hands.push_back(LLVector2(x, y));
        hands.push_back(LLVector2(x + 3.5f, y - 2.f));
        stroke(hands, 0.9f, color);
        break;
    }
    default:
    {
        circle(x, y, 8.f, 0.9f, color);
        std::vector<LLVector2> bar;
        bar.push_back(LLVector2(x - 5.7f, y + 5.7f));
        bar.push_back(LLVector2(x + 5.7f, y - 5.7f));
        stroke(bar, 0.9f, color);
        break;
    }
    }
}

// the number a tab shows when it has something to count
S32 KVPeopleView::tabCount(S32 tab, S32 friends_online)
{
    switch (tab)
    {
    case T_NEARBY:
    {
        uuid_vec_t ids;
        LLWorld::getInstance()->getAvatars(&ids, nullptr, gAgent.getPositionGlobal(), gSavedSettings.getF32("NearMeRange"));
        S32 n = 0;
        for (const LLUUID& id : ids) { if (id != gAgentID) { ++n; } }
        return n;
    }
    case T_FRIENDS: return friends_online;
    case T_GROUPS: return (S32)gAgent.mGroups.size();
    case T_RECENT:
    {
        uuid_vec_t ids;
        LLRecentPeople::instance().get(ids);
        return (S32)ids.size();
    }
    default: return (S32)LLMuteList::getInstance()->getMutes().size();
    }
}

// +--------------------------------------------------------------------------+
// | TABS, VIEW PANEL, FOOTER                                                 |
// +--------------------------------------------------------------------------+

void KVPeopleView::drawTabs(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), kBar, true);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(mA, 0.25f));

    S32 online = 0;
    const S32 friends = friendCount(online);
    // the colour scheme chip, the same as in every other S24 window
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 18;
    const LLRect tr(mW - 6 - tw, top - (h - (mLh + 8)) / 2, mW - 6, top - (h - (mLh + 8)) / 2 - (mLh + 8));
    chip(tr, tl, false, true);
    addHit(tr, H_THEME);

    // the strip, the same as the Profile's: an icon for each tab in its own colour, and the open one says its name
    S32 counts[T_COUNT];
    S32 widths[T_COUNT];
    S32 total = 0;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        counts[t] = t == mTab ? tabCount(t, online) : 0;
        const std::string& label = kvtr(kTabName[t]);
        widths[t] = 34;
        if (t == mTab)
        {
            widths[t] += sm->getWidth(label) + 6;
            if (counts[t] > 0) { widths[t] += sm->getWidth(t == T_FRIENDS ? llformat("%d/%d", online, friends) : llformat("%d", counts[t])) + 8; }
        }
        total += widths[t];
    }
    const S32 avail = tr.mLeft - 8 - 6;
    const S32 spare = std::max(0, avail - total);
    const S32 gap = spare / (T_COUNT - 1);
    S32 x = 6;
    const S32 ty = top - 3;
    const S32 by = top - h + 4;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        const LLColor4 col = fromRgb(kTabColors[t]);
        const LLRect r(x, ty, x + widths[t], by);
        const bool sel = t == mTab;
        const bool hov = over(r);
        if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
        else if (hov) { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
        tabIcon(t, r.mLeft + 17, (r.mTop + r.mBottom) / 2, sel || hov ? col : mix(col, kDim, 0.4f), sel);
        S32 tx = r.mLeft + 32;
        if (sel)
        {
            addText(mText, kvtr(kTabName[t]), sm, tx, (r.mTop + r.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            tx += sm->getWidth(kvtr(kTabName[t])) + 6;
            if (counts[t] > 0) { addText(mText, t == T_FRIENDS ? llformat("%d/%d", online, friends) : llformat("%d", counts[t]), sm, tx, (r.mTop + r.mBottom) / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER); }
        }
        addHit(r, H_TAB, t);
        x += widths[t] + gap;
    }
}

namespace
{
    struct SortChip { const char* label; S32 value; };
}

// the View panel: every sort, the range, and what to show; returns its height
S32 KVPeopleView::drawViewPanel(S32 top, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    static const SortChip kNearby[] = { { KVTR_NOOP("Distance"), SORT_DISTANCE }, { KVTR_NOOP("Recent speakers"), SORT_SPEAKERS }, { KVTR_NOOP("Recent arrival"), SORT_ARRIVAL }, { KVTR_NOOP("Name"), SORT_NAME }, { KVTR_NOOP("Age"), SORT_AGE } };
    static const SortChip kFriends[] = { { KVTR_NOOP("Status"), SORT_STATUS }, { KVTR_NOOP("Name"), SORT_NAME } };
    static const SortChip kRecent[] = { { KVTR_NOOP("Most recent"), SORT_RECENT }, { KVTR_NOOP("Name"), SORT_NAME } };
    static const SortChip kBlocked[] = { { KVTR_NOOP("Name"), SORT_NAME }, { KVTR_NOOP("Type"), SORT_TYPE } };
    const SortChip* chips = nullptr;
    S32 n = 0;
    if (mTab == T_NEARBY) { chips = kNearby; n = 5; }
    else if (mTab == T_FRIENDS) { chips = kFriends; n = 2; }
    else if (mTab == T_RECENT) { chips = kRecent; n = 2; }
    else if (mTab == T_BLOCKED) { chips = kBlocked; n = 2; }

    S32 y = top - 8;
    const S32 x0 = 10;
    const S32 w = mW - 20;
    auto header = [&](const std::string& t)
    {
        if (paint) { addText(mText, t, bold, x0, y, heading()); }
        y -= mBh + 4;
    };
    if (n > 0)
    {
        header(kvtr("SORT BY"));
        S32 cx = x0;
        const S32 ch = mLh + 8;
        const S32 cur = sortOf();
        for (S32 i = 0; i < n; ++i)
        {
            const S32 cw = sm->getWidth(kvtr(chips[i].label)) + 20;
            if (cx + cw > x0 + w) { cx = x0; y -= ch + 4; }
            const LLRect r(cx, y, cx + cw, y - ch);
            if (paint) { chip(r, kvtr(chips[i].label), cur == chips[i].value, true); addHit(r, H_SORT, chips[i].value); }
            cx += cw + 6;
        }
        y -= ch + 8;
    }
    if (mTab == T_NEARBY)
    {
        header(kvtr("RANGE"));
        const F32 range = gSavedSettings.getF32("NearMeRange");
        const std::string label = llformat("%d m", (S32)range);
        const S32 lw = sm->getWidth("8000 m") + 6;
        const LLRect tr(x0, y - 2, x0 + w - lw - 8, y - 12);
        mRangeTrack = LLRect(tr.mLeft, tr.mTop + 8, tr.mRight, tr.mBottom - 8);
        if (paint)
        {
            const S32 midy = y - 7;
            dx_rect_2d(LLRect(tr.mLeft, midy + 2, tr.mRight, midy - 2), LLColor4(1.f, 1.f, 1.f, 0.14f), true);
            const F32 t = sliderFromRange(range);
            const S32 hx = tr.mLeft + (S32)(t * (F32)tr.getWidth());
            dx_rect_2d(LLRect(tr.mLeft, midy + 2, hx, midy - 2), withAlpha(mA, 0.8f), true);
            fillCircle((F32)hx, (F32)midy, 7.f, mA, 20);
            fillCircle((F32)hx, (F32)midy, 3.f, kBg, 16);
            addText(mText, label, sm, x0 + w, midy, kText, LLFontDX::RIGHT, LLFontDX::VCENTER);
            addHit(mRangeTrack, H_RANGE);
        }
        y -= 26;
    }
    // what to show
    std::vector<std::pair<std::string, std::pair<S32, bool>>> toggles;
    if (mTab == T_NEARBY || mTab == T_FRIENDS || mTab == T_RECENT) { toggles.push_back({ kvtr("People icons"), { 0, iconsOn() } }); }
    if (mTab == T_GROUPS) { toggles.push_back({ kvtr("Group icons"), { 0, iconsOn() } }); }
    if (mTab == T_NEARBY || mTab == T_FRIENDS) { toggles.push_back({ kvtr("Usernames"), { 1, usernamesOn() } }); }
    if (mTab == T_FRIENDS) { toggles.push_back({ kvtr("Permissions you have granted"), { 2, permsOn() } }); }
    if (mTab == T_NEARBY) { toggles.push_back({ kvtr("Radar"), { 3, radarOn() } }); }
    if (!toggles.empty())
    {
        header(kvtr("SHOW"));
        for (const auto& t : toggles)
        {
            const S32 rh = mLh + 12;
            if (paint)
            {
                addText(mText, t.first, sm, x0 + 4, y - rh / 2, kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
                drawSwitch(x0 + w - 4, y - rh / 2, t.second.second, kGlass, mA);
                addHit(LLRect(x0, y, x0 + w, y - rh), H_TOGGLE, t.second.first);
            }
            y -= rh;
        }
    }
    if (mTab == T_FRIENDS)
    {
        const S32 rh = mLh + 14;
        const LLRect r(x0, y - 2, x0 + sm->getWidth(kvtr("Conversation log")) + 26, y - 2 - rh + 4);
        if (paint) { chip(r, kvtr("Conversation log"), false, true); addHit(r, H_LOG); }
        y -= rh;
    }
    y -= 6;
    return top - y;
}

void KVPeopleView::drawFooter(S32 h, std::vector<Row>& rows)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, h, mW, 0), kBar, true);
    dx_line_2d(0, h, mW, h, LLColor4(1.f, 1.f, 1.f, 0.1f));
    const S32 top = h - 7;
    const S32 bh = mLh + 10;
    S32 x = 8;
    auto foot = [&](const std::string& label, S32 code)
    {
        const S32 bw = sm->getWidth(label) + 24;
        const LLRect r(x, top, x + bw, top - bh);
        button(r, label, false, true, H_FOOT, code, std::string(), false);
        x += bw + 6;
    };
    std::string msg;
    LLColor4 col = kMute;
    if (mTab == T_NEARBY)
    {
        msg = kvtrf("[COUNT] within [RANGE] m", { { "[COUNT]", llformat("%d", (S32)rows.size()) }, { "[RANGE]", llformat("%d", (S32)gSavedSettings.getF32("NearMeRange")) } });
    }
    else if (mTab == T_FRIENDS)
    {
        foot(kvtr("Add friend"), F_ADDFRIEND);
        S32 online = 0;
        const S32 total = friendCount(online);
        msg = kvtrf("[COUNT] of [TOTAL] online", { { "[COUNT]", llformat("%d", online) }, { "[TOTAL]", llformat("%d", total) } });
    }
    else if (mTab == T_GROUPS)
    {
        foot(kvtr("Join"), F_JOIN);
        foot(kvtr("Create"), F_CREATE);
        const S32 have = (S32)gAgent.mGroups.size();
        const S32 limit = LLAgentBenefitsMgr::current().getGroupMembershipLimit();
        msg = kvtrf("[COUNT] of [LIMIT] groups", { { "[COUNT]", llformat("%d", have) }, { "[LIMIT]", llformat("%d", limit) } });
        if (have >= limit) { col = kWarn; }
    }
    else if (mTab == T_RECENT) { msg = kvtr("People you talked to or stood near lately"); }
    else
    {
        foot(kvtr("Block resident"), F_BLOCKRES);
        foot(kvtr("Block object"), F_BLOCKOBJ);
        static LLCachedControl<S32> limit(gSavedSettings, "MuteListLimit");
        msg = kvtrf("[COUNT] of [LIMIT]", { { "[COUNT]", llformat("%d", (S32)rows.size()) }, { "[LIMIT]", llformat("%d", (S32)limit()) } });
    }
    addText(mText, fitText(sm, msg, mW - x - 10), sm, mW - 10, top - bh / 2, col, LLFontDX::RIGHT, LLFontDX::VCENTER);
}

void KVPeopleView::drawToast()
{
    if (LLTimer::getElapsedSeconds() >= mToastUntil || mToast.empty()) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 w = sm->getWidth(mToast) + 28;
    const LLRect r((mW - w) / 2, mLh + 10 + 46, (mW + w) / 2, mLh + 10 + 46 - (mLh + 14));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(r, kBar, true);
    dx_rect_2d(r, withAlpha(kGood, 0.8f), false);
    addText(mText, mToast, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, LLColor4(0.84f, 1.f, 0.95f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
    flushText(mText);
}

// the filter box sits in the bar under the tabs
void KVPeopleView::syncFilter(const LLRect& bar_rect, S32 view_w)
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLLineEditor* te = fl->findChild<LLLineEditor>("filter");
    if (!te) { return; }
    mFilter = te->getText();
    te->setLabel(LLStringExplicit(mTab == T_GROUPS ? kvtr("Filter groups") : (mTab == T_BLOCKED ? kvtr("Filter blocked") : kvtr("Filter people"))));
    LLRect r = bar_rect;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(te->getRect() == r)) { te->setShape(r); }
    if (!te->getVisible()) { te->setVisible(true); }
    (void)view_w;
}

// +--------------------------------------------------------------------------+
// | THE MINIMAP                                                              |
// +--------------------------------------------------------------------------+

// the row above the map: zoom, and what the map shows
void KVPeopleView::drawMapControls(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), mix(kBg, tabTint(), 0.06f), true);
    const S32 ch = mLh + 8;
    const S32 y = top - (h - ch) / 2;
    S32 x = 8;
    auto place = [&](const std::string& label, bool on, S32 code, S32 min_w)
    {
        const S32 w = std::max(min_w, sm->getWidth(label) + 18);
        const LLRect r(x, y, x + w, y - ch);
        chip(r, label, on, true);
        addHit(r, H_MAPCTL, code);
        x += w + 4;
    };
    place("-", false, 1, 26);
    place("+", false, 0, 26);
    x += 6;
    place(kvtr("Rotate"), gSavedSettings.getBOOL("MiniMapRotate"), 2, 0);
    place(kvtr("Rings"), gSavedSettings.getBOOL("MiniMapRangeRings"), 3, 0);
    place(kvtr("Parcel lines"), gSavedSettings.getBOOL("MiniMapShowPropertyLines"), 4, 0);
    if (mMapPixelsPerMeter > 0.f && gSavedSettings.getBOOL("MiniMapRangeRings"))
    {
        addText(mText, kvtrf("rings every [RANGE] m", { { "[RANGE]", llformat("%d", (S32)LLNetMap::getRingStep(mMapPixelsPerMeter)) } }), sm, mW - 10, y - ch / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
    }
}

// the real minimap sits over the strip under the controls; it is shown only on the Nearby tab when there is room
void KVPeopleView::syncMap(bool show)
{
    LLFloater* fl = getParentByType<LLFloater>();
    LLNetMap* map = fl ? fl->findChild<LLNetMap>("kv_net_map") : nullptr;
    if (!map) { return; }
    if (!show)
    {
        if (map->getVisible()) { map->setVisible(false); }
        mMapPixelsPerMeter = 0.f;
        mMapHover.setNull();
        return;
    }
    LLRect r = mMapRect;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(map->getRect() == r)) { map->setShape(r); }
    if (!map->getVisible()) { map->setVisible(true); }
    uuid_vec_t selected;
    if (!mSel[T_NEARBY].empty()) { selected.push_back(LLUUID(mSel[T_NEARBY])); }
    map->setSelected(selected);
    map->setHoverAgent(mHover.empty() ? LLUUID::null : LLUUID(mHover));
    map->setAgentClickedCallback([this](const LLUUID& id)
    {
        if (id.isNull() || id == gAgentID) { return; }
        mSel[T_NEARBY] = id.asString();
        mReveal = mSel[T_NEARBY];
    });
    mMapHover = map->getClosestAgentToCursor();
    if (mMapHover == gAgentID) { mMapHover.setNull(); }
    mMapPixelsPerMeter = map->getScale() / 256.f;
}

// +--------------------------------------------------------------------------+
// | THE LIST                                                                 |
// +--------------------------------------------------------------------------+

// what opens under the picked row; with paint false it only measures
S32 KVPeopleView::drawExpanded(const Row& row, S32 x, S32 top, S32 w, bool paint)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 pad = 10;
    const S32 bh = mLh + 10;
    const S32 inner = w - 2 * pad;
    S32 y = top - pad;
    const std::string id = row.id.asString();

    auto grid = [&](const char* const* labels, const S32* acts, const bool* enabled, S32 cols, S32 count, S32 main_index)
    {
        const S32 bw = (inner - (cols - 1) * 6) / cols;
        for (S32 i = 0; i < count; ++i)
        {
            const S32 col = i % cols;
            const S32 rowi = i / cols;
            const LLRect r(x + pad + col * (bw + 6), y - rowi * (bh + 6), x + pad + col * (bw + 6) + bw, y - rowi * (bh + 6) - bh);
            if (paint) { button(r, kvtr(labels[i]), i == main_index, enabled ? enabled[i] : true, H_ACT, acts[i], id); }
        }
        y -= ((count + cols - 1) / cols) * (bh + 6);
    };

    if (row.kind == K_PERSON)
    {
        static const char* const kLabels[8] = { KVTR_NOOP("Message"), KVTR_NOOP("Call"), KVTR_NOOP("Profile"), KVTR_NOOP("Pay"), KVTR_NOOP("Offer TP"), KVTR_NOOP("Request TP"), KVTR_NOOP("Share"), KVTR_NOOP("Map") };
        static const S32 kActs[8] = { A_IM, A_CALL, A_PROFILE, A_PAY, A_OFFERTP, A_TPREQ, A_SHARE, A_MAP };
        bool enabled[8] = { true, LLAvatarActions::canCall(), true, true, LLAvatarActions::canOfferTeleport(row.id), true, true, true };
        grid(kLabels, kActs, enabled, 4, 8, 0);
        if (mTab == T_NEARBY)
        {
            if (paint)
            {
                addText(mText, kvtrf("[RANGE] m away", { { "[RANGE]", llformat("%d", (S32)row.dist) } }), sm, x + pad + 2, y - 2, kText);
                std::string right = ageText(row.born);
                if (!right.empty()) { right = kvtrf("account [AGE] old", { { "[AGE]", right } }); }
                const F64 here = LLDate::now().secondsSinceEpoch() - row.arrivedAt;
                right += (right.empty() ? "" : "   ") + kvtrf("here [TIME]", { { "[TIME]", agoText(here) } });
                addText(mText, fitText(sm, right, inner - 90), sm, x + w - pad - 2, y - 2, kDim, LLFontDX::RIGHT);
            }
            y -= mLh + 8;
        }
        else if (mTab == T_RECENT && row.when > 0.0)
        {
            if (paint) { addText(mText, kvtrf("last seen [TIME] ago", { { "[TIME]", agoText(LLDate::now().secondsSinceEpoch() - row.when) } }), sm, x + pad + 2, y - 2, kDim); }
            y -= mLh + 8;
        }
        if (row.isFriend)
        {
            const LLRelationship* rel = LLAvatarTracker::instance().getBuddyInfo(row.id);
            const S32 rights = rel ? rel->getRightsGrantedTo() : 0;
            if (paint) { addText(mText, kvtr("WHAT YOU SHARE WITH THEM"), bold, x + pad + 2, y - 2, heading()); }
            y -= mBh + 6;
            const S32 rh = mLh + 14;
            const bool online_right = (rights & LLRelationship::GRANT_ONLINE_STATUS) != 0;
            if (paint)
            {
                switchRow(x + pad, y, inner, kvtr("See when I am online"), online_right, true, SW_RIGHT + LLRelationship::GRANT_ONLINE_STATUS, id, 0);
                switchRow(x + pad, y - rh, inner, kvtr("See me on the map"), (rights & LLRelationship::GRANT_MAP_LOCATION) != 0, online_right, SW_RIGHT + LLRelationship::GRANT_MAP_LOCATION, id, 1);
                switchRow(x + pad, y - 2 * rh, inner, kvtr("Edit my objects"), (rights & LLRelationship::GRANT_MODIFY_OBJECTS) != 0, true, SW_RIGHT + LLRelationship::GRANT_MODIFY_OBJECTS, id, 2);
            }
            y -= 3 * rh + 4;
        }
        {
            const std::string labels[3] = { row.isFriend ? kvtr("Remove friend") : kvtr("Add friend"), kvtr("Invite to group"), LLAvatarActions::isBlocked(row.id) ? kvtr("Unblock") : kvtr("Block") };
            const S32 acts[3] = { row.isFriend ? (S32)A_REMOVEFRIEND : (S32)A_ADDFRIEND, A_INVITE, A_BLOCK };
            const S32 bw = (inner - 12) / 3;
            for (S32 i = 0; i < 3; ++i)
            {
                const LLRect r(x + pad + i * (bw + 6), y, x + pad + i * (bw + 6) + bw, y - bh);
                if (paint) { button(r, labels[i], false, true, H_ACT, acts[i], id); }
            }
            y -= bh + 8;
        }
        {
            if (paint)
            {
                LLAvatarName an;
                const std::string user = LLAvatarNameCache::get(row.id, &an) ? an.getUserName() : std::string();
                addText(mText, fitText(sm, user, inner - 80), sm, x + pad + 2, y - mLh / 2 - 3, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                const S32 cw = sm->getWidth(kvtr("copy key")) + 18;
                const LLRect r(x + w - pad - cw, y, x + w - pad, y - (mLh + 8));
                chip(r, kvtr("copy key"), false, true);
                listHit(r, H_COPY, 0, id);
            }
            y -= mLh + 8;
        }
    }
    else if (row.kind == K_GROUP && row.key == "none")
    {
        if (paint) { addText(mText, fitText(sm, kvtr("No group is active, so no group tag shows beside your name."), inner - 4), sm, x + pad + 2, y - 2, kDim); }
        y -= mLh + 10;
        if (paint) { button(LLRect(x + pad, y, x + pad + inner, y - bh), row.active ? kvtr("Active") : kvtr("Activate none"), true, !row.active, H_ACT, A_G_ACTIVATE, id); }
        y -= bh + 8;
    }
    else if (row.kind == K_GROUP)
    {
        LLGroupMgrGroupData* gd = LLGroupMgr::getInstance()->getGroupData(row.id);
        // measured and painted from the same text, so a translated placeholder that wraps keeps its height
        const std::string charter = gd && gd->isGroupPropertiesDataComplete() ? (gd->mCharter.empty() ? std::string(kvtr("No charter.")) : gd->mCharter) : std::string(kvtr("Loading..."));
        if (paint)
        {
            const LinkLayout lay = layoutLinked(sm, charter, inner - 4);
            const S32 lines = std::min(lay.lines, 3);
            for (const LinkSeg& sg : lay.segs) { if (sg.line < lines) { addText(mText, sg.text, sm, x + pad + 2 + sg.x, y - sg.line * (mLh + 2), kDim); } }
            y -= lines * (mLh + 2) + 4;
            if (gd && gd->isGroupPropertiesDataComplete()) { addText(mText, gd->mMemberCount == 1 ? std::string(kvtr("1 member")) : kvtrf("[COUNT] members", { { "[COUNT]", llformat("%d", gd->mMemberCount) } }), sm, x + pad + 2, y, kMute); }
            y -= mLh + 8;
        }
        else
        {
            const S32 lines = std::min(layoutLinked(sm, charter, inner - 4).lines, 3);
            y -= lines * (mLh + 2) + 4 + mLh + 8;
        }
        const char* labels[4] = { KVTR_NOOP("Info"), KVTR_NOOP("Chat"), KVTR_NOOP("Call"), row.active ? KVTR_NOOP("Active") : KVTR_NOOP("Activate") };
        const S32 acts[4] = { A_G_INFO, A_G_CHAT, A_G_CALL, A_G_ACTIVATE };
        bool enabled[4] = { true, true, true, !row.active };
        grid(labels, acts, enabled, 4, 4, 0);
        y -= 4;
        if (paint) { addText(mText, kvtr("YOUR SETTINGS FOR THIS GROUP"), bold, x + pad + 2, y - 2, heading()); }
        y -= mBh + 6;
        const S32 rh = mLh + 14;
        if (paint)
        {
            switchRow(x + pad, y, inner, kvtr("Receive group notices"), row.group.mAcceptNotices, true, SW_G_NOTICES, id);
            switchRow(x + pad, y - rh, inner, kvtr("Receive group chat"), !LLGroupChatMute::instance().isGroupChatMuted(row.id), true, SW_G_CHAT, id);
            switchRow(x + pad, y - 2 * rh, inner, kvtr("Show it in my profile"), row.group.mListInProfile, true, SW_G_LIST, id);
        }
        y -= 3 * rh + 4;
        if (paint)
        {
            const S32 bw = sm->getWidth(kvtr("Leave group")) + 30;
            button(LLRect(x + w - pad - bw, y, x + w - pad, y - bh), kvtr("Leave group"), false, true, H_ACT, A_G_LEAVE, id);
        }
        y -= bh + 8;
    }
    else
    {
        const bool has_id = row.mute.mID.notNull();
        if (has_id)
        {
            if (paint) { addText(mText, kvtr("WHAT IS BLOCKED"), bold, x + pad + 2, y - 2, heading()); }
            y -= mBh + 6;
            const S32 rh = mLh + 14;
            const bool agent = row.mute.mType == LLMute::AGENT;
            if (paint)
            {
                LLMuteList* ml = LLMuteList::getInstance();
                switchRow(x + pad, y, inner, kvtr("Voice"), ml->isMuted(row.id, LLMute::flagVoiceChat), agent, SW_M_VOICE, id);
                switchRow(x + pad, y - rh, inner, kvtr("Text chat"), ml->isMuted(row.id, LLMute::flagTextChat), agent, SW_M_TEXT, id);
                switchRow(x + pad, y - 2 * rh, inner, kvtr("Particles"), ml->isMuted(row.id, LLMute::flagParticles), true, SW_M_PARTICLES, id);
                switchRow(x + pad, y - 3 * rh, inner, kvtr("Object sounds"), ml->isMuted(row.id, LLMute::flagObjectSounds), true, SW_M_SOUNDS, id);
            }
            y -= 4 * rh + 4;
        }
        {
            const bool agent = row.mute.mType == LLMute::AGENT;
            const S32 bw = (inner - 6) / 2;
            if (paint)
            {
                button(LLRect(x + pad, y, x + pad + bw, y - bh), kvtr("Unblock"), true, true, H_ACT, A_UNBLOCK, row.key);
                button(LLRect(x + pad + bw + 6, y, x + pad + 2 * bw + 6, y - bh), kvtr("Profile"), false, agent, H_ACT, A_PROFILE, id);
            }
            y -= bh + 8;
        }
    }
    return top - y + 2;
}

void KVPeopleView::drawList(const LLRect& area, std::vector<Row>& rows)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mList = area;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    if (rows.empty())
    {
        const std::string& msg = mFilter.empty() ? (mTab == T_NEARBY ? kvtr("No one is near you.") : (mTab == T_FRIENDS ? kvtr("You have no friends yet.") : (mTab == T_GROUPS ? kvtr("You are not in any groups.") : (mTab == T_RECENT ? kvtr("No one yet.") : kvtr("Nobody is blocked."))))) : kvtr("Nothing matches the filter.");
        addText(mText, fitText(sm, msg, mW - 16), sm, mW / 2, area.mTop - 40, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        mContentH = 0;
        return;
    }
    const S32 pad = 6;
    const S32 headerH = mLh + 14;
    struct Item { S32 row; S32 off; S32 h; bool header; std::string text; S32 sec; };
    std::vector<Item> items;
    S32 off = 0;
    const std::string& sel = mSel[mTab];
    auto add_rows = [&](bool online_section, bool sections)
    {
        S32 count = 0;
        for (const Row& r : rows) { if (!sections || r.online == online_section) { ++count; } }
        const S32 sec = online_section ? 0 : 1;
        if (sections && count > 0)
        {
            if (!items.empty()) { off += 8; }
            items.push_back({ -1, off, headerH, true, (online_section ? kvtr("ONLINE") : kvtr("OFFLINE")) + llformat("  %d", count), sec });
            off += headerH;
        }
        for (S32 i = 0; i < (S32)rows.size(); ++i)
        {
            if (sections && rows[i].online != online_section) { continue; }
            S32 h = mRowH + 2;
            if (rows[i].key == sel) { h += drawExpanded(rows[i], 0, 0, area.getWidth() - 2 * pad - 8, false) + 6; }
            items.push_back({ i, off, h, false, std::string(), sec });
            off += h;
        }
    };
    if (mTab == T_FRIENDS) { add_rows(true, true); add_rows(false, true); }
    else { add_rows(true, false); }
    mContentH = off + pad;

    // the picked row is brought into view when it came from the radar or a link
    S32& scroll = mScroll[mTab];
    if (!mReveal.empty())
    {
        for (const Item& it : items)
        {
            if (it.row >= 0 && rows[it.row].key == mReveal)
            {
                if (it.off < scroll) { scroll = it.off; }
                else if (it.off + it.h > scroll + area.getHeight() - pad) { scroll = it.off + it.h - area.getHeight() + pad; }
                break;
            }
        }
        mReveal.clear();
    }
    scroll = std::clamp(scroll, 0, std::max(0, mContentH - area.getHeight()));

    LLLocalClipRect clip(area);
    const S32 left = pad;
    const S32 width = area.getWidth() - 2 * pad - 8;
    const bool icons = iconsOn();
    const F64 now_s = LLTimer::getElapsedSeconds();
    // each section sits on a card in the colour of its tab
    {
        for (S32 sec = 0; sec < 2; ++sec)
        {
            S32 first = -1;
            S32 last = -1;
            for (const Item& it : items)
            {
                if (it.sec != sec) { continue; }
                if (first < 0) { first = it.off; }
                last = it.off + it.h;
            }
            if (first < 0) { continue; }
            const S32 ct = area.mTop - pad + scroll - first + 3;
            const S32 cb = area.mTop - pad + scroll - last - 1;
            if (cb > area.mTop || ct < area.mBottom) { continue; }
            card(LLRect(left - 3, ct, left + width + 4, cb), tabTint());
        }
    }
    for (const Item& it : items)
    {
        const S32 top = area.mTop - pad + scroll - it.off;
        if (top < area.mBottom || top - it.h > area.mTop) { continue; }
        if (it.header)
        {
            addText(mText, it.text, bold, left + 8, top - 6, heading());
            continue;
        }
        const Row& row = rows[it.row];
        const bool selected = row.key == sel;
        const LLRect head(left, top, left + width, top - mRowH);
        const bool hov = (over(head) && area.pointInRect(mMouseX, mMouseY)) || mHover == row.key;
        mHoverRects.push_back({ LLRect(head.mLeft, std::min(head.mTop, area.mTop), head.mRight, std::max(head.mBottom, area.mBottom)), row.key });
        if (selected)
        {
            dx_rect_2d(head, withAlpha(tabTint(), 0.18f), true);
            dx_rect_2d(head, withAlpha(tabTint(), 0.6f), false);
        }
        else if (hov) { dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
        listHit(head, H_ROW, 0, row.key);

        const S32 midy = (head.mTop + head.mBottom) / 2;
        S32 tx = head.mLeft + 10;
        // the picture
        if (row.kind == K_GROUP && row.key == "none")
        {
            if (icons)
            {
                const F32 cx = (F32)tx + 15.f;
                const F32 cy = (F32)midy;
                strokeCircle(cx, cy, 11.f, 1.3f, withAlpha(kDim, 0.9f));
                std::vector<LLVector2> slash;
                slash.push_back(LLVector2(cx - 7.8f, cy + 7.8f));
                slash.push_back(LLVector2(cx + 7.8f, cy - 7.8f));
                ribbon(slash, 1.3f, withAlpha(kDim, 0.9f));
                tx += 40;
            }
        }
        else if (row.kind == K_GROUP)
        {
            if (icons)
            {
                Img& img = mInsignia[row.id];
                img.set(row.group.mInsigniaID);
                const LLRect ir(tx, midy + 15, tx + 30, midy - 15);
                if (row.group.mInsigniaID.notNull()) { img.draw(ir, tintFor(row.title)); }
                else { gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE); fillChamfer(ir, 0, tintFor(row.title), mix(tintFor(row.title), LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f)); }
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(ir, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
                if (row.group.mInsigniaID.isNull()) { addText(mText, initials(row.title), bold, (ir.mLeft + ir.mRight) / 2, midy, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER); }
                tx += 40;
            }
        }
        else if (row.kind == K_MUTE)
        {
            const bool object = row.mute.mType == LLMute::OBJECT;
            const LLColor4 tint = object ? LLColor4(0.36f, 0.42f, 0.48f, 1.f) : tintFor(row.title);
            fillCircle((F32)tx + 14.f, (F32)midy, 14.f, tint, 24);
            addText(mText, object ? "#" : initials(row.title), bold, tx + 14, midy, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
            tx += 38;
        }
        else if (icons)
        {
            fillCircle((F32)tx + 14.f, (F32)midy, 14.f, tintFor(row.title), 24);
            addText(mText, initials(row.title), bold, tx + 14, midy, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
            fillCircle((F32)tx + 23.f, (F32)midy - 9.f, 5.f, kBg, 16);
            fillCircle((F32)tx + 23.f, (F32)midy - 9.f, 3.5f, row.online ? kGood : kMute, 16);
            tx += 38;
        }
        else
        {
            fillCircle((F32)tx + 4.f, (F32)midy, 4.f, row.online ? kGood : kMute, 14);
            tx += 16;
        }

        // the tags on the right, from the right edge
        S32 rx = head.mRight - 8;
        auto tag = [&](const std::string& label, const LLColor4& c)
        {
            const S32 tw = sm->getWidth(label) + 12;
            const LLRect tr(rx - tw, midy + (mLh + 6) / 2, rx, midy - (mLh + 6) / 2);
            dx_rect_2d(tr, withAlpha(c, 0.10f), true);
            dx_rect_2d(tr, withAlpha(c, 0.55f), false);
            addText(mText, label, sm, (tr.mLeft + tr.mRight) / 2, midy, c, LLFontDX::HCENTER, LLFontDX::VCENTER);
            rx = tr.mLeft - 4;
        };
        if (row.kind == K_PERSON)
        {
            const S32 sort = sortOf();
            if (mTab == T_NEARBY)
            {
                tag(llformat("%d m", (S32)row.dist), kDim);
                if (sort == SORT_AGE && row.born > 0.0) { tag(ageText(row.born), kDim); }
                if (sort == SORT_ARRIVAL) { tag(agoText(LLDate::now().secondsSinceEpoch() - row.arrivedAt), kDim); }
                if (row.speaking)
                {
                    // three bars that move while they speak
                    for (S32 b = 2; b >= 0; --b)
                    {
                        const F32 beat = 0.5f + 0.5f * std::sin((F32)now_s * 9.f + (F32)b * 1.3f);
                        const S32 bh2 = 3 + (S32)(9.f * beat);
                        dx_rect_2d(LLRect(rx - 3, midy - 6 + bh2, rx, midy - 6), kGood, true);
                        rx -= 5;
                    }
                    rx -= 2;
                }
            }
            else if (mTab == T_FRIENDS)
            {
                if (permsOn())
                {
                    // what you let them do, at a glance: lit when granted, faint when not
                    const S32 bits[3] = { LLRelationship::GRANT_ONLINE_STATUS, LLRelationship::GRANT_MAP_LOCATION, LLRelationship::GRANT_MODIFY_OBJECTS };
                    static const char* const kNames[3] = { KVTR_NOOP("Can see when you are online"), KVTR_NOOP("Can see you on the map"), KVTR_NOOP("Can edit your objects") };
                    for (S32 b = 2; b >= 0; --b)
                    {
                        const bool granted = (row.rights & bits[b]) != 0;
                        const LLRect ir(rx - 22, midy + 11, rx, midy - 11);
                        if (granted)
                        {
                            dx_rect_2d(ir, withAlpha(mA, 0.14f), true);
                            dx_rect_2d(ir, withAlpha(mA, 0.50f), false);
                        }
                        permIcon(b, (F32)(ir.mLeft + ir.mRight) / 2.f, (F32)midy, granted ? mA : withAlpha(kMute, 0.45f));
                        if (over(ir) && area.pointInRect(mMouseX, mMouseY)) { setToolTip(LLStringExplicit(granted ? std::string(kvtr(kNames[b])) : kvtrf("[PERMISSION]: no", { { "[PERMISSION]", kvtr(kNames[b]) } }))); }
                        rx -= 25;
                    }
                }
            }
            else if (mTab == T_RECENT && row.when > 0.0)
            {
                tag(agoText(LLDate::now().secondsSinceEpoch() - row.when), kDim);
            }
        }
        else if (row.kind == K_GROUP)
        {
            if (row.active) { tag(kvtr("active"), kGood); }
        }
        else
        {
            LLMuteList* ml = LLMuteList::getInstance();
            if (row.mute.mID.notNull())
            {
                if (ml->isMuted(row.id, LLMute::flagObjectSounds)) { tag(kvtr("sounds"), kWarn); }
                if (ml->isMuted(row.id, LLMute::flagParticles)) { tag(kvtr("particles"), kWarn); }
                if (row.mute.mType == LLMute::AGENT && ml->isMuted(row.id, LLMute::flagTextChat)) { tag(kvtr("text"), kWarn); }
                if (row.mute.mType == LLMute::AGENT && ml->isMuted(row.id, LLMute::flagVoiceChat)) { tag(kvtr("voice"), kWarn); }
            }
        }

        // the name and the line under it
        const S32 name_w = std::max(40, rx - tx - 6);
        std::string sub = row.sub;
        if (row.kind == K_MUTE)
        {
            static const char* const kTypes[] = { KVTR_NOOP("Name"), KVTR_NOOP("Resident"), KVTR_NOOP("Object"), KVTR_NOOP("Group"), KVTR_NOOP("External") };
            const S32 t = std::clamp((S32)row.mute.mType, 0, 4);
            sub = kvtr(kTypes[t]) + (row.sub.empty() ? std::string() : "  |  " + row.sub);
        }
        addText(mText, fitText(bold, row.title, name_w), bold, tx, midy + (sub.empty() ? mBh / 2 : mBh - 2), row.nameReady ? kText : kMute, LLFontDX::LEFT, LLFontDX::TOP);
        if (!sub.empty()) { addText(mText, fitText(sm, sub, name_w), sm, tx, midy - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP); }

        if (selected)
        {
            const S32 exp_h = it.h - mRowH - 2 - 6;
            const LLRect er(head.mLeft, head.mBottom, head.mRight, head.mBottom - exp_h);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(er, 4, mix(kGlass, tabTint(), 0.15f), mix(kGlass, tabTint(), 0.07f));
            outlineChamfer(er, 4, withAlpha(tabTint(), 0.42f));
            drawExpanded(row, head.mLeft, head.mBottom, width, true);
        }
    }
    flushText(mText);

    // the scroll bar
    mTrack = LLRect();
    if (mContentH > area.getHeight())
    {
        const S32 th = area.getHeight() - 4;
        const S32 thumb_h = std::max(24, th * area.getHeight() / mContentH);
        const S32 travel = th - thumb_h;
        const F32 f = (F32)scroll / (F32)std::max(1, mContentH - area.getHeight());
        const S32 thumb_top = area.mTop - 2 - (S32)(f * (F32)travel);
        mTrack = LLRect(area.mRight - 8, area.mTop - 2, area.mRight - 1, area.mBottom + 2);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(area.mRight - 5, thumb_top, area.mRight - 2, thumb_top - thumb_h), withAlpha(mA, over(mTrack) || mDragScroll ? 0.8f : 0.45f), true);
        addHit(mTrack, H_SCROLL);
    }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVPeopleView::draw()
{
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    mRowH = mLh + mBh + 10;
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    setToolTip(LLStringExplicit(std::string()));    // a hover sets its own again below

    // what is under the pointer, from the last frame's rows and dots: it lights both together
    mHover.clear();
    for (const auto& hr : mHoverRects) { if (over(hr.first)) { mHover = hr.second; } }
    mHoverRects.clear();
    if (mMapHover.notNull()) { mHover = mMapHover.asString(); }
    mHits.clear();

    const F64 now = LLTimer::getElapsedSeconds();
    if (mTab == T_NEARBY && now - mLastSpeakerUpdate > 1.5)
    {
        mLastSpeakerUpdate = now;
        LLActiveSpeakerMgr::instance().update(true);
    }
    // the group the pick opened asks for its charter once
    if (mTab == T_GROUPS && !mSel[T_GROUPS].empty())
    {
        const LLUUID gid(mSel[T_GROUPS]);
        if (gid.notNull() && mAskedGroups.insert(gid).second) { LLGroupMgr::getInstance()->sendGroupPropertiesRequest(gid); }
    }

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, mA, mB);
    LLLocalClipRect clip(rect);

    mRows = buildRows();

    const S32 tabs_h = 38;
    const S32 bar_h = mLh + 16;
    const S32 foot_h = mLh + 10 + 14;
    drawTabs(mH, tabs_h);

    // the filter bar
    S32 y = mH - tabs_h;
    const LLRect bar(0, y, mW, y - bar_h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    const S32 vw = sm->getWidth(kvtr("View")) + 34;
    const LLRect vr(mW - 8 - vw, y - 4, mW - 8, y - 4 - (mLh + 8));
    chip(vr, kvtr("View") + "  v", mViewOpen, true);
    addHit(vr, H_VIEW);
    syncFilter(LLRect(8, y - 4, vr.mLeft - 8, y - 4 - (mLh + 8)), mW);
    y -= bar_h;
    if (mViewOpen)
    {
        const S32 vh = drawViewPanel(y, false);
        card(LLRect(6, y - 2, mW - 6, y - vh + 2), tabTint());
        drawViewPanel(y, true);
        y -= vh;
    }
    bool map_shown = false;
    if (mTab == T_NEARBY && radarOn())
    {
        const S32 map_h = std::clamp(mH * 36 / 100, 130, 240);
        const S32 ctl_h = mLh + 16;
        if (y - ctl_h - map_h > foot_h + 90)
        {
            drawMapControls(y, ctl_h);
            mMapRect = LLRect(0, y - ctl_h, mW, y - ctl_h - map_h);
            y -= ctl_h + map_h;
            map_shown = true;
        }
    }
    syncMap(map_shown);
    flushText(mText);
    drawList(LLRect(0, y, mW, foot_h), mRows);
    drawFooter(foot_h, mRows);
    flushText(mText);
    drawToast();
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVPeopleView::activate(const Hit& h)
{
    const LLUUID id(h.text);
    switch (h.kind)
    {
    case H_TAB: setTab(h.a); break;
    case H_VIEW: mViewOpen = !mViewOpen; break;
    case H_SORT: setSort(h.a); break;
    case H_TOGGLE: toggleSetting(h.a); break;
    case H_LOG: LLFloaterReg::toggleInstance("conversation"); break;
    case H_THEME: gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount); break;
    case H_RANGE:
    {
        mDragRange = true;
        gFocusMgr.setMouseCapture(this);
        const F32 t = (F32)(mMouseX - mRangeTrack.mLeft) / (F32)std::max(1, mRangeTrack.getWidth());
        gSavedSettings.setF32("NearMeRange", std::floor(rangeFromSlider(t)));
        break;
    }
    case H_MAPCTL:
    {
        LLFloater* fl = getParentByType<LLFloater>();
        LLNetMap* map = fl ? fl->findChild<LLNetMap>("kv_net_map") : nullptr;
        auto flip = [](const char* name) { gSavedSettings.setBOOL(name, !gSavedSettings.getBOOL(name)); };
        if (h.a == 0 && map) { map->setScale(map->getScale() * 1.4f); }
        else if (h.a == 1 && map) { map->setScale(map->getScale() / 1.4f); }
        else if (h.a == 2) { flip("MiniMapRotate"); }
        else if (h.a == 3) { flip("MiniMapRangeRings"); }
        else if (h.a == 4) { flip("MiniMapShowPropertyLines"); }
        break;
    }
    case H_SCROLL:
        mDragScroll = true;
        gFocusMgr.setMouseCapture(this);
        break;
    case H_ROW:
        // a dot of the radar (a == 1) picks the row and brings it into view; a click on a picked row closes it
        if (h.a == 1) { mSel[mTab] = h.text; mReveal = h.text; }
        else { mSel[mTab] = mSel[mTab] == h.text ? std::string() : h.text; if (!mSel[mTab].empty()) { mReveal = mSel[mTab]; } }
        break;
    case H_COPY: copy(h.text, kvtr("Copied avatar key")); break;
    case H_FOOT:
        switch (h.a)
        {
        case F_ADDFRIEND:
        {
            LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(onAvatarPicked, false, true, false, "kv_people");
            if (picker)
            {
                if (LLFloater* fl = getParentByType<LLFloater>()) { fl->addDependentFloater(picker); }
            }
            break;
        }
        case F_JOIN: LLGroupActions::search(); break;
        case F_CREATE: LLGroupActions::createGroup(); break;
        case F_BLOCKRES:
        {
            LLFloaterAvatarPicker* picker = LLFloaterAvatarPicker::show(onBlockPicked, false, true, false, "kv_people");
            if (picker)
            {
                if (LLFloater* fl = getParentByType<LLFloater>()) { fl->addDependentFloater(picker); }
            }
            break;
        }
        case F_BLOCKOBJ: LLFloaterGetBlockedObjectName::show(onBlockByName); break;
        default: break;
        }
        break;
    case H_ACT:
        switch (h.a)
        {
        case A_IM: LLAvatarActions::startIM(id); break;
        case A_CALL: LLAvatarActions::startCall(id); break;
        case A_PROFILE: LLAvatarActions::showProfile(id); break;
        case A_PAY: LLAvatarActions::pay(id); break;
        case A_OFFERTP: LLAvatarActions::offerTeleport(id); break;
        case A_TPREQ: LLAvatarActions::teleportRequest(id); break;
        case A_SHARE: LLAvatarActions::share(id); break;
        case A_MAP: LLAvatarActions::showOnMap(id); break;
        case A_ADDFRIEND: LLAvatarActions::requestFriendshipDialog(id); break;
        case A_REMOVEFRIEND: LLAvatarActions::removeFriendDialog(id); break;
        case A_INVITE: LLAvatarActions::inviteToGroup(id); break;
        case A_BLOCK: LLAvatarActions::toggleBlock(id); break;
        case A_UNBLOCK:
            if (const Row* row = findRow(h.text))
            {
                LLMuteList::getInstance()->remove(LLMute(row->mute.mID, row->mute.mName, row->mute.mType));
                mSel[T_BLOCKED].clear();
            }
            break;
        case A_G_INFO: LLGroupActions::show(id); break;
        case A_G_CHAT: LLGroupActions::startIM(id); break;
        case A_G_CALL: LLGroupActions::startCall(id); break;
        case A_G_ACTIVATE: LLGroupActions::activate(id); break;
        case A_G_LEAVE: LLGroupActions::leave(id); break;
        default: break;
        }
        break;
    case H_SWITCH:
    {
        if (h.a >= SW_RIGHT && h.a < SW_G_NOTICES)
        {
            // friend rights: the same changes the profile makes
            const S32 bit = h.a - SW_RIGHT;
            const LLRelationship* rel = LLAvatarTracker::instance().getBuddyInfo(id);
            if (!rel) { break; }
            S32 rights = rel->getRightsGrantedTo();
            if (bit == LLRelationship::GRANT_MODIFY_OBJECTS)
            {
                const bool grant = (rights & bit) == 0;
                LLSD args;
                args["NAME"] = LLSLURL("agent", id, "completename").getSLURLString();
                LLNotificationsUtil::add(grant ? "GrantModifyRights" : "RevokeModifyRights", args, LLSD(), [id, bit, grant](const LLSD& notification, const LLSD& response)
                {
                    if (LLNotificationsUtil::getSelectedOption(notification, response) != 0) { return false; }
                    if (const LLRelationship* r2 = LLAvatarTracker::instance().getBuddyInfo(id))
                    {
                        S32 now = r2->getRightsGrantedTo();
                        now = grant ? (now | bit) : (now & ~bit);
                        LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(id, now);
                    }
                    return false;
                });
                break;
            }
            rights ^= bit;
            if (bit == LLRelationship::GRANT_ONLINE_STATUS && !(rights & bit)) { rights &= ~LLRelationship::GRANT_MAP_LOCATION; }
            LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(id, rights);
        }
        else if (h.a >= SW_G_NOTICES && h.a <= SW_G_LIST)
        {
            LLGroupData gd;
            if (!gAgent.getGroupData(id, gd)) { break; }
            if (h.a == SW_G_NOTICES) { gAgent.setUserGroupFlags(id, !gd.mAcceptNotices, gd.mListInProfile); }
            else if (h.a == SW_G_LIST) { gAgent.setUserGroupFlags(id, gd.mAcceptNotices, !gd.mListInProfile); }
            else { LLGroupChatMute::instance().setGroupChatMuted(id, !LLGroupChatMute::instance().isGroupChatMuted(id)); }
        }
        else if (h.a >= SW_M_VOICE)
        {
            const Row* row = findRow(h.text);
            if (!row) { break; }
            const U32 flag = h.a == SW_M_VOICE ? LLMute::flagVoiceChat : (h.a == SW_M_TEXT ? LLMute::flagTextChat : (h.a == SW_M_PARTICLES ? LLMute::flagParticles : LLMute::flagObjectSounds));
            LLMute mute(row->mute.mID, row->mute.mName, row->mute.mType);
            if (!LLMuteList::getInstance()->isMuted(mute.mID, flag)) { LLMuteList::getInstance()->add(mute, flag); }
            else { LLMuteList::getInstance()->remove(mute, flag); }
        }
        break;
    }
    default:
        break;
    }
}

bool KVPeopleView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        mMouseX = x;
        mMouseY = y;
        activate(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

// a right click picks the row, which opens everything the old menu had
bool KVPeopleView::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->kind == H_ROW && it->rect.pointInRect(x, y))
        {
            mSel[mTab] = it->text;
            mReveal = it->text;
            return true;
        }
    }
    return LLView::handleRightMouseDown(x, y, mask);
}

bool KVPeopleView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    if (mDragRange || mDragScroll)
    {
        mDragRange = false;
        mDragScroll = false;
        if (gFocusMgr.getMouseCapture() == this) { gFocusMgr.setMouseCapture(nullptr); }
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVPeopleView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (mDragRange)
    {
        const F32 t = (F32)(x - mRangeTrack.mLeft) / (F32)std::max(1, mRangeTrack.getWidth());
        gSavedSettings.setF32("NearMeRange", std::floor(rangeFromSlider(t)));
    }
    else if (mDragScroll && mContentH > mList.getHeight())
    {
        const S32 span = std::max(1, mTrack.getHeight());
        const F32 f = std::clamp((F32)(mTrack.mTop - y) / (F32)span, 0.f, 1.f);
        mScroll[mTab] = (S32)(f * (F32)(mContentH - mList.getHeight()));
    }
    return true;
}

bool KVPeopleView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (!mList.pointInRect(x, y)) { return LLView::handleScrollWheel(x, y, clicks); }
    mScroll[mTab] = std::clamp(mScroll[mTab] + clicks * (mRowH * 2), 0, std::max(0, mContentH - mList.getHeight()));
    return true;
}

void KVPeopleView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVPeople::LLFloaterKVPeople(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVPeople::postBuild()
{
    return true;
}

void LLFloaterKVPeople::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

void LLFloaterKVPeople::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    KVPeopleHost* host = dynamic_cast<KVPeopleHost*>(findChild<LLView>("people_view"));
    if (host && key.isMap() && key.has("people_panel_tab_name"))
    {
        host->showTab(key["people_panel_tab_name"].asString(), key["blocked_to_select"].asUUID());
    }
}

static KVPeopleHost* peopleHost()
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_people");
    return fl ? dynamic_cast<KVPeopleHost*>(fl->findChild<LLView>("people_view")) : nullptr;
}

// static
void LLFloaterKVPeople::showTab(const std::string& tab, const LLUUID& select)
{
    // a window that is popped out must not be shown again in the main window: the request goes to it where it is
    if (LLFloaterPopoutManager::isPoppedOut("kv_people"))
    {
        if (KVPeopleHost* host = peopleHost())
        {
            host->showTab(tab, select);
            return;
        }
    }
    LLSD key;
    key["people_panel_tab_name"] = tab;
    if (select.notNull()) { key["blocked_to_select"] = select; }
    LLFloaterReg::showInstance("kv_people", key);
}

// static
bool LLFloaterKVPeople::isTabShown(const std::string& tab)
{
    if (!LLFloaterReg::instanceVisible("kv_people")) { return false; }
    KVPeopleHost* host = peopleHost();
    return host && host->currentTab() == tab;
}

// static
void LLFloaterKVPeople::toggleTab(const std::string& tab)
{
    if (isTabShown(tab)) { LLFloaterReg::hideInstance("kv_people"); }
    else { showTab(tab); }
}
