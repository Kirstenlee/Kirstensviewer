/**
 * @file kvclassified.cpp
 * @brief S24 Classified: one window to write, publish and read classifieds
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
#include "lltrans.h"

#include "kvclassified.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llavatarpropertiesprocessor.h"
#include "llclassifiedflags.h"
#include "llclassifiedinfo.h"
#include "llcommandhandler.h"
#include "llcorehttputil.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfloaterworldmap.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llstatusbar.h"
#include "lltexteditor.h"
#include "lltexturectrl.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewerwindow.h"
#include "llweb.h"
#include "llwindow.h"

#include <algorithm>
#include <ctime>
#include <memory>
#include <set>

// +--------------------------------------------------------------------------+
// | S24 Classified                                                           |
// |                                                                          |
// | One window for every classified: yours as tabs that can be written and   |
// | published, and other people's to read. The form is on the left and a     |
// | live preview of the search card on the right. Publishing asks once, in   |
// | the window, with the price and your balance. The data and every request  |
// | are the classic classified ones.                                         |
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
    const LLColor4 kTint(1.f, 0.54f, 0.30f, 1.f);

    constexpr S32 kPad = 12;
    constexpr S32 kRightW = 300;
    constexpr S32 kMinPrice = 50;           // L$, the least a listing can cost
    constexpr S32 kMaxAds = 100;
    constexpr S32 kListingDays = 30;

    enum HitKind
    {
        H_TAB, H_TABX, H_NEW, H_THEME, H_CAT, H_RATE, H_RENEW, H_PRICE, H_SETLOC, H_PIC, H_PRIMARY, H_DELETE,
        H_COPYURL, H_TP, H_MAP, H_PROFILE, H_CONF_OK, H_CONF_CANCEL, H_LINK
    };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        std::string text;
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
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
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

    std::string dateOf(U32 t)
    {
        if (t == 0) { return std::string(); }
        const std::string s = LLDate((F64)t).asString();      // 2009-03-14T10:00:00Z
        return s.size() >= 10 ? s.substr(0, 10) : s;
    }

    struct Ad
    {
        LLUUID id;
        LLUUID creator;
        bool mine = false;
        bool isNew = false;             // written here and not published yet
        bool have = false;              // the details have arrived
        bool fromSearch = false;
        bool locChanged = false;

        std::string name;
        std::string desc;
        std::string sim;
        std::string parcelName;
        U32 category = 0;               // the server's category number
        bool mature = false;
        bool renew = false;
        S32 price = kMinPrice;
        LLUUID parcel;
        LLVector3d pos;
        U32 created = 0;
        U32 expires = 0;
        Img img;

        bool statsAsked = false;
        S32 teleports = 0;
        S32 maps = 0;
        S32 profiles = 0;
        bool haveStats = false;

        bool expired() const { return !isNew && have && expires > 0 && expires < (U32)std::time(nullptr); }
        S32 daysLeft() const { return expires > (U32)std::time(nullptr) ? (S32)((expires - (U32)std::time(nullptr)) / 86400) : 0; }
    };

    std::string placeText(const Ad& a)
    {
        std::string where = a.parcelName;
        if (!a.sim.empty())
        {
            if (!where.empty()) { where += ", "; }
            where += a.sim;
        }
        if (!a.pos.isNull())
        {
            where += llformat(" (%d, %d, %d)", (S32)std::fmod(a.pos.mdV[0], 256.0), (S32)std::fmod(a.pos.mdV[1], 256.0), (S32)a.pos.mdV[2]);
        }
        return where.empty() ? std::string(kvtr("No place set")) : where;
    }
}

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVClassifiedView : public LLView, public LLAvatarPropertiesObserver, public KVClassifiedHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    ~KVClassifiedView() override
    {
        if (LLAvatarPropertiesProcessor::instanceExists()) { LLAvatarPropertiesProcessor::getInstance()->removeObserver(LLUUID(), this); }
    }

    // KVClassifiedHost
    void openAd(const LLUUID& creator, const LLUUID& classified, bool from_search, bool edit) override;
    void openList(const LLUUID& avatar) override;
    void newAd() override;

    // LLAvatarPropertiesObserver
    void processProperties(void* data, EAvatarProcessorType type) override;

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleKeyHere(KEY key, MASK mask) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

    void onStats(const LLUUID& id, const LLSD& result);
    void deleteAd(const LLUUID& id);

protected:
    friend class LLUICtrlFactory;
    KVClassifiedView(const Params& p) : LLView(p)
    {
        LLAvatarPropertiesProcessor::getInstance()->addObserver(LLUUID(), this);
    }

private:
    Ad* find(const LLUUID& id);
    Ad* cur() { return (mCur >= 0 && mCur < (S32)mAds.size()) ? mAds[mCur].get() : nullptr; }
    Ad* addAd(const LLUUID& id, const LLUUID& creator);
    void removeAt(S32 index);
    void askOwn();
    void askInfo(Ad& a);
    void askStats(Ad& a);
    void sendClick(const char* type, const Ad& a);
    std::string validate(Ad& a, bool publishing);
    void sendAd(Ad& a);
    void pickPicture();
    void toast(const std::string& text);
    void copy(const std::string& text, const std::string& done);

    // drawing
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void card(const LLRect& r, const LLColor4& tint);
    void cardTitle(S32 x, S32 y, const std::string& title, const std::string& note, S32 right);
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled);
    LLRect button(S32 right, S32 top, const std::string& label, bool main, S32 kind, bool enabled = true);
    S32 drawLinked(const LinkLayout& lay, LLFontDX* font, S32 x, S32 y, const LLColor4& base, S32 max_lines);
    void drawTabs();
    void drawEmpty();
    S32 cardDetails(Ad& a, S32 x, S32 y, S32 w);
    S32 cardWhere(Ad& a, S32 x, S32 y, S32 w);
    S32 cardListing(Ad& a, S32 x, S32 y, S32 w);
    S32 cardCategory(Ad& a, S32 x, S32 y, S32 w);
    S32 cardRating(Ad& a, S32 x, S32 y, S32 w);
    S32 cardPreview(Ad& a, S32 x, S32 y, S32 w);
    S32 cardStats(Ad& a, S32 x, S32 y, S32 w);
    void drawFooter(Ad& a, S32 foot_h);
    void drawConfirm(Ad& a);
    void drawToast();
    void syncEditors(Ad* a);
    void activate(const Hit& h);

    LLView* parentChild(const char* name);

    std::vector<std::unique_ptr<Ad>> mAds;
    S32 mCur = -1;
    bool mOwnAsked = false;
    bool mOwnLoaded = false;
    std::set<LLUUID> mAsked;                // the people whose lists this window asked for
    LLUUID mSelectFor;                      // select the first of this person's ads when they arrive

    LLUUID mEditorFor;                      // which ad the two text boxes hold
    LLRect mTitleRect;
    LLRect mDescRect;
    bool mEditWanted = false;
    bool mConfirm = false;
    LLHandle<LLFloater> mPickerHandle;
    std::string mError;
    F64 mRefreshAt = 0.0;
    LLUUID mRefreshId;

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

static LLDefaultChildRegistry::Register<KVClassifiedView> r("kv_classified_view");

static KVClassifiedView* findView()
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_classified");
    return fl ? fl->findChild<KVClassifiedView>("classified_view") : nullptr;
}

// +--------------------------------------------------------------------------+
// | DATA                                                                     |
// +--------------------------------------------------------------------------+

Ad* KVClassifiedView::find(const LLUUID& id)
{
    for (auto& a : mAds) { if (a->id == id) { return a.get(); } }
    return nullptr;
}

Ad* KVClassifiedView::addAd(const LLUUID& id, const LLUUID& creator)
{
    std::unique_ptr<Ad> a(new Ad());
    a->id = id;
    a->creator = creator;
    a->mine = creator == gAgentID;
    mAds.push_back(std::move(a));
    return mAds.back().get();
}

void KVClassifiedView::removeAt(S32 index)
{
    if (index < 0 || index >= (S32)mAds.size()) { return; }
    if (mAds[index]->id == mEditorFor) { mEditorFor.setNull(); }
    mAds.erase(mAds.begin() + index);
    if (mAds.empty()) { mCur = -1; }
    else if (mCur > index || mCur >= (S32)mAds.size()) { mCur = std::max(0, std::min(mCur - 1, (S32)mAds.size() - 1)); }
    mConfirm = false;
    mError.clear();
}

void KVClassifiedView::askOwn()
{
    if (mOwnAsked) { return; }
    mOwnAsked = true;
    mAsked.insert(gAgentID);
    LLAvatarPropertiesProcessor::getInstance()->sendAvatarClassifiedsRequest(gAgentID);
}

void KVClassifiedView::askInfo(Ad& a)
{
    LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(a.id);
    askStats(a);
}

// [S24] sends nothing until the region has the capability, so safe to call again; never re-requests the details
void KVClassifiedView::askStats(Ad& a)
{
    if (a.mine && !a.statsAsked && gAgent.getRegion())
    {
        const std::string url = gAgent.getRegion()->getCapability("SearchStatRequest");
        if (!url.empty())
        {
            a.statsAsked = true;
            LLSD body;
            body["classified_id"] = a.id;
            const LLUUID id = a.id;
            LLCoreHttpUtil::HttpCoroutineAdapter::callbackHttpPost(url, body, [id](const LLSD& result)
            {
                if (KVClassifiedView* v = findView()) { v->onStats(id, result); }
            });
        }
    }
}

void KVClassifiedView::onStats(const LLUUID& id, const LLSD& result)
{
    if (Ad* a = find(id))
    {
        a->teleports = result["teleport_clicks"].asInteger() + result["search_teleport_clicks"].asInteger();
        a->maps = result["map_clicks"].asInteger() + result["search_map_clicks"].asInteger();
        a->profiles = result["profile_clicks"].asInteger() + result["search_profile_clicks"].asInteger();
        a->haveStats = true;
    }
}

// the click reports the search statistics are made from; a click on your own ad counts too, as in the classic window
void KVClassifiedView::sendClick(const char* type, const Ad& a)
{
    if (!gAgent.getRegion()) { return; }
    const std::string url = gAgent.getRegion()->getCapability("SearchStatTracking");
    if (url.empty()) { return; }
    LLSD body;
    body["type"] = type;
    body["from_search"] = a.fromSearch;
    body["classified_id"] = a.id;
    body["parcel_id"] = a.parcel;
    body["dest_pos_global"] = a.pos.getValue();
    body["region_name"] = a.sim;
    LLCoreHttpUtil::HttpCoroutineAdapter::messageHttpPost(url, body, "SearchStatTracking Click report sent.", "SearchStatTracking Click report NOT sent.");
}

void KVClassifiedView::openAd(const LLUUID& creator, const LLUUID& classified, bool from_search, bool edit)
{
    mConfirm = false;
    mError.clear();
    if (creator == gAgentID) { askOwn(); }
    if (classified.isNull()) { return; }
    Ad* a = find(classified);
    if (!a)
    {
        a = addAd(classified, creator);
        a->fromSearch = from_search;
        askInfo(*a);
        if (!a->mine && creator.notNull())
        {
            // another person's ad: the click report that profile views make
            sendClick("profile", *a);
        }
    }
    for (S32 i = 0; i < (S32)mAds.size(); ++i) { if (mAds[i].get() == a) { mCur = i; } }
    (void)edit;
}

void KVClassifiedView::openList(const LLUUID& avatar)
{
    if (avatar.isNull()) { return; }
    mConfirm = false;
    if (avatar == gAgentID)
    {
        askOwn();
        if (mCur < 0 && !mAds.empty()) { mCur = 0; }
        return;
    }
    mSelectFor = avatar;
    if (mAsked.insert(avatar).second) { LLAvatarPropertiesProcessor::getInstance()->sendAvatarClassifiedsRequest(avatar); }
    else
    {
        for (S32 i = 0; i < (S32)mAds.size(); ++i) { if (mAds[i]->creator == avatar) { mCur = i; break; } }
    }
}

// a new classified at the place you stand, with what the parcel says about itself
void KVClassifiedView::newAd()
{
    askOwn();
    mConfirm = false;
    mError.clear();
    S32 mine = 0;
    for (auto& a : mAds) { if (a->mine) { ++mine; } }
    if (mine >= kMaxAds) { toast(kvtr("You have the most classifieds you can have")); return; }
    Ad* a = addAd(LLUUID::generateNewID(), gAgentID);
    a->isNew = true;
    a->mine = true;
    a->have = true;
    a->pos = gAgent.getPositionGlobal();
    a->price = kMinPrice;
    if (LLViewerRegion* region = gAgent.getRegion()) { a->sim = region->getName(); }
    if (LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel())
    {
        a->name = parcel->getName();
        a->desc = parcel->getDesc();
        a->img.set(parcel->getSnapshotID());
        a->parcelName = parcel->getName();
    }
    if (a->name.empty()) { a->name = a->sim; }
    if (!LLClassifiedInfo::sCategories.empty()) { a->category = LLClassifiedInfo::sCategories.begin()->first; }
    mCur = (S32)mAds.size() - 1;
    mEditorFor.setNull();
}

void KVClassifiedView::processProperties(void* data, EAvatarProcessorType type)
{
    if (!data) { return; }
    if (type == APT_CLASSIFIEDS)
    {
        const LLAvatarClassifieds* c = static_cast<const LLAvatarClassifieds*>(data);
        if (!mAsked.count(c->target_id)) { return; }
        bool first = true;
        for (const LLAvatarClassifieds::classified_data& cd : c->classifieds_list)
        {
            Ad* a = find(cd.classified_id);
            if (!a)
            {
                a = addAd(cd.classified_id, c->target_id);
                a->name = cd.name;
                askInfo(*a);
            }
            if (first && mSelectFor == c->target_id)
            {
                for (S32 i = 0; i < (S32)mAds.size(); ++i) { if (mAds[i].get() == a) { mCur = i; } }
                mSelectFor.setNull();
            }
            first = false;
        }
        if (c->target_id == gAgentID) { mOwnLoaded = true; }
        if (mCur < 0 && !mAds.empty()) { mCur = 0; }
    }
    else if (type == APT_CLASSIFIED_INFO)
    {
        const LLAvatarClassifiedInfo* c = static_cast<const LLAvatarClassifiedInfo*>(data);
        Ad* a = find(c->classified_id);
        if (!a) { return; }
        a->creator = c->creator_id;
        a->mine = c->creator_id == gAgentID;
        if (a->mine) { askOwn(); }      // your own ad that was asked for by its link brings the rest of yours as tabs
        a->isNew = false;
        a->have = true;
        a->name = c->name;
        a->desc = c->description;
        a->category = c->category;
        a->mature = is_cf_mature(c->flags);
        a->renew = is_cf_auto_renew(c->flags);
        a->price = c->price_for_listing;
        a->parcel = c->parcel_id;
        a->pos = c->pos_global;
        a->sim = c->sim_name;
        a->parcelName = c->parcel_name;
        a->created = c->creation_date;
        a->expires = c->expiration_date;
        a->img.set(c->snapshot_id);
        a->locChanged = false;
        askStats(*a);
        if (mEditorFor == a->id) { mEditorFor.setNull(); }   // the text boxes take what arrived
    }
}

// the same rules the classic window has: a name that starts with a letter or number, the least price, enough L$
std::string KVClassifiedView::validate(Ad& a, bool publishing)
{
    if (a.name.empty()) { return kvtr("A classified needs a title."); }
    if (!isalnum((unsigned char)a.name[0])) { return kvtr("The title must start with a letter or a number."); }
    if (publishing && a.isNew)
    {
        if (a.price < kMinPrice) { return kvtrf("The least a listing can cost is L$ [PRICE].", { { "[PRICE]", llformat("%d", kMinPrice) } }); }
        if (gStatusBar && gStatusBar->getBalance() < a.price) { return kvtrf("You do not have L$ [PRICE] for this listing.", { { "[PRICE]", llformat("%d", a.price) } }); }
    }
    return std::string();
}

void KVClassifiedView::sendAd(Ad& a)
{
    LLAvatarClassifiedInfo c;
    c.agent_id = gAgentID;
    c.classified_id = a.id;
    c.category = a.category;
    c.name = a.name;
    c.description = a.desc;
    c.parcel_id = a.locChanged ? LLUUID::null : a.parcel;      // the server finds the parcel of a new place
    c.snapshot_id = a.img.id;
    c.pos_global = a.pos;
    c.flags = pack_classified_flags_request(a.renew, false, a.mature, false);
    c.price_for_listing = a.price;
    LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoUpdate(&c);
    if (a.isNew)
    {
        a.isNew = false;
        a.created = (U32)std::time(nullptr);
        a.expires = a.created + kListingDays * 86400;
        toast(kvtr("Published"));
    }
    else { toast(kvtr("Saved")); }
    a.locChanged = false;
    // the details come back from the server a moment later
    mRefreshId = a.id;
    mRefreshAt = LLTimer::getElapsedSeconds() + 2.0;
}

void KVClassifiedView::deleteAd(const LLUUID& id)
{
    for (S32 i = 0; i < (S32)mAds.size(); ++i)
    {
        if (mAds[i]->id == id)
        {
            LLAvatarPropertiesProcessor::getInstance()->sendClassifiedDelete(id);
            removeAt(i);
            toast(kvtr("Classified deleted"));
            return;
        }
    }
}

void KVClassifiedView::pickPicture()
{
    Ad* a = cur();
    LLFloater* parent = getParentByType<LLFloater>();
    if (!a || !parent || !a->mine) { return; }
    if (LLFloater* open = mPickerHandle.get())
    {
        open->setMinimized(false);
        open->setVisibleAndFrontmost(true);
        return;
    }
    getWindow()->setCursor(UI_CURSOR_WAIT);
    LLFloaterTexturePicker* picker = new LLFloaterTexturePicker(this, a->img.id, LLUUID::null, a->img.id, false, false, kvtr("SELECT CLASSIFIED PICTURE"), PERM_NONE, PERM_NONE, false, NULL, PICK_TEXTURE);
    mPickerHandle = picker->getHandle();
    const LLUUID id = a->id;
    picker->setOnFloaterCommitCallback([this, id](LLTextureCtrl::ETexturePickOp op, LLPickerSource, const LLUUID& asset_id, const LLUUID&, const LLUUID&)
    {
        if (op != LLTextureCtrl::TEXTURE_SELECT) { return; }
        if (Ad* q = find(id)) { q->img.set(asset_id); }
    });
    picker->setLocalTextureEnabled(false);
    picker->setBakeTextureEnabled(false);
    picker->setCanApply(false, true, false);
    parent->addDependentFloater(mPickerHandle);
    picker->openFloater();
    picker->setFocus(true);
}

void KVClassifiedView::toast(const std::string& text)
{
    mToast = text;
    mToastUntil = LLTimer::getElapsedSeconds() + 2.2;
}

void KVClassifiedView::copy(const std::string& text, const std::string& done)
{
    if (LLWindow* w = getWindow()) { w->copyTextToClipboard(utf8str_to_wstring(text)); }
    toast(done);
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVClassifiedView::addHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.text = text;
    mHits.push_back(h);
}

void KVClassifiedView::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.07f), mix(kGlass, tint, 0.03f));
    outlineChamfer(r, 6, withAlpha(tint, 0.22f));
}

void KVClassifiedView::cardTitle(S32 x, S32 y, const std::string& title, const std::string& note, S32 right)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    // titles arrive in capitals: upper-casing here would not work on translated (UTF-8) text
    addText(mText, title, bold, x, y, mix(kTint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    if (!note.empty()) { addText(mText, note, sm, right, y, kMute, LLFontDX::RIGHT); }
}

// idle faint, lit under the pointer, fully lit while pressed; 'on' marks the chosen one of a group
void KVClassifiedView::chip(const LLRect& r, const std::string& label, bool on, bool enabled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (on || hover ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 8), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

// a button whose right edge is at 'right'; returns where it ended up so the next can sit to its left
LLRect KVClassifiedView::button(S32 right, S32 top, const std::string& label, bool main, S32 kind, bool enabled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 w = sm->getWidth(label) + 26;
    const LLRect r(right - w, top, right, top - (mLh + 10));
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : LLColor4(1.f, 1.f, 1.f, 0.07f)), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, main ? 0.32f : 0.16f)), false);
    addText(mText, label, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { addHit(r, kind); }
    return r;
}

// text with its web addresses coloured, underlined and clickable
S32 KVClassifiedView::drawLinked(const LinkLayout& lay, LLFontDX* font, S32 x, S32 y, const LLColor4& base, S32 max_lines)
{
    const S32 step = mLh + 2;
    const LLColor4 link = mix(mA, LLColor4(1.f, 1.f, 1.f, 1.f), 0.25f);
    for (const LinkSeg& sg : lay.segs)
    {
        if (sg.line >= max_lines) { break; }
        const S32 sy = y - sg.line * step;
        if (sg.url.empty())
        {
            addText(mText, sg.text, font, x + sg.x, sy, base);
            continue;
        }
        const S32 sw = font->getWidth(sg.text);
        const LLRect r(x + sg.x, sy, x + sg.x + sw, sy - mLh);
        const bool hov = over(r);
        const LLColor4 c = hov ? LLColor4(1.f, 1.f, 1.f, 1.f) : link;
        addText(mText, sg.text, font, x + sg.x, sy, c);
        dx_line_2d(r.mLeft, r.mBottom - 1, r.mRight, r.mBottom - 1, withAlpha(c, 0.7f));
        addHit(r, H_LINK, 0, sg.url);
        if (hov) { setToolTip(LLStringExplicit(sg.url)); }
    }
    return std::max(1, std::min(lay.lines, max_lines)) * step;
}

void KVClassifiedView::drawTabs()
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 tabs_h = mLh + 16;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, mH, mW, mH - tabs_h), kBar, true);
    dx_line_2d(0, mH - tabs_h, mW, mH - tabs_h, withAlpha(LLColor4(1.f, 1.f, 1.f, 1.f), 0.1f));

    // the colour scheme, the same as the other S24 windows
    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 18;
    const LLRect tr(mW - 6 - tw, mH - 4, mW - 6, mH - 4 - (mLh + 8));
    chip(tr, tl, false, true);
    addHit(tr, H_THEME);

    const bool can_new = mOwnLoaded || mOwnAsked;
    const S32 new_w = can_new ? sm->getWidth(kvtr("+ New")) + 22 : 0;
    const S32 avail = tr.mLeft - 10 - 6 - new_w;
    const S32 n = (S32)mAds.size();
    const S32 each = n > 0 ? std::clamp(avail / n, 80, 190) : 0;
    S32 x = 6;
    for (S32 i = 0; i < n; ++i)
    {
        if (x + each > tr.mLeft - 10 - new_w) { break; }
        const Ad& a = *mAds[i];
        const bool active = i == mCur;
        const LLRect r(x, mH - 4, x + each, mH - tabs_h + (active ? -1 : 1));
        const bool hov = over(r);
        if (active)
        {
            dx_rect_2d(r, kBg, true);
            dx_line_2d(r.mLeft, r.mBottom, r.mLeft, r.mTop, withAlpha(mA, 0.4f));
            dx_line_2d(r.mRight, r.mBottom, r.mRight, r.mTop, withAlpha(mA, 0.4f));
            dx_line_2d(r.mLeft, r.mTop, r.mRight, r.mTop, withAlpha(mA, 0.4f));
        }
        else { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, hov ? 0.08f : 0.035f), true); }
        const LLColor4 dot = a.isNew ? kWarn : (!a.have ? kMute : (a.expired() ? kBad : kGood));
        fillCircle((F32)r.mLeft + 11.f, (F32)(r.mTop + r.mBottom) / 2.f, 4.f, dot, 16);
        const std::string name = a.name.empty() ? (a.have || a.isNew ? std::string(kvtr("Untitled")) : std::string("...")) : a.name;
        addText(mText, fitText(sm, name, each - 44), sm, r.mLeft + 22, (r.mTop + r.mBottom) / 2, active ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        addHit(r, H_TAB, i);
        if (active || hov)
        {
            const LLRect xr(r.mRight - 20, r.mTop - 2, r.mRight - 4, r.mBottom + 2);
            addText(mText, "x", sm, (xr.mLeft + xr.mRight) / 2, (xr.mTop + xr.mBottom) / 2, over(xr) ? kBad : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
            addHit(xr, H_TABX, i);
        }
        x += each + 2;
    }
    if (can_new)
    {
        const LLRect r(x + 4, mH - 5, x + 4 + new_w, mH - 5 - (mLh + 8));
        chip(r, kvtr("+ New"), false, true);
        addHit(r, H_NEW);
    }
}

void KVClassifiedView::drawEmpty()
{
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 cx = mW / 2;
    const S32 cy = (mH - (mLh + 16)) / 2 + 20;
    const bool waiting = mOwnAsked && !mOwnLoaded;
    addText(mText, waiting ? kvtr("Loading your classifieds...") : kvtr("No classifieds yet"), bold, cx, cy, kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (!waiting)
    {
        addText(mText, fitText(sm, kvtr("Write one to show a place, a shop or a service in search."), mW - 16), sm, cx, cy - 22, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        const S32 w = sm->getWidth(kvtr("New classified")) + 30;
        const LLRect r(cx - w / 2, cy - 44, cx + w / 2, cy - 44 - (mLh + 10));
        chip(r, kvtr("New classified"), true, true);
        addHit(r, H_NEW);
    }
}

// +--------------------------------------------------------------------------+
// | THE CARDS                                                                |
// +--------------------------------------------------------------------------+

S32 KVClassifiedView::cardDetails(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 pic_w = 150;
    const S32 pic_h = 112;
    const bool edit = a.mine;
    const S32 left_h = pic_h + (edit ? 6 + 2 * (mLh + 8) + 6 : 0);
    const S32 content = std::max(left_h, 176);
    const S32 h = 10 + mBh + 8 + content + 10;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("PICTURE AND DETAILS"), "", x + w - 12);
    const S32 top = y - 10 - mBh - 8;

    const LLRect ir(x + 12, top, x + 12 + pic_w, top - pic_h);
    a.img.draw(ir, tintFor(a.name));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(ir, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
    if (a.img.id.isNull()) { addText(mText, fitText(sm, kvtr("No picture"), pic_w - 6), sm, (ir.mLeft + ir.mRight) / 2, (ir.mTop + ir.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER); }
    if (edit)
    {
        const LLRect c1(ir.mLeft, ir.mBottom - 6, ir.mRight, ir.mBottom - 6 - (mLh + 8));
        chip(c1, kvtr("Change picture"), false, true);
        addHit(c1, H_PIC, 0);
        const LLRect c2(ir.mLeft, c1.mBottom - 4, ir.mRight, c1.mBottom - 4 - (mLh + 8));
        chip(c2, kvtr("Use parcel picture"), false, true);
        addHit(c2, H_PIC, 1);
    }

    const S32 x1 = ir.mRight + 12;
    const S32 rw = x + w - 12 - x1;
    if (edit)
    {
        addText(mText, kvtr("Title"), sm, x1, top, kMute);
        addText(mText, llformat("%d / 30", (S32)a.name.length()), sm, x1 + rw, top, kMute, LLFontDX::RIGHT);
        const S32 ty = top - (mLh + 4);
        mTitleRect = LLRect(x1, ty, x1 + rw, ty - (mLh + 10));
        const S32 dy = ty - (mLh + 10) - 10;
        addText(mText, kvtr("Description"), sm, x1, dy, kMute);
        addText(mText, llformat("%d / 256", (S32)a.desc.length()), sm, x1 + rw, dy, kMute, LLFontDX::RIGHT);
        mDescRect = LLRect(x1, dy - (mLh + 4), x1 + rw, top - content);
        mEditWanted = true;
    }
    else
    {
        addText(mText, fitText(bold, a.name.empty() ? std::string("...") : a.name, rw), bold, x1, top, kText);
        const LinkLayout lay = layoutLinked(sm, a.desc.empty() ? std::string(a.have ? kvtr("No description.") : kvtr("Loading...")) : a.desc, rw);
        const S32 max_lines = std::max(1, (content - (mBh + 8)) / (mLh + 2));
        drawLinked(lay, sm, x1, top - (mBh + 8), a.desc.empty() ? kMute : kDim, max_lines);
    }
    return y - h;
}

S32 KVClassifiedView::cardWhere(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const LinkLayout lay = layoutLinked(sm, placeText(a), w - 24);
    const S32 lines = std::min(lay.lines, 2);
    const S32 h = 10 + mBh + 8 + lines * (mLh + 2) + (a.mine ? 8 + mLh + 8 : 0) + 12;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("WHERE IT POINTS"), "", x + w - 12);
    drawLinked(lay, sm, x + 12, y - 10 - mBh - 8, kText, 2);
    if (a.mine)
    {
        const S32 bw = sm->getWidth(kvtr("Set to my location")) + 26;
        const LLRect r(x + 12, y - 10 - mBh - 8 - lines * (mLh + 2) - 8, x + 12 + bw, y - 10 - mBh - 8 - lines * (mLh + 2) - 8 - (mLh + 8));
        chip(r, kvtr("Set to my location"), false, true);
        addHit(r, H_SETLOC);
    }
    return y - h;
}

S32 KVClassifiedView::cardListing(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool live = !a.isNew && a.have && !a.expired();
    const S32 row = mLh + 6;
    S32 rows = a.isNew ? 1 : 3;
    if (!a.mine) { rows = 2; }
    const S32 price_h = a.isNew ? mLh + 14 + (mLh + 10) + 6 : 0;
    const S32 renew_h = a.mine ? mLh + 18 : 0;
    const S32 bar_h = live && a.mine ? 14 : 0;
    const S32 h = 10 + mBh + 8 + rows * row + bar_h + price_h + renew_h + 10;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("LISTING"), "", x + w - 12);
    S32 ly = y - 10 - mBh - 8;
    auto kv = [&](const std::string& k, const std::string& v, const LLColor4& c)
    {
        addText(mText, k, sm, x + 14, ly, kMute);
        addText(mText, v, sm, x + w - 14, ly, c, LLFontDX::RIGHT);
        ly -= row;
    };
    if (a.isNew) { kv(kvtr("Status"), kvtr("Not published yet"), kWarn); }
    else if (!a.have) { kv(kvtr("Status"), kvtr("Loading..."), kMute); }
    else if (a.expired()) { kv(kvtr("Status"), kvtr("Expired"), kBad); }
    else
    {
        std::string live_text = kvtr("Live");
        if (a.mine) { live_text = a.daysLeft() == 1 ? std::string(kvtr("Live, 1 day left")) : kvtrf("Live, [COUNT] days left", { { "[COUNT]", llformat("%d", a.daysLeft()) } }); }
        kv(kvtr("Status"), live_text, kGood);
    }
    if (!a.isNew)
    {
        kv(kvtr("Listed on"), dateOf(a.created), kText);
        if (a.mine) { kv(a.expired() ? kvtr("Expired on") : kvtr("Expires"), dateOf(a.expires), kText); }
    }
    if (bar_h)
    {
        const LLRect br(x + 14, ly + 2, x + w - 14, ly - 4);
        dx_rect_2d(br, LLColor4(1.f, 1.f, 1.f, 0.1f), true);
        const F32 f = std::clamp((F32)a.daysLeft() / (F32)kListingDays, 0.f, 1.f);
        dx_rect_2d(LLRect(br.mLeft, br.mTop, br.mLeft + (S32)(f * br.getWidth()), br.mBottom), mA, true);
        ly -= 14;
    }
    if (a.isNew)
    {
        addText(mText, kvtr("Price for this listing"), sm, x + 14, ly - 2, kMute);
        ly -= mLh + 14;
        S32 bx = x + 14;
        auto step = [&](const char* label, S32 delta)
        {
            const S32 bw = sm->getWidth(label) + 18;
            const LLRect r(bx, ly, bx + bw, ly - (mLh + 10));
            chip(r, label, false, true);
            addHit(r, H_PRICE, delta);
            bx += bw + 4;
        };
        step("-50", -50);
        step("-10", -10);
        const std::string price = llformat("L$ %d", a.price);
        const S32 pw = std::max(70, sm->getWidth(price) + 20);
        const LLRect pr(bx, ly, bx + pw, ly - (mLh + 10));
        dx_rect_2d(pr, LLColor4(0.f, 0.f, 0.f, 0.3f), true);
        dx_rect_2d(pr, LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(mText, price, LLFontDX::getFontSansSerifBold(), (pr.mLeft + pr.mRight) / 2, (pr.mTop + pr.mBottom) / 2, kWarn, LLFontDX::HCENTER, LLFontDX::VCENTER);
        bx += pw + 4;
        step("+10", 10);
        step("+50", 50);
        ly -= mLh + 16;
    }
    else if (a.mine && a.have)
    {
        // what it cost is fixed once it is published
    }
    if (a.mine)
    {
        const S32 mid = ly - (mLh + 18) / 2 + 4;
        addText(mText, kvtr("Renew automatically"), sm, x + 14, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
        drawSwitch(x + w - 14, mid, a.renew, kGlass, mA);
        addHit(LLRect(x + 8, ly, x + w - 8, ly - (mLh + 18)), H_RENEW);
    }
    return y - h;
}

S32 KVClassifiedView::cardCategory(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const auto& cats = LLClassifiedInfo::sCategories;
    const S32 n = (S32)cats.size();
    const S32 cols = 2;
    const S32 rows = std::max(1, (n + cols - 1) / cols);
    const S32 ch = mLh + 10;
    const S32 h = 10 + mBh + 8 + (n == 0 ? mLh : rows * (ch + 6)) + 6;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("CATEGORY"), "", x + w - 12);
    if (n == 0)
    {
        addText(mText, fitText(sm, kvtr("The categories are still loading."), w - 28), sm, x + 14, y - 10 - mBh - 8, kMute);
        return y - h;
    }
    const S32 cw = (w - 24 - 6) / cols;
    S32 i = 0;
    for (const auto& kv : cats)
    {
        const S32 col = i % cols;
        const S32 row = i / cols;
        const LLRect r(x + 12 + col * (cw + 6), y - 10 - mBh - 8 - row * (ch + 6), x + 12 + col * (cw + 6) + cw, y - 10 - mBh - 8 - row * (ch + 6) - ch);
        chip(r, kv.second, a.category == kv.first, a.mine);
        if (a.mine) { addHit(r, H_CAT, (S32)kv.first); }
        ++i;
    }
    return y - h;
}

S32 KVClassifiedView::cardRating(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 bh = 44;
    const S32 h = 10 + mBh + 8 + bh + 12;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("CONTENT RATING"), "", x + w - 12);
    const S32 bw = (w - 24 - 8) / 2;
    for (S32 i = 0; i < 2; ++i)
    {
        const bool mature = i == 1;
        const bool on = a.mature == mature;
        const LLRect r(x + 12 + i * (bw + 8), y - 10 - mBh - 8, x + 12 + i * (bw + 8) + bw, y - 10 - mBh - 8 - bh);
        const bool hov = a.mine && over(r);
        const bool down = hov && lit(r);
        dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.30f) : (hov ? withAlpha(mA, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
        dx_rect_2d(r, on || hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        const LLColor4 badge = mature ? LLColor4(0.85f, 0.64f, 0.11f, 1.f) : LLColor4(0.18f, 0.62f, 0.35f, 1.f);
        const S32 cy = (r.mTop + r.mBottom) / 2;
        fillCircle((F32)r.mLeft + 20.f, (F32)cy, 11.f, badge, 24);
        addText(mText, mature ? "M" : "G", bold, r.mLeft + 20, cy, LLColor4(1.f, 1.f, 1.f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        addText(mText, mature ? LLTrans::getString("SIM_ACCESS_MATURE") : LLTrans::getString("SIM_ACCESS_PG"), bold, r.mLeft + 38, cy + 7, on ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(mText, fitText(sm, mature ? kvtr("Mature regions") : kvtr("Everyone"), bw - 42), sm, r.mLeft + 38, cy - 8, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (a.mine) { addHit(r, H_RATE, mature ? 1 : 0); }
    }
    return y - h;
}

// the card as search shows it
S32 KVClassifiedView::cardPreview(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const S32 iw = 96;
    const S32 ih = 72;
    const S32 h = 10 + mBh + 8 + ih + 12;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("IN SEARCH"), kvtr("preview"), x + w - 12);
    const LLRect ir(x + 12, y - 10 - mBh - 8, x + 12 + iw, y - 10 - mBh - 8 - ih);
    a.img.draw(ir, tintFor(a.name));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(ir, LLColor4(1.f, 1.f, 1.f, 0.2f), false);
    const S32 tx = ir.mRight + 10;
    const S32 tr = x + w - 12 - tx;
    S32 ty = ir.mTop;
    addText(mText, fitText(bold, a.name.empty() ? std::string(kvtr("Untitled")) : a.name, tr), bold, tx, ty, kText);
    ty -= mBh + 2;
    addText(mText, fitText(sm, a.sim.empty() ? std::string(kvtr("No place set")) : a.sim, tr), sm, tx, ty, kDim);
    ty -= mLh + 4;
    const auto it = LLClassifiedInfo::sCategories.find(a.category);
    const std::string cat = it != LLClassifiedInfo::sCategories.end() ? it->second : std::string();
    addText(mText, fitText(sm, cat + (cat.empty() ? "" : "  |  ") + (a.mature ? LLTrans::getString("SIM_ACCESS_MATURE") : LLTrans::getString("SIM_ACCESS_PG")), tr), sm, tx, ty, kMute);
    ty -= mLh + 4;
    addText(mText, llformat("L$ %d", a.price), sm, tx, ty, kWarn);
    return y - h;
}

S32 KVClassifiedView::cardStats(Ad& a, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const S32 th = mLh + 30;
    const S32 h = 10 + mBh + 8 + th + 12;
    card(LLRect(x, y, x + w, y - h), kTint);
    cardTitle(x + 12, y - 8, kvtr("PERFORMANCE"), a.haveStats ? std::string(kvtr("clicks so far")) : std::string(), x + w - 12);
    const S32 tw = (w - 24 - 12) / 3;
    const char* const labels[3] = { KVTR_NOOP("Teleports"), KVTR_NOOP("Map clicks"), KVTR_NOOP("Profile clicks") };
    const S32 vals[3] = { a.teleports, a.maps, a.profiles };
    for (S32 i = 0; i < 3; ++i)
    {
        const LLRect r(x + 12 + i * (tw + 6), y - 10 - mBh - 8, x + 12 + i * (tw + 6) + tw, y - 10 - mBh - 8 - th);
        dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.05f), true);
        dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.12f), false);
        addText(mText, a.haveStats ? llformat("%d", vals[i]) : std::string("-"), big, (r.mLeft + r.mRight) / 2, r.mTop - 6, kText, LLFontDX::HCENTER);
        addText(mText, fitText(sm, kvtr(labels[i]), tw - 4), sm, (r.mLeft + r.mRight) / 2, r.mBottom + mLh + 4, kMute, LLFontDX::HCENTER);
    }
    return y - h;
}

// +--------------------------------------------------------------------------+
// | FOOTER, CONFIRMATION, EDITORS                                            |
// +--------------------------------------------------------------------------+

void KVClassifiedView::drawFooter(Ad& a, S32 foot_h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, foot_h, mW, 0), kBar, true);
    dx_line_2d(0, foot_h, mW, foot_h, LLColor4(1.f, 1.f, 1.f, 0.1f));
    const S32 top = foot_h - kPad;
    S32 right = mW - kPad;
    S32 left_limit = kPad;
    if (a.mine)
    {
        const std::string primary = a.isNew ? kvtrf("Publish for L$ [PRICE]", { { "[PRICE]", llformat("%d", a.price) } }) : std::string(kvtr("Save changes"));
        const LLRect p = button(right, top, primary, true, H_PRIMARY, a.have || a.isNew);
        right = p.mLeft - 8;
        const LLRect d = button(right, top, a.isNew ? kvtr("Discard") : kvtr("Delete"), false, H_DELETE);
        right = d.mLeft - 8;
        if (!a.isNew) { const LLRect c = button(right, top, kvtr("Copy link"), false, H_COPYURL); right = c.mLeft - 8; }
    }
    else
    {
        const bool have_pos = !a.pos.isExactlyZero();
        const LLRect t = button(right, top, kvtr("Teleport"), true, H_TP, have_pos);
        right = t.mLeft - 8;
        const LLRect m = button(right, top, kvtr("Map"), false, H_MAP, have_pos);
        right = m.mLeft - 8;
        const LLRect c = button(right, top, kvtr("Copy link"), false, H_COPYURL);
        right = c.mLeft - 8;
        if (a.creator.notNull()) { const LLRect pr = button(right, top, kvtr("Creator's profile"), false, H_PROFILE); right = pr.mLeft - 8; }
    }
    // a message on the left: what is wrong, or what the window did
    std::string msg = mError;
    LLColor4 col = kBad;
    if (msg.empty() && a.mine && a.isNew) { msg = kvtr("Not published yet. It stays here until you publish or discard it."); col = kMute; }
    else if (msg.empty() && a.mine && a.expired()) { msg = kvtr("This classified has expired. Saving does not list it again."); col = kWarn; }
    if (!msg.empty()) { addText(mText, fitText(sm, msg, right - left_limit), sm, left_limit, top - (mLh + 10) / 2 + mLh / 2, col); }
}

void KVClassifiedView::drawConfirm(Ad& a)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    flushText(mText);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(getLocalRect(), LLColor4(0.f, 0.f, 0.f, 0.66f), true);
    mHits.clear();
    const S32 w = 400;
    const S32 row = mLh + 8;
    const S32 h = 14 + mBh + 12 + (mLh + 6) + 3 * row + 14 + (mLh + 10) + 14;
    const LLRect r((mW - w) / 2, (mH + h) / 2, (mW + w) / 2, (mH - h) / 2);
    card(r, kTint);
    addText(mText, kvtr("PUBLISH THIS CLASSIFIED"), bold, r.mLeft + 16, r.mTop - 14, mix(kTint, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f));
    S32 y = r.mTop - 14 - mBh - 12;
    addText(mText, fitText(bold, a.name, w - 32), bold, r.mLeft + 16, y, kText);
    y -= mLh + 6 + 4;
    const S32 balance = gStatusBar ? gStatusBar->getBalance() : 0;
    auto kv = [&](const std::string& k, const std::string& v, const LLColor4& c)
    {
        addText(mText, k, sm, r.mLeft + 16, y, kMute);
        addText(mText, v, sm, r.mRight - 16, y, c, LLFontDX::RIGHT);
        y -= row;
    };
    kv(kvtr("Listed for"), kvtrf("[COUNT] days", { { "[COUNT]", llformat("%d", kListingDays) } }), kText);
    kv(kvtr("Charged now"), llformat("L$ %d", a.price), kWarn);
    kv(kvtr("Balance after"), llformat("L$ %d", balance - a.price), kText);
    y -= 6;
    const LLRect ok = button(r.mRight - 16, y - 4, kvtrf("Pay L$ [PRICE] and publish", { { "[PRICE]", llformat("%d", a.price) } }), true, H_CONF_OK);
    button(ok.mLeft - 8, y - 4, kvtr("Cancel"), false, H_CONF_CANCEL);
    flushText(mText);
}

void KVClassifiedView::drawToast()
{
    if (LLTimer::getElapsedSeconds() >= mToastUntil || mToast.empty()) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 w = sm->getWidth(mToast) + 28;
    const LLRect r((mW - w) / 2, 70, (mW + w) / 2, 70 - (mLh + 14));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(r, kBar, true);
    dx_rect_2d(r, withAlpha(kGood, 0.8f), false);
    addText(mText, mToast, sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, LLColor4(0.84f, 1.f, 0.95f, 1.f), LLFontDX::HCENTER, LLFontDX::VCENTER);
    flushText(mText);
}

// the two real text boxes sit over the title and the description of your own ad, and are hidden otherwise
void KVClassifiedView::syncEditors(Ad* a)
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLLineEditor* te = fl->findChild<LLLineEditor>("edit_title");
    LLTextEditor* ed = fl->findChild<LLTextEditor>("edit_desc");
    if (!te || !ed) { return; }
    if (!a || !a->mine || !mEditWanted || mConfirm)
    {
        if (te->getVisible()) { te->setVisible(false); }
        if (ed->getVisible()) { ed->setVisible(false); }
        return;
    }
    // what is typed goes into the ad; a freshly loaded ad goes into the boxes
    if (mEditorFor == a->id)
    {
        a->name = te->getText();
        a->desc = ed->getValue().asString();
    }
    else
    {
        te->setText(LLStringExplicit(a->name));
        ed->setText(LLStringExplicit(a->desc));
        mEditorFor = a->id;
        if (a->isNew) { te->setFocus(true); }
    }
    LLRect tr = mTitleRect;
    tr.translate(getRect().mLeft, getRect().mBottom);
    LLRect dr = mDescRect;
    dr.translate(getRect().mLeft, getRect().mBottom);
    if (!(te->getRect() == tr)) { te->setShape(tr); }
    if (!(ed->getRect() == dr)) { ed->setShape(dr); }
    if (!te->getVisible()) { te->setVisible(true); }
    if (!ed->getVisible()) { ed->setVisible(true); }
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVClassifiedView::draw()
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
    mEditWanted = false;
    setToolTip(LLStringExplicit(std::string()));    // a hover sets its own again below

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, mA, mB);
    LLLocalClipRect clip(rect);

    if (mRefreshAt > 0.0 && LLTimer::getElapsedSeconds() >= mRefreshAt)
    {
        mRefreshAt = 0.0;
        if (Ad* r2 = find(mRefreshId)) { LLAvatarPropertiesProcessor::getInstance()->sendClassifiedInfoRequest(r2->id); }
    }

    Ad* a = cur();
    // a new ad has the first category until another is chosen
    if (a && a->mine && a->category == 0 && !LLClassifiedInfo::sCategories.empty() && (a->isNew || !a->have))
    {
        a->category = LLClassifiedInfo::sCategories.begin()->first;
    }

    drawTabs();
    const S32 tabs_h = mLh + 16;
    const S32 foot_h = mLh + 10 + 2 * kPad;
    if (!a)
    {
        drawEmpty();
    }
    else
    {
        const S32 top = mH - tabs_h - 10;
        const S32 lw = mW - 3 * kPad - kRightW;
        const S32 lx = kPad;
        const S32 rx = lx + lw + kPad;
        S32 y = top;
        y = cardDetails(*a, lx, y, lw) - 10;
        y = cardWhere(*a, lx, y, lw) - 10;
        cardListing(*a, lx, y, lw);
        S32 y2 = top;
        y2 = cardCategory(*a, rx, y2, kRightW) - 10;
        y2 = cardRating(*a, rx, y2, kRightW) - 10;
        y2 = cardPreview(*a, rx, y2, kRightW) - 10;
        if (a->mine && !a->isNew && a->have)
        {
            askStats(*a);       // [S24] picks up a capability that arrived after the details
            cardStats(*a, rx, y2, kRightW);
        }
        drawFooter(*a, foot_h);
    }
    flushText(mText);
    if (a && mConfirm) { drawConfirm(*a); }
    syncEditors(a);
    drawToast();
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVClassifiedView::activate(const Hit& h)
{
    Ad* a = cur();
    switch (h.kind)
    {
    case H_TAB:
        if (h.a >= 0 && h.a < (S32)mAds.size() && h.a != mCur) { mCur = h.a; mError.clear(); mConfirm = false; }
        break;
    case H_TABX:
        removeAt(h.a);
        break;
    case H_NEW:
        newAd();
        break;
    case H_THEME:
        gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount);
        break;
    case H_LINK:
        LLWeb::loadURLExternal(h.text);
        break;
    case H_CONF_CANCEL:
        mConfirm = false;
        break;
    case H_CONF_OK:
        mConfirm = false;
        if (a) { sendAd(*a); }
        break;
    default:
        break;
    }
    if (!a) { return; }
    switch (h.kind)
    {
    case H_CAT:
        if (a->mine) { a->category = (U32)h.a; }
        break;
    case H_RATE:
        if (a->mine) { a->mature = h.a != 0; }
        break;
    case H_RENEW:
        if (a->mine) { a->renew = !a->renew; }
        break;
    case H_PRICE:
        if (a->mine && a->isNew) { a->price = std::clamp(a->price + h.a, 0, 1000000); mError.clear(); }
        break;
    case H_SETLOC:
        if (a->mine)
        {
            a->pos = gAgent.getPositionGlobal();
            if (LLViewerRegion* region = gAgent.getRegion()) { a->sim = region->getName(); }
            a->parcelName.clear();
            if (LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel()) { a->parcelName = parcel->getName(); }
            a->locChanged = true;
        }
        break;
    case H_PIC:
        if (!a->mine) { break; }
        if (h.a == 0) { pickPicture(); }
        else if (LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel()) { a->img.set(parcel->getSnapshotID()); }
        break;
    case H_PRIMARY:
        if (!a->mine) { break; }
        mError = validate(*a, true);
        if (mError.empty())
        {
            if (a->isNew) { mConfirm = true; }
            else { sendAd(*a); }
        }
        break;
    case H_DELETE:
        if (!a->mine) { break; }
        if (a->isNew) { removeAt(mCur); toast(kvtr("Discarded")); }
        else
        {
            LLSD args;
            args["NAME"] = a->name;
            const LLUUID id = a->id;
            LLNotificationsUtil::add("DeleteClassified", args, LLSD(), [id](const LLSD& notification, const LLSD& response)
            {
                if (LLNotificationsUtil::getSelectedOption(notification, response) == 0)
                {
                    if (KVClassifiedView* v = findView()) { v->deleteAd(id); }
                }
            });
        }
        break;
    case H_COPYURL:
        copy("secondlife:///app/classified/" + a->id.asString() + "/about", kvtr("Copied classified link"));
        break;
    case H_TP:
        if (!a->pos.isExactlyZero())
        {
            sendClick("teleport", *a);
            gAgent.teleportViaLocation(a->pos);
            LLFloaterWorldMap::getInstance()->trackLocation(a->pos);
        }
        break;
    case H_MAP:
        if (!a->pos.isExactlyZero())
        {
            sendClick("map", *a);
            LLFloaterWorldMap::getInstance()->trackLocation(a->pos);
            LLFloaterReg::showInstance("world_map", "center");
        }
        break;
    case H_PROFILE:
        LLAvatarActions::showProfile(a->creator);
        break;
    default:
        break;
    }
}

bool KVClassifiedView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        activate(h);
        return true;
    }
    if (mConfirm) { return true; }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVClassifiedView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    mPressed = false;
    return LLView::handleMouseUp(x, y, mask);
}

bool KVClassifiedView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

void KVClassifiedView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVClassifiedView::handleKeyHere(KEY key, MASK mask)
{
    if (key == KEY_ESCAPE && mConfirm)
    {
        mConfirm = false;
        return true;
    }
    return LLView::handleKeyHere(key, mask);
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVClassified::LLFloaterKVClassified(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVClassified::postBuild()
{
    return true;
}

void LLFloaterKVClassified::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

static void handleOpenKey(const LLSD& key, KVClassifiedHost* host)
{
    if (!host) { return; }
    if (key.isMap() && key.has("new")) { host->newAd(); }
    else if (key.isMap() && key.has("list_id")) { host->openList(key["list_id"].asUUID()); }
    else if (key.isMap() && key.has("classified_id")) { host->openAd(key["creator_id"].asUUID(), key["classified_id"].asUUID(), key["from_search"].asBoolean(), key["edit"].asBoolean()); }
    else { host->openList(gAgentID); }
}

void LLFloaterKVClassified::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    handleOpenKey(key, dynamic_cast<KVClassifiedHost*>(findChild<LLView>("classified_view")));
}

// a window that is popped out must not be shown again in the main window: the request goes to it where it is
static void dispatch(const LLSD& key)
{
    if (LLFloaterPopoutManager::isPoppedOut("kv_classified"))
    {
        if (LLFloater* fl = LLFloaterReg::findInstance("kv_classified"))
        {
            if (KVClassifiedHost* host = dynamic_cast<KVClassifiedHost*>(fl->findChild<LLView>("classified_view")))
            {
                handleOpenKey(key, host);
                return;
            }
        }
    }
    LLFloaterReg::showInstance("kv_classified", key);
}

// static
void LLFloaterKVClassified::showAd(const LLUUID& creator, const LLUUID& classified, bool from_search, bool edit)
{
    LLSD key;
    key["creator_id"] = creator;
    key["classified_id"] = classified;
    key["from_search"] = from_search;
    key["edit"] = edit;
    dispatch(key);
}

// static
void LLFloaterKVClassified::showList(const LLUUID& avatar)
{
    LLSD key;
    key["list_id"] = avatar;
    dispatch(key);
}

// static
void LLFloaterKVClassified::showNew()
{
    LLSD key;
    key["new"] = true;
    dispatch(key);
}

// +--------------------------------------------------------------------------+
// | secondlife:///app/classified                                             |
// +--------------------------------------------------------------------------+

// app/classified/create, app/classified/{id}/about and app/classified/{id}/edit
class LLClassifiedHandler : public LLCommandHandler
{
public:
    // throttle calls from untrusted browsers
    LLClassifiedHandler() : LLCommandHandler("classified", UNTRUSTED_THROTTLE) {}

    bool canHandleUntrusted(const LLSD& params, const LLSD& query_map, LLMediaCtrl* web, const std::string& nav_type) override
    {
        if (params.size() < 1) { return true; }      // don't block, will fail later
        if (nav_type == NAV_TYPE_CLICKED || nav_type == NAV_TYPE_EXTERNAL) { return true; }
        return params[0].asString() != "create";
    }

    bool handle(const LLSD& params, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web) override
    {
        if (LLStartUp::getStartupState() < STATE_STARTED) { return true; }
        if (!LLUI::getInstance()->mSettingGroups["config"]->getBOOL("EnableClassifieds"))
        {
            LLNotificationsUtil::add("NoClassifieds", LLSD(), LLSD(), std::string("SwitchToStandardSkinAndQuit"));
            return true;
        }
        if (params.size() == 1 && params[0].asString() == "create")
        {
            LLFloaterKVClassified::showNew();
            return true;
        }
        if (params.size() < 2) { return false; }
        LLUUID classified_id;
        if (!classified_id.set(params[0], false)) { return false; }
        const std::string verb = params[1].asString();
        if (verb == "about")
        {
            // the window asks the server for the ad, and knows whose it is when it arrives
            LLFloaterKVClassified::showAd(LLUUID::null, classified_id, true, false);
            return true;
        }
        if (verb == "edit")
        {
            LLFloaterKVClassified::showAd(gAgentID, classified_id, false, true);
            return true;
        }
        return false;
    }
};
LLClassifiedHandler gClassifiedHandler;
