/**
 * @file kvplaces.cpp
 * @brief S24 Places: your landmarks, the places you have visited and the place you are in, in one window that can pop out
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

#include "kvplaces.h"
#include "kvlang.h"
#include "kvprofile.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "llagent.h"
#include "llagentpicksinfo.h"
#include "message.h"
#include "llagentui.h"
#include "llavataractions.h"
#include "llavatarname.h"
#include "llavatarnamecache.h"
#include "llclipboard.h"
#include "llcachename.h"
#include "llfloaterpopout.h"
#include "llfloaterprofile.h"
#include "llfloaterreg.h"
#include "llfloatersidepanelcontainer.h"
#include "llfloaterworldmap.h"
#include "llfocusmgr.h"
#include "llfontdx.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llavatarpropertiesprocessor.h"
#include "llgroupactions.h"
#include "lllandmarkactions.h"
#include "lllandmarklist.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llnotificationsutil.h"
#include "llregionflags.h"
#include "llremoteparcelrequest.h"
#include "lltexteditor.h"
#include "llparcel.h"
#include "llregionhandle.h"
#include "llslurl.h"
#include "llteleporthistorystorage.h"
#include "lltimer.h"
#include "llviewerinventory.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llviewercontrol.h"
#include "llworldmap.h"

#include <algorithm>
#include <ctime>
#include <functional>
#include <map>
#include <set>

// +--------------------------------------------------------------------------+
// | S24 Places                                                               |
// |                                                                          |
// | Landmarks (the folders of the inventory, with the favourites), Visited   |
// | (the teleport history by day) and Here (the parcel you are in). A place  |
// | looks the same wherever it is listed. Nothing is stored here: a landmark |
// | is still its inventory item, and the actions are the classic ones.       |
// | Buttons, chips, switches and focus rings take the DISP colour; each tab  |
// | keeps its own colour for its icon, its headers and the open row.         |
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

    enum Tab { T_LAND = 0, T_VISIT, T_HERE, T_COUNT };
    const char* const kTabName[T_COUNT] = { KVTR_NOOP("Landmarks"), KVTR_NOOP("Visited"), KVTR_NOOP("Here") };
    const U32 kTabColors[T_COUNT] = { 0x5AD1FF, 0xFF6AC8, 0x3DDC97 };

    enum HitKind { H_TAB, H_THEME, H_ROW, H_FOLDER, H_STAR, H_ACT, H_CHIP, H_SORT, H_NEWFOLDER, H_SCROLL };

    enum Act
    {
        A_TELEPORT = 1, A_MAP, A_COPY, A_EDIT, A_DELETE, A_REMOVE, A_LANDMARK, A_CLEAR, A_PARCEL, A_HERE_LM, A_HERE_LINK
    };

    enum Sort { S_NAME = 0, S_DISTANCE, S_NEWEST, S_COUNT };
    const char* const kSortedBy[S_COUNT] = { KVTR_NOOP("sorted by name"), KVTR_NOOP("sorted by distance"), KVTR_NOOP("sorted by newest") };
    const char* const kSortToast[S_COUNT] = { KVTR_NOOP("Sorted by name"), KVTR_NOOP("Sorted by distance"), KVTR_NOOP("Sorted by newest") };
    // the days of the history; the English is the value, translated where it is drawn
    const char* const kDayName[4] = { KVTR_NOOP("Today"), KVTR_NOOP("Yesterday"), KVTR_NOOP("Last 7 days"), KVTR_NOOP("Older") };

    struct Hit
    {
        LLRect rect;
        S32 kind = 0;
        S32 a = 0;
        std::string text;
    };

    // one place in a list: a landmark of the inventory or an entry of the teleport history
    struct Place
    {
        std::string key;
        LLUUID itemId;
        LLUUID assetId;
        LLUUID folderId;
        std::string name;
        std::string folder;
        bool fav = false;
        S32 histIndex = -1;
        LLDate date;
        LLVector3d pos;
        bool havePos = false;
    };

    // one line of the scrolled list
    enum LineKind { L_HEADER, L_ROW, L_DETAIL, L_TEXT, L_BUTTON };
    struct Line
    {
        S32 kind = L_TEXT;
        S32 y = 0;       // from the top of the list content
        S32 h = 0;
        S32 place = -1;
        std::string text;
        std::string shown;   // a header's words as drawn; text stays the value
        S32 count = 0;
        bool closed = false;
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
            if (c == ' ' || c == '.' || c == '_' || c == '(') { start = true; continue; }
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

    std::string upper(const std::string& s)
    {
        LLWString out = utf8str_to_wstring(s);
        LLWStringUtil::toUpper(out);
        return wstring_to_utf8str(out);
    }

    std::string distanceText(F64 meters)
    {
        if (meters < 20.0) { return kvtr("here"); }
        if (meters < 1000.0) { return llformat("%d m", (S32)meters); }
        return llformat("%.1f km", meters / 1000.0);
    }

    // the day a time falls on, counted back from today
    S32 daysAgo(const LLDate& date)
    {
        time_t t = (time_t)date.secondsSinceEpoch();
        time_t now = time(nullptr);
        struct tm a;
        struct tm b;
        localtime_s(&a, &t);
        localtime_s(&b, &now);
        a.tm_hour = a.tm_min = a.tm_sec = 0;
        b.tm_hour = b.tm_min = b.tm_sec = 0;
        const double diff = difftime(mktime(&b), mktime(&a));
        return (S32)std::floor(diff / 86400.0 + 0.5);
    }

    std::string clockText(const LLDate& date)
    {
        time_t t = (time_t)date.secondsSinceEpoch();
        struct tm a;
        localtime_s(&a, &t);
        char buf[16];
        strftime(buf, sizeof(buf), "%H:%M", &a);
        return buf;
    }

    void copyText(const std::string& s)
    {
        LLClipboard::instance().copyToClipboard(utf8str_to_wstring(s), 0, (S32)utf8str_to_wstring(s).size());
    }

    // ---- the profile page ----
    enum ProfKind { PK_HERE = 0, PK_LANDMARK, PK_REMOTE, PK_HISTORY };

    enum ProfAct
    {
        A_PBACK = 40, A_PTP, A_PMAP, A_PLM, A_PPICK, A_PSHARE, A_PLINK, A_PSAVE, A_PREVERT, A_PDELETE, A_PFOLDER, A_POWNER, A_PABOUT, A_PSEC, A_DETAILS
    };

    // what the server last said about the estate and its covenant (it answers every request for the region you are in)
    std::string sEstateName;
    LLUUID sEstateOwner;
    std::string sCovenant;
    bool sCovenantKnown = false;
    std::map<LLUUID, std::string> sGroupNames;

    // an image fetched from the grid, drawn to fill a frame (the parcel snapshot)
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

        // drawn to cover the frame, the middle of the picture kept; false while it is still coming
        bool draw(const LLRect& r)
        {
            if (tex.notNull())
            {
                tex->addTextureStats((F32)(r.getWidth() * r.getHeight()));
                tex->setKnownDrawSize(r.getWidth(), r.getHeight());
            }
            if (!ready()) { return false; }
            F32 u0 = 0.f, u1 = 1.f, v0 = 0.f, v1 = 1.f;
            const F32 tex_aspect = (F32)std::max(1, tex->getFullWidth()) / (F32)std::max(1, tex->getFullHeight());
            const F32 frame_aspect = (F32)r.getWidth() / (F32)std::max(1, r.getHeight());
            if (frame_aspect > tex_aspect)
            {
                const F32 ext = tex_aspect / frame_aspect;
                v0 = 0.5f - ext * 0.5f;
                v1 = 0.5f + ext * 0.5f;
            }
            else
            {
                const F32 ext = frame_aspect / tex_aspect;
                u0 = 0.5f - ext * 0.5f;
                u1 = 0.5f + ext * 0.5f;
            }
            dx_draw_scaled_image(r.mLeft, r.mBottom, r.getWidth(), r.getHeight(), tex, LLColor4(1.f, 1.f, 1.f, 1.f), LLRectf(u0, v1, u1, v0));
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            return true;
        }
    };

    // everything the profile shows, worked out afresh each time it is drawn
    struct PD
    {
        std::string name, desc, regionLine;
        LLUUID snapshot;
        std::string rating;               // G, M, A or empty while unknown
        bool youHere = false;
        bool forSale = false;
        bool haveFlags = false;
        bool flags[8] = {};
        bool haveLand = false;
        std::string owner, group, area, traffic, prims, scripts, terraform, subdivide, resale, price, saleTo;
        bool ownerPublic = false;
        // name and desc also go into a new pick, so a stand-in stays English here and is translated where drawn
        bool nameStandIn = false;
        bool descStandIn = false;
        LLUUID ownerId;
        bool ownerIsGroup = false;
        bool haveRegion = false;
        std::string regionName, regionType, regionRating, regionOwner, regionGroup, estateName, estateRating, estateOwner;
        bool error = false;
    };

    // moves a landmark into another folder once the rename that goes with it has been stored, as the classic landmark editor did
    class KVLandmarkParent : public LLInventoryCallback
    {
    public:
        KVLandmarkParent(LLPointer<LLViewerInventoryItem> item, const LLUUID& new_parent) : mItem(item), mNewParent(new_parent) {}
        void fire(const LLUUID&) override
        {
            LLInventoryModel::update_list_t update;
            update.push_back(LLInventoryModel::LLCategoryUpdate(mItem->getParentUUID(), -1));
            update.push_back(LLInventoryModel::LLCategoryUpdate(mNewParent, 1));
            gInventory.accountForUpdate(update);
            mItem->setParent(mNewParent);
            mItem->updateParentOnServer(false);
            gInventory.updateItem(mItem);
            gInventory.notifyObservers();
        }
    private:
        LLPointer<LLViewerInventoryItem> mItem;
        LLUUID mNewParent;
    };
}

// what the floater asks of its view
class KVPlacesHost
{
public:
    virtual ~KVPlacesHost() {}
    virtual void setTab(S32 tab) = 0;
    virtual S32 currentTab() const = 0;
    virtual void openProfile(const LLSD& params) = 0;
    virtual void closeProfile() = 0;
    virtual bool profileShown() const = 0;
};

// +--------------------------------------------------------------------------+
// | THE VIEW                                                                 |
// +--------------------------------------------------------------------------+

class KVPlacesView : public LLView, public KVPlacesHost
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params>
    {
        Params() {}
    };

    void setTab(S32 tab) override
    {
        mTab = std::clamp(tab, 0, (S32)T_COUNT - 1);
        mOpen.clear();
        mArmed.clear();
        mSort = mTab == T_VISIT ? (S32)S_NEWEST : (S32)S_NAME;
    }
    S32 currentTab() const override { return mTab; }
    void openProfile(const LLSD& params) override;
    void closeProfile() override;
    bool profileShown() const override { return mProfile; }

    ~KVPlacesView() override;
    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleHover(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    void onMouseLeave(S32 x, S32 y, MASK mask) override;

protected:
    friend class LLUICtrlFactory;
    KVPlacesView(const Params& p) : LLView(p) { mParcelObs.v = this; mSelObs.v = this; }

private:
    // ---- data ----
    void rebuild();
    void buildLandmarks();
    void buildVisited();
    void ensurePos(Place& p);
    std::string regionText(const LLVector3d& pos);
    std::string subtitle(Place& p);
    bool match(const Place& p) const;
    std::string folderLabel(size_t i) const;
    std::string shownFolder(const Place& p) const;
    LLUUID landmarkRoot() const { return gInventory.findCategoryUUIDForType(LLFolderType::FT_LANDMARK); }
    LLUUID favoritesRoot() const { return gInventory.findCategoryUUIDForType(LLFolderType::FT_FAVORITE); }

    // ---- drawing pieces ----
    bool over(const LLRect& r) const { return mInside && r.pointInRect(mMouseX, mMouseY); }
    bool lit(const LLRect& r) const { return over(r) && LLTimer::getElapsedSeconds() - mPressAt < (mPressed ? 2.0 : 0.18); }
    void addHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    void listHit(const LLRect& r, S32 kind, S32 a = 0, const std::string& text = std::string());
    LLColor4 tabColor() const { return fromRgb(kTabColors[mTab]); }
    void card(const LLRect& r, const LLColor4& tint);
    void chip(const LLRect& r, const std::string& label, bool on, bool enabled);
    void button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 act, const std::string& key);
    void strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color);
    void tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow);
    void starShape(F32 cx, F32 cy, F32 r, bool filled, const LLColor4& color);
    void toast(const std::string& s) { mToast = s; mToastUntil = LLTimer::getElapsedSeconds() + 2.0; }

    S32 detailHeight(const Place& p, S32 w);
    void layoutLines(S32 w);
    void paintLine(const Line& ln, S32 x, S32 top, S32 w);
    void paintDetail(Place& p, S32 x, S32 top, S32 w);
    void paintHere(S32 x, S32 top, S32 w);
    S32 hereHeight(S32 w);
    void drawStrip(S32 top, S32 h);
    void drawTools(S32 top, S32 h);
    S32 chipsHeight(S32 w);
    void drawChips(S32 top, S32 w);
    void drawFooter(S32 h);
    void syncFilter();
    // [S24] the floater's real text boxes, kept once found
    LLHandle<LLView> mFilterBox;
    LLHandle<LLView> mNameBox;
    LLHandle<LLView> mNotesBox;

    // ---- the profile page ----
    struct ParcelObs : public LLRemoteParcelInfoObserver
    {
        KVPlacesView* v = nullptr;
        void processParcelInfo(const LLParcelData& d) override { if (v) { v->onParcelData(d); } }
        void setParcelID(const LLUUID& id) override { if (v) { v->onParcelId(id); } }
        void setErrorStatus(S32 status, const std::string&) override { if (v) { v->onParcelError(status); } }
    };
    struct SelObs : public LLParcelObserver
    {
        KVPlacesView* v = nullptr;
        void changed() override {}
    };
    void beginProfile(S32 kind);
    void endProfileObservers();
    void requestRegionParcel(const LLUUID& region_id, const LLVector3d& pos);
    void onParcelData(const LLParcelData& d);
    void onParcelId(const LLUUID& id);
    void onParcelError(S32 status);
    void onLandmarkLoaded(LLLandmark* lm);
    void loadLandmarkProfile(const LLUUID& item_id);
    void buildFolderChoices();
    bool landmarkDirty() const;
    bool buildPD(PD& d);
    bool buildHere(PD& d);
    void buildRemote(PD& d);
    std::string ownerText(const LLUUID& id, bool group);
    LLColor4 profTint() const { return fromRgb(mProfKind == PK_HERE ? 0x3DDC97 : (mProfKind == PK_LANDMARK ? 0x5AD1FF : 0xFF6AC8)); }
    typedef std::function<S32(bool, S32, S32, S32)> body_fn_t;
    S32 psection(bool paint, S32 x, S32 y, S32 w, const std::string& id, const std::string& title, const std::string& summary, bool def_open, const body_fn_t& body);
    S32 profileBody(bool paint, S32 x, S32 y, S32 w);
    void drawProfile();
    void drawProfileNav(S32 top, S32 h);
    void syncProfileEditors();
    void profileAct(S32 code, const std::string& key);

    // ---- actions ----
    void activate(const Hit& h);
    void act(S32 code, const std::string& key);
    Place* findPlace(const std::string& key);

    // ---- state ----
    S32 mTab = T_LAND;
    S32 mSort = S_NAME;
    S32 mChip = 0;                    // 0 all, 1 favourites, then the folders
    std::set<std::string> mCollapsed;
    std::string mOpen;
    std::string mArmed;
    std::string mFilter;
    S32 mScroll[T_COUNT] = {};
    S32 mContentH = 0;
    LLRect mList;
    LLRect mTrack;
    bool mDragScroll = false;

    std::vector<Place> mPlaces;       // the places of the tab that is open
    std::vector<std::string> mFolderNames;
    std::vector<LLUUID> mFolderIds;
    std::vector<Line> mLines;
    F64 mBuiltAt = -10.0;
    std::string mBuiltFilter;
    S32 mBuiltTab = -1;
    S32 mBuiltChip = -1;
    S32 mBuiltSort = -1;
    std::map<LLUUID, LLVector3d> mPosCache;
    std::set<LLUUID> mPosAsked;
    std::set<U64> mRegionAsked;
    S32 mHistorySize = -1;

    LLRect mFilterRect;
    bool mFilterWanted = false;

    // the profile page: what is open, where Back goes, and the answers still on their way
    bool mProfile = false;
    S32 mProfKind = PK_HERE;
    S32 mBackTab = T_LAND;
    LLPointer<LLViewerInventoryItem> mProfItem;
    LLUUID mProfParcelId;
    LLUUID mObservedParcel;
    LLVector3d mProfPos;
    bool mProfHavePos = false;
    LLParcelData mRemote;
    bool mHaveRemote = false;
    bool mRemoteError = false;
    Img mSnap;
    S32 mProfScroll = 0;
    std::map<std::string, bool> mSecOpen;
    std::string mProfArmed;
    bool mProfEditable = false;
    std::string mEditName;
    std::string mEditNotes;
    LLUUID mEditFolder;
    std::vector<std::pair<LLUUID, std::string>> mFolderChoices;
    bool mProfSelecting = false;
    F64 mCovenantAskedAt = -100.0;
    LLUUID mCovenantRegion;
    LLRect mNameRect;
    LLRect mNotesRect;
    bool mEditorsWanted = false;
    LLUUID mEditorsFor;
    ParcelObs mParcelObs;
    SelObs mSelObs;

    TextList mText;
    LLColor4 mA, mB;
    S32 mLh = 12;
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

static LLDefaultChildRegistry::Register<KVPlacesView> r("kv_places_view");

// +--------------------------------------------------------------------------+
// | DATA                                                                     |
// +--------------------------------------------------------------------------+

// the two system folders are shown translated; the others are the user's own names
std::string KVPlacesView::folderLabel(size_t i) const
{
    if (mFolderIds[i] == favoritesRoot()) { return kvtr("Favorites"); }
    if (mFolderIds[i] == landmarkRoot()) { return kvtr("Landmarks"); }
    return mFolderNames[i];
}

std::string KVPlacesView::shownFolder(const Place& p) const
{
    if (p.histIndex >= 0) { return kvtr(p.folder.c_str()); }
    if (p.fav) { return kvtr("Favorites"); }
    if (p.folderId == landmarkRoot()) { return kvtr("Landmarks"); }
    return p.folder;
}

bool KVPlacesView::match(const Place& p) const
{
    if (mFilter.empty()) { return true; }
    const std::string want = lower(mFilter);
    return lower(p.name + " " + p.folder).find(want) != std::string::npos
        || lower(p.name + " " + shownFolder(p)).find(want) != std::string::npos;
}

// the landmarks of the inventory: the favourites, the landmarks folder and the folders in it
void KVPlacesView::buildLandmarks()
{
    mPlaces.clear();
    mFolderNames.clear();
    mFolderIds.clear();
    const LLUUID lm_root = landmarkRoot();
    const LLUUID fav_root = favoritesRoot();

    std::map<LLUUID, std::string> names;
    auto path_of = [&](LLUUID id)
    {
        std::string path;
        for (S32 guard = 0; guard < 16 && id.notNull() && id != lm_root; ++guard)
        {
            LLViewerInventoryCategory* cat = gInventory.getCategory(id);
            if (!cat) { break; }
            path = path.empty() ? cat->getName() : cat->getName() + " / " + path;
            id = cat->getParentUUID();
        }
        return path;
    };

    if (fav_root.notNull()) { mFolderNames.push_back("Favorites"); mFolderIds.push_back(fav_root); }
    if (lm_root.notNull()) { mFolderNames.push_back("Landmarks"); mFolderIds.push_back(lm_root); }

    auto add_items = [&](const LLInventoryModel::item_array_t& items, bool favorites)
    {
        for (const auto& item : items)
        {
            if (!item || item->getInventoryType() != LLInventoryType::IT_LANDMARK || item->getIsLinkType()) { continue; }
            Place p;
            p.itemId = item->getUUID();
            p.assetId = item->getAssetUUID();
            p.folderId = item->getParentUUID();
            p.name = item->getName();
            p.fav = favorites;
            p.folder = favorites ? "Favorites" : (p.folderId == lm_root ? std::string("Landmarks") : path_of(p.folderId));
            p.key = "l" + p.itemId.asString();
            auto cached = mPosCache.find(p.itemId);
            if (cached != mPosCache.end()) { p.pos = cached->second; p.havePos = true; }
            mPlaces.push_back(p);
        }
    };

    if (lm_root.notNull())
    {
        LLInventoryModel::cat_array_t cats;
        LLInventoryModel::item_array_t items;
        gInventory.collectDescendents(lm_root, cats, items, LLInventoryModel::EXCLUDE_TRASH);
        std::vector<std::pair<std::string, LLUUID>> subs;
        for (const auto& cat : cats) { if (cat) { subs.push_back({ path_of(cat->getUUID()), cat->getUUID() }); } }
        std::sort(subs.begin(), subs.end());
        for (const auto& sf : subs) { mFolderNames.push_back(sf.first); mFolderIds.push_back(sf.second); }
        add_items(items, false);
    }
    if (fav_root.notNull())
    {
        LLInventoryModel::cat_array_t cats;
        LLInventoryModel::item_array_t items;
        gInventory.collectDescendents(fav_root, cats, items, LLInventoryModel::EXCLUDE_TRASH);
        add_items(items, true);
    }
}

// the teleport history, the newest first
void KVPlacesView::buildVisited()
{
    mPlaces.clear();
    const auto& items = LLTeleportHistoryStorage::getInstance()->getItems();
    for (S32 i = (S32)items.size() - 1; i >= 0; --i)
    {
        Place p;
        p.histIndex = i;
        p.name = items[i].mTitle;
        p.date = items[i].mDate;
        p.pos = items[i].mGlobalPos;
        p.havePos = true;
        p.key = "v" + std::to_string(i);
        const S32 ago = daysAgo(p.date);
        p.folder = kDayName[ago <= 0 ? 0 : (ago == 1 ? 1 : (ago <= 7 ? 2 : 3))];
        mPlaces.push_back(p);
    }
}

// where a landmark points; the landmark is fetched the first time a row that shows it is drawn
void KVPlacesView::ensurePos(Place& p)
{
    if (p.havePos || p.itemId.isNull()) { return; }
    LLVector3d pos;
    if (LLLandmarkActions::getLandmarkGlobalPos(p.itemId, pos) && !pos.isExactlyZero())
    {
        p.pos = pos;
        p.havePos = true;
        mPosCache[p.itemId] = pos;
    }
    else if (mPosAsked.insert(p.itemId).second)
    {
        LLLandmarkActions::getLandmark(p.itemId);
    }
}

std::string KVPlacesView::regionText(const LLVector3d& pos)
{
    LLSimInfo* sim = LLWorldMap::getInstance()->simInfoFromPosGlobal(pos);
    if (!sim)
    {
        const U64 handle = to_region_handle(pos);
        if (mRegionAsked.insert(handle).second)
        {
            // the answer is kept by the world map; the next draw finds it there
            LLLandmarkActions::getRegionNameAndCoordsFromPosGlobal(pos, [](std::string&, S32, S32, S32) {});
        }
        return "...";
    }
    const LLVector3 local = sim->getLocalPos(pos);
    return llformat("%s (%d, %d, %d)", sim->getName().c_str(), (S32)local.mV[VX], (S32)local.mV[VY], (S32)local.mV[VZ]);
}

std::string KVPlacesView::subtitle(Place& p)
{
    ensurePos(p);
    std::string s;
    if (p.havePos)
    {
        s = regionText(p.pos) + "  |  " + distanceText((p.pos - gAgent.getPositionGlobal()).length());
    }
    else { s = kvtr("finding where it is..."); }
    if (p.histIndex >= 0) { s += "  |  " + clockText(p.date); }
    return s;
}

// the lists are rebuilt twice a second, and at once when the tab, the filter, the chip or the sort changes
void KVPlacesView::rebuild()
{
    const F64 now = LLTimer::getElapsedSeconds();
    const S32 hist = (S32)LLTeleportHistoryStorage::getInstance()->getItems().size();
    if (now - mBuiltAt < 0.5 && mBuiltTab == mTab && mBuiltFilter == mFilter && mBuiltChip == mChip && mBuiltSort == mSort && hist == mHistorySize) { return; }
    mBuiltAt = now;
    mBuiltTab = mTab;
    mBuiltFilter = mFilter;
    mBuiltChip = mChip;
    mBuiltSort = mSort;
    mHistorySize = hist;
    if (mTab == T_LAND) { buildLandmarks(); }
    else if (mTab == T_VISIT) { buildVisited(); }
    else { mPlaces.clear(); }
}

Place* KVPlacesView::findPlace(const std::string& key)
{
    for (Place& p : mPlaces) { if (p.key == key) { return &p; } }
    return nullptr;
}

// +--------------------------------------------------------------------------+
// | DRAWING PIECES                                                           |
// +--------------------------------------------------------------------------+

void KVPlacesView::addHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    if (r.getWidth() <= 0 || r.getHeight() <= 0) { return; }
    Hit h;
    h.rect = r;
    h.kind = kind;
    h.a = a;
    h.text = text;
    mHits.push_back(h);
}

// a hit inside the scrolled list only counts where the list is showing
void KVPlacesView::listHit(const LLRect& r, S32 kind, S32 a, const std::string& text)
{
    LLRect c = r;
    c.mTop = std::min(c.mTop, mList.mTop);
    c.mBottom = std::max(c.mBottom, mList.mBottom);
    c.mLeft = std::max(c.mLeft, mList.mLeft);
    c.mRight = std::min(c.mRight, mList.mRight - 8);
    addHit(c, kind, a, text);
}

void KVPlacesView::card(const LLRect& r, const LLColor4& tint)
{
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    fillChamfer(r, 6, mix(kGlass, tint, 0.09f), mix(kGlass, tint, 0.035f));
    outlineChamfer(r, 6, withAlpha(tint, 0.26f));
    dx_line_2d(r.mLeft + 8, r.mTop - 1, r.mRight - 8, r.mTop - 1, LLColor4(1.f, 1.f, 1.f, 0.07f));
}

// chips and buttons take the DISP colour
void KVPlacesView::chip(const LLRect& r, const std::string& label, bool on, bool enabled)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hover = enabled && over(r);
    const bool down = hover && lit(r);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (on ? withAlpha(mA, 0.34f) : (hover ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f))), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (on || hover ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f)), false);
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? (on || hover ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
}

void KVPlacesView::button(const LLRect& r, const std::string& label, bool main, bool enabled, S32 act_code, const std::string& key)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const bool hov = enabled && over(r);
    const bool down = hov && lit(r);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(r, down ? withAlpha(mA, 0.8f) : (hov ? withAlpha(mA, 0.28f) : (main ? withAlpha(mA, 0.12f) : LLColor4(1.f, 1.f, 1.f, 0.07f))), true);
    dx_rect_2d(r, down ? withAlpha(mA, 1.f) : (hov ? withAlpha(mA, 0.9f) : (main ? withAlpha(mA, 0.55f) : LLColor4(1.f, 1.f, 1.f, 0.2f))), false);
    addText(mText, fitText(sm, label, r.getWidth() - 6), sm, (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
    if (enabled) { listHit(r, H_ACT, act_code, key); }
}

void KVPlacesView::strokeCircle(F32 cx, F32 cy, F32 radius, F32 half, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    for (int i = 0; i <= 40; ++i)
    {
        const F32 a = 6.2831853f * (F32)i / 40.f;
        pts.push_back(LLVector2(cx + std::cos(a) * radius, cy + std::sin(a) * radius));
    }
    ribbon(pts, half, color);
}

void KVPlacesView::tabIcon(S32 tab, F32 cx, F32 cy, const LLColor4& color, bool glow)
{
    auto stroke = [&](const std::vector<LLVector2>& pts, F32 half)
    {
        ribbon(pts, half * (glow ? 2.8f : 2.0f), withAlpha(color, glow ? 0.20f : 0.24f));
        ribbon(pts, half * 1.15f, color);
    };
    switch (tab)
    {
    case T_LAND:
    {
        std::vector<LLVector2> pin;
        for (int i = 0; i <= 14; ++i)
        {
            const F32 a = 3.14159f * 0.15f + (6.2832f - 3.14159f * 0.3f) * (F32)i / 14.f;
            pin.push_back(LLVector2(cx + std::cos(a + 1.5708f) * 5.5f, cy + 2.f + std::sin(a + 1.5708f) * 5.5f));
        }
        stroke(pin, 0.9f);
        stroke({ LLVector2(cx - 3.5f, cy - 2.6f), LLVector2(cx, cy - 8.f), LLVector2(cx + 3.5f, cy - 2.6f) }, 0.9f);
        strokeCircle(cx, cy + 2.f, 1.8f, 0.8f, color);
        break;
    }
    case T_VISIT:
        strokeCircle(cx, cy, 8.f, 0.9f, color);
        stroke({ LLVector2(cx, cy + 4.5f), LLVector2(cx, cy), LLVector2(cx + 3.f, cy - 2.f) }, 0.9f);
        break;
    default:
        strokeCircle(cx, cy, 5.5f, 0.9f, color);
        fillCircle(cx, cy, 2.f, color, 12);
        stroke({ LLVector2(cx, cy + 8.f), LLVector2(cx, cy + 6.f) }, 0.9f);
        stroke({ LLVector2(cx, cy - 8.f), LLVector2(cx, cy - 6.f) }, 0.9f);
        stroke({ LLVector2(cx - 8.f, cy), LLVector2(cx - 6.f, cy) }, 0.9f);
        stroke({ LLVector2(cx + 8.f, cy), LLVector2(cx + 6.f, cy) }, 0.9f);
        break;
    }
}

// a five point star, drawn as an outline or filled
void KVPlacesView::starShape(F32 cx, F32 cy, F32 r, bool filled, const LLColor4& color)
{
    std::vector<LLVector2> pts;
    for (int i = 0; i <= 10; ++i)
    {
        const F32 a = 3.14159f / 2.f + (F32)i * 3.14159f / 5.f;
        const F32 rr = (i % 2 == 0) ? r : r * 0.45f;
        pts.push_back(LLVector2(cx + std::cos(a) * rr, cy + std::sin(a) * rr));
    }
    if (filled)
    {
        gDX.begin(LLRender::TRIANGLES);
        gDX.color4fv(color.mV);
        for (int i = 0; i < 10; ++i)
        {
            gDX.vertex2f(cx, cy);
            gDX.vertex2f(pts[i].mV[0], pts[i].mV[1]);
            gDX.vertex2f(pts[i + 1].mV[0], pts[i + 1].mV[1]);
        }
        gDX.end();
    }
    ribbon(pts, 0.7f, color);
}

// +--------------------------------------------------------------------------+
// | HEADER, TOOLS, CHIPS, FOOTER                                             |
// +--------------------------------------------------------------------------+

void KVPlacesView::drawStrip(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), kBar, true);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(mA, 0.25f));

    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 18;
    const S32 ch = mLh + 8;
    const LLRect tr(mW - 6 - tw, top - (h - ch) / 2, mW - 6, top - (h - ch) / 2 - ch);
    chip(tr, tl, false, true);
    addHit(tr, H_THEME);

    S32 x = 6;
    for (S32 t = 0; t < T_COUNT; ++t)
    {
        const LLColor4 col = fromRgb(kTabColors[t]);
        const S32 w = 32 + (t == mTab ? sm->getWidth(kvtr(kTabName[t])) + 6 : 0);
        const LLRect r(x, top - 3, x + w, top - h + 4);
        const bool sel = t == mTab;
        const bool hov = over(r);
        if (sel) { dx_rect_2d(r, withAlpha(col, 0.16f), true); dx_rect_2d(r, withAlpha(col, 0.5f), false); }
        else if (hov) { dx_rect_2d(r, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
        tabIcon(t, (F32)r.mLeft + 16.f, (F32)(r.mTop + r.mBottom) / 2.f, sel || hov ? col : mix(col, kDim, 0.4f), sel);
        if (sel) { addText(mText, kvtr(kTabName[t]), sm, r.mLeft + 30, (r.mTop + r.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER); }
        addHit(r, H_TAB, t);
        x += w + 3;
    }
}

// the filter box and the three small buttons beside it
void KVPlacesView::drawTools(S32 top, S32 h)
{
    const S32 bw = h;
    S32 right = mW - 8;
    auto tool = [&](const char* label, S32 kind, bool on, const char* tip)
    {
        const LLRect r(right - bw, top, right, top - h);
        right -= bw + 4;
        const bool hov = over(r);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(r, on ? withAlpha(mA, 0.25f) : (hov ? withAlpha(mA, 0.18f) : LLColor4(1.f, 1.f, 1.f, 0.05f)), true);
        dx_rect_2d(r, on || hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        addText(mText, label, LLFontDX::getFontSansSerifBold(), (r.mLeft + r.mRight) / 2, (r.mTop + r.mBottom) / 2, hov || on ? kText : kDim, LLFontDX::HCENTER, LLFontDX::VCENTER);
        addHit(r, kind);
        if (hov) { setToolTip(LLStringExplicit(kvtr(tip))); }
    };
    if (mTab == T_LAND)
    {
        tool("[]", H_NEWFOLDER, false, KVTR_NOOP("New folder"));
    }
    tool("+", H_ACT, false, KVTR_NOOP("Landmark the place you are in"));
    mHits.back().a = A_HERE_LM;
    tool("=", H_SORT, false, KVTR_NOOP("Sort"));
    mFilterRect = LLRect(8, top, right + 0, top - h);
    mFilterWanted = true;
}

S32 KVPlacesView::chipsHeight(S32 w)
{
    if (mTab != T_LAND) { return 0; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 x = 0;
    S32 rows = 1;
    const S32 n = 1 + (S32)mFolderNames.size();
    for (S32 i = 0; i < n; ++i)
    {
        const std::string label = i == 0 ? kvtr("All") : folderLabel(i - 1);
        const S32 cw = sm->getWidth(label) + 18;
        if (x + cw > w && x > 0) { x = 0; ++rows; }
        x += cw + 4;
    }
    return rows * (mLh + 8 + 4) + 2;
}

void KVPlacesView::drawChips(S32 top, S32 w)
{
    if (mTab != T_LAND) { return; }
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 x = 8;
    S32 y = top;
    const S32 ch = mLh + 8;
    const S32 n = 1 + (S32)mFolderNames.size();
    for (S32 i = 0; i < n; ++i)
    {
        const std::string label = i == 0 ? kvtr("All") : folderLabel(i - 1);
        const S32 cw = sm->getWidth(label) + 18;
        if (x + cw > 8 + w && x > 8) { x = 8; y -= ch + 4; }
        const LLRect r(x, y, x + cw, y - ch);
        chip(r, label, mChip == i, true);
        addHit(r, H_CHIP, i);
        x += cw + 4;
    }
}

void KVPlacesView::drawFooter(S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, h, mW, 0), kBar, true);
    dx_line_2d(0, h, mW, h, LLColor4(1.f, 1.f, 1.f, 0.1f));
    std::string msg;
    LLColor4 col = kMute;
    if (LLTimer::getElapsedSeconds() < mToastUntil && !mToast.empty()) { msg = mToast; col = kGood; }
    else if (mTab == T_LAND)
    {
        S32 shown = 0;
        for (const Place& p : mPlaces) { if (match(p)) { ++shown; } }
        msg = (shown == 1 ? kvtr("1 landmark") : kvtrf("[COUNT] landmarks", { { "[COUNT]", llformat("%d", shown) } })) + "  |  " + kvtr(kSortedBy[mSort]);
    }
    else if (mTab == T_VISIT)
    {
        S32 shown = 0;
        for (const Place& p : mPlaces) { if (match(p)) { ++shown; } }
        msg = (shown == 1 ? kvtr("1 visited") : kvtrf("[COUNT] visited", { { "[COUNT]", llformat("%d", shown) } })) + "  |  " + kvtr(kSortedBy[mSort]);
    }
    else { msg = kvtr("The place you are in"); }
    if (mProfile && !(LLTimer::getElapsedSeconds() < mToastUntil && !mToast.empty()))
    {
        PD d;
        buildPD(d);
        msg = (d.nameStandIn ? kvtr(d.name.c_str()) : d.name) + (d.regionLine.empty() ? std::string() : "  |  " + d.regionLine);
        col = kMute;
    }
    addText(mText, fitText(sm, msg, mW - 20), sm, 10, h / 2, col, LLFontDX::LEFT, LLFontDX::VCENTER);
}

// +--------------------------------------------------------------------------+
// | THE LIST                                                                 |
// +--------------------------------------------------------------------------+

S32 KVPlacesView::detailHeight(const Place& p, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    S32 h = 8 + 2 * (mLh + 4) + 8;
    // the buttons wrap to as many rows as they need
    const bool land = p.histIndex < 0;
    const char* labels[6] = { KVTR_NOOP("Details"), KVTR_NOOP("Teleport"), KVTR_NOOP("Show on map"), KVTR_NOOP("Copy link"),
        land ? KVTR_NOOP("Edit") : KVTR_NOOP("Landmark this"), land ? KVTR_NOOP("Delete") : KVTR_NOOP("Remove") };
    S32 x = 0;
    S32 rows = 1;
    for (S32 i = 0; i < 6; ++i)
    {
        const S32 bw = sm->getWidth(kvtr(labels[i])) + 20;
        if (x + bw > w - 20 && x > 0) { x = 0; ++rows; }
        x += bw + 4;
    }
    return h + rows * (mLh + 8 + 4) + 4;
}

void KVPlacesView::layoutLines(S32 w)
{
    mLines.clear();
    S32 y = 4;
    auto push = [&](Line ln) { ln.y = y; y += ln.h; mLines.push_back(ln); };
    const S32 row_h = 44;

    if (mTab == T_HERE) { mContentH = hereHeight(w) + 8; return; }

    // sort the places
    std::vector<S32> order;
    for (S32 i = 0; i < (S32)mPlaces.size(); ++i)
    {
        if (match(mPlaces[i])) { order.push_back(i); }
    }
    auto dist_of = [&](Place& p) { ensurePos(p); return p.havePos ? (p.pos - gAgent.getPositionGlobal()).length() : 1.0e12; };
    if (mTab == T_LAND)
    {
        if (mSort == S_DISTANCE) { std::stable_sort(order.begin(), order.end(), [&](S32 a, S32 b) { return dist_of(mPlaces[a]) < dist_of(mPlaces[b]); }); }
        else { std::stable_sort(order.begin(), order.end(), [&](S32 a, S32 b) { return lower(mPlaces[a].name) < lower(mPlaces[b].name); }); }
    }
    else if (mSort == S_NAME) { std::stable_sort(order.begin(), order.end(), [&](S32 a, S32 b) { return lower(mPlaces[a].name) < lower(mPlaces[b].name); }); }
    else if (mSort == S_DISTANCE) { std::stable_sort(order.begin(), order.end(), [&](S32 a, S32 b) { return dist_of(mPlaces[a]) < dist_of(mPlaces[b]); }); }

    auto add_place = [&](S32 idx)
    {
        Line r;
        r.kind = L_ROW;
        r.place = idx;
        r.h = row_h + 3;
        push(r);
        if (mPlaces[idx].key == mOpen)
        {
            Line d;
            d.kind = L_DETAIL;
            d.place = idx;
            d.h = detailHeight(mPlaces[idx], w) + 3;
            push(d);
        }
    };

    if (mTab == T_LAND)
    {
        const std::string only = mChip >= 1 && mChip - 1 < (S32)mFolderNames.size() ? mFolderNames[mChip - 1] : std::string();
        for (const std::string& folder : mFolderNames)
        {
            if (!only.empty() && folder != only) { continue; }
            std::vector<S32> in_folder;
            for (S32 i : order) { if (mPlaces[i].folder == folder) { in_folder.push_back(i); } }
            if (in_folder.empty() && (!mFilter.empty() || !only.empty())) { continue; }
            Line hd;
            hd.kind = L_HEADER;
            hd.h = 26 + 6;
            hd.text = folder;
            hd.shown = folderLabel(&folder - mFolderNames.data());
            hd.count = (S32)in_folder.size();
            hd.closed = mCollapsed.count(folder) > 0;
            push(hd);
            if (!hd.closed) { for (S32 i : in_folder) { add_place(i); } }
        }
        if (mLines.empty())
        {
            Line t;
            t.kind = L_TEXT;
            t.h = mLh + 30;
            t.text = mFilter.empty() ? kvtr("No landmarks yet. Use + to landmark the place you are in.") : kvtr("No landmarks match.");
            push(t);
        }
    }
    else
    {
        std::string day;
        for (S32 i : order)
        {
            if (mSort == S_NEWEST && mPlaces[i].folder != day)
            {
                day = mPlaces[i].folder;
                S32 n = 0;
                for (S32 j : order) { if (mPlaces[j].folder == day) { ++n; } }
                Line hd;
                hd.kind = L_HEADER;
                hd.h = 26 + 6;
                hd.text = day;
                hd.shown = kvtr(day.c_str());
                hd.count = n;
                hd.closed = false;
                hd.place = -2;     // a day: it does not fold
                push(hd);
            }
            add_place(i);
        }
        if (order.empty())
        {
            Line t;
            t.kind = L_TEXT;
            t.h = mLh + 30;
            t.text = mFilter.empty() ? kvtr("Nothing visited yet.") : kvtr("Nothing visited matches.");
            push(t);
        }
        else
        {
            Line b;
            b.kind = L_BUTTON;
            b.h = mLh + 8 + 14;
            push(b);
        }
    }
    mContentH = y + 8;
}

// one row of the list, or its header, its details or the clear button
void KVPlacesView::paintLine(const Line& ln, S32 x, S32 top, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    const LLColor4 tc = tabColor();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

    if (ln.kind == L_HEADER)
    {
        const LLRect r(x, top - 6, x + w, top - 6 - 26);
        dx_rect_2d(r, mix(kGlass, tc, 0.09f), true);
        dx_rect_2d(r, withAlpha(tc, 0.28f), false);
        const F32 cx = (F32)r.mLeft + 12.f;
        const F32 cy = (F32)(r.mTop + r.mBottom) / 2.f;
        if (ln.place != -2)
        {
            std::vector<LLVector2> chev;
            if (ln.closed) { chev = { LLVector2(cx - 2.f, cy + 3.5f), LLVector2(cx + 1.5f, cy), LLVector2(cx - 2.f, cy - 3.5f) }; }
            else { chev = { LLVector2(cx - 3.5f, cy + 2.f), LLVector2(cx, cy - 1.5f), LLVector2(cx + 3.5f, cy + 2.f) }; }
            ribbon(chev, 0.9f, kDim);
        }
        const std::string up = upper(ln.shown);
        addText(mText, fitText(bold, up, w - 70), bold, r.mLeft + (ln.place != -2 ? 24 : 10), (r.mTop + r.mBottom) / 2, mix(tc, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f), LLFontDX::LEFT, LLFontDX::VCENTER);
        addText(mText, llformat("%d", ln.count), sm, r.mRight - 8, (r.mTop + r.mBottom) / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        if (ln.place != -2) { listHit(r, H_FOLDER, 0, ln.text); }
        return;
    }
    if (ln.kind == L_TEXT)
    {
        addText(mText, fitText(sm, ln.text, w - 16), sm, x + 8, top - 14, kMute);
        return;
    }
    if (ln.kind == L_BUTTON)
    {
        const bool armed = mArmed == "clear";
        const std::string label = armed ? kvtr("Confirm clear history") : kvtr("Clear history");
        const S32 bw = sm->getWidth(kvtr("Confirm clear history")) + 24;
        button(LLRect(x, top - 8, x + bw, top - 8 - (mLh + 8)), label, false, true, A_CLEAR, "clear");
        return;
    }

    Place& p = mPlaces[ln.place];
    if (ln.kind == L_DETAIL) { paintDetail(p, x, top, w); return; }

    // a row
    const LLRect rr(x, top, x + w, top - 44);
    const bool open = p.key == mOpen;
    const bool hov = over(rr) && mList.pointInRect(mMouseX, mMouseY);
    if (open) { dx_rect_2d(rr, withAlpha(tc, 0.13f), true); dx_rect_2d(rr, withAlpha(tc, 0.42f), false); }
    else if (hov) { dx_rect_2d(rr, LLColor4(1.f, 1.f, 1.f, 0.06f), true); }
    const LLRect th(rr.mLeft + 6, rr.mTop - 4, rr.mLeft + 6 + 36, rr.mTop - 4 - 36);
    fillChamfer(th, 0, tintFor(p.name), mix(tintFor(p.name), LLColor4(0.f, 0.f, 0.f, 1.f), 0.45f));
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    addText(mText, initials(p.name), bold, (th.mLeft + th.mRight) / 2, (th.mTop + th.mBottom) / 2, LLColor4(1.f, 1.f, 1.f, 0.92f), LLFontDX::HCENTER, LLFontDX::VCENTER);

    const bool star_col = p.histIndex < 0;
    const S32 tx = th.mRight + 9;
    S32 right = rr.mRight - 8 - (star_col ? 22 : 0);
    // the quick buttons while the pointer is over the row
    const bool here = p.havePos && (p.pos - gAgent.getPositionGlobal()).length() < 12.0;
    if (hov && !open)
    {
        const S32 bh = mLh + 8;
        const S32 by = rr.mTop - 22 + bh / 2;
        const S32 mw = sm->getWidth(kvtr("Map")) + 16;
        const S32 tw = sm->getWidth(kvtr("Teleport")) + 16;
        const LLRect map_r(right - mw, by, right, by - bh);
        const LLRect tp_r(map_r.mLeft - 4 - tw, by, map_r.mLeft - 4, by - bh);
        button(tp_r, kvtr("Teleport"), false, true, A_TELEPORT, p.key);
        button(map_r, kvtr("Map"), false, true, A_MAP, p.key);
        right = tp_r.mLeft - 6;
    }
    else if (here) { addText(mText, kvtr("HERE"), sm, right, (rr.mTop + rr.mBottom) / 2, kGood, LLFontDX::RIGHT, LLFontDX::VCENTER); right -= sm->getWidth(kvtr("HERE")) + 8; }
    addText(mText, fitText(bold, p.name, right - tx), bold, tx, rr.mTop - 6, kText);
    addText(mText, fitText(sm, subtitle(p), right - tx), sm, tx, rr.mTop - 6 - bold->getLineHeight() - 1, kMute);
    listHit(rr, H_ROW, 0, p.key);
    if (star_col)
    {
        const LLRect sr(rr.mRight - 24, rr.mTop - 10, rr.mRight - 4, rr.mTop - 34);
        const bool shov = over(sr);
        starShape((F32)(sr.mLeft + sr.mRight) / 2.f, (F32)(sr.mTop + sr.mBottom) / 2.f, 7.f, p.fav, p.fav ? kWarn : (shov ? kWarn : kMute));
        listHit(sr, H_STAR, 0, p.key);
    }
}

// the opened row: where it is, and what can be done with it
void KVPlacesView::paintDetail(Place& p, S32 x, S32 top, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const LLColor4 tc = tabColor();
    const S32 h = detailHeight(p, w);
    const LLRect dr(x, top, x + w, top - h);
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(dr, mix(kGlass, tc, 0.07f), true);
    dx_rect_2d(dr, withAlpha(tc, 0.40f), false);
    S32 y = top - 8;
    auto line = [&](const std::string& label, const std::string& value)
    {
        addText(mText, fitText(sm, label, 64), sm, dr.mLeft + 10, y, kMute);
        addText(mText, fitText(sm, value, w - 90), sm, dr.mLeft + 78, y, kText);
        y -= mLh + 4;
    };
    const bool land = p.histIndex < 0;
    if (land) { line(kvtr("Folder"), shownFolder(p)); }
    else { line(kvtr("Visited", "date line"), shownFolder(p) + ", " + clockText(p.date)); }
    ensurePos(p);
    line(kvtr("Position"), p.havePos ? regionText(p.pos) : std::string("..."));
    y -= 4;
    // the buttons, wrapped
    const bool here = p.havePos && (p.pos - gAgent.getPositionGlobal()).length() < 12.0;
    const bool can_landmark = here && !LLLandmarkActions::landmarkAlreadyExists();
    struct B { const char* label; S32 act; bool main; bool enabled; };
    const B list[6] = {
        { KVTR_NOOP("Details"), A_DETAILS, false, true },
        { KVTR_NOOP("Teleport"), A_TELEPORT, true, true },
        { KVTR_NOOP("Show on map"), A_MAP, false, true },
        { KVTR_NOOP("Copy link"), A_COPY, false, true },
        { land ? KVTR_NOOP("Edit") : KVTR_NOOP("Landmark this"), land ? A_EDIT : A_LANDMARK, false, land || can_landmark },
        { land ? (mArmed == p.key ? KVTR_NOOP("Confirm delete") : KVTR_NOOP("Delete")) : (mArmed == p.key ? KVTR_NOOP("Confirm remove") : KVTR_NOOP("Remove")), land ? A_DELETE : A_REMOVE, false, true } };
    S32 bx = dr.mLeft + 10;
    const S32 bh = mLh + 8;
    for (const B& b : list)
    {
        const S32 bw = sm->getWidth(kvtr(b.label)) + 20;
        if (bx + bw > dr.mRight - 10 && bx > dr.mLeft + 10) { bx = dr.mLeft + 10; y -= bh + 4; }
        button(LLRect(bx, y, bx + bw, y - bh), kvtr(b.label), b.main, b.enabled, b.act, p.key);
        bx += bw + 4;
    }
    if (!land && !can_landmark && over(dr)) { setToolTip(LLStringExplicit(kvtr("A place can be landmarked only where you are standing now"))); }
}

// the place you are in
S32 KVPlacesView::hereHeight(S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLViewerParcelMgr* mgr = LLViewerParcelMgr::getInstance();
    LLParcel* parcel = mgr->getAgentParcel();
    const std::string desc = parcel ? parcel->getDesc() : std::string();
    const LinkLayout lay = layoutLinked(sm, desc.empty() ? std::string(" ") : desc, w - 24);
    return 12 + LLFontDX::getFontSansSerifBig()->getLineHeight() + 4 + (mLh + 4) + 8 + 4 * (mLh + 4) + std::min(lay.lines, 6) * (mLh + 2) + 12 + 2 * 46 + 8 + (mLh + 14) + 14;
}

void KVPlacesView::paintHere(S32 x, S32 top, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    LLViewerParcelMgr* mgr = LLViewerParcelMgr::getInstance();
    LLViewerRegion* region = gAgent.getRegion();
    LLParcel* parcel = mgr->getAgentParcel();
    const LLColor4 tc = tabColor();
    const S32 h = hereHeight(w);
    card(LLRect(x, top, x + w, top - h), tc);
    if (!region || !parcel)
    {
        addText(mText, kvtr("Waiting for the parcel..."), sm, x + 12, top - 14, kMute);
        return;
    }
    S32 y = top - 12;
    addText(mText, fitText(big, parcel->getName().empty() ? region->getName() : parcel->getName(), w - 24), big, x + 12, y, kText);
    y -= big->getLineHeight() + 4;
    const LLVector3 pos = gAgent.getPositionAgent();
    const U8 access = region->getSimAccess();
    const std::string rating = access >= 42 ? "A" : (access >= 21 ? "M" : "G");
    addText(mText, fitText(sm, llformat("%s (%d, %d, %d)", region->getName().c_str(), (S32)pos.mV[VX], (S32)pos.mV[VY], (S32)pos.mV[VZ]), w - 70), sm, x + 12, y, kDim);
    const LLColor4 rc = rating == "G" ? kGood : (rating == "M" ? kWarn : kBad);
    const LLRect rr(x + w - 12 - 20, y + 1, x + w - 12, y - mLh - 1);
    dx_rect_2d(rr, withAlpha(rc, 0.15f), true);
    dx_rect_2d(rr, withAlpha(rc, 0.6f), false);
    addText(mText, rating, sm, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, rc, LLFontDX::HCENTER, LLFontDX::VCENTER);
    y -= mLh + 8;

    auto line = [&](const std::string& label, const std::string& value)
    {
        addText(mText, fitText(sm, label, 64), sm, x + 12, y, kMute);
        addText(mText, fitText(sm, value, w - 90), sm, x + 80, y, kText);
        y -= mLh + 4;
    };
    std::string owner;
    if (parcel->getIsGroupOwned()) { owner = kvtr("Group owned"); }
    else
    {
        LLAvatarName an;
        owner = LLAvatarNameCache::get(parcel->getOwnerID(), &an) ? an.getDisplayName() : std::string("...");
    }
    line(kvtr("Owner"), owner);
    line(kvtr("Area"), llformat("%d m2", parcel->getArea()));
    line(kvtr("Prims"), kvtrf("[USED] of [MAX]", { { "[USED]", llformat("%d", parcel->getOwnerPrimCount() + parcel->getGroupPrimCount() + parcel->getOtherPrimCount()) },
        { "[MAX]", llformat("%d", parcel->getMaxPrimCapacity()) } }));
    line(kvtr("For sale"), parcel->getForSale() ? llformat("L$ %d", parcel->getSalePrice()) : kvtr("No"));
    const std::string desc = parcel->getDesc();
    if (!desc.empty())
    {
        const LinkLayout lay = layoutLinked(sm, desc, w - 24);
        for (const LinkSeg& sg : lay.segs) { if (sg.line < 6) { addText(mText, sg.text, sm, x + 12 + sg.x, y - sg.line * (mLh + 2), kDim); } }
        y -= std::min(lay.lines, 6) * (mLh + 2);
    }
    y -= 12;

    // what is allowed here
    struct Flag { const char* label; bool on; };
    const Flag flags[8] = {
        { KVTR_NOOP("Fly"), mgr->allowAgentFly(region, parcel) }, { KVTR_NOOP("Build"), mgr->allowAgentBuild(parcel) },
        { KVTR_NOOP("Push"), mgr->allowAgentPush(region, parcel) }, { KVTR_NOOP("Scripts"), mgr->allowAgentScripts(region, parcel) },
        { KVTR_NOOP("Voice"), mgr->allowAgentVoice(region, parcel) }, { KVTR_NOOP("Damage"), mgr->allowAgentDamage(region, parcel) },
        { KVTR_NOOP("See avatars"), parcel->getSeeAVs() }, { KVTR_NOOP("Safe"), !mgr->allowAgentDamage(region, parcel) } };
    const S32 fw = (w - 24 - 3 * 4) / 4;
    for (S32 i = 0; i < 8; ++i)
    {
        const S32 col = i % 4;
        const S32 row = i / 4;
        const LLRect fr(x + 12 + col * (fw + 4), y - row * 46, x + 12 + col * (fw + 4) + fw, y - row * 46 - 42);
        const bool on = flags[i].on;
        dx_rect_2d(fr, on ? withAlpha(tc, 0.14f) : LLColor4(1.f, 1.f, 1.f, 0.03f), true);
        dx_rect_2d(fr, on ? withAlpha(tc, 0.5f) : LLColor4(1.f, 1.f, 1.f, 0.10f), false);
        const LLColor4 col_i = on ? kText : kMute;
        const F32 cx = (F32)(fr.mLeft + fr.mRight) / 2.f;
        const F32 cy = (F32)fr.mTop - 14.f;
        // a plain mark: a ring with a dot when it is allowed, a ring with a bar when it is not
        strokeCircle(cx, cy, 6.f, 0.8f, on ? tc : kMute);
        if (on) { fillCircle(cx, cy, 2.f, tc, 10); }
        else { ribbon({ LLVector2(cx - 4.f, cy - 4.f), LLVector2(cx + 4.f, cy + 4.f) }, 0.8f, kMute); }
        addText(mText, fitText(sm, kvtr(flags[i].label), fw - 4), sm, (fr.mLeft + fr.mRight) / 2, fr.mBottom + mLh / 2 + 3, col_i, LLFontDX::HCENTER, LLFontDX::VCENTER);
    }
    y -= 2 * 46 + 8;

    // the actions
    const S32 bh = mLh + 8;
    const bool exists = LLLandmarkActions::landmarkAlreadyExists();
    const S32 w1 = sm->getWidth(kvtr("Landmark here")) + 22;
    const S32 w2 = sm->getWidth(kvtr("Copy link")) + 22;
    const S32 w3 = sm->getWidth(kvtr("Parcel info")) + 22;
    button(LLRect(x + 12, y, x + 12 + w1, y - bh), exists ? kvtr("Landmarked") : kvtr("Landmark here"), true, !exists, A_HERE_LM, "");
    button(LLRect(x + 12 + w1 + 4, y, x + 12 + w1 + 4 + w2, y - bh), kvtr("Copy link"), false, true, A_HERE_LINK, "");
    button(LLRect(x + 12 + w1 + w2 + 8, y, x + 12 + w1 + w2 + 8 + w3, y - bh), kvtr("Parcel info"), false, true, A_PARCEL, "");
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

// [S24] searched for by name until found, then reached by handle
template <class T> static T* keptPlacesChild(LLHandle<LLView>& kept, const LLView* root, const char* name)
{
    if (LLView* v = kept.get()) { return static_cast<T*>(v); }
    T* found = root->findChild<T>(name);
    if (found) { kept = static_cast<LLView*>(found)->getHandle(); }
    return found;
}

// the filter box is a real text box, placed by the view
void KVPlacesView::syncFilter()
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLLineEditor* filter = keptPlacesChild<LLLineEditor>(mFilterBox, fl, "places_filter");
    if (!filter) { return; }
    if (!mProfile)
    {
        if (LLLineEditor* name = keptPlacesChild<LLLineEditor>(mNameBox, fl, "place_name")) { if (name->getVisible()) { name->setVisible(false); } }
        if (LLTextEditor* notes = keptPlacesChild<LLTextEditor>(mNotesBox, fl, "place_notes")) { if (notes->getVisible()) { notes->setVisible(false); } }
    }
    const bool show = mFilterWanted && mFilterRect.getWidth() > 20;
    if (!show)
    {
        if (filter->getVisible()) { filter->setVisible(false); }
        if (mTab == T_HERE && !mFilter.empty()) { mFilter.clear(); filter->setText(LLStringExplicit(std::string())); }
        return;
    }
    LLRect r = mFilterRect;
    r.translate(getRect().mLeft, getRect().mBottom);
    if (!(filter->getRect() == r)) { filter->setShape(r); }
    if (!filter->getVisible()) { filter->setVisible(true); }
    filter->setLabel(LLStringExplicit(kvtr("Search places")));
    mFilter = filter->getText();
}

void KVPlacesView::draw()
{
    themeColors(std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1), mA, mB);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    mLh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    mW = rect.getWidth();
    mH = rect.getHeight();
    mHits.clear();
    mFilterWanted = false;
    setToolTip(LLStringExplicit(std::string()));

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, mA, mB);
    LLLocalClipRect clip(rect);

    rebuild();

    if (mProfile)
    {
        drawProfile();
        return;
    }
    syncProfileEditors();

    const S32 strip_h = 38;
    const S32 foot_h = 24;
    drawStrip(mH, strip_h);
    S32 y = mH - strip_h - 8;
    if (mTab != T_HERE)
    {
        const S32 tool_h = 24;
        drawTools(y, tool_h);
        y -= tool_h + 6;
        if (mTab == T_LAND)
        {
            drawChips(y, mW - 16);
            y -= chipsHeight(mW - 16);
        }
    }
    drawFooter(foot_h);
    flushText(mText);

    mList = LLRect(0, y, mW, foot_h);
    const S32 w = mW - 16 - 8;
    layoutLines(w);
    S32& scroll = mScroll[mTab];
    scroll = std::clamp(scroll, 0, std::max(0, mContentH - mList.getHeight()));
    {
        LLLocalClipRect list_clip(mList);
        if (mTab == T_HERE) { paintHere(8, mList.mTop - 4 + scroll, w); }
        else
        {
            for (const Line& ln : mLines)
            {
                const S32 top = mList.mTop + scroll - ln.y;
                if (top < mList.mBottom || top - ln.h > mList.mTop) { continue; }
                paintLine(ln, 8, top, w);
            }
        }
        flushText(mText);
    }
    mTrack = LLRect();
    if (mContentH > mList.getHeight())
    {
        const S32 th = mList.getHeight() - 4;
        const S32 thumb_h = std::max(24, th * mList.getHeight() / mContentH);
        const F32 f = (F32)scroll / (F32)std::max(1, mContentH - mList.getHeight());
        const S32 thumb_top = mList.mTop - 2 - (S32)(f * (F32)(th - thumb_h));
        mTrack = LLRect(mList.mRight - 8, mList.mTop - 2, mList.mRight - 1, mList.mBottom + 2);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(mList.mRight - 5, thumb_top, mList.mRight - 2, thumb_top - thumb_h), withAlpha(mA, over(mTrack) || mDragScroll ? 0.8f : 0.45f), true);
        addHit(mTrack, H_SCROLL);
    }
    syncFilter();
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

void KVPlacesView::act(S32 code, const std::string& key)
{
    Place* p = findPlace(key);
    switch (code)
    {
    case A_TELEPORT:
        if (!p) { break; }
        ensurePos(*p);
        if (p->histIndex >= 0) { gAgent.teleportViaLocation(p->pos); }
        else if (p->assetId.notNull()) { gAgent.teleportViaLandmark(p->assetId); }
        toast(kvtrf("Teleporting to [NAME]", { { "[NAME]", p->name } }));
        break;
    case A_MAP:
        if (!p) { break; }
        ensurePos(*p);
        if (p->havePos)
        {
            if (LLFloaterWorldMap* wm = LLFloaterWorldMap::getInstance()) { wm->trackLocation(p->pos); }
            LLFloaterReg::showInstance("world_map", "center");
        }
        else { toast(kvtr("Where this landmark is has not loaded yet")); }
        break;
    case A_COPY:
        if (!p) { break; }
        ensurePos(*p);
        if (p->havePos)
        {
            LLLandmarkActions::getSLURLfromPosGlobal(p->pos, [](std::string& slurl) { copyText(slurl); });
            toast(kvtr("Link copied"));
        }
        else { toast(kvtr("Where this landmark is has not loaded yet")); }
        break;
    case A_EDIT:
        if (p) { openProfile(LLSD().with("type", "landmark").with("id", p->itemId)); }
        break;
    case A_DELETE:
        if (!p) { break; }
        if (mArmed == p->key)
        {
            const LLUUID trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
            if (trash.notNull()) { change_item_parent(p->itemId, trash); }
            mArmed.clear();
            mOpen.clear();
            mBuiltAt = -10.0;
            toast(kvtr("Landmark moved to the trash"));
        }
        else { mArmed = p->key; }
        break;
    case A_REMOVE:
        if (!p) { break; }
        if (mArmed == p->key)
        {
            LLTeleportHistoryStorage::getInstance()->removeItem(p->histIndex);
            LLTeleportHistoryStorage::getInstance()->save(); // [S24] removeItem() does not persist
            mArmed.clear();
            mOpen.clear();
            mBuiltAt = -10.0;
            toast(kvtr("Removed from the history"));
        }
        else { mArmed = p->key; }
        break;
    case A_CLEAR:
        if (mArmed == "clear")
        {
            LLTeleportHistoryStorage::getInstance()->purgeItems();
            LLTeleportHistoryStorage::getInstance()->save(); // [S24] purgeItems() does not persist
            mArmed.clear();
            mOpen.clear();
            mBuiltAt = -10.0;
            toast(kvtr("History cleared"));
        }
        else { mArmed = "clear"; }
        break;
    case A_LANDMARK:
    case A_HERE_LM:
        if (LLLandmarkActions::landmarkAlreadyExists()) { toast(kvtr("This place is already a landmark")); }
        else { LLLandmarkActions::createLandmarkHere(); toast(kvtr("Landmark created")); mBuiltAt = -10.0; }
        break;
    case A_HERE_LINK:
    {
        LLSLURL slurl;
        LLAgentUI::buildSLURL(slurl);
        copyText(slurl.getSLURLString());
        toast(kvtr("Link copied"));
        break;
    }
    case A_PARCEL: { openProfile(LLSD().with("type", "agent")); break; }
    case A_DETAILS:
        if (p)
        {
            if (p->histIndex >= 0) { openProfile(LLSD().with("type", "teleport_history").with("id", p->histIndex)); }
            else { openProfile(LLSD().with("type", "landmark").with("id", p->itemId)); }
        }
        break;
    default: break;
    }
}

void KVPlacesView::activate(const Hit& h)
{
    switch (h.kind)
    {
    case H_TAB: setTab(h.a); mBuiltAt = -10.0; break;
    case H_THEME: gSavedSettings.setS32("KVPrefsTheme", (std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1) + 1) % kThemeCount); break;
    case H_CHIP: mChip = h.a; break;
    case H_SORT:
        do { mSort = (mSort + 1) % S_COUNT; } while (mTab == T_LAND && mSort == S_NEWEST);
        toast(kvtr(kSortToast[mSort]));
        break;
    case H_FOLDER: if (mCollapsed.count(h.text)) { mCollapsed.erase(h.text); } else { mCollapsed.insert(h.text); } break;
    case H_ROW: mOpen = mOpen == h.text ? std::string() : h.text; mArmed.clear(); break;
    case H_STAR:
        if (Place* p = findPlace(h.text))
        {
            const LLUUID target = p->fav ? landmarkRoot() : favoritesRoot();
            if (target.notNull() && p->itemId.notNull())
            {
                change_item_parent(p->itemId, target);
                toast(p->fav ? kvtr("Removed from the favourites bar") : kvtr("Added to the favourites bar"));
                mBuiltAt = -10.0;
            }
        }
        break;
    case H_NEWFOLDER:
        if (landmarkRoot().notNull())
        {
            gInventory.createNewCategory(landmarkRoot(), LLFolderType::FT_NONE, "New folder");
            toast(kvtr("Folder created"));
            mBuiltAt = -10.0;
        }
        break;
    case H_ACT:
        if (h.a >= A_PBACK && h.a <= A_PSEC) { profileAct(h.a, h.text); }
        else { act(h.a, h.text); }
        break;
    default: break;
    }
}

bool KVPlacesView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    mPressed = true;
    mPressAt = LLTimer::getElapsedSeconds();
    mMouseX = x;
    mMouseY = y;
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        if (h.kind == H_SCROLL) { mDragScroll = true; gFocusMgr.setMouseCapture(this); return true; }
        activate(h);
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVPlacesView::handleMouseUp(S32 x, S32 y, MASK mask)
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

bool KVPlacesView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    if (mDragScroll && mContentH > mList.getHeight())
    {
        const S32 span = std::max(1, mTrack.getHeight());
        const F32 f = std::clamp((F32)(mTrack.mTop - y) / (F32)span, 0.f, 1.f);
        (mProfile ? mProfScroll : mScroll[mTab]) = (S32)(f * (F32)(mContentH - mList.getHeight()));
    }
    return true;
}

bool KVPlacesView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (!mList.pointInRect(x, y)) { return LLView::handleScrollWheel(x, y, clicks); }
    S32& scroll = mProfile ? mProfScroll : mScroll[mTab];
    scroll = std::clamp(scroll + clicks * 60, 0, std::max(0, mContentH - mList.getHeight()));
    return true;
}

void KVPlacesView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

// +--------------------------------------------------------------------------+
// | THE PROFILE PAGE                                                         |
// +--------------------------------------------------------------------------+

KVPlacesView::~KVPlacesView()
{
    endProfileObservers();
}

void KVPlacesView::endProfileObservers()
{
    if (mObservedParcel.notNull())
    {
        if (LLRemoteParcelInfoProcessor::instanceExists()) { LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mObservedParcel, &mParcelObs); }
        mObservedParcel.setNull();
    }
    if (LLViewerParcelMgr::instanceExists())
    {
        LLViewerParcelMgr::getInstance()->removeObserver(&mSelObs);
        // the land selection that was made to read the parcel's traffic goes away with the page
        if (mProfSelecting && !LLViewerParcelMgr::getInstance()->selectionEmpty()) { LLViewerParcelMgr::getInstance()->deselectUnused(); }
    }
    mProfSelecting = false;
}

// a fresh page: nothing of the last one is kept
void KVPlacesView::beginProfile(S32 kind)
{
    endProfileObservers();
    if (!mProfile) { mBackTab = mTab; }
    mProfile = true;
    mProfKind = kind;
    mProfItem = nullptr;
    mProfParcelId.setNull();
    mProfPos.setZero();
    mProfHavePos = false;
    mRemote = LLParcelData();
    mHaveRemote = false;
    mRemoteError = false;
    mSnap.set(LLUUID::null);
    mProfScroll = 0;
    mProfArmed.clear();
    mProfEditable = false;
    mEditName.clear();
    mEditNotes.clear();
    mEditFolder.setNull();
    mFolderChoices.clear();
    mEditorsFor.setNull();
    mCovenantAskedAt = -100.0;
    mSecOpen.clear();
    mSecOpen["about"] = true;
    mSecOpen["parcel"] = true;
    mSecOpen["mine"] = true;
}

void KVPlacesView::closeProfile()
{
    if (!mProfile) { return; }
    endProfileObservers();
    mProfile = false;
    mProfItem = nullptr;
    mEditorsWanted = false;
    mTab = std::clamp(mBackTab, 0, (S32)T_COUNT - 1);
    mBuiltAt = -10.0;
}

// the place's parcel, asked for by where it is
void KVPlacesView::requestRegionParcel(const LLUUID& region_id, const LLVector3d& pos)
{
    LLViewerRegion* region = gAgent.getRegion();
    if (!region) { return; }
    const std::string url = region->getCapability("RemoteParcelRequest");
    if (url.empty()) { mRemoteError = true; return; }
    const LLVector3 pos_region((F32)fmod(pos.mdV[VX], (F64)REGION_WIDTH_METERS), (F32)fmod(pos.mdV[VY], (F64)REGION_WIDTH_METERS), (F32)pos.mdV[VZ]);
    LLRemoteParcelInfoProcessor::getInstance()->requestRegionParcelInfo(url, region_id, pos_region, pos, mParcelObs.getObserverHandle());
}

void KVPlacesView::onParcelData(const LLParcelData& d)
{
    mRemote = d;
    mHaveRemote = true;
    mRemoteError = false;
    mSnap.set(d.snapshot_id);
    // a parcel asked for by its id tells where it is
    if (!mProfHavePos && (d.global_x != 0.f || d.global_y != 0.f))
    {
        mProfPos = LLVector3d(d.global_x, d.global_y, d.global_z);
        mProfHavePos = true;
    }
}

// a place asked for by where it is answers first with its parcel's id: the details are asked for with that
void KVPlacesView::onParcelId(const LLUUID& id)
{
    if (!mProfile || id.isNull()) { mRemoteError = id.isNull(); return; }
    if (mObservedParcel == id) { return; }
    if (mObservedParcel.notNull()) { LLRemoteParcelInfoProcessor::getInstance()->removeObserver(mObservedParcel, &mParcelObs); }
    mProfParcelId = id;
    mObservedParcel = id;
    LLRemoteParcelInfoProcessor::getInstance()->addObserver(id, &mParcelObs);
    LLRemoteParcelInfoProcessor::getInstance()->sendParcelInfoRequest(id);
}

void KVPlacesView::onParcelError(S32)
{
    mRemoteError = true;
}

void KVPlacesView::onLandmarkLoaded(LLLandmark* lm)
{
    if (!lm || !mProfile || mProfKind != PK_LANDMARK) { return; }
    LLUUID region_id;
    lm->getRegionID(region_id);
    LLVector3d pos;
    if (lm->getGlobalPos(pos) && !pos.isExactlyZero())
    {
        mProfPos = pos;
        mProfHavePos = true;
    }
    requestRegionParcel(region_id, mProfPos);
}

// the folders a landmark can be moved to: the Landmarks folder and the folders in it, and where it is now if that is somewhere else
void KVPlacesView::buildFolderChoices()
{
    mFolderChoices.clear();
    const LLUUID root = landmarkRoot();
    auto path_of = [&](LLUUID id)
    {
        std::string path;
        for (S32 guard = 0; guard < 16 && id.notNull() && id != root; ++guard)
        {
            LLViewerInventoryCategory* cat = gInventory.getCategory(id);
            if (!cat) { break; }
            path = path.empty() ? cat->getName() : cat->getName() + " / " + path;
            id = cat->getParentUUID();
        }
        return path;
    };
    if (root.notNull()) { mFolderChoices.push_back({ root, kvtr("Landmarks") }); }
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLIsType is_category(LLAssetType::AT_CATEGORY);
    gInventory.collectDescendentsIf(root, cats, items, LLInventoryModel::EXCLUDE_TRASH, is_category);
    std::vector<std::pair<std::string, LLUUID>> subs;
    for (const auto& cat : cats) { if (cat) { subs.push_back({ path_of(cat->getUUID()), cat->getUUID() }); } }
    std::sort(subs.begin(), subs.end());
    for (const auto& sf : subs) { mFolderChoices.push_back({ sf.second, sf.first }); }
    if (mEditFolder.notNull())
    {
        bool known = false;
        for (const auto& f : mFolderChoices) { if (f.first == mEditFolder) { known = true; } }
        if (!known)
        {
            if (LLViewerInventoryCategory* cat = gInventory.getCategory(mEditFolder)) { mFolderChoices.push_back({ mEditFolder, cat->getName() }); }
        }
    }
}

void KVPlacesView::loadLandmarkProfile(const LLUUID& item_id)
{
    LLViewerInventoryItem* item = gInventory.getItem(item_id);
    if (!item) { return; }
    // an item that is a link shows the landmark it links to
    if (item->getActualType() == LLAssetType::AT_LINK)
    {
        item = gInventory.getItem(item->getLinkedUUID());
        if (!item) { return; }
    }
    if (item->getActualType() != LLAssetType::AT_LANDMARK) { return; }
    beginProfile(PK_LANDMARK);
    mProfItem = item;
    mProfEditable = gInventory.isObjectDescendentOf(item->getUUID(), gInventory.getRootFolderID()) && item->getPermissions().allowModifyBy(gAgent.getID());
    mEditName = item->getName();
    mEditNotes = item->getDescription();
    mEditFolder = item->getParentUUID();
    buildFolderChoices();
    LLHandle<LLView> handle = getHandle();
    LLLandmark* lm = gLandmarkList.getAsset(item->getAssetUUID(), [handle](LLLandmark* loaded)
    {
        if (KVPlacesView* view = dynamic_cast<KVPlacesView*>(handle.get())) { view->onLandmarkLoaded(loaded); }
    });
    if (lm) { onLandmarkLoaded(lm); }
}

// the keys the classic Places window took
void KVPlacesView::openProfile(const LLSD& params)
{
    const std::string type = params["type"].asString();
    if (type == "open_landmark_tab" || type == "list")
    {
        closeProfile();
        setTab(T_LAND);
        mBuiltAt = -10.0;
        return;
    }
    if (type == "open_teleport_history_tab")
    {
        closeProfile();
        setTab(T_VISIT);
        mBuiltAt = -10.0;
        return;
    }
    if (type == "agent")
    {
        beginProfile(PK_HERE);
        mProfPos = gAgent.getPositionGlobal();
        mProfHavePos = true;
        // reading the parcel's traffic needs the land selected, as the classic window did
        LLViewerParcelMgr::getInstance()->addObserver(&mSelObs);
        LLViewerParcelMgr::getInstance()->selectParcelAt(mProfPos);
        mProfSelecting = true;
        return;
    }
    if (type == "landmark")
    {
        loadLandmarkProfile(params["id"].asUUID());
        return;
    }
    if (type == "remote_place")
    {
        beginProfile(PK_REMOTE);
        if (params.has("id"))
        {
            mProfParcelId = params["id"].asUUID();
            mObservedParcel = mProfParcelId;
            LLRemoteParcelInfoProcessor::getInstance()->addObserver(mProfParcelId, &mParcelObs);
            LLRemoteParcelInfoProcessor::getInstance()->sendParcelInfoRequest(mProfParcelId);
        }
        else
        {
            mProfPos = LLVector3d(params["x"].asReal(), params["y"].asReal(), params["z"].asReal());
            mProfHavePos = true;
            requestRegionParcel(LLUUID::null, mProfPos);
        }
        return;
    }
    if (type == "teleport_history")
    {
        const auto& items = LLTeleportHistoryStorage::getInstance()->getItems();
        const S32 index = params["id"].asInteger();
        if (index < 0 || index >= (S32)items.size()) { return; }
        beginProfile(PK_HISTORY);
        mProfPos = items[index].mGlobalPos;
        mProfHavePos = true;
        requestRegionParcel(LLUUID::null, mProfPos);
        return;
    }
}

std::string KVPlacesView::ownerText(const LLUUID& id, bool group)
{
    if (id.isNull()) { return kvtr("(none)"); }
    if (group)
    {
        auto it = sGroupNames.find(id);
        if (it != sGroupNames.end()) { return it->second; }
        if (gCacheName)
        {
            gCacheName->getGroup(id, [](const LLUUID& gid, const std::string& name, bool) { sGroupNames[gid] = name; });
        }
        return "...";
    }
    LLAvatarName an;
    return LLAvatarNameCache::get(id, &an) ? an.getDisplayName() : std::string("...");
}

// the place you are in, read the way the classic profile read the selected parcel
bool KVPlacesView::buildHere(PD& d)
{
    LLViewerParcelMgr* vpm = LLViewerParcelMgr::getInstance();
    LLViewerRegion* region = gAgent.getRegion();
    LLParcel* parcel = vpm->getAgentParcel();
    if (!region || !parcel) { return false; }

    // the estate and its covenant are asked for again each minute and when the region changes
    if (mCovenantRegion != region->getRegionID() || LLTimer::getElapsedSeconds() - mCovenantAskedAt > 60.0)
    {
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessage("EstateCovenantRequest");
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->sendReliable(region->getHost());
        mCovenantAskedAt = LLTimer::getElapsedSeconds();
        mCovenantRegion = region->getRegionID();
    }

    mProfPos = gAgent.getPositionGlobal();
    const LLVector3 pos = gAgent.getPositionAgent();
    d.name = parcel->getName().empty() ? region->getName() : parcel->getName();
    d.desc = parcel->getDesc();
    d.regionLine = llformat("%s (%d, %d, %d)", region->getName().c_str(), (S32)pos.mV[VX], (S32)pos.mV[VY], (S32)pos.mV[VZ]);
    d.snapshot = parcel->getSnapshotID();
    const U8 access = region->getSimAccess();
    d.rating = access >= SIM_ACCESS_ADULT ? "A" : (access >= SIM_ACCESS_MATURE ? "M" : "G");
    d.youHere = true;
    d.forSale = parcel->getForSale();
    d.haveFlags = true;
    d.flags[0] = vpm->allowAgentFly(region, parcel);
    d.flags[1] = vpm->allowAgentBuild(parcel);
    d.flags[2] = vpm->allowAgentPush(region, parcel);
    d.flags[3] = vpm->allowAgentScripts(region, parcel);
    d.flags[4] = vpm->allowAgentVoice(region, parcel);
    d.flags[5] = vpm->allowAgentDamage(region, parcel);
    d.flags[6] = parcel->getSeeAVs();
    d.flags[7] = !d.flags[5];

    // the land
    d.haveLand = true;
    d.ownerId = parcel->getIsGroupOwned() ? parcel->getGroupID() : parcel->getOwnerID();
    d.ownerIsGroup = parcel->getIsGroupOwned();
    d.ownerPublic = parcel->isPublic();
    d.owner = d.ownerPublic ? kvtr("Public") : ownerText(d.ownerId, d.ownerIsGroup);
    d.group = parcel->getGroupID().isNull() ? kvtr("(none)") : ownerText(parcel->getGroupID(), true);
    d.area = llformat("%d m2", parcel->getArea());
    d.traffic = "...";
    LLParcelSelectionHandle sel = vpm->getFloatingParcelSelection();
    if (sel.notNull() && sel->getParcel() && vpm->getSelectionRegion() == region && sel->getParcel()->getLocalID() == parcel->getLocalID())
    {
        S32 area = 0, claim = 0, rent = 0;
        bool for_sale = false;
        F32 dwell = 0.f;
        vpm->getDisplayInfo(&area, &claim, &rent, &for_sale, &dwell);
        d.traffic = llformat("%.0f", dwell);
    }
    const S32 primitives = llmin(ll_round(parcel->getMaxPrimCapacity() * parcel->getParcelPrimBonus()), (S32)region->getMaxTasks());
    d.prims = kvtrf("[AVAILABLE] available, [ALLOCATED] allocated", { { "[AVAILABLE]", llformat("%d", primitives) }, { "[ALLOCATED]", llformat("%d", parcel->getPrimCount()) } });
    d.scripts = parcel->getAllowOtherScripts() ? kvtr("All residents") : (parcel->getAllowGroupScripts() ? kvtr("Group") : kvtr("Off"));
    d.terraform = parcel->getAllowTerraform() ? kvtr("On") : kvtr("Off");
    d.subdivide = region->getRegionFlag(REGION_FLAGS_ALLOW_PARCEL_CHANGES) ? kvtr("Can be changed") : kvtr("Cannot be changed");
    d.resale = region->getRegionFlag(REGION_FLAGS_BLOCK_LAND_RESELL) ? kvtr("Cannot be resold") : kvtr("Can be resold");
    d.price = d.forSale ? llformat("L$ %d", parcel->getSalePrice()) : kvtr("Not for sale");
    if (d.forSale)
    {
        const LLUUID buyer = parcel->getAuthorizedBuyerID();
        d.saleTo = buyer.isNull() ? kvtr("Anyone") : ownerText(buyer, false);
    }

    // the region and the estate
    d.haveRegion = true;
    d.regionName = region->getName();
    d.regionType = region->getLocalizedSimProductName();
    d.regionRating = region->getSimAccessString();
    LLAvatarName an;
    d.regionOwner = parcel->isPublic() ? kvtr("Public") : (LLAvatarNameCache::get(region->getOwner(), &an) ? an.getDisplayName() : std::string("..."));
    d.regionGroup = d.group;
    d.estateName = sEstateName.empty() ? std::string("...") : sEstateName;
    d.estateRating = region->getSimAccessString();
    d.estateOwner = sEstateOwner.isNull() ? std::string("...") : ownerText(sEstateOwner, false);
    return true;
}

// a place that is not where you are: what the server tells about its parcel
void KVPlacesView::buildRemote(PD& d)
{
    const bool landmark = mProfKind == PK_LANDMARK && mProfItem.notNull();
    if (mHaveRemote)
    {
        d.nameStandIn = mRemote.name.empty() && !landmark;
        d.name = mRemote.name.empty() ? (landmark ? mProfItem->getName() : std::string(KVTR_NOOP("(unnamed)"))) : mRemote.name;
        d.descStandIn = mRemote.desc.empty();
        d.desc = mRemote.desc.empty() ? std::string(KVTR_NOOP("No description.")) : mRemote.desc;
        d.snapshot = mRemote.snapshot_id;
        d.rating = (mRemote.flags & 0x2) ? "A" : ((mRemote.flags & 0x1) ? "M" : "G");
        d.forSale = mRemote.sale_price > 0;
        d.haveLand = true;
        d.ownerIsGroup = (mRemote.flags & 0x4) != 0;
        d.ownerId = mRemote.owner_id;
        d.owner = ownerText(mRemote.owner_id, d.ownerIsGroup);
        d.area = mRemote.billable_area == mRemote.actual_area ? llformat("%d m2", mRemote.actual_area)
            : kvtrf("[BILLABLE] of [ACTUAL] m2", { { "[BILLABLE]", llformat("%d", mRemote.billable_area) }, { "[ACTUAL]", llformat("%d", mRemote.actual_area) } });
        d.traffic = llformat("%.0f", mRemote.dwell);
        d.price = mRemote.sale_price > 0 ? llformat("L$ %d", mRemote.sale_price) : kvtr("Not for sale");
    }
    else
    {
        d.nameStandIn = !landmark;
        d.name = landmark ? mProfItem->getName() : std::string(KVTR_NOOP("Loading..."));
        d.descStandIn = true;
        d.desc = mRemoteError ? std::string(KVTR_NOOP("This place's details are not available from the server right now.")) : std::string(KVTR_NOOP("Loading the details..."));
        d.error = mRemoteError;
    }
    if (mProfHavePos) { d.regionLine = regionText(mProfPos); }
    else if (mHaveRemote) { d.regionLine = mRemote.sim_name; }
    d.youHere = mProfHavePos && (mProfPos - gAgent.getPositionGlobal()).length() < gSavedSettings.getF32("YouAreHereDistance");
}

bool KVPlacesView::buildPD(PD& d)
{
    if (mProfKind == PK_HERE) { return buildHere(d); }
    buildRemote(d);
    return true;
}

bool KVPlacesView::landmarkDirty() const
{
    if (mProfItem.isNull() || !mProfEditable) { return false; }
    std::string name = mEditName;
    std::string notes = mEditNotes;
    LLStringUtil::trim(name);
    LLStringUtil::trim(notes);
    return (!name.empty() && name != mProfItem->getName()) || notes != mProfItem->getDescription() || mEditFolder != mProfItem->getParentUUID();
}

// a section of the page: a header that opens and closes it, and a short fact shown while it is closed
S32 KVPlacesView::psection(bool paint, S32 x, S32 y, S32 w, const std::string& id, const std::string& title, const std::string& summary, bool def_open, const body_fn_t& body)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    auto found = mSecOpen.find(id);
    if (found == mSecOpen.end()) { found = mSecOpen.insert({ id, def_open }).first; }
    const bool open = found->second;
    const S32 hh = mLh + 14;
    S32 inner = 0;
    if (open) { inner = body(false, x + 10, y - hh, w - 20); }
    const S32 h = hh + (open ? inner + 10 : 0);
    if (paint)
    {
        const LLColor4 tc = profTint();
        card(LLRect(x, y, x + w, y - h), tc);
        const std::string up = upper(title);
        const S32 tw = bold->getWidth(up);
        addText(mText, up, bold, x + 10, y - hh / 2, mix(tc, LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f), LLFontDX::LEFT, LLFontDX::VCENTER);
        if (!open && !summary.empty()) { addText(mText, fitText(sm, summary, std::max(20, w - 20 - tw - 40)), sm, x + w - 26, y - hh / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER); }
        const F32 cx = (F32)(x + w - 15);
        const F32 cy = (F32)(y - hh / 2);
        std::vector<LLVector2> chev;
        if (open) { chev = { LLVector2(cx - 4.f, cy + 2.f), LLVector2(cx, cy - 2.f), LLVector2(cx + 4.f, cy + 2.f) }; }
        else { chev = { LLVector2(cx - 2.f, cy + 4.f), LLVector2(cx + 2.f, cy), LLVector2(cx - 2.f, cy - 4.f) }; }
        ribbon(chev, 0.9f, kDim);
        listHit(LLRect(x, y, x + w, y - hh), H_ACT, A_PSEC, id);
        if (open) { body(true, x + 10, y - hh, w - 20); }
    }
    return h;
}

// the whole page: the picture, the actions and the sections
S32 KVPlacesView::profileBody(bool paint, S32 x, S32 y, S32 w)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifBold();
    LLFontDX* big = LLFontDX::getFontSansSerifBig();
    const LLColor4 tc = profTint();
    PD d;
    const bool have = buildPD(d);
    S32 used = 0;
    mEditorsWanted = false;

    if (!have)
    {
        if (paint) { addText(mText, kvtr("Waiting for the parcel..."), sm, x + 4, y - 8, kMute); }
        return mLh + 24;
    }

    // ---- the picture, with the name over it ----
    const S32 hero_h = 168;
    const std::string name_shown = d.nameStandIn ? kvtr(d.name.c_str()) : d.name;
    if (paint)
    {
        const LLRect hr(x, y, x + w, y - hero_h);
        mSnap.set(d.snapshot);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        if (!mSnap.draw(hr))
        {
            fillChamfer(hr, 0, mix(tintFor(d.name), LLColor4(0.f, 0.f, 0.f, 1.f), 0.2f), mix(tintFor(d.name), LLColor4(0.f, 0.f, 0.f, 1.f), 0.6f));
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            addText(mText, initials(d.name), big, (hr.mLeft + hr.mRight) / 2, hr.mTop - hero_h / 2 + 10, LLColor4(1.f, 1.f, 1.f, 0.25f), LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        // the lower part fades to dark so the name can be read over any picture
        fillChamfer(LLRect(hr.mLeft, hr.mBottom + 74, hr.mRight, hr.mBottom), 0, kvtheme::themed(LLColor4(0.008f, 0.024f, 0.043f, 0.0f)), kvtheme::themed(LLColor4(0.008f, 0.024f, 0.043f, 0.92f)));
        dx_rect_2d(hr, withAlpha(tc, 0.45f), false);
        // the badges
        S32 bx = hr.mLeft + 8;
        auto badge = [&](const std::string& label, const LLColor4& col)
        {
            const S32 bw = sm->getWidth(label) + 12;
            const LLRect br(bx, hr.mTop - 8, bx + bw, hr.mTop - 8 - (mLh + 4));
            dx_rect_2d(br, kvtheme::themed(LLColor4(0.008f, 0.024f, 0.043f, 0.75f)), true);
            dx_rect_2d(br, withAlpha(col, 0.7f), false);
            addText(mText, label, sm, (br.mLeft + br.mRight) / 2, (br.mTop + br.mBottom) / 2, col, LLFontDX::HCENTER, LLFontDX::VCENTER);
            bx += bw + 5;
        };
        if (d.youHere) { badge(kvtr("YOU ARE HERE"), kGood); }
        if (d.forSale) { badge(kvtr("FOR SALE"), kWarn); }
        addText(mText, fitText(big, name_shown, w - 24), big, hr.mLeft + 12, hr.mBottom + 12 + mLh + 4, kText, LLFontDX::LEFT, LLFontDX::BOTTOM);
        std::string line = d.regionLine;
        S32 rate_w = 0;
        if (!d.rating.empty()) { rate_w = 28; }
        addText(mText, fitText(sm, line, w - 24 - rate_w), sm, hr.mLeft + 12, hr.mBottom + 8, kDim, LLFontDX::LEFT, LLFontDX::BOTTOM);
        if (!d.rating.empty())
        {
            const LLColor4 rc = d.rating == "G" ? kGood : (d.rating == "M" ? kWarn : kBad);
            const S32 lw = sm->getWidth(fitText(sm, line, w - 24 - rate_w));
            const LLRect rr(hr.mLeft + 12 + lw + 8, hr.mBottom + 8 + mLh, hr.mLeft + 12 + lw + 8 + 20, hr.mBottom + 8);
            dx_rect_2d(rr, withAlpha(rc, 0.15f), true);
            dx_rect_2d(rr, withAlpha(rc, 0.6f), false);
            addText(mText, d.rating, sm, (rr.mLeft + rr.mRight) / 2, (rr.mTop + rr.mBottom) / 2, rc, LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
    }
    used += hero_h + 8;

    // ---- the actions ----
    {
        const bool landmark = mProfKind == PK_LANDMARK && mProfItem.notNull();
        const bool here_kind = mProfKind == PK_HERE;
        const bool exists = here_kind && LLLandmarkActions::landmarkAlreadyExists();
        const bool can_tp = mProfHavePos && !here_kind && !d.youHere;
        const bool can_lm = here_kind && !exists;
        struct B { const char* label; S32 act; bool main; bool enabled; };
        const B list[6] = {
            { KVTR_NOOP("Teleport"), A_PTP, true, can_tp },
            { KVTR_NOOP("Show on map"), A_PMAP, false, mProfHavePos },
            { (landmark || exists) ? KVTR_NOOP("Edit landmark") : KVTR_NOOP("Landmark"), A_PLM, false, landmark || exists || can_lm },
            { KVTR_NOOP("Create pick"), A_PPICK, false, mProfHavePos && !LLAgentPicksInfo::getInstance()->isPickLimitReached() },
            { KVTR_NOOP("Share"), A_PSHARE, false, landmark },
            { KVTR_NOOP("Copy link"), A_PLINK, false, mProfHavePos } };
        S32 bx = x;
        S32 row_top = y - used;
        const S32 bh = mLh + 10;
        for (const B& b : list)
        {
            const S32 bw = sm->getWidth(kvtr(b.label)) + 22;
            if (bx + bw > x + w && bx > x) { bx = x; row_top -= bh + 5; }
            if (paint) { button(LLRect(bx, row_top, bx + bw, row_top - bh), kvtr(b.label), b.main, b.enabled, b.act, std::string()); }
            bx += bw + 5;
        }
        const S32 rows = 1 + (S32)((y - used - row_top) / (bh + 5));
        used += rows * (bh + 5) + 3;
    }

    // ---- My landmark ----
    if (mProfKind == PK_LANDMARK && mProfItem.notNull())
    {
        const bool editable = mProfEditable;
        used += psection(paint, x, y - used, w, "mine", kvtr("My landmark"), mProfItem->getName(), true,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                S32 yy = 0;
                const S32 label_w = 52;
                if (p) { addText(mText, fitText(sm, kvtr("Name"), label_w - 4), sm, ix, iy - yy - 4, kMute); }
                if (editable)
                {
                    if (p) { mNameRect = LLRect(ix + label_w, iy - yy, ix + iw, iy - yy - 22); mEditorsWanted = true; }
                }
                else if (p) { addText(mText, fitText(sm, mProfItem->getName(), iw - label_w), sm, ix + label_w, iy - yy - 4, kText); }
                yy += 22 + 8;
                if (p) { addText(mText, editable ? kvtr("Notes") : fitText(sm, kvtr("Notes"), label_w - 4), sm, ix, iy - yy - 2, kMute); }
                if (editable)
                {
                    yy += mLh + 4;
                    if (p) { mNotesRect = LLRect(ix, iy - yy, ix + iw, iy - yy - 56); }
                    yy += 56 + 8;
                }
                else
                {
                    const LinkLayout lay = layoutLinked(sm, mProfItem->getDescription().empty() ? kvtr("No notes.") : mProfItem->getDescription(), iw - label_w);
                    if (p) { for (const LinkSeg& sg : lay.segs) { addText(mText, sg.text, sm, ix + label_w + sg.x, iy - yy - 2 - sg.line * (mLh + 2), kDim); } }
                    yy += std::max(1, lay.lines) * (mLh + 2) + 8;
                }
                // the folder
                if (editable)
                {
                    if (p) { addText(mText, kvtr("Folder"), sm, ix, iy - yy - 2, kMute); }
                    yy += mLh + 6;
                    S32 cx = ix;
                    S32 rows = 1;
                    const S32 ch = mLh + 8;
                    for (size_t i = 0; i < mFolderChoices.size(); ++i)
                    {
                        const S32 cw = sm->getWidth(mFolderChoices[i].second) + 18;
                        if (cx + cw > ix + iw && cx > ix) { cx = ix; ++rows; }
                        if (p)
                        {
                            const LLRect r(cx, iy - yy - (rows - 1) * (ch + 4), cx + cw, iy - yy - (rows - 1) * (ch + 4) - ch);
                            chip(r, mFolderChoices[i].second, mFolderChoices[i].first == mEditFolder, true);
                            listHit(r, H_ACT, A_PFOLDER, mFolderChoices[i].first.asString());
                        }
                        cx += cw + 4;
                    }
                    yy += rows * (ch + 4) + 4;
                }
                // when and by whom
                {
                    LLAvatarName an;
                    const std::string creator = mProfItem->getCreatorUUID().isNull() ? kvtr("unknown") : (LLAvatarNameCache::get(mProfItem->getCreatorUUID(), &an) ? an.getDisplayName() : std::string("..."));
                    const time_t made = (time_t)mProfItem->getCreationDate();
                    char when[32] = "";
                    struct tm lt;
                    if (made > 0 && localtime_s(&lt, &made) == 0) { strftime(when, sizeof(when), "%d %b %Y", &lt); }
                    if (p) { addText(mText, fitText(sm, kvtrf("Made [DATE] by [NAME]", { { "[DATE]", when }, { "[NAME]", creator } }), iw), sm, ix, iy - yy - 2, kMute); }
                    yy += mLh + 8;
                }
                if (editable)
                {
                    const bool dirty = landmarkDirty();
                    const S32 bh = mLh + 10;
                    const S32 w1 = sm->getWidth(kvtr("Save")) + 26;
                    const S32 w2 = sm->getWidth(kvtr("Revert")) + 22;
                    const S32 w3 = sm->getWidth(kvtr("Confirm delete")) + 22;
                    if (p)
                    {
                        button(LLRect(ix, iy - yy, ix + w1, iy - yy - bh), kvtr("Save"), true, dirty, A_PSAVE, std::string());
                        button(LLRect(ix + w1 + 4, iy - yy, ix + w1 + 4 + w2, iy - yy - bh), kvtr("Revert"), false, dirty, A_PREVERT, std::string());
                        button(LLRect(ix + iw - w3, iy - yy, ix + iw, iy - yy - bh), mProfArmed == "delete" ? kvtr("Confirm delete") : kvtr("Delete"), false, true, A_PDELETE, std::string());
                    }
                    yy += bh + 2;
                }
                return yy;
            });
        used += 8;
    }

    // ---- About ----
    const std::string desc_shown = d.descStandIn ? kvtr(d.desc.c_str()) : d.desc;
    used += psection(paint, x, y - used, w, "about", kvtr("About"), d.descStandIn ? desc_shown : d.desc.substr(0, 40), true,
        [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
        {
            const LinkLayout lay = layoutLinked(sm, desc_shown.empty() ? kvtr("No description.") : desc_shown, iw - 2);
            const S32 lines = std::min(lay.lines, 12);
            if (p) { for (const LinkSeg& sg : lay.segs) { if (sg.line < 12) { addText(mText, sg.text, sm, ix + 2 + sg.x, iy - 2 - sg.line * (mLh + 2), kDim); } } }
            return std::max(1, lines) * (mLh + 2) + 4;
        });
    used += 8;

    // ---- Parcel: what is allowed ----
    if (d.haveFlags)
    {
        static const char* const kFlag[8] = { KVTR_NOOP("Fly"), KVTR_NOOP("Build"), KVTR_NOOP("Push"), KVTR_NOOP("Scripts"),
            KVTR_NOOP("Voice"), KVTR_NOOP("Damage"), KVTR_NOOP("See avatars"), KVTR_NOOP("Safe") };
        S32 on_count = 0;
        for (bool f : d.flags) { if (f) { ++on_count; } }
        used += psection(paint, x, y - used, w, "parcel", kvtr("Parcel"), kvtrf("[COUNT] of 8 allowed", { { "[COUNT]", llformat("%d", on_count) } }), true,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                const S32 fw = (iw - 3 * 4) / 4;
                if (p)
                {
                    for (S32 i = 0; i < 8; ++i)
                    {
                        const S32 col = i % 4;
                        const S32 row = i / 4;
                        const LLRect fr(ix + col * (fw + 4), iy - row * 46, ix + col * (fw + 4) + fw, iy - row * 46 - 42);
                        const bool on = d.flags[i];
                        dx_rect_2d(fr, on ? withAlpha(tc, 0.14f) : LLColor4(1.f, 1.f, 1.f, 0.03f), true);
                        dx_rect_2d(fr, on ? withAlpha(tc, 0.5f) : LLColor4(1.f, 1.f, 1.f, 0.10f), false);
                        const F32 cx = (F32)(fr.mLeft + fr.mRight) / 2.f;
                        const F32 cy = (F32)fr.mTop - 14.f;
                        strokeCircle(cx, cy, 6.f, 0.8f, on ? tc : kMute);
                        if (on) { fillCircle(cx, cy, 2.f, tc, 10); }
                        else { ribbon({ LLVector2(cx - 4.f, cy - 4.f), LLVector2(cx + 4.f, cy + 4.f) }, 0.8f, kMute); }
                        addText(mText, fitText(sm, kvtr(kFlag[i]), fw - 4), sm, (fr.mLeft + fr.mRight) / 2, fr.mBottom + mLh / 2 + 3, on ? kText : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
                    }
                }
                return 2 * 46;
            });
        used += 8;
    }

    // ---- Land ----
    if (d.haveLand)
    {
        used += psection(paint, x, y - used, w, "land", kvtr("Land"), d.traffic.empty() ? d.area : kvtrf("[AREA], traffic [TRAFFIC]", { { "[AREA]", d.area }, { "[TRAFFIC]", d.traffic } }), mProfKind != PK_HERE,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                S32 yy = 0;
                auto row = [&](const std::string& label, const std::string& value, S32 link_act = 0, const std::string& link_key = std::string())
                {
                    if (p)
                    {
                        addText(mText, fitText(sm, label, 94), sm, ix + 2, iy - yy, kMute);
                        const std::string v = fitText(sm, value, iw - 100);
                        addText(mText, v, sm, ix + 98, iy - yy, link_act ? tc : kText);
                        if (link_act) { listHit(LLRect(ix + 96, iy - yy + 2, ix + 98 + sm->getWidth(v), iy - yy - mLh - 2), H_ACT, link_act, link_key); }
                    }
                    yy += mLh + 5;
                };
                row(kvtr("Owner"), d.owner, d.ownerId.notNull() && !d.ownerPublic ? A_POWNER : 0, d.ownerId.asString() + (d.ownerIsGroup ? "g" : "a"));
                if (mProfKind == PK_HERE) { row(kvtr("Group"), d.group); }
                row(kvtr("Area"), d.area);
                row(kvtr("Traffic"), d.traffic);
                if (!d.prims.empty()) { row(kvtr("Prims"), d.prims); }
                if (!d.scripts.empty()) { row(kvtr("Scripts"), d.scripts); }
                if (!d.terraform.empty()) { row(kvtr("Terraform"), d.terraform); }
                if (!d.subdivide.empty()) { row(kvtr("Subdivide"), d.subdivide); }
                if (!d.resale.empty()) { row(kvtr("Resale"), d.resale); }
                row(kvtr("For sale"), d.price);
                if (!d.saleTo.empty()) { row(kvtr("Sale to"), d.saleTo); }
                if (mProfKind == PK_HERE)
                {
                    const S32 bw = sm->getWidth(kvtr("About Land")) + 22;
                    if (p) { button(LLRect(ix, iy - yy - 2, ix + bw, iy - yy - 2 - (mLh + 8)), kvtr("About Land"), false, true, A_PABOUT, std::string()); }
                    yy += mLh + 12;
                }
                return yy;
            });
        used += 8;
    }

    // ---- Region and estate ----
    if (d.haveRegion)
    {
        used += psection(paint, x, y - used, w, "region", kvtr("Region and estate"), d.regionName + ", " + d.estateName, false,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                S32 yy = 0;
                auto row = [&](const std::string& label, const std::string& value)
                {
                    if (p)
                    {
                        addText(mText, fitText(sm, label, 94), sm, ix + 2, iy - yy, kMute);
                        addText(mText, fitText(sm, value, iw - 100), sm, ix + 98, iy - yy, kText);
                    }
                    yy += mLh + 5;
                };
                row(kvtr("Region"), d.regionName);
                row(kvtr("Type"), d.regionType);
                row(kvtr("Rating"), d.regionRating);
                row(kvtr("Owner"), d.regionOwner);
                row(kvtr("Group"), d.regionGroup);
                row(kvtr("Estate"), d.estateName);
                row(kvtr("Estate rating"), d.estateRating);
                row(kvtr("Estate owner"), d.estateOwner);
                return yy;
            });
        used += 8;

        // ---- Covenant ----
        const std::string cov = sCovenantKnown ? (sCovenant.empty() ? kvtr("No covenant for this estate.") : sCovenant) : kvtr("Loading the covenant...");
        used += psection(paint, x, y - used, w, "cov", kvtr("Covenant"), sCovenantKnown && !sCovenant.empty() ? cov.substr(0, 40) : cov, false,
            [&](bool p, S32 ix, S32 iy, S32 iw) -> S32
            {
                const LinkLayout lay = layoutLinked(sm, cov, iw - 2);
                const S32 lines = std::min(lay.lines, 40);
                if (p) { for (const LinkSeg& sg : lay.segs) { if (sg.line < 40) { addText(mText, sg.text, sm, ix + 2 + sg.x, iy - 2 - sg.line * (mLh + 2), kDim); } } }
                return std::max(1, lines) * (mLh + 2) + 4;
            });
        used += 8;
    }
    return used;
}

void KVPlacesView::drawProfileNav(S32 top, S32 h)
{
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(LLRect(0, top, mW, top - h), kBar, true);
    dx_line_2d(0, top - h, mW, top - h, withAlpha(mA, 0.25f));
    const S32 ch = mLh + 10;
    const S32 cy = top - (h - ch) / 2;

    // Back: to the list this page was opened from
    const std::string back = kvtr(kTabName[std::clamp(mBackTab, 0, (S32)T_COUNT - 1)]);
    const S32 bw = sm->getWidth(back) + 34;
    const LLRect br(8, cy, 8 + bw, cy - ch);
    const bool hov = over(br);
    dx_rect_2d(br, hov ? withAlpha(mA, 0.22f) : LLColor4(1.f, 1.f, 1.f, 0.05f), true);
    dx_rect_2d(br, hov ? withAlpha(mA, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
    const F32 ax = (F32)br.mLeft + 13.f;
    const F32 ay = (F32)(br.mTop + br.mBottom) / 2.f;
    ribbon({ LLVector2(ax + 3.f, ay + 4.f), LLVector2(ax - 1.f, ay), LLVector2(ax + 3.f, ay - 4.f) }, 0.9f, hov ? kText : kDim);
    addText(mText, back, sm, br.mLeft + 22, (br.mTop + br.mBottom) / 2, hov ? kText : kDim, LLFontDX::LEFT, LLFontDX::VCENTER);
    addHit(br, H_ACT, A_PBACK);

    static const char* const kKind[4] = { KVTR_NOOP("HERE"), KVTR_NOOP("LANDMARK"), KVTR_NOOP("PLACE"), KVTR_NOOP("VISITED PLACE") };
    addText(mText, kvtr(kKind[std::clamp(mProfKind, 0, 3)]), LLFontDX::getFontSansSerifBold(), br.mRight + 12, (br.mTop + br.mBottom) / 2, mix(profTint(), LLColor4(1.f, 1.f, 1.f, 1.f), 0.45f), LLFontDX::LEFT, LLFontDX::VCENTER);

    const S32 theme = std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1);
    const std::string tl = std::string("DISP: ") + themeName(theme);
    const S32 tw = sm->getWidth(tl) + 18;
    const LLRect tr(mW - 8 - tw, cy, mW - 8, cy - ch);
    chip(tr, tl, false, true);
    addHit(tr, H_THEME);
}

// the real name and notes boxes of a landmark sit in its card; one that would stick out of the list is hidden
void KVPlacesView::syncProfileEditors()
{
    LLFloater* fl = getParentByType<LLFloater>();
    if (!fl) { return; }
    LLLineEditor* name = keptPlacesChild<LLLineEditor>(mNameBox, fl, "place_name");
    LLTextEditor* notes = keptPlacesChild<LLTextEditor>(mNotesBox, fl, "place_notes");
    if (!name || !notes) { return; }
    const bool show = mProfile && mProfKind == PK_LANDMARK && mProfItem.notNull() && mProfEditable && mEditorsWanted && mSecOpen["mine"]
        && mNameRect.mTop <= mList.mTop && mNameRect.mBottom >= mList.mBottom && mNotesRect.mTop <= mList.mTop && mNotesRect.mBottom >= mList.mBottom;
    if (!show)
    {
        if (name->getVisible()) { name->setVisible(false); }
        if (notes->getVisible()) { notes->setVisible(false); }
        return;
    }
    if (mEditorsFor != mProfItem->getUUID() || !name->getVisible())
    {
        if (mEditorsFor != mProfItem->getUUID())
        {
            name->setText(LLStringExplicit(mEditName));
            notes->setText(LLStringExplicit(mEditNotes));
            mEditorsFor = mProfItem->getUUID();
        }
    }
    auto place = [&](LLView* v, const LLRect& local)
    {
        LLRect r = local;
        r.translate(getRect().mLeft, getRect().mBottom);
        if (!(v->getRect() == r)) { v->setShape(r); }
        if (!v->getVisible()) { v->setVisible(true); }
    };
    place(name, mNameRect);
    place(notes, mNotesRect);
    mEditName = name->getText();
    mEditNotes = notes->getValue().asString();
}

void KVPlacesView::drawProfile()
{
    const S32 nav_h = 38;
    const S32 foot_h = 24;
    drawProfileNav(mH, nav_h);
    drawFooter(foot_h);
    // the footer says what the page is about
    flushText(mText);

    mList = LLRect(0, mH - nav_h - 6, mW, foot_h);
    const S32 w = mW - 16 - 8;
    mContentH = profileBody(false, 8, 0, w) + 14;
    mProfScroll = std::clamp(mProfScroll, 0, std::max(0, mContentH - mList.getHeight()));
    {
        LLLocalClipRect list_clip(mList);
        profileBody(true, 8, mList.mTop - 4 + mProfScroll, w);
        flushText(mText);
    }
    mTrack = LLRect();
    if (mContentH > mList.getHeight())
    {
        const S32 th = mList.getHeight() - 4;
        const S32 thumb_h = std::max(24, th * mList.getHeight() / mContentH);
        const F32 f = (F32)mProfScroll / (F32)std::max(1, mContentH - mList.getHeight());
        const S32 thumb_top = mList.mTop - 2 - (S32)(f * (F32)(th - thumb_h));
        mTrack = LLRect(mList.mRight - 8, mList.mTop - 2, mList.mRight - 1, mList.mBottom + 2);
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(mList.mRight - 5, thumb_top, mList.mRight - 2, thumb_top - thumb_h), withAlpha(mA, over(mTrack) || mDragScroll ? 0.8f : 0.45f), true);
        addHit(mTrack, H_SCROLL);
    }
    syncProfileEditors();
    syncFilter();
    LLView::draw();
}

// the actions of the page: the ones the classic profile had
void KVPlacesView::profileAct(S32 code, const std::string& key)
{
    const bool landmark = mProfKind == PK_LANDMARK && mProfItem.notNull();
    PD d;
    buildPD(d);
    switch (code)
    {
    case A_PBACK: closeProfile(); break;
    case A_PSEC: mSecOpen[key] = !mSecOpen[key]; break;
    case A_PTP:
        if (!mProfHavePos) { break; }
        if (landmark)
        {
            LLSD payload;
            payload["asset_id"] = mProfItem->getAssetUUID();
            LLSD args;
            args["LOCATION"] = mProfItem->getName();
            LLNotificationsUtil::add("TeleportFromLandmark", args, payload);
        }
        else
        {
            gAgent.teleportViaLocation(mProfPos);
            if (LLFloaterWorldMap* wm = LLFloaterWorldMap::getInstance()) { wm->trackLocation(mProfPos); }
        }
        break;
    case A_PMAP:
        if (mProfHavePos)
        {
            if (LLFloaterWorldMap* wm = LLFloaterWorldMap::getInstance()) { wm->trackLocation(mProfPos); }
            LLFloaterReg::showInstance("world_map", "center");
        }
        break;
    case A_PLM:
        if (landmark) { mSecOpen["mine"] = true; }
        else if (mProfKind == PK_HERE)
        {
            if (LLViewerInventoryItem* existing = LLLandmarkActions::findLandmarkForAgentPos()) { loadLandmarkProfile(existing->getUUID()); }
            else { LLLandmarkActions::createLandmarkHere(); toast(kvtr("Landmark created")); }
        }
        break;
    case A_PPICK:
    {
        if (!mProfHavePos) { break; }
        LLPickData data;
        data.pos_global = mProfPos;
        data.name = d.name;
        data.sim_name = mProfKind == PK_HERE && gAgent.getRegion() ? gAgent.getRegion()->getName() : (mHaveRemote ? mRemote.sim_name : std::string());
        data.desc = d.desc;
        data.snapshot_id = d.snapshot;
        data.parcel_id = mProfParcelId;
        if (gSavedSettings.getBOOL("KVProfileNew")) { LLFloaterKVProfile::createPick(data); }
        else
        {
            LLFloaterProfile* profile = dynamic_cast<LLFloaterProfile*>(LLFloaterReg::showInstance("profile", LLSD().with("id", gAgentID)));
            if (profile) { profile->createPick(data); }
        }
        break;
    }
    case A_PSHARE:
        if (landmark)
        {
            uuid_set_t ids;
            ids.insert(mProfItem->getUUID());
            LLAvatarActions::shareWithAvatars(ids, getParentByType<LLFloater>());
        }
        break;
    case A_PLINK:
        if (mProfHavePos)
        {
            LLLandmarkActions::getSLURLfromPosGlobal(mProfPos, [](std::string& slurl)
            {
                if (slurl.empty()) { LLNotificationsUtil::add("LandmarkLocationUnknown"); }
                else { copyText(slurl); }
            });
            toast(kvtr("Link copied"));
        }
        break;
    case A_PFOLDER: mEditFolder = LLUUID(key); break;
    case A_PREVERT:
        if (landmark)
        {
            mEditName = mProfItem->getName();
            mEditNotes = mProfItem->getDescription();
            mEditFolder = mProfItem->getParentUUID();
            mEditorsFor.setNull();
            toast(kvtr("Changes discarded"));
        }
        break;
    case A_PSAVE:
    {
        if (!landmark || !mProfEditable) { break; }
        std::string name = mEditName;
        std::string notes = mEditNotes;
        LLStringUtil::trim(name);
        LLStringUtil::trim(notes);
        const LLUUID folder_id = mEditFolder;
        const bool change_parent = folder_id != mProfItem->getParentUUID();
        LLPointer<LLViewerInventoryItem> new_item = new LLViewerInventoryItem(mProfItem.get());
        if (!name.empty() && (mProfItem->getName() != name || mProfItem->getDescription() != notes))
        {
            new_item->rename(name);
            new_item->setDescription(notes);
            LLPointer<LLInventoryCallback> cb;
            if (change_parent) { cb = new KVLandmarkParent(new_item, folder_id); }
            LLInventoryModel::LLCategoryUpdate up(mProfItem->getParentUUID(), 0);
            gInventory.accountForUpdate(up);
            update_inventory_item(new_item, cb);
        }
        else if (change_parent)
        {
            LLInventoryModel::update_list_t update;
            update.push_back(LLInventoryModel::LLCategoryUpdate(mProfItem->getParentUUID(), -1));
            update.push_back(LLInventoryModel::LLCategoryUpdate(folder_id, 1));
            gInventory.accountForUpdate(update);
            new_item->setParent(folder_id);
            new_item->updateParentOnServer(false);
        }
        gInventory.updateItem(new_item);
        gInventory.notifyObservers();
        mProfItem = new_item;
        mEditorsFor.setNull();
        mBuiltAt = -10.0;
        toast(kvtr("Landmark saved"));
        break;
    }
    case A_PDELETE:
        if (!landmark) { break; }
        if (mProfArmed == "delete")
        {
            const LLUUID trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
            if (trash.notNull()) { change_item_parent(mProfItem->getUUID(), trash); }
            mProfArmed.clear();
            mBuiltAt = -10.0;
            closeProfile();
            toast(kvtr("Landmark moved to the trash"));
        }
        else { mProfArmed = "delete"; }
        break;
    case A_POWNER:
    {
        if (key.empty()) { break; }
        const LLUUID id(key.substr(0, key.size() - 1));
        if (key.back() == 'g') { LLGroupActions::show(id); }
        else { LLAvatarActions::showProfile(id); }
        break;
    }
    case A_PABOUT: LLFloaterReg::showInstance("about_land"); break;
    default: break;
    }
}

// +--------------------------------------------------------------------------+
// | THE FLOATER                                                              |
// +--------------------------------------------------------------------------+

LLFloaterKVPlaces::LLFloaterKVPlaces(const LLSD& key)
    : LLFloater(key)
{
}

bool LLFloaterKVPlaces::postBuild()
{
    return true;
}

void LLFloaterKVPlaces::setFocus(bool b)
{
    if (b && !hasFocus()) { gFocusMgr.clearLastFocusForGroup(this); }
    LLFloater::setFocus(b);
}

static KVPlacesHost* placesHost()
{
    LLFloater* fl = LLFloaterReg::findInstance("kv_places");
    return fl ? dynamic_cast<KVPlacesHost*>(fl->findChild<LLView>("places_view")) : nullptr;
}

void LLFloaterKVPlaces::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);
    if (KVPlacesHost* host = dynamic_cast<KVPlacesHost*>(findChild<LLView>("places_view")))
    {
        if (key.isMap() && key.has("tab")) { host->setTab(key["tab"].asInteger()); }
    }
}

// static
void LLFloaterKVPlaces::showTab(S32 tab)
{
    LLSD key;
    if (tab >= 0) { key["tab"] = tab; }
    LLFloaterReg::showInstance("kv_places", key);
    if (tab >= 0)
    {
        // the window may already have been open: onOpen is not called again for it
        if (KVPlacesHost* host = placesHost()) { host->setTab(tab); }
    }
}

// static
void LLFloaterKVPlaces::toggleTab(S32 tab)
{
    KVPlacesHost* host = placesHost();
    if (host && LLFloaterReg::instanceVisible("kv_places") && host->currentTab() == tab)
    {
        LLFloaterReg::hideInstance("kv_places");
        return;
    }
    showTab(tab);
}

// static
void LLFloaterKVPlaces::showProfile(const LLSD& params)
{
    const std::string type = params["type"].asString();
    // the flows that open the classic landmark and pick editors are still the classic ones
    if (type == "create_pick" || type == "create_landmark")
    {
        LLFloaterSidePanelContainer::showPanel("places", params);
        return;
    }
    if (!LLFloaterPopoutManager::isPoppedOut("kv_places")) { LLFloaterReg::showInstance("kv_places"); }
    if (KVPlacesHost* host = placesHost()) { host->openProfile(params); }
}

// static
void LLFloaterKVPlaces::setEstateInfo(const std::string& name, const LLUUID& owner_id)
{
    sEstateName = name;
    sEstateOwner = owner_id;
}

// static
void LLFloaterKVPlaces::setCovenant(const std::string& text)
{
    sCovenant = text;
    sCovenantKnown = true;
}
