/**
 * @file kvgroup.cpp
 * @brief S24 Group: the information about a group and its management in one window that can pop out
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

#include "kvgroup.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llfloateravatarpicker.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llgroupactions.h"
#include "llgroupchatmute.h"
#include "llgroupmgr.h"
#include "llagentui.h"
#include "llexperiencecache.h"
#include "llgiveinventory.h"
#include "llinventory.h"
#include "llinventorymodel.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "llfloaterworldmap.h"
#include "llcachename.h"
#include "llproductinforequest.h"
#include "lltransactiontypes.h"
#include "lltrans.h"
#include "llparcel.h"
#include "llqueryflags.h"
#include "llstatusbar.h"
#include "lluiconstants.h"
#include "llslurl.h"
#include "llviewerinventory.h"
#include "llviewermessage.h"
#include "message.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "lltexteditor.h"
#include "lltimer.h"
#include "lltooldraganddrop.h"
#include "llviewercontrol.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "llwindow.h"
#include "roles_constants.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>

// +--------------------------------------------------------------------------+
// | S24 Group                                                                |
// |                                                                          |
// | One window for one group: General (the charter, your settings, how the   |
// | group is joined), People (members, roles, abilities and bans), and the   |
// | notices, land and experiences that are still shown by the classic        |
// | window while they are rebuilt. Each area is a few sections that open and |
// | close. The data and every request are the classic ones, and the window   |
// | shows only what the group's own abilities allow you to change.           |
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

    enum Tab { T_GENERAL = 0, T_PEOPLE, T_NOTICES, T_LAND, T_EXP, T_COUNT };
    const char* const kTabName[T_COUNT] = { KVTR_NOOP("General"), KVTR_NOOP("People"), KVTR_NOOP("Notices"), KVTR_NOOP("Land & L$"), KVTR_NOOP("Experiences") };
    const U32 kTabColors[T_COUNT] = { 0x5AD1FF, 0xFF6AC8, 0xFFB454, 0x3DDC97, 0xA78BFF };

    enum Sub { S_MEMBERS = 0, S_ROLES, S_ABILITIES, S_BANNED, S_COUNT };
    const char* const kSubName[S_COUNT] = { KVTR_NOOP("Members"), KVTR_NOOP("Roles"), KVTR_NOOP("Abilities"), KVTR_NOOP("Banned") };

    enum HitKind
    {
        H_TAB, H_THEME, H_SEC, H_SUB, H_SW, H_FEE, H_RATE, H_TITLE, H_MEMBER, H_MROLE, H_ROLE, H_RPOWER, H_CAT, H_SAVE, H_DISCARD,
        H_INVITE, H_INVROLE, H_INVDEL, H_PICK, H_ACT, H_GOPEOPLE, H_CLEARPIC, H_NOTICE, H_CONTRIB, H_MSUB, H_MINT
    };

    enum Act
    {
        A_JOIN = 1, A_ACTIVATE, A_CHAT, A_CALL, A_INVITE_OPEN, A_PROFILE, A_EJECT, A_BAN, A_REMOVEBAN, A_ADDBAN, A_NEWROLE, A_COPYROLE, A_DELROLE, A_NOTICE_REFRESH, A_NOTICE_NEW, A_NOTICE_SEND, A_NOTICE_CANCEL, A_ATT_OPEN, A_ATT_REMOVE, A_EXP_OPEN, A_MAP, A_INVITE_SEND
    };

    enum Sw { SW_NOTICES = 1, SW_CHAT, SW_PROFILE, SW_OPENENR, SW_FEEON, SW_SEARCH };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        std::string text;
    };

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

    LLColor4 fromRgb(U32 rgb)
    {
        return LLColor4((F32)((rgb >> 16) & 0xFF) / 255.f, (F32)((rgb >> 8) & 0xFF) / 255.f, (F32)(rgb & 0xFF) / 255.f, 1.f);
    }

    LLColor4 tintFor(const std::string& s)
    {
        U32 h = 2166136261u;
        for (char c : s) { h = (h ^ (U8)c) * 16777619u; }
        static const U32 kPalette[] = { 0x1F6FB2, 0x7A3FD1, 0xD1417A, 0x2F8F5C, 0xB8741A, 0x2A8F9F, 0x8F3F4C, 0x4A5FB8 };
        return fromRgb(kPalette[h % (sizeof(kPalette) / sizeof(kPalette[0]))]);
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

    // the notices list, the land and the account pages as the server sends them, handed to the window
    struct NoticeInfo
    {
        LLUUID id;
        std::string subject;
        std::string from;
        U32 timestamp = 0;
        bool hasAttachment = false;
    };

    struct PlacesInfo
    {
        struct Parcel
        {
            std::string name;
            std::string location;
            std::string area;
            std::string type;
            F32 globalX = 0.f;
            F32 globalY = 0.f;
        };
        LLUUID groupId;
        LLUUID transId;
        bool hasTotals = false;
        S32 totalContributed = 0;
        S32 committed = 0;
        std::vector<Parcel> parcels;
    };

    boost::signals2::signal<void(const LLUUID&, const std::vector<NoticeInfo>&)> sNoticeSignal;
    boost::signals2::signal<void(const PlacesInfo&)> sPlacesSignal;
    // kind 0 summary, 1 details, 2 sales
    boost::signals2::signal<void(const LLUUID&, S32, const LLSD&)> sMoneySignal;

    std::vector<LLSD> rowsOf(const LLSD& array)
    {
        std::vector<LLSD> out;
        for (LLSD::array_const_iterator it = array.beginArray(); it != array.endArray(); ++it) { out.push_back(*it); }
        return out;
    }

    S32 popcount64(U64 v)
    {
        S32 n = 0;
        for (; v; v &= v - 1) { ++n; }
        return n;
    }

    // a number with its noun: pass the singular and plural keys marked KVTR_NOOP
    std::string counted(S32 n, const char* one, const char* many)
    {
        return kvtrf(n == 1 ? one : many, { { "[COUNT]", llformat("%d", n) } });
    }

    std::string lower(std::string s)
    {
        for (char& c : s) { c = (char)std::tolower((unsigned char)c); }
        return s;
    }

    // what you have edited on the General tab, kept apart from the group's data until you save
    struct GEdit
    {
        std::string charter;
        LLUUID insignia;
        bool openEnr = false;
        bool feeOn = false;
        S32 feeAmt = 0;
        bool mature = false;
        bool showInList = false;
        bool notices = false;
        bool chat = false;
        bool profile = false;
        LLUUID titleRole;

        bool operator==(const GEdit& o) const
        {
            return charter == o.charter && insignia == o.insignia && openEnr == o.openEnr && feeOn == o.feeOn && (!feeOn || feeAmt == o.feeAmt)
                && mature == o.mature && showInList == o.showInList && notices == o.notices && chat == o.chat && profile == o.profile && titleRole == o.titleRole;
        }
    };

    struct MRow
    {
        LLUUID id;
        std::string name;
        std::string user;
        bool nameReady = false;
        std::string status;
        bool online = false;
        S32 contribution = 0;
        std::string roles;
        std::string title;
    };

    struct NoticeRow
    {
        LLUUID id;
        std::string subject;
        std::string from;
        U32 ts = 0;
        bool att = false;
    };

    struct NoticeBody
    {
        std::string subject;
        std::string text;
        std::string inventory;
        bool hasInventory = false;
        bool ready = false;
    };

    // a date and a time of day, from the seconds a notice carries
    std::string noticeDate(U32 ts)
    {
        const std::string s = (ts ? LLDate((F64)ts) : LLDate::now()).asString();    // 2026-11-20T12:30:00Z
        return s.size() >= 16 ? s.substr(0, 10) + " " + s.substr(11, 5) : s;
    }

    struct RRow
    {
        LLUUID id;
        LLRoleData data;
        S32 count = 0;
        bool created = false;
    };
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVGroupView : public LLView, public KVGroupHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    // KVGroupHost
    ~KVGroupView() override;
    void showGroup(const LLUUID& group_id, S32 tab) override;
    LLUUID currentGroup() const override { return mGroupId; }
    bool showNotice(const LLUUID& group_id, const std::string& subject, const std::string& message, bool has_inventory, const std::string& inventory_name, LLOfferInfo* offer) override;
    void refreshNotices(const LLUUID& group_id) override;
    void refreshData(const LLUUID& group_id) override;
    void invite(const uuid_vec_t& ids) override;
    void setExperiences(const LLSD& experiences);

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;
    bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data, EAcceptance* accept, std::string& tooltip_msg) override;

protected:
    friend class LLUICtrlFactory;
    KVGroupView(const Params& p) : LLView(p)
    {
        mPlacesConn = sPlacesSignal.connect(boost::bind(&KVGroupView::onPlaces, this, _1));
        mMoneyConn = sMoneySignal.connect(boost::bind(&KVGroupView::onMoney, this, _1, _2, _3));
        mNoticeConn = sNoticeSignal.connect(boost::bind(&KVGroupView::onNoticeList, this, _1, _2));
    }

private:
    // ---- data ----
    LLGroupMgrGroupData* gd() const { return mGroupId.notNull() ? LLGroupMgr::getInstance()->getGroupData(mGroupId) : nullptr; }
    bool has(U64 power) const { return mGroupId.notNull() && gAgent.hasPowerInGroup(mGroupId, power); }
    bool isMember() const;
    bool agentIsOwner();
    bool agentInRole(const LLUUID& role_id);
    void requestData();
    void loadEdit();
    bool generalDirty() const { return !(mEdit == mOrig); }
    bool anyDirty();
    void save();
    void discard();
    void applyGeneral();
    void buildMembers();
    std::vector<RRow> buildRoles();
    std::string nameOf(const LLUUID& id);
    bool canAssignRole(const LLUUID& role_id, bool add);
    bool memberHasRole(const LLUUID& member, const LLUUID& role_id);

    // ---- drawing pieces ----
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void bodyHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void card(const LLRect& r, const LLColor4& tint);
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled);
    LLRect button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a = 0, const std::string& text = std::string(), bool in_body = true);
    void strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color);
    void tabIcon(S32 tab, S32 cx, S32 cy, const LLColor4& color, bool glow);
    LLColor4 tint() const { return fromRgb(kTabColors[mTab]); }
    LLColor4 heading() const { return mix(tint(), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f); }
    void toast(const std::string& text);

    typedef std::function<S32(bool, S32, S32, S32)> body_fn_t;
    S32 section(bool paint, S32 x, S32 y, S32 w, const std::string& id, const std::string& title, const std::string& summary, bool def_open, const body_fn_t& body);
    S32 switchRow(bool paint, S32 x, S32 y, S32 w, const std::string& label, bool on, bool enabled, S32 code, const std::string& lock);

    void drawHero(S32 top, S32 h);
    void drawStrip(S32 top, S32 h);
    void drawFooter(S32 h);
    S32 bodyGeneral(bool paint, S32 x, S32 y, S32 w);
    S32 bodyPeople(bool paint, S32 x, S32 y, S32 w);
    S32 bodyStub(bool paint, S32 x, S32 y, S32 w);
    S32 peopleMembers(bool paint, S32 x, S32 y, S32 w);
    S32 peopleRoles(bool paint, S32 x, S32 y, S32 w);
    S32 peopleAbilities(bool paint, S32 x, S32 y, S32 w);
    S32 peopleBanned(bool paint, S32 x, S32 y, S32 w);
    S32 memberExpanded(bool paint, S32 x, S32 y, S32 w, const MRow& m);
    S32 roleExpanded(bool paint, S32 x, S32 y, S32 w, const RRow& r);
    void syncEditors();
    void activate(const Hit& h);
    void pickPeople(bool ban);
    void onNoticeList(const LLUUID& group_id, const std::vector<NoticeInfo>& list);
    void requestNotices();
    void requestExperiences();
    void sendNotice();
    S32 bodyNotices(bool paint, S32 x, S32 y, S32 w);
    S32 bodyExperiences(bool paint, S32 x, S32 y, S32 w);
    S32 bodyLand(bool paint, S32 x, S32 y, S32 w);
    S32 moneyBody(bool paint, S32 ix, S32 iy, S32 iw);
    void onPlaces(const PlacesInfo& info);
    void onMoney(const LLUUID& request_id, S32 kind, const LLSD& data);
    void requestLand();
    void requestMoney(S32 kind);
    S32 storedContribution() const;
    S32 maxContribution() const { return storedContribution() + (gStatusBar ? gStatusBar->getSquareMetersLeft() : 0); }

    // ---- state ----
    LLUUID mGroupId;
    S32 mTab = T_GENERAL;
    S32 mSub = S_MEMBERS;
    std::map<std::string, bool> mOpen;
    S32 mScroll[T_COUNT * S_COUNT] = {};
    S32 mContentH = 0;
    LLRect mBody;
    LLRect mTrack;
    bool mDragScroll = false;

    bool mAskedProps = false;
    bool mAskedMembers = false;
    bool mAskedRoles = false;
    bool mAskedBans = false;

    GEdit mEdit;
    GEdit mOrig;
    bool mEditLoaded = false;
    Img mInsignia;
    LLRect mDropRect;

    std::vector<MRow> mMembers;
    F64 mMembersBuilt = -10.0;
    std::string mFilter;
    std::string mFilterBuilt;
    LLUUID mSelMember;
    LLUUID mSelRole;
    bool mSelRoleSet = false;
    std::map<LLUUID, std::map<LLUUID, LLRoleMemberChangeType>> mMemberChanges;
    std::string mConfirm;
    bool mInviteOpen = false;
    std::vector<LLUUID> mInvitees;
    LLUUID mInviteRole;

    // text boxes
    LLRect mCharterRect;
    LLRect mRoleNameRect;
    LLRect mRoleTitleRect;
    LLRect mRoleDescRect;
    LLRect mFilterRect;
    bool mCharterWanted = false;
    std::string mCharterShown;
    bool mRoleWanted = false;
    bool mFilterWanted = false;
    LLUUID mRoleEditorFor;

    // notices
    std::vector<NoticeRow> mNotices;
    bool mNoticesAsked = false;
    bool mNoticesLoaded = false;
    F64 mNoticesRefreshAt = 0.0;
    LLUUID mViewedNotice;
    NoticeBody mNoticeBody;
    LLOfferInfo* mOffer = nullptr;
    bool mComposing = false;
    std::string mSubject;
    std::string mMessage;
    std::string mNoticeError;
    LLPointer<LLInventoryItem> mAttach;
    LLRect mSubjectRect;
    LLRect mMessageRect;
    LLRect mAttachRect;
    bool mNoticeWanted = false;
    boost::signals2::scoped_connection mNoticeConn;

    // land and L$
    bool mLandAsked = false;
    LLUUID mLandTrans;
    bool mLandTotals = false;
    S32 mLandTotal = 0;
    S32 mLandCommitted = 0;
    std::vector<PlacesInfo::Parcel> mParcels;
    bool mParcelsLoaded = false;
    S32 mContrib = -1;
    S32 mContribOrig = -1;
    S32 mMoneySub = 0;
    S32 mMoneyInterval = 0;
    LLUUID mMoneyId;
    LLSD mMoneyData[3];
    bool mMoneyLoaded[3] = { false, false, false };
    bool mMoneyAsked = false;
    boost::signals2::scoped_connection mPlacesConn;
    boost::signals2::scoped_connection mMoneyConn;

    // experiences
    std::vector<LLUUID> mExperiences;
    bool mExpAsked = false;
    bool mExpLoaded = false;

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
    bool mPressed = false;
    F64 mPressAt = -10.0;
    std::string mToast;
    F64 mToastUntil = 0.0;
};

static LLDefaultChildRegistry::Register<KVGroupView> r("kv_group_view");

// +--------------------------------------------------------------------------+
// | DATA                                                                     |
// +--------------------------------------------------------------------------+

void KVGroupView::showGroup(const LLUUID& group_id, S32 tab)
{
    if (group_id != mGroupId)
    {
        mGroupId = group_id;
        mEditLoaded = false;
        mAskedProps = mAskedMembers = mAskedRoles = mAskedBans = false;
        mMembers.clear();
        mMembersBuilt = -10.0;
        mSelMember.setNull();
        mSelRole.setNull();
        mSelRoleSet = false;
        mMemberChanges.clear();
        mConfirm.clear();
        mInviteOpen = false;
        mInvitees.clear();
        mInviteRole.setNull();      // [S24] a role belongs to its group: back to Everyone
        mFilter.clear();
        mSub = S_MEMBERS;
        mRoleEditorFor.setNull();
        mNotices.clear();
        mNoticesAsked = mNoticesLoaded = false;
        mViewedNotice.setNull();
        mNoticeBody = NoticeBody();
        if (mOffer) { mOffer->forceResponse(IOR_DECLINE); mOffer = nullptr; }
        mComposing = false;
        mSubject.clear();
        mMessage.clear();
        mAttach = nullptr;
        mExperiences.clear();
        mExpAsked = mExpLoaded = false;
        mLandAsked = mLandTotals = mParcelsLoaded = mMoneyAsked = false;
        mParcels.clear();
        mContrib = mContribOrig = -1;
        mMoneySub = 0;
        mMoneyInterval = 0;
        for (bool& b : mMoneyLoaded) { b = false; }
        for (LLSD& d : mMoneyData) { d = LLSD(); }
        for (S32& s : mScroll) { s = 0; }
        if (LLFloater* fl = getParentByType<LLFloater>())
        {
            if (LLLineEditor* fe = fl->findChild<LLLineEditor>("member_filter")) { fe->setText(LLStringExplicit(std::string())); }
        }
    }
    mTab = std::clamp(tab, 0, (S32)T_COUNT - 1);
    requestData();
}

bool KVGroupView::isMember() const
{
    LLGroupData data;
    return mGroupId.notNull() && gAgent.getGroupData(mGroupId, data);
}

bool KVGroupView::agentIsOwner()
{
    LLGroupMgrGroupData* g = gd();
    if (!g) { return false; }
    auto it = g->mMembers.find(gAgentID);
    return it != g->mMembers.end() && it->second && it->second->isOwner();
}

bool KVGroupView::agentInRole(const LLUUID& role_id)
{
    LLGroupMgrGroupData* g = gd();
    if (!g) { return false; }
    auto it = g->mMembers.find(gAgentID);
    return it != g->mMembers.end() && it->second && it->second->isInRole(role_id);
}

// asks for what the open area needs, once
void KVGroupView::requestData()
{
    if (mGroupId.isNull()) { return; }
    LLGroupMgr* mgr = LLGroupMgr::getInstance();
    if (!mAskedProps)
    {
        mAskedProps = true;
        mgr->sendGroupPropertiesRequest(mGroupId);
        mgr->sendGroupTitlesRequest(mGroupId);
    }
    if (mTab == T_PEOPLE)
    {
        LLGroupMgrGroupData* g = gd();
        if (!mAskedMembers)
        {
            mAskedMembers = true;
            if (!g || !g->isMemberDataComplete()) { mgr->sendCapGroupMembersRequest(mGroupId); }
            if (!g || !g->isRoleMemberDataComplete()) { mgr->sendGroupRoleMembersRequest(mGroupId); }
        }
        if (!mAskedRoles)
        {
            mAskedRoles = true;
            if (!g || !g->isRoleDataComplete()) { mgr->sendGroupRoleDataRequest(mGroupId); }
        }
        if (!mAskedBans && mSub == S_BANNED)
        {
            mAskedBans = true;
            mgr->sendGroupBanRequest(LLGroupMgr::REQUEST_GET, mGroupId);
        }
    }
    if (mTab == T_NOTICES && !mNoticesAsked && has(GP_NOTICES_RECEIVE)) { requestNotices(); }
    if (mTab == T_EXP && !mExpAsked) { requestExperiences(); }
    if (mTab == T_LAND && isMember())
    {
        if (!mLandAsked) { requestLand(); }
        if (!mMoneyAsked) { mMoneyAsked = true; mMoneyId.generate(); requestMoney(mMoneySub); }
    }
}

S32 KVGroupView::storedContribution() const
{
    LLGroupData data;
    data.mContribution = 0;
    gAgent.getGroupData(mGroupId, data);
    return data.mContribution;
}

void KVGroupView::requestLand()
{
    mLandAsked = true;
    mParcelsLoaded = false;
    mParcels.clear();
    mLandTrans.generate();
    send_places_query(mGroupId, mLandTrans, "", DFQ_GROUP_OWNED, LLParcel::C_ANY, "");
}

void KVGroupView::onPlaces(const PlacesInfo& info)
{
    if (info.groupId != mGroupId) { return; }
    if (info.hasTotals)
    {
        mLandTotals = true;
        mLandTotal = info.totalContributed;
        mLandCommitted = info.committed;
    }
    if (info.transId != mLandTrans || !isMember()) { return; }
    mParcelsLoaded = true;
    for (const auto& pc : info.parcels) { mParcels.push_back(pc); }
}

// one of the three account pages, for the week shown
void KVGroupView::requestMoney(S32 kind)
{
    mMoneyLoaded[kind] = false;
    mMoneyData[kind] = LLSD();
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(kind == 0 ? _PREHASH_GroupAccountSummaryRequest : (kind == 1 ? _PREHASH_GroupAccountDetailsRequest : _PREHASH_GroupAccountTransactionsRequest));
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->addUUIDFast(_PREHASH_GroupID, mGroupId);
    msg->nextBlockFast(_PREHASH_MoneyData);
    msg->addUUIDFast(_PREHASH_RequestID, mMoneyId);
    msg->addS32Fast(_PREHASH_IntervalDays, SUMMARY_INTERVAL);
    msg->addS32Fast(_PREHASH_CurrentInterval, kind == 0 ? 0 : mMoneyInterval);
    gAgent.sendReliableMessage();
}

void KVGroupView::onMoney(const LLUUID& request_id, S32 kind, const LLSD& data)
{
    if (request_id != mMoneyId || kind < 0 || kind > 2 || data["group"].asUUID() != mGroupId) { return; }
    // a reply for a week that is no longer the one shown is dropped
    if (data["interval_days"].asInteger() != SUMMARY_INTERVAL || data["current_interval"].asInteger() != (kind == 0 ? 0 : mMoneyInterval)) { return; }
    if (kind == 2 && mMoneyLoaded[2])
    {
        // the sales come in several packets
        for (const LLSD& row : rowsOf(data["rows"])) { mMoneyData[2]["rows"].append(row); }
        return;
    }
    mMoneyData[kind] = data;
    mMoneyLoaded[kind] = true;
}

KVGroupView::~KVGroupView()
{
    if (mOffer) { mOffer->forceResponse(IOR_DECLINE); mOffer = nullptr; }
}

// a list of notices came from the server: the ones not known yet are added
void KVGroupView::onNoticeList(const LLUUID& group_id, const std::vector<NoticeInfo>& list)
{
    if (group_id != mGroupId) { return; }
    for (const NoticeInfo& n : list)
    {
        bool known = false;
        for (const NoticeRow& r : mNotices) { if (r.id == n.id) { known = true; break; } }
        if (known) { continue; }
        NoticeRow row;
        row.id = n.id;
        row.subject = n.subject;
        row.from = n.from;
        row.ts = n.timestamp;
        row.att = n.hasAttachment;
        mNotices.push_back(row);
    }
    mNoticesLoaded = true;
}

void KVGroupView::requestNotices()
{
    if (mGroupId.isNull()) { return; }
    mNoticesAsked = true;
    mNoticesLoaded = false;
    mNotices.clear();
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("GroupNoticesListRequest");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    msg->nextBlock("Data");
    msg->addUUID("GroupID", mGroupId);
    gAgent.sendReliableMessage();
}

bool KVGroupView::showNotice(const LLUUID& group_id, const std::string& subject, const std::string& message, bool has_inventory, const std::string& inventory_name, LLOfferInfo* offer)
{
    if (group_id != mGroupId) { return false; }
    if (mOffer) { mOffer->forceResponse(IOR_DECLINE); mOffer = nullptr; }
    mNoticeBody.subject = subject;
    mNoticeBody.text = message;
    mNoticeBody.hasInventory = has_inventory && offer;
    mNoticeBody.inventory = inventory_name;
    mNoticeBody.ready = true;
    mOffer = offer;
    return true;
}

// people to invite: the ones in the group already or the ones already chosen are left out
void KVGroupView::invite(const uuid_vec_t& ids)
{
    LLGroupMgrGroupData* g = gd();
    for (const LLUUID& id : ids)
    {
        if (g && g->mMembers.find(id) != g->mMembers.end()) { continue; }
        if (std::find(mInvitees.begin(), mInvitees.end(), id) != mInvitees.end()) { continue; }
        mInvitees.push_back(id);
    }
    mTab = T_PEOPLE;
    mSub = S_MEMBERS;
    mInviteOpen = true;
    requestData();
}

// the group's data changed on the server (a member was ejected, a group was joined or left): what the open page shows is asked for again
void KVGroupView::refreshData(const LLUUID& group_id)
{
    if (group_id.notNull() && group_id != mGroupId) { return; }
    if (mGroupId.isNull()) { return; }
    LLGroupMgr* mgr = LLGroupMgr::getInstance();
    mgr->sendGroupPropertiesRequest(mGroupId);
    if (mTab == T_PEOPLE)
    {
        mgr->sendCapGroupMembersRequest(mGroupId);
        mgr->sendGroupRoleMembersRequest(mGroupId);
        mMembersBuilt = -10.0;
    }
    else if (mTab == T_LAND && isMember()) { requestLand(); }
}

void KVGroupView::refreshNotices(const LLUUID& group_id)
{
    if (group_id.notNull() && group_id != mGroupId) { return; }
    if (mNoticesAsked || mTab == T_NOTICES) { requestNotices(); }
}

void KVGroupView::requestExperiences()
{
    if (mGroupId.isNull()) { return; }
    mExpAsked = true;
    LLHandle<LLView> handle = getHandle();
    LLExperienceCache::instance().getGroupExperiences(mGroupId, [handle](const LLSD& experiences)
    {
        if (KVGroupView* v = dynamic_cast<KVGroupView*>(handle.get())) { v->setExperiences(experiences); }
    });
}

void KVGroupView::setExperiences(const LLSD& experiences)
{
    mExperiences.clear();
    for (LLSD::array_const_iterator it = experiences.beginArray(); it != experiences.endArray(); ++it) { mExperiences.push_back(it->asUUID()); }
    mExpLoaded = true;
}

void KVGroupView::sendNotice()
{
    if (mSubject.empty()) { mNoticeError = kvtr("A notice needs a subject."); return; }
    send_group_notice(mGroupId, mSubject, mMessage, mAttach.get());
    NoticeRow row;
    row.id = LLUUID::generateNewID();
    row.subject = mSubject;
    std::string name;
    LLAgentUI::buildFullname(name);
    row.from = name;
    row.ts = (U32)time(nullptr);
    row.att = mAttach.notNull();
    mNotices.push_back(row);
    mSubject.clear();
    mMessage.clear();
    mAttach = nullptr;
    mComposing = false;
    mNoticeError.clear();
    mNoticesRefreshAt = LLTimer::getElapsedSeconds() + 2.0;
    toast(kvtr("Notice sent"));
}

// what the group's data says now; kept in step while nothing has been edited
void KVGroupView::loadEdit()
{
    LLGroupMgrGroupData* g = gd();
    if (!g || !g->isGroupPropertiesDataComplete()) { return; }
    GEdit e;
    e.charter = g->mCharter;
    e.insignia = g->mInsigniaID;
    e.openEnr = g->mOpenEnrollment;
    e.feeOn = g->mMembershipFee > 0;
    e.feeAmt = g->mMembershipFee;
    e.mature = g->mMaturePublish;
    e.showInList = g->mShowInList;
    LLGroupData agent_data;
    if (gAgent.getGroupData(mGroupId, agent_data))
    {
        e.notices = agent_data.mAcceptNotices;
        e.profile = agent_data.mListInProfile;
    }
    e.chat = !LLGroupChatMute::instance().isGroupChatMuted(mGroupId);
    for (const LLGroupTitle& t : g->mTitles) { if (t.mSelected) { e.titleRole = t.mRoleID; } }
    mOrig = e;
    mEdit = e;
    mEditLoaded = true;
}

bool KVGroupView::anyDirty()
{
    LLGroupMgrGroupData* g = gd();
    return generalDirty() || !mMemberChanges.empty() || (g && g->pendingRoleChanges()) || (mContribOrig >= 0 && mContrib != mContribOrig);
}

// the changes to the group's identity and options, the same ones the classic panel sends
void KVGroupView::applyGeneral()
{
    LLGroupMgrGroupData* g = gd();
    if (!g) { return; }
    LLGroupMgr* mgr = LLGroupMgr::getInstance();
    if (mEdit.titleRole != mOrig.titleRole && mEdit.titleRole.notNull()) { mgr->sendGroupTitleUpdate(mGroupId, mEdit.titleRole); }
    const bool can_ident = has(GP_GROUP_CHANGE_IDENTITY);
    const bool can_options = has(GP_MEMBER_OPTIONS);
    if (can_ident)
    {
        g->mCharter = mEdit.charter;
        g->mInsigniaID = mEdit.insignia;
        g->mMaturePublish = gAgent.isTeen() ? false : mEdit.mature;
        g->mShowInList = mEdit.showInList;
    }
    if (can_options)
    {
        g->mOpenEnrollment = mEdit.openEnr;
        g->mMembershipFee = mEdit.feeOn ? mEdit.feeAmt : 0;
    }
    if (can_ident || can_options) { mgr->sendUpdateGroupInfo(mGroupId); }
    gAgent.setUserGroupFlags(mGroupId, mEdit.notices, mEdit.profile);
    LLGroupChatMute::instance().setGroupChatMuted(mGroupId, !mEdit.chat);
    mOrig = mEdit;
}

// [S24] an Owner cannot be removed by anyone else: ask before sending. send must hold its group and people by value
static void confirmNewOwner(LLGroupMgrGroupData* g, const std::function<void()>& send)
{
    LLRoleData rd;
    g->getRoleData(g->mOwnerRole, rd);
    LLSD args;
    args["ROLE_NAME"] = rd.mRoleName;
    LLNotificationsUtil::add("AddGroupOwnerWarning", args, LLSD(), [send](const LLSD& notification, const LLSD& response)
    {
        if (LLNotificationsUtil::getSelectedOption(notification, response) == 0) { send(); }
    });
}

// [S24] false when any change could not be applied to the group's data
static bool sendMemberChanges(const LLUUID& group_id, const std::map<LLUUID, std::map<LLUUID, LLRoleMemberChangeType>>& changes)
{
    LLGroupMgrGroupData* g = LLGroupMgr::getInstance()->getGroupData(group_id);
    if (!g) { return false; }
    bool all = true;
    for (const auto& member : changes)
    {
        for (const auto& role : member.second) { all = g->changeRoleMember(role.first, member.first, role.second) && all; }
    }
    LLGroupMgr::getInstance()->sendGroupRoleMemberChanges(group_id);
    return all;
}

void KVGroupView::save()
{
    LLGroupMgrGroupData* g = gd();
    if (!g) { return; }
    if (generalDirty()) { applyGeneral(); }
    if (mContribOrig >= 0 && mContrib != mContribOrig)
    {
        if (gAgent.setGroupContribution(mGroupId, mContrib)) { mContribOrig = mContrib; requestLand(); }
        else { toast(kvtr("The contribution could not be set")); return; }
    }
    if (g->pendingRoleChanges()) { LLGroupMgr::getInstance()->sendGroupRoleChanges(mGroupId); }
    if (!mMemberChanges.empty())
    {
        bool new_owner = false;
        for (const auto& member : mMemberChanges)
        {
            auto it = member.second.find(g->mOwnerRole);
            if (it != member.second.end() && it->second == RMC_ADD) { new_owner = true; }
        }
        if (new_owner)
        {
            // [S24] the role changes stay pending until confirmed
            const LLHandle<LLView> handle = getHandle();
            const LLUUID gid = mGroupId;
            const auto changes = mMemberChanges;
            confirmNewOwner(g, [handle, gid, changes]()
            {
                if (!sendMemberChanges(gid, changes)) { return; }
                KVGroupView* v = dynamic_cast<KVGroupView*>(handle.get());
                if (!v || v->currentGroup() != gid) { return; }
                for (const auto& member : changes)
                {
                    auto m = v->mMemberChanges.find(member.first);
                    if (m == v->mMemberChanges.end()) { continue; }
                    for (const auto& role : member.second)
                    {
                        auto r = m->second.find(role.first);
                        if (r != m->second.end() && r->second == role.second) { m->second.erase(r); }
                    }
                    if (m->second.empty()) { v->mMemberChanges.erase(m); }
                }
                v->toast(kvtr("Saved"));
            });
            return;
        }
        sendMemberChanges(mGroupId, mMemberChanges);
        mMemberChanges.clear();
    }
    toast(kvtr("Saved"));
}

void KVGroupView::discard()
{
    LLGroupMgrGroupData* g = gd();
    mMemberChanges.clear();
    if (mContribOrig >= 0) { mContrib = mContribOrig; }
    if (g && g->pendingRoleChanges()) { LLGroupMgr::getInstance()->cancelGroupRoleChanges(mGroupId); }
    mRoleEditorFor.setNull();
    loadEdit();
    toast(kvtr("Changes discarded"));
}

std::string KVGroupView::nameOf(const LLUUID& id)
{
    LLAvatarName an;
    return LLAvatarNameCache::get(id, &an) ? an.getDisplayName() : std::string("...");
}

// the people of the group, sorted online first and then by name; rebuilt twice a second and when the filter changes
void KVGroupView::buildMembers()
{
    LLGroupMgrGroupData* g = gd();
    const F64 now = LLTimer::getElapsedSeconds();
    if (!g) { mMembers.clear(); return; }
    if (now - mMembersBuilt < 0.5 && mFilter == mFilterBuilt) { return; }
    mMembersBuilt = now;
    mFilterBuilt = mFilter;
    const std::string q = lower(mFilter);
    mMembers.clear();
    for (const auto& pr : g->mMembers)
    {
        LLGroupMemberData* m = pr.second;
        if (!m) { continue; }
        MRow row;
        row.id = pr.first;
        LLAvatarName an;
        if (LLAvatarNameCache::get(row.id, &an)) { row.name = an.getDisplayName(); row.user = an.getUserName(); row.nameReady = true; }
        else { row.name = "..."; }
        if (!q.empty() && lower(row.name + " " + row.user).find(q) == std::string::npos) { continue; }
        row.status = m->getOnlineStatus();
        row.online = row.status == LLTrans::getString("group_member_status_online");
        row.contribution = m->getContribution();
        row.title = m->getTitle();
        for (auto it = m->roleBegin(); it != m->roleEnd(); ++it)
        {
            if (it->first.isNull() || !it->second) { continue; }
            if (!row.roles.empty()) { row.roles += ", "; }
            row.roles += it->second->getRoleData().mRoleName;
        }
        mMembers.push_back(row);
    }
    std::stable_sort(mMembers.begin(), mMembers.end(), [](const MRow& a, const MRow& b)
    {
        if (a.online != b.online) { return a.online; }
        return lower(a.name) < lower(b.name);
    });
}

std::vector<RRow> KVGroupView::buildRoles()
{
    std::vector<RRow> out;
    LLGroupMgrGroupData* g = gd();
    if (!g) { return out; }
    for (const auto& pr : g->mRoles)
    {
        RRow r;
        r.id = pr.first;
        if (!g->getRoleData(pr.first, r.data)) { continue; }
        r.count = pr.second ? pr.second->getTotalMembersInRole() : 0;
        out.push_back(r);
    }
    for (const auto& ch : g->mRoleChanges)
    {
        if (ch.second.mChangeType != RC_CREATE) { continue; }
        RRow r;
        r.id = ch.first;
        r.data = ch.second;
        r.created = true;
        out.push_back(r);
    }
    const LLUUID owner = g->mOwnerRole;
    std::stable_sort(out.begin(), out.end(), [&](const RRow& a, const RRow& b)
    {
        const S32 ra = a.id == owner ? 0 : (a.id.isNull() ? 2 : 1);
        const S32 rb = b.id == owner ? 0 : (b.id.isNull() ? 2 : 1);
        if (ra != rb) { return ra < rb; }
        return lower(a.data.mRoleName) < lower(b.data.mRoleName);
    });
    return out;
}

bool KVGroupView::memberHasRole(const LLUUID& member, const LLUUID& role_id)
{
    LLGroupMgrGroupData* g = gd();
    if (!g) { return false; }
    bool has_role = false;
    auto it = g->mMembers.find(member);
    if (it != g->mMembers.end() && it->second) { has_role = it->second->isInRole(role_id); }
    auto m = mMemberChanges.find(member);
    if (m != mMemberChanges.end())
    {
        auto r = m->second.find(role_id);
        if (r != m->second.end()) { has_role = r->second == RMC_ADD; }
    }
    return has_role;
}

// who may put a member into a role, or take one away, follows the group's own abilities
bool KVGroupView::canAssignRole(const LLUUID& role_id, bool add)
{
    LLGroupMgrGroupData* g = gd();
    if (!g || role_id.isNull()) { return false; }
    if (role_id == g->mOwnerRole) { return agentIsOwner(); }
    if (!add) { return has(GP_ROLE_REMOVE_MEMBER); }
    return has(GP_ROLE_ASSIGN_MEMBER) || (has(GP_ROLE_ASSIGN_MEMBER_LIMITED) && agentInRole(role_id));
}

void KVGroupView::toast(const std::string& text)
{
    mToast = text;
    mToastUntil = LLTimer::getElapsedSeconds() + 2.0;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVGroupView::addHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.text = text;
    mHits.push_back(h);
}

// a hit inside the scrolled area only counts where that area is showing
void KVGroupView::bodyHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    LLRect c = r;
    c.mTop = std::min(c.mTop, mBody.mTop);
    c.mBottom = std::max(c.mBottom, mBody.mBottom);
    c.mLeft = std::max(c.mLeft, mBody.mLeft);
    c.mRight = std::min(c.mRight, mBody.mRight - 8);
    addHit(c, kind, a, text);
}

void KVGroupView::card(const LLRect& r, const LLColor4& tint_color)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint_color, 0.09f), mix(kGlass, tint_color, 0.035f));
    outlineChamfer(r, 6, withAlpha(tint_color, 0.26f));
    dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, LLColor4(1.f, 1.f, 1.f, 0.07f));
}

void KVGroupView::chip(const LLRect& r, const std::string& label, bool on, bool enabled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    dx_rect_2d(r, down ? withAlpha(tint(), 0.8f) : (on ? withAlpha(tint(), 0.34f) : (hover ? withAlpha(tint(), 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, down ? withAlpha(tint(), 1.f) : (on || hover ? withAlpha(tint(), 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

LLRect KVGroupView::button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 kind, S32 a, const std::string& text, bool in_body)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : LLColor4(1.f, 1.f, 1.f, 0.07f)), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, main ? 0.32f : 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { if (in_body) { bodyHit(r, kind, a, text); } else { addHit(r, kind, a, text); } }
    return r;
}

void KVGroupView::strokeCircle(F32 cx, F32 cy, F32 r, F32 half, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    for (int i = 0; i <= 40; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / 40.f;
        pts.push_back(LLVector2(cx + std::cos(a) * r, cy + std::sin(a) * r));
    }
    ribbon(pts, half, color);
}

// the tab icons, with the soft halo the other windows' tab icons have
void KVGroupView::tabIcon(S32 tab, S32 cx, S32 cy, const LLColor4& color, bool glow)
{
    const F32 x = (F32)cx;
    const F32 y = (F32)cy;
    auto stroke = [&](const std::vector<LLVector2>& pts, F32 half)
    {
        ribbon(pts, half * (glow ? 2.8f : 2.0f), withAlpha(color, glow ? 0.20f : 0.24f));
        ribbon(pts, half * 1.15f, color);
    };
    auto circle = [&](F32 ox, F32 oy, F32 r, F32 half)
    {
        std::vector<LLVector2> pts;
        for (int i = 0; i <= 48; ++i)
        {
            const F32 a = 6.2831853f * (F32)i / 48.f;
            pts.push_back(LLVector2(ox + std::cos(a) * r, oy + std::sin(a) * r));
        }
        stroke(pts, half);
    };
    switch (tab)
    {
    case T_GENERAL:
        circle(x, y, 8.5f, 0.9f);
        stroke({ LLVector2(x, y - 1.f), LLVector2(x, y - 5.f) }, 0.9f);
        stroke({ LLVector2(x, y + 3.5f), LLVector2(x, y + 4.2f) }, 0.9f);
        break;
    case T_PEOPLE:
    {
        circle(x - 3.f, y + 3.f, 3.4f, 0.9f);
        std::vector<LLVector2> sh;
        for (int i = 0; i <= 10; ++i) { const F32 a = 3.14159f * (F32)i / 10.f; sh.push_back(LLVector2(x - 3.f + std::cos(a) * 6.8f, y - 6.f + std::sin(a) * 6.f)); }
        stroke(sh, 0.9f);
        circle(x + 6.f, y + 4.f, 2.5f, 0.8f);
        break;
    }
    case T_NOTICES:
        stroke({ LLVector2(x - 8.f, y + 7.f), LLVector2(x + 8.f, y + 7.f), LLVector2(x + 8.f, y - 4.f), LLVector2(x - 2.f, y - 4.f), LLVector2(x - 7.f, y - 8.f), LLVector2(x - 7.f, y - 4.f), LLVector2(x - 8.f, y - 4.f), LLVector2(x - 8.f, y + 7.f) }, 0.9f);
        stroke({ LLVector2(x - 4.f, y + 3.f), LLVector2(x + 4.f, y + 3.f) }, 0.8f);
        stroke({ LLVector2(x - 4.f, y), LLVector2(x + 1.f, y) }, 0.8f);
        break;
    case T_LAND:
        stroke({ LLVector2(x - 9.f, y - 7.f), LLVector2(x - 3.f, y + 3.f), LLVector2(x + 1.f, y - 3.f), LLVector2(x + 4.f, y + 1.f), LLVector2(x + 9.f, y - 7.f), LLVector2(x - 9.f, y - 7.f) }, 0.9f);
        circle(x + 5.f, y + 6.f, 2.f, 0.8f);
        break;
    default:
        stroke({ LLVector2(x, y + 9.f), LLVector2(x + 2.5f, y + 3.f), LLVector2(x + 9.f, y + 2.5f), LLVector2(x + 4.f, y - 2.f), LLVector2(x + 5.5f, y - 8.f), LLVector2(x, y - 4.5f), LLVector2(x - 5.5f, y - 8.f), LLVector2(x - 4.f, y - 2.f), LLVector2(x - 9.f, y + 2.5f), LLVector2(x - 2.5f, y + 3.f), LLVector2(x, y + 9.f) }, 0.9f);
        break;
    }
}

// a section of a tab: a card with a header that opens and closes it, and a short fact in the header when it is closed
S32 KVGroupView::section(bool paint, S32 x, S32 y, S32 w, const std::string& id, const std::string& title, const std::string& summary, bool def_open, const body_fn_t& body)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    auto found = mOpen.find(id);
    const bool open = found != mOpen.end() ? found->second : def_open;
    const S32 hh = mLh + 18;
    S32 inner = 0;
    if (open) { inner = body(false, x + 12, y - hh, w - 24); }
    const S32 h = hh + (open ? inner + 12 : 0);
    if (paint)
    {
        card(LLRect(x, y, x + w, y - h), tint());
        std::string up = title;
        LLStringUtil::toUpper(up);
        const S32 tw = bold->getWidth(up);
        addText(mText, up, bold, x + 12, y - 9, heading());
        if (!summary.empty()) { addText(mText, fitText(sm, summary, std::max(20, w - 24 - tw - 40)), sm, x + w - 30, y - 9, kMute, LLFontDX::RIGHT); }
        // the chevron
        const F32 cx = (F32)(x + w - 17);
        const F32 cy = (F32)(y - hh / 2);
        std::vector<LLVector2> chev;
        if (open) { chev = { LLVector2(cx - 4.f, cy + 2.f), LLVector2(cx, cy - 2.f), LLVector2(cx + 4.f, cy + 2.f) }; }
        else { chev = { LLVector2(cx - 2.f, cy + 4.f), LLVector2(cx + 2.f, cy), LLVector2(cx - 2.f, cy - 4.f) }; }
        ribbon(chev, 0.9f, kDim);
        bodyHit(LLRect(x, y, x + w, y - hh), H_SEC, 0, id);
        if (open) { body(true, x + 12, y - hh, w - 24); }
    }
    return h;
}

// a label with a switch at the right; the reason it is locked is said in the tooltip
S32 KVGroupView::switchRow(bool paint, S32 x, S32 y, S32 w, const std::string& label, bool on, bool enabled, S32 code, const std::string& lock)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 h = mLh + 14;
    if (paint)
    {
        const S32 mid = y - h / 2;
        addText(mText, label, sm, x + 2, mid, enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        drawSwitch(x + w - 2, mid, on, kGlass, enabled ? mA : kMute);
        const LLRect row(x, y, x + w, y - h);
        if (enabled) { bodyHit(row, H_SW, code); }
        else if (!lock.empty() && over(row) && mBody.pointInRect(mMouseX, mMouseY)) { setToolTip(LLStringExplicit(kvtrf("Needs: [ABILITY]", { { "[ABILITY]", lock } }))); }
    }
    return h;
}

// +--------------------------------------------------------------------------+
// | HEADER, TABS, FOOTER                                                     |
// +--------------------------------------------------------------------------+

void KVGroupView::drawHero(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    LLGroupMgrGroupData* g = gd();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(LLRect(0, top, mW, top - h), 0, mix(kBar, tint(), 0.26f), kBar);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(LLColor4(1.f, 1.f, 1.f, 1.f), 0.10f));

    const LLRect ir(10, top - 10, 10 + 56, top - 10 - 56);
    const std::string name = g && !g->mName.empty() ? g->mName : kvtr("Loading...");
    mInsignia.set(g ? (mEditLoaded ? mEdit.insignia : g->mInsigniaID) : LLUUID::null);
    if (mInsignia.id.notNull()) { mInsignia.draw(ir, tintFor(name)); }
    else
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        fillChamfer(ir, 0, tintFor(name), mix(tintFor(name), LLColor4(0.f, 0.f, 0.f, 1.f), 0.5f));
        addText(mText, initials(name), big, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(ir, LLColor4(1.f, 1.f, 1.f, 0.3f), false);

    const S32 x0 = ir.mRight + 12;
    const S32 x1 = mW - 10;
    addText(mText, fitText(big, name, x1 - x0), big, x0, top - 9, kText);
    std::string sub;
    if (g && g->isGroupPropertiesDataComplete())
    {
        sub = counted(g->mMemberCount, KVTR_NOOP("[COUNT] member"), KVTR_NOOP("[COUNT] members"));
        if (g->mFounderID.notNull()) { sub += "  |  " + kvtrf("founded by [NAME]", { { "[NAME]", nameOf(g->mFounderID) } }); }
        sub += "  |  " + (isMember() ? (agentIsOwner() ? kvtr("you are an owner") : kvtr("you are a member")) : kvtr("you are not a member"));
    }
    addText(mText, fitText(sm, sub, x1 - x0), sm, x0, top - 9 - big->getLineHeight() - 2, kDim);

    // the actions
    const S32 bh = mLh + 8;
    const S32 by = top - h + 8 + bh;
    S32 bx = x0;
    auto place = [&](const std::string& label, S32 code, bool main, bool enabled)
    {
        const S32 bw = sm->getWidth(label) + 22;
        button(LLRect(bx, by, bx + bw, by - bh), label, main, enabled, H_ACT, code, std::string(), false);
        bx += bw + 6;
    };
    const bool member = isMember();
    if (!member) { place(kvtr("Join"), A_JOIN, true, mGroupId.notNull()); }
    else
    {
        place(gAgent.getGroupID() == mGroupId ? kvtr("Active") : kvtr("Activate"), A_ACTIVATE, true, gAgent.getGroupID() != mGroupId);
        place(kvtr("Chat"), A_CHAT, false, true);
        place(kvtr("Call"), A_CALL, false, true);
        place(kvtr("Invite"), A_INVITE_OPEN, false, has(GP_MEMBER_INVITE));
    }
}

void KVGroupView::drawStrip(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), kBar, true);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(mA, 0.25f));

    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 18;
    const LLRect tr(mW - 6 - tw, top - (h - (mLh + 8)) / 2, mW - 6, top - (h - (mLh + 8)) / 2 - (mLh + 8));
    chip(tr, tl, false, true);
    addHit(tr, H_THEME);

    // the strip, the same as the Profile's: an icon for each area in its own colour, and the open one says its name
    S32 widths[T_COUNT];
    S32 total = 0;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        widths[t] = 34 + (t == mTab ? sm->getWidth(kvtr(kTabName[t])) + 6 : 0);
        total += widths[t];
    }
    const S32 avail = tr.mLeft - 8 - 6;
    const S32 gap = std::max(0, avail - total) / (T_COUNT - 1);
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
        if (sel) { addText(mText, kvtr(kTabName[t]), sm, r.mLeft + 32, (r.mTop + r.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER); }
        addHit(r, H_TAB, t);
        x += widths[t] + gap;
    }
}

void KVGroupView::drawFooter(S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, h, mW, 0), kBar, true);
    dx_line_2d(0, h, mW, h, LLColor4(1.f, 1.f, 1.f, 0.1f));
    const S32 bh = mLh + 10;
    const S32 top = h - (h - bh) / 2;
    S32 right = mW - 8;
    std::string msg;
    LLColor4 col = kMute;
    if (anyDirty())
    {
        const S32 sw_ = sm->getWidth(kvtr("Save")) + 28;
        button(LLRect(right - sw_, top, right, top - bh), kvtr("Save"), true, true, H_SAVE, 0, std::string(), false);
        right -= sw_ + 6;
        const S32 dw = sm->getWidth(kvtr("Discard")) + 24;
        button(LLRect(right - dw, top, right, top - bh), kvtr("Discard"), false, true, H_DISCARD, 0, std::string(), false);
        right -= dw + 8;
        msg = kvtr("You have unsaved changes.");
        col = kWarn;
    }
    else if (LLTimer::getElapsedSeconds() < mToastUntil && !mToast.empty()) { msg = mToast; col = kGood; }
    else
    {
        LLGroupMgrGroupData* g = gd();
        if (mTab == T_PEOPLE && g) { msg = counted(g->mMemberCount, KVTR_NOOP("[COUNT] member"), KVTR_NOOP("[COUNT] members")) + ", " + counted((S32)g->mRoles.size(), KVTR_NOOP("[COUNT] role"), KVTR_NOOP("[COUNT] roles")); }
        else if (mTab == T_GENERAL) { msg = kvtr("Changes you make here are saved with Save."); }
        else if (mTab == T_NOTICES) { msg = counted((S32)mNotices.size(), KVTR_NOOP("[COUNT] notice"), KVTR_NOOP("[COUNT] notices")); }
        else if (mTab == T_EXP) { msg = counted((S32)mExperiences.size(), KVTR_NOOP("[COUNT] experience"), KVTR_NOOP("[COUNT] experiences")); }
        else { msg = counted((S32)mParcels.size(), KVTR_NOOP("[COUNT] parcel"), KVTR_NOOP("[COUNT] parcels")); }
    }
    addText(mText, fitText(sm, msg, std::max(40, right - 14)), sm, 12, h / 2, col, LLFontDX::LEFT, LLFontDX::VCENTER);
}

// +--------------------------------------------------------------------------+
// | GENERAL                                                                  |
// +--------------------------------------------------------------------------+

S32 KVGroupView::bodyGeneral(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLGroupMgrGroupData* g = gd();
    const bool ident = has(GP_GROUP_CHANGE_IDENTITY);
    const bool options = has(GP_MEMBER_OPTIONS);
    S32 used = 0;

    // ---- about ----
    used += section(paint, x, y - used, w, "about", kvtr("About"), mEdit.charter.empty() ? std::string() : mEdit.charter.substr(0, 60), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            const S32 pic = 64;
            const LLRect ir(ix, iy - 4, ix + pic, iy - 4 - pic);
            if (p)
            {
                mDropRect = ir;
                mInsignia.set(mEdit.insignia);
                if (mEdit.insignia.notNull()) { mInsignia.draw(ir, tintFor(g ? g->mName : std::string("g"))); }
                else
                {
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    dx_rect_2d(ir, withAlpha(tint(), 0.05f), true);
                    // the hint is one phrase, broken at its last space into the box's two lines
                    const std::string hint = ident ? kvtr("Drop a texture") : kvtr("No picture");
                    const size_t cut = hint.rfind(' ');
                    const std::string first = hint.substr(0, cut);
                    const std::string second = cut == std::string::npos ? std::string() : hint.substr(cut + 1);
                    addText(mText, fitText(sm, first, pic - 4), sm, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2 + mLh / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                    addText(mText, fitText(sm, second, pic - 4), sm, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2 - mLh / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                }
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(ir, withAlpha(tint(), ident ? 0.55f : 0.25f), false);
                if (ident && mEdit.insignia.notNull())
                {
                    const LLRect xr(ir.mRight - 18, ir.mTop - 2, ir.mRight - 2, ir.mTop - 18);
                    dx_rect_2d(xr, LLColor4(0.f, 0.f, 0.f, 0.6f), true);
                    addText(mText, "x", sm, (xr.mLeft + xr.mRight) / 2, (xr.mTop + xr.mBottom) / 2, over(xr) ? kBad : kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
                    bodyHit(xr, H_CLEARPIC);
                }
                mCharterRect = LLRect(ir.mRight + 10, iy - 4, ix + iw, iy - 4 - pic);
                mCharterWanted = true;
                if (!ident)
                {
                    // read only: the charter is drawn as text
                    mCharterWanted = false;
                    const LinkLayout lay = layoutLinked(sm, mEdit.charter.empty() ? kvtr("No charter.") : mEdit.charter, mCharterRect.getWidth());
                    for (const LinkSeg& sg : lay.segs) { if (sg.line < 5) { addText(mText, sg.text, sm, mCharterRect.mLeft + sg.x, mCharterRect.mTop - sg.line * (mLh + 2), kDim); } }
                }
            }
            if (p) { addText(mText, ident ? llformat("%d / 511", (S32)mEdit.charter.size()) : std::string(), sm, ix + iw, iy - 4 - pic - 4, kMute, LLFontDX::RIGHT); }
            return pic + 8 + mLh;
        });
    used += 6;

    // ---- my settings ----
    const std::string title_now = [&]()
    {
        if (g) { for (const LLGroupTitle& t : g->mTitles) { if (t.mRoleID == mEdit.titleRole) { return t.mTitle; } } }
        return std::string();
    }();
    used += section(paint, x, y - used, w, "mine", kvtr("My settings"), title_now.empty() ? std::string() : kvtrf("Title: [TITLE]", { { "[TITLE]", title_now } }), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (g && !g->mTitles.empty())
            {
                if (p) { addText(mText, kvtr("My title in this group"), sm, ix + 2, iy - yy - 2, kMute); }
                yy += mLh + 6;
                S32 cx = ix;
                S32 cy = iy - yy;
                for (S32 i = 0; i < (S32)g->mTitles.size(); ++i)
                {
                    const LLGroupTitle& t = g->mTitles[i];
                    const std::string label = t.mTitle.empty() ? kvtr("(no title)") : t.mTitle;
                    const S32 cw = sm->getWidth(label) + 20;
                    if (cx + cw > ix + iw && cx > ix) { cx = ix; cy -= mLh + 12; yy += mLh + 12; }
                    if (p) { const LLRect r(cx, cy, cx + cw, cy - (mLh + 8)); chip(r, label, t.mRoleID == mEdit.titleRole, true); bodyHit(r, H_TITLE, i); }
                    cx += cw + 6;
                }
                yy += mLh + 14;
            }
            yy += switchRow(p, ix, iy - yy, iw, kvtr("Receive group notices"), mEdit.notices, isMember(), SW_NOTICES, std::string());
            yy += switchRow(p, ix, iy - yy, iw, kvtr("Receive group chat"), mEdit.chat, isMember(), SW_CHAT, std::string());
            yy += switchRow(p, ix, iy - yy, iw, kvtr("Show it in my profile"), mEdit.profile, isMember(), SW_PROFILE, std::string());
            return yy;
        });
    used += 6;

    // ---- membership ----
    std::string msum = (mEdit.openEnr ? kvtr("Open", "membership") : kvtr("By invitation")) + (mEdit.feeOn ? llformat(", L$ %d", mEdit.feeAmt) : std::string())
        + ", " + LLTrans::getString(mEdit.mature ? "SIM_ACCESS_MATURE" : "SIM_ACCESS_PG");
    used += section(paint, x, y - used, w, "mem", kvtr("Membership"), msum, false,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            yy += switchRow(p, ix, iy - yy, iw, kvtr("Anyone can join"), mEdit.openEnr, options, SW_OPENENR, kvtr("Change open enrollment and fee"));
            // the fee, with its amount and steps when on
            {
                const S32 h = mLh + 14;
                if (p)
                {
                    const S32 mid = iy - yy - h / 2;
                    addText(mText, kvtr("Charge a fee to join"), sm, ix + 2, mid, options ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                    if (mEdit.feeOn)
                    {
                        const S32 bh = mLh + 8;
                        S32 sx = ix + iw - 44;
                        auto step = [&](const char* label, S32 delta)
                        {
                            const S32 bw = sm->getWidth(label) + 12;
                            const LLRect r(sx - bw, mid + bh / 2, sx, mid - bh / 2);
                            chip(r, label, false, options);
                            if (options) { bodyHit(r, H_FEE, delta); }
                            sx -= bw + 3;
                        };
                        step("+10", 10);
                        const std::string amount = llformat("L$ %d", mEdit.feeAmt);
                        const S32 aw = std::max(54, sm->getWidth(amount) + 12);
                        const LLRect ar(sx - aw, mid + bh / 2, sx, mid - bh / 2);
                        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                        dx_rect_2d(ar, LLColor4(0.f, 0.f, 0.f, 0.3f), true);
                        dx_rect_2d(ar, LLColor4(1.f, 1.f, 1.f, 0.16f), false);
                        addText(mText, amount, sm, (ar.mLeft + ar.mRight) / 2, mid, kWarn, LLFontDX::HCENTER, LLFontDX::VCENTER);
                        sx -= aw + 3;
                        step("-10", -10);
                    }
                    drawSwitch(ix + iw - 2, mid, mEdit.feeOn, kGlass, options ? mA : kMute);
                    const LLRect sr(ix + iw - 42, iy - yy, ix + iw + 2, iy - yy - h);
                    if (options) { bodyHit(sr, H_SW, SW_FEEON); }
                    else if (over(sr) && mBody.pointInRect(mMouseX, mMouseY)) { setToolTip(LLStringExplicit(kvtrf("Needs: [ABILITY]", { { "[ABILITY]", kvtr("Change open enrollment and fee") } }))); }
                }
                yy += h;
            }
            // the content rating
            {
                const S32 h = mLh + 14;
                if (p)
                {
                    const S32 mid = iy - yy - h / 2;
                    addText(mText, kvtr("Content rating"), sm, ix + 2, mid, ident ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                    const S32 bw = 84;
                    const S32 bh = mLh + 8;
                    const LLRect gr(ix + iw - 2 * bw - 6, mid + bh / 2, ix + iw - bw - 6, mid - bh / 2);
                    const LLRect mr(ix + iw - bw, mid + bh / 2, ix + iw, mid - bh / 2);
                    chip(gr, LLTrans::getString("SIM_ACCESS_PG"), !mEdit.mature, ident);
                    chip(mr, LLTrans::getString("SIM_ACCESS_MATURE"), mEdit.mature, ident);
                    if (ident) { bodyHit(gr, H_RATE, 0); bodyHit(mr, H_RATE, 1); }
                }
                yy += h;
            }
            yy += switchRow(p, ix, iy - yy, iw, kvtr("Show in search"), mEdit.showInList, ident, SW_SEARCH, kvtr("Change charter, picture and listing"));
            return yy;
        });
    used += 6;

    // ---- a few of the members ----
    buildMembers();
    used += section(paint, x, y - used, w, "top", kvtr("Members"), g ? kvtrf("[COUNT], [SHOWN] shown", { { "[COUNT]", llformat("%d", g->mMemberCount) }, { "[SHOWN]", llformat("%d", (S32)std::min<size_t>(mMembers.size(), 4)) } }) : std::string(), false,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (mMembers.empty())
            {
                if (p) { addText(mText, g && g->isMemberDataComplete() ? kvtr("No members to show.") : kvtr("Open the People tab to load the members."), sm, ix + 2, iy - 2, kMute); }
                yy += mLh + 8;
            }
            const S32 rh = mLh * 2 + 10;
            for (size_t i = 0; i < mMembers.size() && i < 4; ++i)
            {
                const MRow& m = mMembers[i];
                if (p)
                {
                    const S32 mid = iy - yy - rh / 2;
                    fillCircle((F32)ix + 14.f, (F32)mid, 12.f, tintFor(m.name), 20);
                    addText(mText, initials(m.name), sm, ix + 14, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                    addText(mText, fitText(LLFontDX::getFontSansSerifBold(), m.name, iw - 120), LLFontDX::getFontSansSerifBold(), ix + 34, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    addText(mText, fitText(sm, m.roles.empty() ? kvtr("Member") : m.roles, iw - 120), sm, ix + 34, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    addText(mText, m.online ? kvtr("online") : m.status, sm, ix + iw - 2, mid, m.online ? kGood : kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                }
                yy += rh;
            }
            const LLRect gr(ix, iy - yy - 4, ix + sm->getWidth(kvtr("All members")) + 22, iy - yy - 4 - (mLh + 8));
            if (p) { chip(gr, kvtr("All members"), false, true); bodyHit(gr, H_GOPEOPLE); }
            yy += mLh + 14;
            return yy;
        });
    used += 6;
    return used;
}

// +--------------------------------------------------------------------------+
// | PEOPLE                                                                   |
// +--------------------------------------------------------------------------+

S32 KVGroupView::memberExpanded(bool paint, S32 x, S32 y, S32 w, const MRow& m)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLGroupMgrGroupData* g = gd();
    S32 used = 6;
    if (!g) { return used; }
    const std::vector<RRow> roles = buildRoles();
    S32 shown = 0;
    if (paint) { addText(mText, kvtr("ROLES"), LLFontDX::getFontSansSerifBold(), x + 10, y - used, heading()); }
    used += mLh + 8;
    for (const RRow& r : roles)
    {
        if (r.id.isNull()) { continue; }
        const bool on = memberHasRole(m.id, r.id);
        const bool can = canAssignRole(r.id, !on);
        used += switchRow(paint, x + 8, y - used, w - 16, r.data.mRoleName, on, can, 0, kvtr("Assign members to roles"));
        if (paint && can)
        {
            // the switch above needs to know which member and role: a second, exact hit over it
            const S32 h = mLh + 14;
            const LLRect row(x + 8, y - used + h, x + w - 8, y - used);
            bodyHit(row, H_MROLE, 0, m.id.asString() + "|" + r.id.asString());
        }
        ++shown;
    }
    if (shown == 0)
    {
        if (paint) { addText(mText, kvtr("This group has no roles other than Everyone."), sm, x + 10, y - used, kMute); }
        used += mLh + 8;
    }
    // the actions on this member
    const S32 bh = mLh + 10;
    S32 bx = x + 10;
    const std::string eject_key = "eject:" + m.id.asString();
    const std::string ban_key = "ban:" + m.id.asString();
    auto btn = [&](const std::string& label, bool enabled, S32 code, const std::string& key)
    {
        const S32 bw = sm->getWidth(label) + 22;
        if (paint) { button(LLRect(bx, y - used, bx + bw, y - used - bh), label, false, enabled, H_ACT, code, m.id.asString()); }
        bx += bw + 6;
        (void)key;
    };
    btn(kvtr("Profile"), true, A_PROFILE, std::string());
    const bool is_self = m.id == gAgentID;
    btn(mConfirm == eject_key ? kvtr("Confirm eject") : kvtr("Eject"), has(GP_MEMBER_EJECT) && !is_self, A_EJECT, eject_key);
    btn(mConfirm == ban_key ? kvtr("Confirm ban") : kvtr("Ban"), has(GP_GROUP_BAN_ACCESS) && !is_self, A_BAN, ban_key);
    used += bh + 8;
    return used;
}

S32 KVGroupView::peopleMembers(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLGroupMgrGroupData* g = gd();
    buildMembers();
    S32 used = 0;
    const S32 total = g ? g->mMemberCount : 0;
    const std::string sum = counted(total, KVTR_NOOP("[COUNT] member"), KVTR_NOOP("[COUNT] members"));
    used += section(paint, x, y - used, w, "mlist", kvtr("Members"), sum, true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            // the filter and the invite button
            const S32 ih = mLh + 10;
            const S32 invw = sm->getWidth(kvtr("Invite")) + 24;
            if (p)
            {
                mFilterRect = LLRect(ix, iy - yy, ix + iw - invw - 6, iy - yy - 22);
                mFilterWanted = true;
                button(LLRect(ix + iw - invw, iy - yy, ix + iw, iy - yy - 22), kvtr("Invite"), false, has(GP_MEMBER_INVITE), H_ACT, A_INVITE_OPEN);
                (void)ih;
            }
            yy += 22 + 8;
            // the invite card
            if (mInviteOpen)
            {
                if (p) { addText(mText, kvtr("Invite people, and give them the role:"), sm, ix + 2, iy - yy, kDim); }
                yy += mLh + 6;
                S32 cx = ix;
                S32 cy = iy - yy;
                const std::vector<RRow> roles = buildRoles();
                std::vector<RRow> assignable;
                for (const RRow& r : roles)
                {
                    if (r.id.isNull() || canAssignRole(r.id, true)) { assignable.push_back(r); }
                }
                for (const RRow& r : assignable)
                {
                    const std::string label = r.id.isNull() ? kvtr("Everyone") : r.data.mRoleName;
                    const S32 cw = sm->getWidth(label) + 20;
                    if (cx + cw > ix + iw && cx > ix) { cx = ix; cy -= mLh + 12; yy += mLh + 12; }
                    if (p) { const LLRect rr(cx, cy, cx + cw, cy - (mLh + 8)); chip(rr, label, mInviteRole == r.id, true); bodyHit(rr, H_INVROLE, 0, r.id.asString()); }
                    cx += cw + 6;
                }
                yy += mLh + 14;
                // the people chosen so far; each one is removed by clicking it
                cx = ix;
                cy = iy - yy;
                for (size_t i = 0; i < mInvitees.size(); ++i)
                {
                    const std::string label = nameOf(mInvitees[i]) + "  x";
                    const S32 cw = sm->getWidth(label) + 20;
                    if (cx + cw > ix + iw && cx > ix) { cx = ix; cy -= mLh + 12; yy += mLh + 12; }
                    if (p) { const LLRect rr(cx, cy, cx + cw, cy - (mLh + 8)); chip(rr, label, true, true); bodyHit(rr, H_INVDEL, (S32)i); }
                    cx += cw + 6;
                }
                if (!mInvitees.empty()) { yy += mLh + 14; }
                const S32 bw = sm->getWidth(kvtr("Choose people...")) + 26;
                const std::string send_label = mInvitees.empty() ? kvtr("Send invitations") : kvtrf("Send invitations ([COUNT])", { { "[COUNT]", llformat("%d", (S32)mInvitees.size()) } });
                const S32 sw_ = sm->getWidth(send_label) + 26;
                if (p)
                {
                    button(LLRect(ix, iy - yy, ix + bw, iy - yy - ih), kvtr("Choose people..."), false, true, H_PICK, 0);
                    button(LLRect(ix + bw + 6, iy - yy, ix + bw + 6 + sw_, iy - yy - ih), send_label, true, !mInvitees.empty(), H_ACT, A_INVITE_SEND);
                }
                yy += ih + 10;
            }
            if (g && !g->isMemberDataComplete() && mMembers.empty())
            {
                if (p) { addText(mText, kvtr("Loading the members..."), sm, ix + 2, iy - yy, kMute); }
                yy += mLh + 10;
            }
            else if (mMembers.empty())
            {
                if (p) { addText(mText, mFilter.empty() ? kvtr("No members.") : kvtr("Nobody matches the filter."), sm, ix + 2, iy - yy, kMute); }
                yy += mLh + 10;
            }
            // the rows; only the ones in view are drawn
            const S32 rh = mLh * 2 + 12;
            for (const MRow& m : mMembers)
            {
                const bool sel = m.id == mSelMember;
                S32 h = rh + 2;
                S32 exp_h = 0;
                if (sel) { exp_h = memberExpanded(false, ix, 0, iw, m); h += exp_h + 4; }
                const S32 top = iy - yy;
                if (p && top > mBody.mBottom && top - h < mBody.mTop)
                {
                    const LLRect head(ix, top, ix + iw, top - rh);
                    if (sel) { dx_rect_2d(head, withAlpha(tint(), 0.18f), true); dx_rect_2d(head, withAlpha(tint(), 0.6f), false); }
                    else if (over(head) && mBody.pointInRect(mMouseX, mMouseY)) { dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
                    const S32 mid = (head.mTop + head.mBottom) / 2;
                    fillCircle((F32)head.mLeft + 18.f, (F32)mid, 13.f, tintFor(m.name), 22);
                    addText(mText, initials(m.name), sm, head.mLeft + 18, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                    fillCircle((F32)head.mLeft + 26.f, (F32)mid - 9.f, 5.f, kBg, 14);
                    fillCircle((F32)head.mLeft + 26.f, (F32)mid - 9.f, 3.5f, m.online ? kGood : kMute, 14);
                    const S32 tx = head.mLeft + 38;
                    addText(mText, fitText(bold, m.name, iw - 150), bold, tx, mid + 1, m.nameReady ? kText : kMute, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    addText(mText, fitText(sm, (m.roles.empty() ? kvtr("Member") : m.roles) + "  |  " + llformat("%d m2", m.contribution), iw - 150), sm, tx, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    addText(mText, m.online ? kvtr("online") : m.status, sm, head.mRight - 8, mid, m.online ? kGood : kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                    bodyHit(head, H_MEMBER, 0, m.id.asString());
                    if (sel)
                    {
                        const LLRect er(head.mLeft, head.mBottom, head.mRight, head.mBottom - exp_h - 2);
                        fillChamfer(er, 4, mix(kGlass, tint(), 0.15f), mix(kGlass, tint(), 0.07f));
                        outlineChamfer(er, 4, withAlpha(tint(), 0.42f));
                        memberExpanded(true, head.mLeft, head.mBottom - 2, iw, m);
                    }
                }
                yy += h;
            }
            return yy;
        });
    return used;
}

S32 KVGroupView::roleExpanded(bool paint, S32 x, S32 y, S32 w, const RRow& r)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLGroupMgrGroupData* g = gd();
    S32 used = 8;
    if (!g) { return used; }
    const bool everyone = r.id.isNull();
    const bool owners = r.id == g->mOwnerRole;
    const bool can_props = has(GP_ROLE_PROPERTIES) && !everyone;
    const bool can_powers = has(GP_ROLE_CHANGE_ACTIONS) && !owners;
    const S32 ix = x + 10;
    const S32 iw = w - 20;
    // name, title and description are real text boxes
    const S32 label_w = std::max(50, std::max(sm->getWidth(kvtr("Name")), sm->getWidth(kvtr("Title", "member title"))) + 8);
    if (paint)
    {
        addText(mText, kvtr("Name"), sm, ix, y - used, kMute);
        mRoleNameRect = LLRect(ix + label_w, y - used + 4, ix + iw, y - used - 18);
    }
    used += 26;
    if (paint)
    {
        addText(mText, kvtr("Title", "member title"), sm, ix, y - used, kMute);
        mRoleTitleRect = LLRect(ix + label_w, y - used + 4, ix + iw, y - used - 18);
    }
    used += 26;
    if (paint)
    {
        mRoleDescRect = LLRect(ix, y - used, ix + iw, y - used - 44);
        mRoleWanted = true;
    }
    used += 44 + 8;
    (void)can_props;
    if (paint) { addText(mText, kvtrf("ABILITIES  ([COUNT])", { { "[COUNT]", llformat("%d", popcount64(r.data.mRolePowers)) } }), bold, ix, y - used, heading()); }
    used += mLh + 8;
    for (LLRoleActionSet* set : LLGroupMgr::getInstance()->mRoleActionSets)
    {
        if (!set || !set->mActionSetData) { continue; }
        const std::string key = "rc" + set->mActionSetData->mName;
        const bool open = mOpen[key];
        S32 n = 0;
        for (LLRoleAction* a : set->mActions) { if (a && (r.data.mRolePowers & a->mPowerBit)) { ++n; } }
        const S32 ch = mLh + 10;
        if (paint)
        {
            const LLRect head(ix, y - used, ix + iw, y - used - ch);
            dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, over(head) ? 0.07f : 0.03f), true);
            dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
            addText(mText, set->mActionSetData->mName, sm, head.mLeft + 8, (head.mTop + head.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            addText(mText, kvtrf("[COUNT] of [TOTAL]", { { "[COUNT]", llformat("%d", n) }, { "[TOTAL]", llformat("%d", (S32)set->mActions.size()) } }), sm, head.mRight - 22, (head.mTop + head.mBottom) / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
            const F32 cx = (F32)(head.mRight - 11);
            const F32 cy = (F32)(head.mTop + head.mBottom) / 2.f;
            std::vector<LLVector2> chev;
            if (open) { chev = { LLVector2(cx - 3.f, cy + 1.5f), LLVector2(cx, cy - 1.5f), LLVector2(cx + 3.f, cy + 1.5f) }; }
            else { chev = { LLVector2(cx - 1.5f, cy + 3.f), LLVector2(cx + 1.5f, cy), LLVector2(cx - 1.5f, cy - 3.f) }; }
            ribbon(chev, 0.8f, kDim);
            bodyHit(head, H_CAT, 0, key);
        }
        used += ch + 2;
        if (open)
        {
            for (LLRoleAction* a : set->mActions)
            {
                if (!a) { continue; }
                const bool on = (r.data.mRolePowers & a->mPowerBit) != 0;
                const bool can = can_powers && (on || has(a->mPowerBit));
                const S32 rh = mLh + 14;
                if (paint)
                {
                    const S32 mid = y - used - rh / 2;
                    addText(mText, fitText(sm, a->mName, iw - 70), sm, ix + 8, mid, can ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
                    drawSwitch(ix + iw - 4, mid, on, kGlass, can ? mA : kMute);
                    const LLRect row(ix, y - used, ix + iw, y - used - rh);
                    if (can) { bodyHit(row, H_RPOWER, 0, r.id.asString() + "|" + llformat("%llu", (unsigned long long)a->mPowerBit)); }
                    else if (over(row) && mBody.pointInRect(mMouseX, mMouseY)) { setToolTip(LLStringExplicit(owners ? kvtr("The owners role can always do everything") : (!has(GP_ROLE_CHANGE_ACTIONS) ? kvtr("Needs: Change what a role can do") : kvtr("You can only grant abilities you have yourself")))); }
                }
                used += rh;
            }
            used += 4;
        }
    }
    // the actions on the role
    const S32 bh = mLh + 10;
    S32 bx = ix;
    const std::string del_key = "delrole:" + r.id.asString();
    auto btn = [&](const std::string& label, bool enabled, S32 code)
    {
        const S32 bw = sm->getWidth(label) + 22;
        if (paint) { button(LLRect(bx, y - used - 4, bx + bw, y - used - 4 - bh), label, false, enabled, H_ACT, code, r.id.asString()); }
        bx += bw + 6;
    };
    btn(kvtr("Copy role"), has(GP_ROLE_CREATE), A_COPYROLE);
    btn(mConfirm == del_key ? kvtr("Confirm delete") : kvtr("Delete role"), has(GP_ROLE_DELETE) && !everyone && !owners, A_DELROLE);
    used += bh + 14;
    return used;
}

S32 KVGroupView::peopleRoles(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLGroupMgrGroupData* g = gd();
    const std::vector<RRow> roles = buildRoles();
    S32 used = 0;
    used += section(paint, x, y - used, w, "rlist", kvtr("Roles"), counted((S32)roles.size(), KVTR_NOOP("[COUNT] role"), KVTR_NOOP("[COUNT] roles")), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (g && !g->isRoleDataComplete() && roles.empty())
            {
                if (p) { addText(mText, kvtr("Loading the roles..."), sm, ix + 2, iy - 2, kMute); }
                yy += mLh + 10;
            }
            const S32 rh = mLh * 2 + 12;
            for (const RRow& r : roles)
            {
                const bool sel = mSelRoleSet && r.id == mSelRole;
                S32 h = rh + 2;
                S32 exp_h = 0;
                if (sel) { exp_h = roleExpanded(false, ix, 0, iw, r); h += exp_h + 4; }
                const S32 top = iy - yy;
                if (p && top > mBody.mBottom && top - h < mBody.mTop)
                {
                    const LLRect head(ix, top, ix + iw, top - rh);
                    if (sel) { dx_rect_2d(head, withAlpha(tint(), 0.18f), true); dx_rect_2d(head, withAlpha(tint(), 0.6f), false); }
                    else if (over(head) && mBody.pointInRect(mMouseX, mMouseY)) { dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
                    const S32 mid = (head.mTop + head.mBottom) / 2;
                    const std::string nm = r.id.isNull() ? kvtr("Everyone") : r.data.mRoleName;
                    fillCircle((F32)head.mLeft + 18.f, (F32)mid, 13.f, tintFor(nm), 22);
                    addText(mText, initials(nm), sm, head.mLeft + 18, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                    addText(mText, fitText(bold, nm, iw - 150), bold, head.mLeft + 38, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    addText(mText, fitText(sm, r.data.mRoleTitle, iw - 150), sm, head.mLeft + 38, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    addText(mText, r.created ? kvtr("new", "role") : counted(r.count, KVTR_NOOP("[COUNT] member"), KVTR_NOOP("[COUNT] members")), sm, head.mRight - 8, mid, r.created ? kWarn : kDim, LLFontDX::RIGHT, LLFontDX::VCENTER);
                    bodyHit(head, H_ROLE, 0, r.id.asString());
                    if (sel)
                    {
                        const LLRect er(head.mLeft, head.mBottom, head.mRight, head.mBottom - exp_h - 2);
                        fillChamfer(er, 4, mix(kGlass, tint(), 0.15f), mix(kGlass, tint(), 0.07f));
                        outlineChamfer(er, 4, withAlpha(tint(), 0.42f));
                        roleExpanded(true, head.mLeft, head.mBottom - 2, iw, r);
                    }
                }
                yy += h;
            }
            const S32 bw = sm->getWidth(kvtr("New role")) + 24;
            if (p) { button(LLRect(ix, iy - yy - 6, ix + bw, iy - yy - 6 - (mLh + 10)), kvtr("New role"), false, has(GP_ROLE_CREATE), H_ACT, A_NEWROLE); }
            yy += mLh + 22;
            return yy;
        });
    return used;
}

S32 KVGroupView::peopleAbilities(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLGroupMgrGroupData* g = gd();
    const std::vector<RRow> roles = buildRoles();
    S32 used = 0;
    S32 count = 0;
    for (LLRoleActionSet* set : LLGroupMgr::getInstance()->mRoleActionSets) { if (set) { count += (S32)set->mActions.size(); } }
    used += section(paint, x, y - used, w, "alist", kvtr("Abilities"), counted(count, KVTR_NOOP("[COUNT] ability"), KVTR_NOOP("[COUNT] abilities")), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (p) { addText(mText, kvtr("Open a group of abilities to see which roles have each one."), sm, ix + 2, iy - 2, kMute); }
            yy += mLh + 8;
            for (LLRoleActionSet* set : LLGroupMgr::getInstance()->mRoleActionSets)
            {
                if (!set || !set->mActionSetData) { continue; }
                const std::string key = "ac" + set->mActionSetData->mName;
                const bool open = mOpen[key];
                const S32 ch = mLh + 10;
                if (p)
                {
                    const LLRect head(ix, iy - yy, ix + iw, iy - yy - ch);
                    dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, over(head) ? 0.07f : 0.03f), true);
                    dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.10f), false);
                    addText(mText, set->mActionSetData->mName, sm, head.mLeft + 8, (head.mTop + head.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                    addText(mText, llformat("%d", (S32)set->mActions.size()), sm, head.mRight - 22, (head.mTop + head.mBottom) / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
                    bodyHit(head, H_CAT, 0, key);
                }
                yy += ch + 2;
                if (!open) { continue; }
                for (LLRoleAction* a : set->mActions)
                {
                    if (!a) { continue; }
                    std::string holders;
                    for (const RRow& r : roles)
                    {
                        if (!(r.data.mRolePowers & a->mPowerBit)) { continue; }
                        if (!holders.empty()) { holders += ", "; }
                        holders += r.id.isNull() ? kvtr("Everyone") : r.data.mRoleName;
                    }
                    if (holders.empty()) { holders = kvtr("no role"); }
                    const LinkLayout lay = layoutLinked(sm, holders, iw / 2 - 8);
                    const S32 rh = std::max(mLh + 10, lay.lines * (mLh + 2) + 8);
                    if (p)
                    {
                        addText(mText, fitText(sm, a->mName, iw / 2 - 12), sm, ix + 8, iy - yy - 4, kText);
                        for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, ix + iw / 2 + sg.x, iy - yy - 4 - sg.line * (mLh + 2), kDim); }
                    }
                    yy += rh;
                }
                yy += 4;
            }
            (void)g;
            return yy;
        });
    return used;
}

S32 KVGroupView::peopleBanned(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLGroupMgrGroupData* g = gd();
    S32 used = 0;
    const S32 n = g ? (S32)g->mBanList.size() : 0;
    used += section(paint, x, y - used, w, "blist", kvtr("Banned residents"), kvtrf("[COUNT] banned", { { "[COUNT]", llformat("%d", n) } }), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (n == 0)
            {
                if (p) { addText(mText, kvtr("Nobody is banned from this group."), sm, ix + 2, iy - 2, kMute); }
                yy += mLh + 10;
            }
            if (g)
            {
                const S32 rh = mLh * 2 + 12;
                for (const auto& pr : g->mBanList)
                {
                    if (p)
                    {
                        const S32 top = iy - yy;
                        const S32 mid = top - rh / 2;
                        fillCircle((F32)ix + 18.f, (F32)mid, 13.f, LLColor4(0.36f, 0.42f, 0.48f, 1.f), 22);
                        addText(mText, "x", sm, ix + 18, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                        addText(mText, fitText(bold, nameOf(pr.first), iw - 150), bold, ix + 38, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                        addText(mText, kvtrf("Banned [DATE]", { { "[DATE]", pr.second.mBanDate.asString().substr(0, 10) } }), sm, ix + 38, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                        const S32 bw = sm->getWidth(kvtr("Remove ban")) + 22;
                        button(LLRect(ix + iw - bw, mid + (mLh + 8) / 2, ix + iw, mid - (mLh + 8) / 2), kvtr("Remove ban"), false, has(GP_GROUP_BAN_ACCESS), H_ACT, A_REMOVEBAN, pr.first.asString());
                    }
                    yy += rh;
                }
            }
            const S32 bw = sm->getWidth(kvtr("Ban someone...")) + 24;
            if (p) { button(LLRect(ix, iy - yy - 6, ix + bw, iy - yy - 6 - (mLh + 10)), kvtr("Ban someone..."), false, has(GP_GROUP_BAN_ACCESS), H_ACT, A_ADDBAN); }
            yy += mLh + 22;
            return yy;
        });
    return used;
}

S32 KVGroupView::bodyPeople(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 used = 0;
    // the four pages
    {
        const S32 ch = mLh + 10;
        S32 cx = x;
        for (S32 s = 0; s < S_COUNT; ++s)
        {
            const S32 cw = (w - 3 * 6) / S_COUNT;
            if (paint) { const LLRect r(cx, y - 2, cx + cw, y - 2 - ch); chip(r, kvtr(kSubName[s]), mSub == s, true); bodyHit(r, H_SUB, s); }
            cx += cw + 6;
        }
        used += ch + 10;
        (void)sm;
    }
    switch (mSub)
    {
    case S_MEMBERS: used += peopleMembers(paint, x, y - used, w); break;
    case S_ROLES: used += peopleRoles(paint, x, y - used, w); break;
    case S_ABILITIES: used += peopleAbilities(paint, x, y - used, w); break;
    default: used += peopleBanned(paint, x, y - used, w); break;
    }
    return used;
}

S32 KVGroupView::bodyNotices(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const bool can_read = has(GP_NOTICES_RECEIVE);
    const bool can_send = has(GP_NOTICES_SEND);
    std::vector<NoticeRow> sorted = mNotices;
    std::stable_sort(sorted.begin(), sorted.end(), [](const NoticeRow& a, const NoticeRow& b) { return a.ts > b.ts; });
    S32 used = 0;
    used += section(paint, x, y - used, w, "nlist", kvtr("Past notices"), can_read ? counted((S32)sorted.size(), KVTR_NOOP("[COUNT] notice"), KVTR_NOOP("[COUNT] notices")) : kvtr("Needs: Receive notices"), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (!can_read)
            {
                if (p) { addText(mText, kvtr("You need the ability to receive notices and view the history."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            }
            if (p) { button(LLRect(ix + iw - sm->getWidth(kvtr("Refresh")) - 22, iy, ix + iw, iy - (mLh + 8)), kvtr("Refresh"), false, true, H_ACT, A_NOTICE_REFRESH); }
            yy += mLh + 14;
            if (!mNoticesLoaded)
            {
                if (p) { addText(mText, kvtr("Loading the notices..."), sm, ix + 2, iy - yy, kMute); }
                yy += mLh + 10;
            }
            else if (sorted.empty())
            {
                if (p) { addText(mText, kvtr("This group has no notices."), sm, ix + 2, iy - yy, kMute); }
                yy += mLh + 10;
            }
            const S32 rh = mLh * 2 + 12;
            for (const NoticeRow& n : sorted)
            {
                const bool sel = n.id == mViewedNotice;
                S32 h = rh + 2;
                S32 exp_h = 0;
                LinkLayout lay;
                if (sel)
                {
                    lay = layoutLinked(sm, mNoticeBody.ready ? (mNoticeBody.text.empty() ? kvtr("(no message)") : mNoticeBody.text) : kvtr("Loading the notice..."), iw - 24);
                    exp_h = 8 + std::min(lay.lines, 40) * (mLh + 2) + (mNoticeBody.hasInventory ? mLh + 18 : 0) + 8;
                    h += exp_h + 4;
                }
                const S32 top = iy - yy;
                if (p && top > mBody.mBottom && top - h < mBody.mTop)
                {
                    const LLRect head(ix, top, ix + iw, top - rh);
                    if (sel) { dx_rect_2d(head, withAlpha(tint(), 0.18f), true); dx_rect_2d(head, withAlpha(tint(), 0.6f), false); }
                    else if (over(head) && mBody.pointInRect(mMouseX, mMouseY)) { dx_rect_2d(head, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
                    const S32 mid = (head.mTop + head.mBottom) / 2;
                    fillCircle((F32)head.mLeft + 18.f, (F32)mid, 13.f, tintFor(n.from), 22);
                    addText(mText, initials(n.from), sm, head.mLeft + 18, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                    addText(mText, fitText(bold, n.subject.empty() ? kvtr("(no subject)") : n.subject, iw - 130), bold, head.mLeft + 38, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    addText(mText, fitText(sm, n.from + "  |  " + noticeDate(n.ts), iw - 130), sm, head.mLeft + 38, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    if (n.att) { addText(mText, kvtr("attachment"), sm, head.mRight - 8, mid, tint(), LLFontDX::RIGHT, LLFontDX::VCENTER); }
                    bodyHit(head, H_NOTICE, 0, n.id.asString());
                    if (sel)
                    {
                        const LLRect er(head.mLeft, head.mBottom, head.mRight, head.mBottom - exp_h - 2);
                        fillChamfer(er, 4, mix(kGlass, tint(), 0.15f), mix(kGlass, tint(), 0.07f));
                        outlineChamfer(er, 4, withAlpha(tint(), 0.42f));
                        S32 ty = er.mTop - 8;
                        for (const LinkSeg& sg : lay.segs) { if (sg.line < 40) { addText(mText, sg.text, sm, er.mLeft + 12 + sg.x, ty - sg.line * (mLh + 2), mNoticeBody.ready ? kDim : kMute); } }
                        if (mNoticeBody.hasInventory)
                        {
                            const S32 ay = er.mBottom + 8 + (mLh + 10);
                            addText(mText, fitText(sm, mNoticeBody.inventory, iw - 150), sm, er.mLeft + 12, ay - (mLh + 10) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                            const S32 bw = sm->getWidth(kvtr("Open attachment")) + 22;
                            button(LLRect(er.mRight - 10 - bw, ay, er.mRight - 10, ay - (mLh + 10)), kvtr("Open attachment"), false, mOffer != nullptr, H_ACT, A_ATT_OPEN);
                        }
                    }
                }
                yy += h;
            }
            return yy;
        });
    used += 6;
    used += section(paint, x, y - used, w, "ncomp", kvtr("New notice"), can_send ? kvtr("You can send notices") : kvtr("Needs: Send notices"), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (!mComposing)
            {
                const S32 bw = sm->getWidth(kvtr("Write a notice")) + 26;
                if (p) { button(LLRect(ix, iy, ix + bw, iy - (mLh + 10)), kvtr("Write a notice"), true, can_send, H_ACT, A_NOTICE_NEW); }
                if (!can_send && p && over(LLRect(ix, iy, ix + bw, iy - (mLh + 10))) && mBody.pointInRect(mMouseX, mMouseY)) { setToolTip(LLStringExplicit(kvtr("Needs: Send notices"))); }
                return mLh + 14;
            }
            if (p)
            {
                addText(mText, kvtr("Subject"), sm, ix + 2, iy - yy, kMute);
                addText(mText, llformat("%d / 63", (S32)mSubject.size()), sm, ix + iw, iy - yy, kMute, LLFontDX::RIGHT);
            }
            yy += mLh + 4;
            if (p) { mSubjectRect = LLRect(ix, iy - yy, ix + iw, iy - yy - 22); mNoticeWanted = true; }
            yy += 22 + 8;
            if (p)
            {
                addText(mText, kvtr("Message"), sm, ix + 2, iy - yy, kMute);
                addText(mText, llformat("%d / 511", (S32)mMessage.size()), sm, ix + iw, iy - yy, kMute, LLFontDX::RIGHT);
            }
            yy += mLh + 4;
            if (p) { mMessageRect = LLRect(ix, iy - yy, ix + iw, iy - yy - 84); }
            yy += 84 + 8;
            // the attachment: dropped from the inventory
            {
                const S32 ah = 30;
                if (p)
                {
                    mAttachRect = LLRect(ix, iy - yy, ix + iw, iy - yy - ah);
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    dx_rect_2d(mAttachRect, withAlpha(tint(), 0.05f), true);
                    for (S32 t = mAttachRect.mLeft; t < mAttachRect.mRight; t += 8)
                    {
                        const S32 e = std::min(t + 4, mAttachRect.mRight);
                        dx_line_2d(t, mAttachRect.mTop, e, mAttachRect.mTop, withAlpha(tint(), 0.5f));
                        dx_line_2d(t, mAttachRect.mBottom, e, mAttachRect.mBottom, withAlpha(tint(), 0.5f));
                    }
                    const S32 mid = (mAttachRect.mTop + mAttachRect.mBottom) / 2;
                    if (mAttach.notNull())
                    {
                        addText(mText, fitText(sm, mAttach->getName(), iw - 60), sm, mAttachRect.mLeft + 10, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
                        const LLRect xr(mAttachRect.mRight - 24, mAttachRect.mTop - 4, mAttachRect.mRight - 4, mAttachRect.mBottom + 4);
                        chip(xr, "x", false, true);
                        bodyHit(xr, H_ACT, A_ATT_REMOVE);
                    }
                    else { addText(mText, kvtr("Drop an inventory item here to attach it"), sm, (mAttachRect.mLeft + mAttachRect.mRight) / 2, mid, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER); }
                }
                yy += ah + 8;
            }
            if (!mNoticeError.empty())
            {
                if (p) { addText(mText, mNoticeError, sm, ix + 2, iy - yy, kBad); }
                yy += mLh + 6;
            }
            const S32 bh = mLh + 10;
            if (p)
            {
                const S32 sw_ = sm->getWidth(kvtr("Send notice")) + 26;
                const S32 cw_ = sm->getWidth(kvtr("Cancel")) + 22;
                button(LLRect(ix + iw - sw_, iy - yy, ix + iw, iy - yy - bh), kvtr("Send notice"), true, can_send, H_ACT, A_NOTICE_SEND);
                button(LLRect(ix + iw - sw_ - 6 - cw_, iy - yy, ix + iw - sw_ - 6, iy - yy - bh), kvtr("Cancel"), false, true, H_ACT, A_NOTICE_CANCEL);
            }
            yy += bh + 6;
            return yy;
        });
    return used;
}

S32 KVGroupView::bodyExperiences(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    return section(paint, x, y, w, "exps", kvtr("Group experiences"), mExpLoaded ? llformat("%d", (S32)mExperiences.size()) : std::string(), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (!mExpLoaded)
            {
                if (p) { addText(mText, kvtr("Loading the experiences..."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            }
            if (mExperiences.empty())
            {
                if (p) { addText(mText, kvtr("This group owns no experiences."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            }
            const S32 rh = mLh * 2 + 12;
            for (const LLUUID& id : mExperiences)
            {
                if (p)
                {
                    const LLSD& e = LLExperienceCache::instance().get(id);
                    const std::string name = e.has(LLExperienceCache::NAME) ? e[LLExperienceCache::NAME].asString() : std::string("...");
                    const std::string desc = e.has(LLExperienceCache::DESCRIPTION) ? e[LLExperienceCache::DESCRIPTION].asString() : std::string();
                    const S32 props = e.has(LLExperienceCache::PROPERTIES) ? e[LLExperienceCache::PROPERTIES].asInteger() : 0;
                    const S32 top = iy - yy;
                    const S32 mid = top - rh / 2;
                    fillCircle((F32)ix + 18.f, (F32)mid, 13.f, tintFor(name), 22);
                    addText(mText, "*", bold, ix + 18, mid, LLColor4(1.f, 1.f, 1.f, 0.9f), LLFontDX::HCENTER, LLFontDX::VCENTER);
                    addText(mText, fitText(bold, name, iw - 150), bold, ix + 38, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    std::string sub = desc;
                    if (props & LLExperienceCache::PROPERTY_DISABLED) { sub = kvtr("disabled"); }
                    else if (props & LLExperienceCache::PROPERTY_SUSPENDED) { sub = kvtr("suspended"); }
                    addText(mText, fitText(sm, sub, iw - 150), sm, ix + 38, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    const S32 bw = sm->getWidth(kvtr("Open")) + 22;
                    button(LLRect(ix + iw - bw, mid + (mLh + 8) / 2, ix + iw, mid - (mLh + 8) / 2), kvtr("Open"), false, true, H_ACT, A_EXP_OPEN, id.asString());
                }
                yy += rh;
            }
            return yy;
        });
}

S32 KVGroupView::moneyBody(bool p, S32 ix, S32 iy, S32 iw)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    S32 yy = 0;
    // the three pages and the week
    {
        static const char* const names[3] = { KVTR_NOOP("Summary"), KVTR_NOOP("Details"), KVTR_NOOP("Sales") };
        const S32 ch = mLh + 10;
        S32 cx = ix;
        for (S32 k = 0; k < 3; ++k)
        {
            const S32 cw = sm->getWidth(kvtr(names[k])) + 26;
            if (p) { const LLRect r(cx, iy - yy, cx + cw, iy - yy - ch); chip(r, kvtr(names[k]), mMoneySub == k, true); bodyHit(r, H_MSUB, k); }
            cx += cw + 6;
        }
        if (p && mMoneySub != 0)
        {
            const S32 bw = sm->getWidth(kvtr("Later")) + 22;
            const S32 ew = sm->getWidth(kvtr("Earlier")) + 22;
            const LLRect lr(ix + iw - bw, iy - yy, ix + iw, iy - yy - ch);
            const LLRect er(lr.mLeft - 6 - ew, iy - yy, lr.mLeft - 6, iy - yy - ch);
            chip(er, kvtr("Earlier"), false, mMoneyInterval < SUMMARY_MAX);
            chip(lr, kvtr("Later"), false, mMoneyInterval > 0);
            if (mMoneyInterval < SUMMARY_MAX) { bodyHit(er, H_MINT, 1); }
            if (mMoneyInterval > 0) { bodyHit(lr, H_MINT, -1); }
        }
        yy += ch + 10;
    }
    const LLSD& d = mMoneyData[mMoneySub];
    if (!mMoneyLoaded[mMoneySub])
    {
        if (p) { addText(mText, kvtr("Loading..."), sm, ix + 2, iy - yy, kMute); }
        return yy + mLh + 10;
    }
    auto money = [&](S32 v) { return llformat("L$ %d", v); };
    auto line = [&](const std::string& label, S32 v, bool strong)
    {
        if (p)
        {
            LLFontDX* f = strong ? bold : sm;
            addText(mText, fitText(f, label, iw - 110), f, ix + 2, iy - yy, strong ? kText : kDim);
            addText(mText, money(v), f, ix + iw - 2, iy - yy, v < 0 ? kBad : (strong ? kGood : kText), LLFontDX::RIGHT);
        }
        yy += mLh + 6;
    };
    if (mMoneySub == 0)
    {
        if (p) { addText(mText, kvtrf("Week starting [DATE]", { { "[DATE]", d["start_date"].asString() } }), sm, ix + 2, iy - yy, kMute); }
        yy += mLh + 6;
        if (p && !d["next_stipend"].asString().empty()) { addText(mText, kvtrf("Next stipend day [DATE]", { { "[DATE]", d["next_stipend"].asString() } }), sm, ix + 2, iy - yy, kMute); }
        if (!d["next_stipend"].asString().empty()) { yy += mLh + 6; }
        yy += 4;
        line(kvtr("Balance"), d["balance"].asInteger(), true);
        line(kvtr("Credits"), d["credits"].asInteger(), false);
        line(kvtr("Debits"), d["debits"].asInteger(), false);
        line(kvtr("Total"), d["credits"].asInteger() + d["debits"].asInteger(), true);
    }
    else if (mMoneySub == 1)
    {
        if (p) { addText(mText, kvtrf("Week starting [DATE]", { { "[DATE]", d["start_date"].asString() } }), sm, ix + 2, iy - yy, kMute); }
        yy += mLh + 8;
        S32 total = 0;
        for (const LLSD& row : rowsOf(d["rows"]))
        {
            line(row["desc"].asString(), row["amount"].asInteger(), false);
            total += row["amount"].asInteger();
        }
        if (d["rows"].size() == 0)
        {
            if (p) { addText(mText, kvtr("Nothing this week."), sm, ix + 2, iy - yy, kMute); }
            yy += mLh + 6;
        }
        yy += 4;
        line(kvtr("Total"), total, true);
    }
    else
    {
        if (p) { addText(mText, kvtrf("Week starting [DATE]", { { "[DATE]", d["start_date"].asString() } }), sm, ix + 2, iy - yy, kMute); }
        yy += mLh + 8;
        for (const LLSD& row : rowsOf(d["rows"]))
        {
            const std::string what = row["user"].asString() + " " + row["verb"].asString() + " " + row["item"].asString();
            if (p)
            {
                addText(mText, row["time"].asString(), sm, ix + 2, iy - yy, kMute);
                addText(mText, money(row["amount"].asInteger()), sm, ix + iw - 2, iy - yy, row["amount"].asInteger() < 0 ? kBad : kGood, LLFontDX::RIGHT);
                addText(mText, fitText(sm, what, iw - 190), sm, ix + 100, iy - yy, kText);
            }
            yy += mLh + 6;
        }
        if (d["rows"].size() == 0)
        {
            if (p) { addText(mText, kvtr("No sales this week."), sm, ix + 2, iy - yy, kMute); }
            yy += mLh + 6;
        }
    }
    return yy + 4;
}

S32 KVGroupView::bodyLand(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    if (!isMember())
    {
        return section(paint, x, y, w, "lnone", kvtr("Land & L$"), kvtr("members only"), true,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                if (p) { addText(mText, kvtr("Join the group to see its land and L$."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            });
    }
    const S32 maxc = maxContribution();
    const S32 available = mLandTotal - mLandCommitted;
    S32 used = 0;
    used += section(paint, x, y - used, w, "lcon", kvtr("Land"), mLandTotals ? kvtrf("[AREA] m2 contributed", { { "[AREA]", llformat("%d", mLandTotal) } }) : std::string(), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            auto stat = [&](const std::string& label, S32 v, const LLColor4& col)
            {
                if (p)
                {
                    addText(mText, label, sm, ix + 2, iy - yy, kDim);
                    addText(mText, mLandTotals ? llformat("%d m2", v) : std::string("..."), bold, ix + iw - 2, iy - yy, col, LLFontDX::RIGHT);
                }
                yy += mLh + 6;
            };
            stat(kvtr("Contributed by the members"), mLandTotal, kText);
            stat(kvtr("In use by the group"), mLandCommitted, kText);
            stat(kvtr("Available"), available, mLandTotals && available < 0 ? kBad : kGood);
            if (mLandTotals && available < 0)
            {
                if (p) { addText(mText, kvtr("The group is using more land than its members contribute."), sm, ix + 2, iy - yy, kBad); }
                yy += mLh + 6;
            }
            yy += 6;
            if (p)
            {
                addText(mText, kvtr("Your contribution"), bold, ix + 2, iy - yy, heading());
                addText(mText, kvtrf("up to [AREA] m2", { { "[AREA]", llformat("%d", maxc) } }), sm, ix + iw - 2, iy - yy, kMute, LLFontDX::RIGHT);
            }
            yy += mLh + 8;
            if (p)
            {
                const S32 bh = mLh + 8;
                const S32 mid = iy - yy - bh / 2;
                S32 sx = ix;
                auto step = [&](const char* label, S32 delta)
                {
                    const S32 bw = sm->getWidth(label) + 14;
                    const LLRect r(sx, mid + bh / 2, sx + bw, mid - bh / 2);
                    chip(r, label, false, true);
                    bodyHit(r, H_CONTRIB, delta);
                    sx += bw + 4;
                };
                step("-100", -100);
                step("-10", -10);
                const std::string amount = llformat("%d m2", std::max(0, mContrib));
                const S32 aw = std::max(80, sm->getWidth(amount) + 16);
                const LLRect ar(sx, mid + bh / 2, sx + aw, mid - bh / 2);
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                dx_rect_2d(ar, LLColor4(0.f, 0.f, 0.f, 0.3f), true);
                dx_rect_2d(ar, withAlpha(tint(), mContrib != mContribOrig ? 0.8f : 0.3f), false);
                addText(mText, amount, sm, (ar.mLeft + ar.mRight) / 2, mid, mContrib != mContribOrig ? kWarn : kText, LLFontDX::HCENTER, LLFontDX::VCENTER);
                sx += aw + 4;
                step("+10", 10);
                step("+100", 100);
            }
            yy += mLh + 12;
            return yy;
        });
    used += 6;
    used += section(paint, x, y - used, w, "lpar", kvtr("Group parcels"), mParcelsLoaded ? llformat("%d", (S32)mParcels.size()) : std::string(), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            S32 yy = 0;
            if (!mParcelsLoaded)
            {
                if (p) { addText(mText, kvtr("Loading the parcels..."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            }
            if (mParcels.empty())
            {
                if (p) { addText(mText, kvtr("The group owns no land."), sm, ix + 2, iy - 2, kMute); }
                return mLh + 10;
            }
            const S32 rh = mLh * 2 + 12;
            for (size_t i = 0; i < mParcels.size(); ++i)
            {
                if (p)
                {
                    const auto& pc = mParcels[i];
                    const S32 mid = iy - yy - rh / 2;
                    addText(mText, fitText(bold, pc.name, iw - 120), bold, ix + 2, mid + 1, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
                    addText(mText, fitText(sm, pc.location + "  |  " + pc.area + " m2  |  " + pc.type, iw - 120), sm, ix + 2, mid - 1, kMute, LLFontDX::LEFT, LLFontDX::TOP);
                    const S32 bw = sm->getWidth(kvtr("Show on map")) + 22;
                    button(LLRect(ix + iw - bw, mid + (mLh + 8) / 2, ix + iw, mid - (mLh + 8) / 2), kvtr("Show on map"), false, true, H_ACT, A_MAP, llformat("%d", (S32)i));
                }
                yy += rh;
            }
            return yy;
        });
    used += 6;
    used += section(paint, x, y - used, w, "lmon", kvtr("Group L$"), std::string(), true, [&](bool p, S32 ix, S32 iy, S32 iw) -> S32 { return moneyBody(p, ix, iy, iw); });
    return used;
}

// +--------------------------------------------------------------------------+
// | TEXT BOXES                                                               |
// +--------------------------------------------------------------------------+

// the real text boxes sit in the section being edited; one that would stick out of the scrolled area is hidden
void KVGroupView::syncEditors()
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLTextEditor* charter = fl->findChild<LLTextEditor>("charter");
    LLLineEditor* rname = fl->findChild<LLLineEditor>("role_name");
    LLLineEditor* rtitle = fl->findChild<LLLineEditor>("role_title");
    LLTextEditor* rdesc = fl->findChild<LLTextEditor>("role_desc");
    LLLineEditor* filter = fl->findChild<LLLineEditor>("member_filter");
    LLLineEditor* nsub = fl->findChild<LLLineEditor>("notice_subject");
    LLTextEditor* nmsg = fl->findChild<LLTextEditor>("notice_message");
    if (!charter || !rname || !rtitle || !rdesc || !filter || !nsub || !nmsg) { return; }
    auto inside = [&](const LLRect& r) { return r.mTop <= mBody.mTop && r.mBottom >= mBody.mBottom && r.getWidth() > 10 && r.getHeight() > 10; };
    auto place = [&](LLView* v, const LLRect& local, bool show)
    {
        if (!show) { if (v->getVisible()) { v->setVisible(false); } return; }
        LLRect r = local;
        r.translate(getRect().mLeft, getRect().mBottom);
        if (!(v->getRect() == r)) { v->setShape(r); }
        if (!v->getVisible()) { v->setVisible(true); }
    };

    // the charter
    const bool ident = has(GP_GROUP_CHANGE_IDENTITY);
    const bool show_charter = mCharterWanted && ident && mTab == T_GENERAL && inside(mCharterRect);
    if (show_charter && !charter->getVisible()) { charter->setText(LLStringExplicit(mEdit.charter)); mCharterShown = mEdit.charter; }
    place(charter, mCharterRect, show_charter);
    if (show_charter)
    {
        // what is typed goes into the form; a change made elsewhere (Discard, a reload) goes into the box
        const std::string t = charter->getValue().asString();
        if (t != mCharterShown) { mEdit.charter = t; mCharterShown = t; }
        else if (mEdit.charter != mCharterShown) { charter->setText(LLStringExplicit(mEdit.charter)); mCharterShown = mEdit.charter; }
    }

    // the filter of the members
    const bool show_filter = mFilterWanted && mTab == T_PEOPLE && mSub == S_MEMBERS && inside(mFilterRect);
    place(filter, mFilterRect, show_filter);
    if (show_filter)
    {
        filter->setLabel(LLStringExplicit(kvtr("Filter members")));
        mFilter = filter->getText();
    }

    // the notice being written
    const bool show_notice = mNoticeWanted && mComposing && mTab == T_NOTICES && inside(mSubjectRect) && inside(mMessageRect);
    if (show_notice && !nsub->getVisible()) { nsub->setText(LLStringExplicit(mSubject)); nmsg->setText(LLStringExplicit(mMessage)); }
    place(nsub, mSubjectRect, show_notice);
    place(nmsg, mMessageRect, show_notice);
    if (show_notice) { mSubject = nsub->getText(); mMessage = nmsg->getValue().asString(); }

    // the selected role
    LLGroupMgrGroupData* g = gd();
    const bool role_on = mRoleWanted && g && mSelRoleSet && mTab == T_PEOPLE && mSub == S_ROLES && inside(mRoleNameRect) && inside(mRoleDescRect);
    if (role_on)
    {
        LLRoleData rd;
        if (g->getRoleData(mSelRole, rd))
        {
            const bool can_props = has(GP_ROLE_PROPERTIES) && !mSelRole.isNull();
            if (mRoleEditorFor != mSelRole)
            {
                rname->setText(LLStringExplicit(rd.mRoleName));
                rtitle->setText(LLStringExplicit(rd.mRoleTitle));
                rdesc->setText(LLStringExplicit(rd.mRoleDescription));
                mRoleEditorFor = mSelRole;
            }
            rname->setEnabled(can_props);
            rtitle->setEnabled(can_props);
            rdesc->setEnabled(can_props);
            if (can_props)
            {
                const std::string n = rname->getText();
                const std::string t = rtitle->getText();
                const std::string d = rdesc->getValue().asString();
                if (n != rd.mRoleName || t != rd.mRoleTitle || d != rd.mRoleDescription)
                {
                    rd.mRoleName = n;
                    rd.mRoleTitle = t;
                    rd.mRoleDescription = d;
                    g->setRoleData(mSelRole, rd);
                }
            }
        }
    }
    else { mRoleEditorFor.setNull(); }
    place(rname, mRoleNameRect, role_on);
    place(rtitle, mRoleTitleRect, role_on);
    place(rdesc, mRoleDescRect, role_on);
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVGroupView::draw()
{
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    mLh = std::max(sm->getLineHeight(), 10);
    mBh = bold->getLineHeight();
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    mHits.clear();
    mCharterWanted = false;
    mRoleWanted = false;
    mFilterWanted = false;
    mNoticeWanted = false;
    setToolTip(LLStringExplicit(std::string()));
    if (mNoticesRefreshAt > 0.0 && LLTimer::getElapsedSeconds() > mNoticesRefreshAt) { mNoticesRefreshAt = 0.0; requestNotices(); }

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, mA, mB);
    LLLocalClipRect clip(rect);

    requestData();
    if (mSub == S_BANNED && mTab == T_PEOPLE && !mAskedBans)
    {
        mAskedBans = true;
        LLGroupMgr::getInstance()->sendGroupBanRequest(LLGroupMgr::REQUEST_GET, mGroupId);
    }
    if (isMember())
    {
        const S32 stored = storedContribution();
        if (mContribOrig < 0 || (mContrib == mContribOrig && stored != mContribOrig)) { mContrib = stored; }
        mContribOrig = stored;
    }
    // what the group's data says is shown while nothing here has been edited
    if (!mEditLoaded || !generalDirty()) { loadEdit(); }

    const S32 hero_h = 78;
    const S32 strip_h = 38;
    const S32 foot_h = 44;
    drawHero(mH, hero_h);
    drawStrip(mH - hero_h, strip_h);
    drawFooter(foot_h);

    // the scrolled body
    mBody = LLRect(0, mH - hero_h - strip_h, mW, foot_h);
    {
        flushText(mText);
        const S32 pad = 8;
        const S32 w = mW - 2 * pad - 8;
        S32& scroll = mScroll[mTab * S_COUNT + (mTab == T_PEOPLE ? mSub : 0)];
        auto run = [&](bool paint, S32 y) -> S32
        {
            switch (mTab)
            {
            case T_GENERAL: return bodyGeneral(paint, pad, y, w);
            case T_PEOPLE: return bodyPeople(paint, pad, y, w);
            case T_NOTICES: return bodyNotices(paint, pad, y, w);
            case T_EXP: return bodyExperiences(paint, pad, y, w);
            default: return bodyLand(paint, pad, y, w);
            }
        };
        mContentH = run(false, 0) + 2 * pad;
        scroll = std::clamp(scroll, 0, std::max(0, mContentH - mBody.getHeight()));
        {
            LLLocalClipRect body_clip(mBody);
            run(true, mBody.mTop - pad + scroll);
            flushText(mText);
        }
        // the scroll bar
        mTrack = LLRect();
        if (mContentH > mBody.getHeight())
        {
            const S32 th = mBody.getHeight() - 4;
            const S32 thumb_h = std::max(24, th * mBody.getHeight() / mContentH);
            const F32 f = (F32)scroll / (F32)std::max(1, mContentH - mBody.getHeight());
            const S32 thumb_top = mBody.mTop - 2 - (S32)(f * (F32)(th - thumb_h));
            mTrack = LLRect(mBody.mRight - 8, mBody.mTop - 2, mBody.mRight - 1, mBody.mBottom + 2);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(mBody.mRight - 5, thumb_top, mBody.mRight - 2, thumb_top - thumb_h), withAlpha(mA, over(mTrack) || mDragScroll ? 0.8f : 0.45f), true);
            addHit(mTrack, H_TAB + 1000);
        }
    }
    flushText(mText);
    syncEditors();
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVGroupView::pickPeople(bool ban)
{
    LLFloaterAvatarPicker* picker = nullptr;
    const LLUUID gid = mGroupId;
    if (ban)
    {
        picker = LLFloaterAvatarPicker::show([gid](const uuid_vec_t& ids, const std::vector<LLAvatarName>&)
        {
            if (ids.empty()) { return; }
            LLGroupMgr::getInstance()->sendGroupBanRequest(LLGroupMgr::REQUEST_POST, gid, LLGroupMgr::BAN_CREATE, ids);
            LLGroupMgr::getInstance()->sendGroupBanRequest(LLGroupMgr::REQUEST_GET, gid);
        }, true, true, true, "kv_group");
    }
    else
    {
        LLHandle<LLView> handle = getHandle();
        picker = LLFloaterAvatarPicker::show([handle, gid](const uuid_vec_t& ids, const std::vector<LLAvatarName>&)
        {
            // [S24] picks belong to the group the picker was opened for
            KVGroupView* v = dynamic_cast<KVGroupView*>(handle.get());
            if (v && v->currentGroup() == gid) { v->invite(ids); }
        }, true, true, true, "kv_group");
    }
    if (picker)
    {
        if (LLFloater* fl = getParentByType<LLFloater>()) { fl->addDependentFloater(picker); }
    }
}

void KVGroupView::activate(const Hit& h)
{
    LLGroupMgrGroupData* g = gd();
    const LLUUID id(h.text);
    switch (h.kind)
    {
    case H_TAB: mTab = h.a; mConfirm.clear(); requestData(); break;
    case H_THEME: gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount); break;
    case H_SEC: mOpen[h.text] = !(mOpen.count(h.text) ? mOpen[h.text] : (h.text == "about" || h.text == "mine" || h.text == "mlist" || h.text == "rlist" || h.text == "alist" || h.text == "blist" || h.text == "stub")); break;
    case H_SUB: mSub = h.a; mConfirm.clear(); requestData(); break;
    case H_GOPEOPLE: mTab = T_PEOPLE; mSub = S_MEMBERS; requestData(); break;
    case H_CAT: mOpen[h.text] = !mOpen[h.text]; break;
    case H_SAVE: save(); break;
    case H_DISCARD: discard(); break;
    case H_CLEARPIC: if (has(GP_GROUP_CHANGE_IDENTITY)) { mEdit.insignia.setNull(); } break;
    case H_TITLE:
        if (g && h.a >= 0 && h.a < (S32)g->mTitles.size()) { mEdit.titleRole = g->mTitles[h.a].mRoleID; }
        break;
    case H_RATE: mEdit.mature = h.a != 0; break;
    case H_FEE: mEdit.feeAmt = std::clamp(mEdit.feeAmt + h.a, 0, 99999); break;
    case H_SW:
        switch (h.a)
        {
        case SW_NOTICES: mEdit.notices = !mEdit.notices; break;
        case SW_CHAT: mEdit.chat = !mEdit.chat; break;
        case SW_PROFILE: mEdit.profile = !mEdit.profile; break;
        case SW_OPENENR: mEdit.openEnr = !mEdit.openEnr; break;
        case SW_FEEON: mEdit.feeOn = !mEdit.feeOn; if (mEdit.feeOn && mEdit.feeAmt == 0) { mEdit.feeAmt = 10; } break;
        case SW_SEARCH: mEdit.showInList = !mEdit.showInList; break;
        default: break;
        }
        break;
    case H_MEMBER:
        mSelMember = mSelMember == id ? LLUUID::null : id;
        mConfirm.clear();
        break;
    case H_MROLE:
    {
        const size_t bar = h.text.find('|');
        if (bar == std::string::npos) { break; }
        const LLUUID member(h.text.substr(0, bar));
        const LLUUID role(h.text.substr(bar + 1));
        const bool now = memberHasRole(member, role);
        // a change that undoes itself is no change
        LLRoleMemberChangeType want = now ? RMC_REMOVE : RMC_ADD;
        bool original = false;
        if (g)
        {
            auto it = g->mMembers.find(member);
            if (it != g->mMembers.end() && it->second) { original = it->second->isInRole(role); }
        }
        if ((want == RMC_ADD) == original) { mMemberChanges[member].erase(role); if (mMemberChanges[member].empty()) { mMemberChanges.erase(member); } }
        else { mMemberChanges[member][role] = want; }
        break;
    }
    case H_ROLE:
        if (mSelRoleSet && mSelRole == id) { mSelRoleSet = false; }
        else { mSelRole = id; mSelRoleSet = true; }
        mConfirm.clear();
        break;
    case H_RPOWER:
    {
        const size_t bar = h.text.find('|');
        if (bar == std::string::npos || !g) { break; }
        const LLUUID role(h.text.substr(0, bar));
        const U64 bit = std::strtoull(h.text.substr(bar + 1).c_str(), nullptr, 10);
        LLRoleData rd;
        if (g->getRoleData(role, rd))
        {
            rd.mRolePowers ^= bit;
            g->setRoleData(role, rd);
        }
        break;
    }
    case H_CONTRIB: mContrib = std::clamp(mContrib + h.a, 0, std::max(0, maxContribution())); break;
    case H_MSUB: mMoneySub = h.a; mMoneyInterval = 0; requestMoney(mMoneySub); break;
    case H_MINT: mMoneyInterval = std::clamp(mMoneyInterval + h.a, 0, (S32)SUMMARY_MAX); requestMoney(mMoneySub); break;
    case H_INVROLE: mInviteRole = id; break;
    case H_INVDEL: if (h.a >= 0 && h.a < (S32)mInvitees.size()) { mInvitees.erase(mInvitees.begin() + h.a); } break;
    case H_NOTICE:
        if (mViewedNotice == id) { mViewedNotice.setNull(); }
        else
        {
            mViewedNotice = id;
            mNoticeBody = NoticeBody();
            if (mOffer) { mOffer->forceResponse(IOR_DECLINE); mOffer = nullptr; }
            LLMessageSystem* msg = gMessageSystem;
            msg->newMessage("GroupNoticeRequest");
            msg->nextBlock("AgentData");
            msg->addUUID("AgentID", gAgent.getID());
            msg->addUUID("SessionID", gAgent.getSessionID());
            msg->nextBlock("Data");
            msg->addUUID("GroupNoticeID", id);
            gAgent.sendReliableMessage();
        }
        break;
    case H_PICK: pickPeople(false); break;
    case H_ACT:
        switch (h.a)
        {
        case A_JOIN: LLGroupActions::join(mGroupId); break;
        case A_ACTIVATE: LLGroupActions::activate(mGroupId); break;
        case A_CHAT: LLGroupActions::startIM(mGroupId); break;
        case A_CALL: LLGroupActions::startCall(mGroupId); break;
        case A_INVITE_OPEN: mTab = T_PEOPLE; mSub = S_MEMBERS; mInviteOpen = !mInviteOpen; requestData(); break;
        case A_PROFILE: LLAvatarActions::showProfile(id); break;
        case A_EJECT:
        {
            const std::string key = "eject:" + h.text;
            if (mConfirm == key)
            {
                uuid_vec_t ids;
                ids.push_back(id);
                LLGroupMgr::sendGroupMemberEjects(mGroupId, ids);
                // the same notice the classic panel adds to the conversation
                if (g)
                {
                    LLSD args;
                    args["AVATAR_NAME"] = LLSLURL("agent", id, "completename").getSLURLString();
                    args["GROUP_NAME"] = g->mName;
                    LLNotifications::instance().add(LLNotification::Params("EjectAvatarFromGroup").substitutions(args));
                }
                mConfirm.clear();
                mSelMember.setNull();
                toast(kvtr("Ejected"));
            }
            else { mConfirm = key; }
            break;
        }
        case A_BAN:
        {
            const std::string key = "ban:" + h.text;
            if (mConfirm == key)
            {
                uuid_vec_t ids;
                ids.push_back(id);
                LLGroupMgr* mgr = LLGroupMgr::getInstance();
                mgr->sendGroupBanRequest(LLGroupMgr::REQUEST_POST, mGroupId, LLGroupMgr::BAN_CREATE | LLGroupMgr::BAN_UPDATE, ids);
                LLGroupMgr::sendGroupMemberEjects(mGroupId, ids);
                mConfirm.clear();
                mSelMember.setNull();
                toast(kvtr("Banned", "done"));
            }
            else { mConfirm = key; }
            break;
        }
        case A_REMOVEBAN:
        {
            uuid_vec_t ids;
            ids.push_back(id);
            LLGroupMgr* mgr = LLGroupMgr::getInstance();
            mgr->sendGroupBanRequest(LLGroupMgr::REQUEST_POST, mGroupId, LLGroupMgr::BAN_DELETE, ids);
            mgr->sendGroupBanRequest(LLGroupMgr::REQUEST_GET, mGroupId);
            break;
        }
        case A_ADDBAN: pickPeople(true); break;
        case A_INVITE_SEND:
        {
            std::map<LLUUID, LLUUID> pairs;
            for (const LLUUID& who : mInvitees) { pairs[who] = mInviteRole; }
            // [S24] bound by value: the invitations go to the group and people shown when Send was pressed
            const LLHandle<LLView> handle = getHandle();
            const LLUUID gid = mGroupId;
            auto send = [handle, gid, pairs]() mutable
            {
                if (!pairs.empty()) { LLGroupMgr::sendGroupMemberInvites(gid, pairs); }
                KVGroupView* v = dynamic_cast<KVGroupView*>(handle.get());
                if (!v || v->currentGroup() != gid) { return; }
                v->toast(kvtrf("Invited [COUNT]", { { "[COUNT]", llformat("%d", (S32)pairs.size()) } }));
                std::erase_if(v->mInvitees, [&pairs](const LLUUID& who) { return pairs.count(who) != 0; });
                v->mInviteOpen = !v->mInvitees.empty();
            };
            if (g && !pairs.empty() && mInviteRole.notNull() && mInviteRole == g->mOwnerRole) { confirmNewOwner(g, send); }
            else { send(); }
            break;
        }
        case A_NOTICE_REFRESH: requestNotices(); break;
        case A_NOTICE_NEW: mComposing = true; mSubject.clear(); mMessage.clear(); mAttach = nullptr; mNoticeError.clear(); break;
        case A_NOTICE_CANCEL: mComposing = false; mNoticeError.clear(); break;
        case A_NOTICE_SEND: sendNotice(); break;
        case A_ATT_REMOVE: mAttach = nullptr; break;
        case A_ATT_OPEN:
            if (mOffer)
            {
                mOffer->forceResponse(IOR_ACCEPT);
                mOffer = nullptr;
                mNoticeBody.hasInventory = false;
                toast(kvtr("The attachment is in your inventory"));
            }
            break;
        case A_MAP:
        {
            const S32 i = std::atoi(h.text.c_str());
            if (i >= 0 && i < (S32)mParcels.size())
            {
                const LLVector3d pos(mParcels[i].globalX, mParcels[i].globalY, gAgent.getPositionGlobal().mdV[VZ]);
                if (LLFloaterWorldMap* wm = LLFloaterWorldMap::getInstance())
                {
                    wm->trackLocation(pos);
                    LLFloaterReg::showInstance("world_map", "center");
                }
            }
            break;
        }
        case A_EXP_OPEN: LLFloaterReg::showInstance("experience_profile", id); break;
        case A_NEWROLE:
            if (g)
            {
                LLRoleData rd;
                rd.mRoleName = "new role";
                rd.mRoleTitle = "new title";
                rd.mRolePowers = 0;
                const LLUUID new_id = LLUUID::generateNewID();
                g->createRole(new_id, rd);
                mSelRole = new_id;
                mSelRoleSet = true;
                mRoleEditorFor.setNull();
            }
            break;
        case A_COPYROLE:
            if (g)
            {
                LLRoleData rd;
                if (g->getRoleData(id, rd))
                {
                    rd.mRoleName += " (copy)";
                    const LLUUID new_id = LLUUID::generateNewID();
                    g->createRole(new_id, rd);
                    mSelRole = new_id;
                    mSelRoleSet = true;
                    mRoleEditorFor.setNull();
                }
            }
            break;
        case A_DELROLE:
        {
            const std::string key = "delrole:" + h.text;
            if (mConfirm == key)
            {
                if (g) { g->deleteRole(id); }
                mConfirm.clear();
                mSelRoleSet = false;
            }
            else { mConfirm = key; }
            break;
        }
        default: break;
        }
        break;
    default:
        break;
    }
}

bool KVGroupView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        mMouseX = x;
        mMouseY = y;
        if (h.kind == H_TAB + 1000) { mDragScroll = true; gFocusMgr.setMouseCapture(this); return true; }
        activate(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGroupView::handleMouseUp(S32 x, S32 y, MASK mask)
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

bool KVGroupView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (mDragScroll && mContentH > mBody.getHeight())
    {
        const S32 span = std::max(1, mTrack.getHeight());
        const F32 f = std::clamp((F32)(mTrack.mTop - y) / (F32)span, 0.f, 1.f);
        mScroll[mTab * S_COUNT + (mTab == T_PEOPLE ? mSub : 0)] = (S32)(f * (F32)(mContentH - mBody.getHeight()));
    }
    return true;
}

bool KVGroupView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (!mBody.pointInRect(x, y)) { return LLView::handleScrollWheel(x, y, clicks); }
    S32& scroll = mScroll[mTab * S_COUNT + (mTab == T_PEOPLE ? mSub : 0)];
    scroll = std::clamp(scroll + clicks * 60, 0, std::max(0, mContentH - mBody.getHeight()));
    return true;
}

void KVGroupView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// a texture dragged from the inventory onto the picture becomes the group's picture, for someone who may change it
bool KVGroupView::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data, EAcceptance* accept, std::string& tooltip_msg)
{
    if (mTab == T_NOTICES && mComposing && mBody.pointInRect(x, y) && mAttachRect.pointInRect(x, y))
    {
        if (!has(GP_NOTICES_SEND)) { *accept = ACCEPT_NO; return true; }
        switch (cargo_type)
        {
        case DAD_TEXTURE: case DAD_SOUND: case DAD_LANDMARK: case DAD_SCRIPT: case DAD_OBJECT: case DAD_NOTECARD: case DAD_CLOTHING:
        case DAD_BODYPART: case DAD_ANIMATION: case DAD_GESTURE: case DAD_CALLINGCARD: case DAD_MESH: case DAD_SETTINGS: case DAD_MATERIAL:
        {
            LLViewerInventoryItem* inv_item = (LLViewerInventoryItem*)cargo_data;
            if (inv_item && gInventory.getItem(inv_item->getUUID()) && LLGiveInventory::isInventoryGroupGiveAcceptable(inv_item))
            {
                *accept = ACCEPT_YES_COPY_SINGLE;
                if (drop) { mAttach = inv_item; }
            }
            else { *accept = ACCEPT_NO; }
            break;
        }
        default: *accept = ACCEPT_NO; break;
        }
        return true;
    }
    if (mTab != T_GENERAL || !mBody.pointInRect(x, y) || !mDropRect.pointInRect(x, y) || !has(GP_GROUP_CHANGE_IDENTITY))
    {
        return LLView::handleDragAndDrop(x, y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg);
    }
    LLInventoryItem* item = (LLInventoryItem*)cargo_data;
    if (cargo_type == DAD_TEXTURE && item)
    {
        *accept = ACCEPT_YES_SINGLE;
        if (drop) { mEdit.insignia = item->getAssetUUID(); }
    }
    else { *accept = ACCEPT_NO; }
    return true;
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVGroup::LLFloaterKVGroup(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVGroup::postBuild()
{
    return true;
}

void LLFloaterKVGroup::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

static KVGroupHost* groupHost()
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_group");
    return fl ? dynamic_cast<KVGroupHost*>(fl->findChild<LLView>("group_view")) : nullptr;
}

void LLFloaterKVGroup::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    if (KVGroupHost* host = dynamic_cast<KVGroupHost*>(findChild<LLView>("group_view")))
    {
        if (key.isMap() && key.has("group_id")) { host->showGroup(key["group_id"].asUUID(), key["tab"].asInteger()); }
    }
}

// static
void LLFloaterKVGroup::showGroup(const LLUUID& group_id, S32 tab)
{
    if (group_id.isNull()) { return; }
    // a window that is popped out must not be shown again in the main window: the request goes to it where it is
    if (LLFloaterPopoutManager::isPoppedOut("kv_group"))
    {
        if (KVGroupHost* host = groupHost())
        {
            host->showGroup(group_id, tab);
            return;
        }
    }
    LLSD key;
    key["group_id"] = group_id;
    key["tab"] = tab;
    LLFloaterReg::showInstance("kv_group", key);
}

// static
bool LLFloaterKVGroup::isShowing(const LLUUID& group_id)
{
    KVGroupHost* host = groupHost();
    return host && host->currentGroup() == group_id && LLFloaterReg::instanceVisible("kv_group");
}

// static
void LLFloaterKVGroup::closeGroup(const LLUUID& group_id)
{
    if (isShowing(group_id)) { LLFloaterReg::hideInstance("kv_group"); }
}

// static
bool LLFloaterKVGroup::showNotice(const LLUUID& group_id, const std::string& subject, const std::string& message, bool has_inventory, const std::string& inventory_name, LLOfferInfo* offer)
{
    if (!LLFloaterReg::instanceVisible("kv_group")) { return false; }
    KVGroupHost* host = groupHost();
    return host && host->showNotice(group_id, subject, message, has_inventory, inventory_name, offer);
}

// static
void LLFloaterKVGroup::refreshNotices(const LLUUID& group_id)
{
    if (KVGroupHost* host = groupHost()) { host->refreshNotices(group_id); }
}

// +--------------------------------------------------------------------------+
// | MESSAGES                                                                 |
// +--------------------------------------------------------------------------+

// the places reply, read the way processGroupLand reads it
static void publishPlaces(LLMessageSystem* msg)
{
    if (sPlacesSignal.empty()) { return; }
    const S32 count = msg->getNumberOfBlocks("QueryData");
    if (count <= 0) { return; }
    PlacesInfo info;
    msg->getUUID("AgentData", "QueryID", info.groupId);
    msg->getUUID("TransactionData", "TransactionID", info.transId);

    S32 first = 0;
    LLUUID owner_id;
    msg->getUUID("QueryData", "OwnerID", owner_id, 0);
    if (owner_id.isNull())
    {
        first = 1;
        S32 committed = 0;
        S32 billable = 0;
        if (count == 1) { msg->getS32("QueryData", "BillableArea", committed, 0); }
        else
        {
            for (S32 i = first; i < count; ++i)
            {
                msg->getS32("QueryData", "BillableArea", billable, i);
                committed += billable;
            }
        }
        msg->getS32("QueryData", "ActualArea", info.totalContributed, 0);
        info.committed = committed;
        info.hasTotals = true;
    }
    for (S32 i = first; i < count; ++i)
    {
        PlacesInfo::Parcel p;
        S32 actual = 0;
        S32 billable = 0;
        std::string sim_name;
        std::string sku;
        msg->getString("QueryData", "Name", p.name, i);
        msg->getS32("QueryData", "ActualArea", actual, i);
        msg->getS32("QueryData", "BillableArea", billable, i);
        msg->getF32("QueryData", "GlobalX", p.globalX, i);
        msg->getF32("QueryData", "GlobalY", p.globalY, i);
        msg->getString("QueryData", "SimName", sim_name, i);
        if (msg->getSizeFast(_PREHASH_QueryData, i, _PREHASH_ProductSKU) > 0)
        {
            msg->getStringFast(_PREHASH_QueryData, _PREHASH_ProductSKU, sku, i);
            p.type = LLProductInfoRequestManager::instance().getDescriptionForSku(sku);
        }
        else { p.type = LLTrans::getString("land_type_unknown"); }
        p.location = sim_name + llformat(" (%d, %d)", ll_round(p.globalX) % REGION_WIDTH_UNITS, ll_round(p.globalY) % REGION_WIDTH_UNITS);
        p.area = billable == actual ? llformat("%d", billable) : llformat("%d / %d", billable, actual);
        info.parcels.push_back(p);
    }
    sPlacesSignal(info);
}

// the three account replies as maps: group, interval_days, current_interval, start_date and, by kind,
// 0: balance, credits, debits, next_stipend; 1: rows of {desc, amount}; 2: rows of {time, amount, user, verb, item}
static void publishMoney(LLMessageSystem* msg, S32 kind)
{
    if (sMoneySignal.empty()) { return; }
    LLUUID agent_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_AgentID, agent_id);
    if (gAgent.getID() != agent_id) { return; }
    LLUUID request_id;
    msg->getUUIDFast(_PREHASH_MoneyData, _PREHASH_RequestID, request_id);
    LLUUID group_id;
    msg->getUUIDFast(_PREHASH_AgentData, _PREHASH_GroupID, group_id);
    S32 interval_days = 0;
    S32 current_interval = 0;
    std::string start_date;
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_IntervalDays, interval_days);
    msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_CurrentInterval, current_interval);
    msg->getStringFast(_PREHASH_MoneyData, _PREHASH_StartDate, start_date);

    LLSD d;
    d["group"] = group_id;
    d["interval_days"] = interval_days;
    d["current_interval"] = current_interval;
    d["start_date"] = start_date;
    if (kind == 0)
    {
        S32 balance = 0, credits = 0, debits = 0;
        std::string next_date;
        msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_Balance, balance);
        msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_TotalCredits, credits);
        msg->getS32Fast(_PREHASH_MoneyData, _PREHASH_TotalDebits, debits);
        msg->getStringFast(_PREHASH_MoneyData, _PREHASH_TaxDate, next_date);
        d["balance"] = balance;
        d["credits"] = credits;
        d["debits"] = debits;
        d["next_stipend"] = next_date;
    }
    else
    {
        LLSD rows = LLSD::emptyArray();
        const S32 n = msg->getNumberOfBlocksFast(_PREHASH_HistoryData);
        for (S32 i = 0; i < n; ++i)
        {
            S32 amount = 0;
            msg->getS32Fast(_PREHASH_HistoryData, _PREHASH_Amount, amount, i);
            if (amount == 0) { continue; }
            LLSD row;
            row["amount"] = amount;
            if (kind == 1)
            {
                std::string desc;
                msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Description, desc, i);
                row["desc"] = desc;
            }
            else
            {
                std::string time, user, item;
                S32 type = 0;
                msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Time, time, i);
                msg->getStringFast(_PREHASH_HistoryData, _PREHASH_User, user, i);
                msg->getS32Fast(_PREHASH_HistoryData, _PREHASH_Type, type, i);
                msg->getStringFast(_PREHASH_HistoryData, _PREHASH_Item, item, i);
                std::string verb;
                switch (type)
                {
                case TRANS_OBJECT_SALE: verb = LLTrans::getString("GroupMoneyBought"); break;
                case TRANS_GIFT: verb = LLTrans::getString("GroupMoneyPaidYou"); break;
                case TRANS_PAY_OBJECT: verb = LLTrans::getString("GroupMoneyPaidInto"); break;
                case TRANS_LAND_PASS_SALE: verb = LLTrans::getString("GroupMoneyBoughtPassTo"); break;
                case TRANS_EVENT_FEE: verb = LLTrans::getString("GroupMoneyPaidFeeForEvent"); break;
                case TRANS_EVENT_PRIZE: verb = LLTrans::getString("GroupMoneyPaidPrizeForEvent"); break;
                default: break;
                }
                row["time"] = time;
                row["user"] = user;
                row["verb"] = verb;
                row["item"] = item;
            }
            rows.append(row);
        }
        d["rows"] = rows;
    }
    sMoneySignal(request_id, kind, d);
}

// static
void LLFloaterKVGroup::processNoticesListReply(LLMessageSystem* msg, void**)
{
    if (sNoticeSignal.empty()) { return; }
    LLUUID group_id;
    msg->getUUID("AgentData", "GroupID", group_id);
    std::vector<NoticeInfo> list;
    const S32 count = msg->getNumberOfBlocks("Data");
    for (S32 i = 0; i < count; ++i)
    {
        NoticeInfo info;
        msg->getUUID("Data", "NoticeID", info.id, i);
        if (1 == count && info.id.isNull()) { break; }    // the dummy entry of a group with no notices
        msg->getString("Data", "Subject", info.subject, i);
        msg->getString("Data", "FromName", info.from, i);
        msg->getBOOL("Data", "HasAttachment", info.hasAttachment, i);
        msg->getU32("Data", "Timestamp", info.timestamp, i);
        info.from = LLCacheName::buildUsername(info.from);
        list.push_back(info);
    }
    sNoticeSignal(group_id, list);
}

// static
void LLFloaterKVGroup::processPlacesReply(LLMessageSystem* msg, void**) { publishPlaces(msg); }

// static
void LLFloaterKVGroup::processAccountSummaryReply(LLMessageSystem* msg, void**) { publishMoney(msg, 0); }

// static
void LLFloaterKVGroup::processAccountDetailsReply(LLMessageSystem* msg, void**) { publishMoney(msg, 1); }

// static
void LLFloaterKVGroup::processAccountTransactionsReply(LLMessageSystem* msg, void**) { publishMoney(msg, 2); }

// static
void LLFloaterKVGroup::refresh(const LLUUID& group_id)
{
    if (KVGroupHost* host = groupHost()) { host->refreshData(group_id); }
}

// static
void LLFloaterKVGroup::invite(const LLUUID& group_id, const uuid_vec_t& ids)
{
    if (group_id.isNull()) { return; }
    showGroup(group_id, 1);
    if (KVGroupHost* host = groupHost()) { host->invite(ids); }
}
