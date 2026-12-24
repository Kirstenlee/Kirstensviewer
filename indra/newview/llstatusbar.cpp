/**
* @file llstatusbar.cpp
* @brief LLStatusBar class implementation
*
* $LicenseInfo:firstyear=2002&license=viewerlgpl$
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

#include "llstatusbar.h"

// viewer includes
#include "llagent.h"
#include "llagentcamera.h"
#include "llbutton.h"
#include "llcommandhandler.h"
#include "llfirstuse.h"
#include "llviewercontrol.h"
#include "llfloaterbuycurrency.h"
#include "llbuycurrencyhtml.h"
#include "llpanelnearbymedia.h"
#include "llpanelpresetscamerapulldown.h"
#include "llpanelpresetspulldown.h"
#include "llpanelvolumepulldown.h"
#include "llfloatermarketplace.h"
#include "llfloaterregioninfo.h"
#include "llfloaterscriptdebug.h"
#include "llhints.h"
#include "llhudicon.h"
#include "llnavigationbar.h"
#include "llkeyboard.h"
#include "llmenugl.h"
#include "llrootview.h"
#include "llsd.h"
#include "lltextbox.h"
#include "llui.h"
#include "llviewerparceloverlay.h"
#include "llviewerregion.h"
#include "llviewerstats.h"
#include "llviewerwindow.h"
#include "kvtopbar.h"
#include "llwindow.h"
#include "kvbuttonpaint.h"
#include "kvpalette.h"
#include "DXUIImage.h"
#include "llframetimer.h"
#include "llvoavatarself.h"
#include "llresmgr.h"
#include "llworld.h"
#include "llstatgraph.h"
#include "llviewermedia.h"
#include "llviewermenu.h"   // for gMenuBarView
#include "llviewerparcelmgr.h"
#include "llviewerthrottle.h"
#include "lluictrlfactory.h"

#include "lltoolmgr.h"
#include "llfocusmgr.h"
#include "llappviewer.h"
#include "lltrans.h"

// library includes
#include "llfloaterreg.h"
#include "DXFont.h"
#include "llrect.h"
#include "llerror.h"
#include "llnotificationsutil.h"
#include "llparcel.h"
#include "llstring.h"
#include "message.h"
#include "llsearchableui.h"
#include "llsearcheditor.h"

// system includes
#include <iomanip>


//
// Globals
//
LLStatusBar *gStatusBar = NULL;
S32 STATUS_BAR_HEIGHT = 26;
extern S32 MENU_BAR_HEIGHT;


// TODO: these values ought to be in the XML too
const S32 SIM_STAT_WIDTH = 8;
const LLColor4 SIM_OK_COLOR(0.f, 1.f, 0.f, 1.f);
const LLColor4 SIM_WARN_COLOR(1.f, 1.f, 0.f, 1.f);
const LLColor4 SIM_FULL_COLOR(1.f, 0.f, 0.f, 1.f);
const F32 ICON_TIMER_EXPIRY     = 3.f; // How long the balance and health icons should flash after a change.

static void onClickVolume(void*);

LLStatusBar::LLStatusBar(const LLRect& rect)
:   LLPanel(),
    mTextTime(NULL),
    mSGBandwidth(NULL),
    mSGPacketLoss(NULL),
    mBtnVolume(NULL),
    mBoxBalance(NULL),
    mBalance(0),
    mBalanceClicked(false),
    mObscureBalance(false),
    mHealth(100),
    mSquareMetersCredit(0),
    mSquareMetersCommitted(0),
    mFilterEdit(NULL),          // Edit for filtering
    mSearchPanel(NULL)          // Panel for filtering
{
    setRect(rect);

    // status bar can possible overlay menus?
    setMouseOpaque(false);

    buildFromFile("panel_status_bar.xml");
}

LLStatusBar::~LLStatusBar()
{
    // LLView destructor cleans up children
}

//-----------------------------------------------------------------------
// Overrides
//-----------------------------------------------------------------------

// virtual
// [S24] the camera, graphics and media pictures are plain white: a light theme draws them in its text colour
void LLStatusBar::tintWhiteIcons()
{
    static const LLUIColor stock = LLUIColorTable::instance().getColor("ButtonImageColor");
    const bool light = kvpalette::light();
    const LLColor4 ink = light ? kvpalette::tone(kvpalette::T_TEXT) : LLColor4::white;
    mIconPresetsCamera->setColor(ink);
    mIconPresetsGraphic->setColor(ink);
    mMediaToggle->setImageColor(light ? LLUIColor(ink) : stock);
    mMediaToggle->setDisabledImageColor(light ? LLUIColor(ink % 0.5f) : stock);
}

void LLStatusBar::draw()
{
    refresh();
    tintWhiteIcons();
    updateIslandLayout();
    updateNarrowLayout();
    if (mIslandStyle)
    {
        for (const LLRect& island : islandRects()) { kvtopbar::drawIsland(island); }
        if (mSearchPanel && mSearchPanel->getVisible())
        {
            const LLColor4 fill(0.80f, 0.82f, 0.86f, 0.95f);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            kvbutton::tray(mSearchPanel->getRect(), kvbutton::STYLE_PILL, fill, fill, LLColor4(1.f, 1.f, 1.f, 0.35f), fill);
            if (mSearchIcon && !mSearchOpen)
            {
                if (DXUIImagePtr glass = LLUI::getUIImage("Search"))
                {
                    const LLRect& r = mSearchPanel->getRect();
                    glass->draw(r.getCenterX() - 6, r.getCenterY() - 6, 12, 12, LLColor4(0.2f, 0.22f, 0.28f, 1.f));
                }
            }
        }
    }
    LLPanel::draw();
}

namespace
{
    // the status controls left to right by kind, then the two net graphs: which cluster plate each sits on
    constexpr const char* ISLAND_CONTROLS[] = { "menu_search_panel", "balance_bg", "TimeText", "presets_icon_camera",
                                                "presets_icon_graphic", "media_toggle_btn", "volume_btn" };
    constexpr S32 ISLAND_CLUSTER[] = { 0, 1, 2, 3, 3, 4, 4, 5, 5 };
    constexpr S32 ISLAND_MARGIN = 16;   // from the window edges
    constexpr S32 ISLAND_DROP = 4;      // controls move down to the middle of the taller strip
    constexpr S32 ISLAND_APART = 16;    // extra room between clusters
    constexpr S32 ISLAND_BUY_GAP = 4;
    constexpr S32 ISLAND_GRAPH_TRIM = 3;
    constexpr S32 ISLAND_SEARCH_ICON = 26;    // the search box with no room to show
}

// [S24] stretch over the taller strip and move the menus and controls into their places, or put them back
void LLStatusBar::updateIslandLayout()
{
    static LLCachedControl<S32> top_style(gSavedSettings, "KVTopStyle", 0);
    const S32 style = gViewerWindow->isTopStripClear() ? llclamp((S32)top_style, 1, 2) : 0;

    // the menu bar holder fixes the classic height; the strip is taller only while islands show
    LLView* strip = getParent();
    LLView* menu_holder = gMenuBarView ? gMenuBarView->getParent() : nullptr;
    if (!strip || !menu_holder) { return; }
    const S32 top = strip->getRect().getHeight();
    const S32 height = style ? top : menu_holder->getRect().getHeight();
    const LLRect wanted(0, top, strip->getRect().getWidth(), top - height);
    if (getRect() != wanted) { setShape(wanted); }

    if (style == mIslandStyle) { return; }
    mIslandStyle = style;
    setSearchIcon(false, false);    // whole again while things are moved; the fit pass decides afresh

    const bool was_islands = !mIslandShifts.empty();
    for (const IslandShift& moved : mIslandShifts)
    {
        LLRect rect = moved.view->getRect();
        rect.mTop += moved.trim_top;
        rect.mBottom -= moved.trim_bottom;
        rect.translate(-moved.dx, -moved.dy);
        moved.view->setShape(rect);
    }
    mIslandShifts.clear();

    if (mIslandViews.empty())
    {
        for (const char* name : ISLAND_CONTROLS) { mIslandViews.push_back(getChildView(name)); }
        mIslandViews.push_back(mSGBandwidth);
        mIslandViews.push_back(mSGPacketLoss);
    }
    if (style)
    {
        auto shift = [this](LLView* view, S32 dx, S32 dy, S32 trim_top, S32 trim_bottom)
        {
            LLRect rect = view->getRect();
            rect.translate(dx, dy);
            rect.mTop -= trim_top;
            rect.mBottom += trim_bottom;
            view->setShape(rect);
            mIslandShifts.push_back({ view, dx, dy, trim_top, trim_bottom });
        };
        shift(menu_holder, ISLAND_MARGIN, -ISLAND_DROP, 0, 0);
        for (size_t i = 0; i < mIslandViews.size(); ++i)
        {
            // the search box follows the balance, so it only moves down here
            const S32 apart = style == 2 ? (5 - ISLAND_CLUSTER[i]) * ISLAND_APART : 0;
            const S32 dx = i == 0 ? 0 : -(ISLAND_MARGIN + apart);
            // the net graphs hang from the bottom edge, which has already dropped the whole growth; they are
            // also cut down to sit inside their plate
            const bool graph = mIslandViews[i] == mSGBandwidth || mIslandViews[i] == mSGPacketLoss;
            if (graph) { shift(mIslandViews[i], dx, ISLAND_DROP, ISLAND_GRAPH_TRIM, ISLAND_GRAPH_TRIM); }
            else { shift(mIslandViews[i], dx, i == 0 ? -ISLAND_DROP : -(ISLAND_DROP - 1), 0, 0); }    // the search pill sits a pixel lower than text
        }
        shift(getChildView("buyL"), -ISLAND_BUY_GAP, 0, 1, 0);
        shift(getChildView("goShop"), 0, 0, 1, 0);
    }
    if (was_islands != (style != 0)) { styleIslandControls(style != 0); }
    if (mSearchPanel->getVisible()) { updateMenuSearchPosition(); }
}

// [S24] room is what is left between the window edge and the controls
void LLStatusBar::updateNarrowLayout()
{
    if (!gMenuBarView || gAgentCamera.cameraMouselook()) { return; }
    if (!mIslandStyle) { gMenuBarView->fitWidth(S32_MAX); return; }

    const bool search = mSearchPanel->getVisible();
    if (!mSearchWidth) { mSearchWidth = mSearchPanel->getRect().getWidth(); }
    const S32 controls_left = mIslandViews[1]->getRect().mLeft    // balance_bg, cached: no name search per frame
                               - (mIslandStyle == 2 ? ISLAND_APART : 0);
    const S32 room = controls_left - ISLAND_MARGIN - 48;    // plate padding and a gap between the two ends

    const bool icon = search && gMenuBarView->fullWidth() > room - mSearchWidth - 12;
    bool open = icon && mSearchOpen;
    if (open && !gFocusMgr.childHasKeyboardFocus(mFilterEdit) && mFilterEdit->getText().empty()) { open = false; }
    setSearchIcon(icon, open);

    gMenuBarView->fitWidth(room - (search ? (icon ? ISLAND_SEARCH_ICON : mSearchWidth) + 12 : 0));
}

// opened, the box grows to the right over the balance, so the menus it searches stay in sight
void LLStatusBar::setSearchIcon(bool icon, bool open)
{
    if (icon == mSearchIcon && open == mSearchOpen) { return; }
    const bool was_open = mSearchOpen;
    mSearchIcon = icon;
    mSearchOpen = open;

    const bool closed = icon && !open;
    const S32 width = closed ? ISLAND_SEARCH_ICON : mSearchWidth;
    mFilterEdit->setVisible(!closed);
    if (open != was_open) { getChildView("balance_bg")->setVisible(!open); }
    LLRect rect = mSearchPanel->getRect();
    rect.mRight = rect.mLeft + width;
    mSearchPanel->setShape(rect);
    updateMenuSearchPosition();
}

// a pill shaped search box and a centred clock; the classic bar gets its own looks back
void LLStatusBar::styleIslandControls(bool islands)
{
    mTextTime->setHAlignment(islands ? DXFont::HCENTER : DXFont::RIGHT);
    mSearchPanel->setBackgroundVisible(!islands);
    mFilterEdit->setFieldHidden(islands);
}

// the menus get one plate; the controls one (Living centre) or one for each kind (Clusters)
std::vector<LLRect> LLStatusBar::islandRects()
{
    std::vector<LLRect> islands;
    if (!mIslandStyle || gAgentCamera.cameraMouselook()) { return islands; }    // mouselook hides what sits on them

    const S32 top = getRect().getHeight() - 2;
    const S32 bottom = 2;
    const bool apart = mIslandStyle == 2;
    const S32 pad = apart ? 9 : 14;

    if (gMenuBarView && gMenuBarView->getVisible())
    {
        LLRect menus;
        gMenuBarView->localRectToOtherView(gMenuBarView->getLocalRect(), &menus, this);
        islands.push_back(LLRect(llmax(menus.mLeft - 12, 2), top, menus.mRight + 12, bottom));
    }

    LLRect span[6];
    for (size_t i = 0; i < mIslandViews.size(); ++i)
    {
        LLView* view = mIslandViews[i];
        if (!view || !view->getVisible() || view->getRect().isEmpty()) { continue; }
        LLRect& group = span[apart ? ISLAND_CLUSTER[i] : 0];
        if (group.isEmpty()) { group = view->getRect(); }
        else { group.unionWith(view->getRect()); }
    }
    for (const LLRect& group : span)
    {
        if (!group.isEmpty()) { islands.push_back(LLRect(group.mLeft - pad, top, llmin(group.mRight + pad, getRect().getWidth() - 2), bottom)); }
    }
    return islands;
}

bool LLStatusBar::onIsland(S32 x, S32 y)
{
    for (const LLRect& island : islandRects())
    {
        if (island.pointInRect(x, y)) { return true; }
    }
    return false;
}

// a click on a plate stays with the bar; between plates it belongs to the world
bool LLStatusBar::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (mSearchIcon && !mSearchOpen && mSearchPanel->getVisible() && mSearchPanel->getRect().pointInRect(x, y))
    {
        setSearchIcon(true, true);
        mFilterEdit->setFocus(true);
        return true;
    }
    if (LLPanel::handleMouseDown(x, y, mask)) { return true; }
    return onIsland(x, y);
}

bool LLStatusBar::handleHover(S32 x, S32 y, MASK mask)
{
    if (LLPanel::handleHover(x, y, mask)) { return true; }
    if (!onIsland(x, y)) { return false; }
    getWindow()->setCursor(UI_CURSOR_ARROW);
    return true;
}

bool LLStatusBar::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    if (gViewerWindow->isTopStripClear() && !onIsland(x, y)) { return false; }
    show_navbar_context_menu(this,x,y);
    return true;
}

bool LLStatusBar::postBuild()
{
    gMenuBarView->setRightMouseDownCallback(boost::bind(&show_navbar_context_menu, _1, _2, _3));

    mTextTime = getChild<LLTextBox>("TimeText" );

    getChild<LLUICtrl>("buyL")->setCommitCallback(
        boost::bind(&LLStatusBar::onClickBuyCurrency, this));

    getChild<LLUICtrl>("goShop")->setCommitCallback(
        boost::bind(&LLStatusBar::onClickShop, this));

    mBoxBalance = getChild<LLTextBox>("balance");
    mBoxBalance->setClickedCallback(&LLStatusBar::onClickRefreshBalance, this);
    mBoxBalance->setDoubleClickCallback([this](LLUICtrl*, S32 x, S32 y, MASK mask) { onClickToggleBalance(); });

    mIconPresetsCamera = getChild<LLIconCtrl>( "presets_icon_camera" );
    mIconPresetsCamera->setMouseEnterCallback(boost::bind(&LLStatusBar::onMouseEnterPresetsCamera, this));

    mIconPresetsGraphic = getChild<LLIconCtrl>( "presets_icon_graphic" );
    mIconPresetsGraphic->setMouseEnterCallback(boost::bind(&LLStatusBar::onMouseEnterPresets, this));

    mBtnVolume = getChild<LLButton>( "volume_btn" );
    mBtnVolume->setClickedCallback( onClickVolume, this );
    mBtnVolume->setMouseEnterCallback(boost::bind(&LLStatusBar::onMouseEnterVolume, this));

    mMediaToggle = getChild<LLButton>("media_toggle_btn");
    mMediaToggle->setClickedCallback( &LLStatusBar::onClickMediaToggle, this );
    mMediaToggle->setMouseEnterCallback(boost::bind(&LLStatusBar::onMouseEnterNearbyMedia, this));

    LLHints::getInstance()->registerHintTarget("linden_balance", getChild<LLView>("balance_bg")->getHandle());

    gSavedSettings.getControl("MuteAudio")->getSignal()->connect(boost::bind(&LLStatusBar::onVolumeChanged, this, _2));
    gSavedSettings.getControl("EnableVoiceChat")->getSignal()->connect(boost::bind(&LLStatusBar::onVoiceChanged, this, _2));
    gSavedSettings.getControl("ObscureBalanceInStatusBar")->getSignal()->connect(boost::bind(&LLStatusBar::onObscureBalanceChanged, this, _2));

    if (!gSavedSettings.getBOOL("EnableVoiceChat") && LLAppViewer::instance()->isSecondInstance())
    {
        // Indicate that second instance started without sound
        mBtnVolume->setImageUnselected(LLUI::getUIImage("VoiceMute_Off"));
    }
    mObscureBalance = gSavedSettings.getBOOL("ObscureBalanceInStatusBar");

    // Adding Net Stat Graph
    S32 x = getRect().getWidth() - 2;
    S32 y = 0;
    LLRect r;
    r.set( x-SIM_STAT_WIDTH, y+MENU_BAR_HEIGHT-1, x, y+1);
    LLStatGraph::Params sgp;
    sgp.name("BandwidthGraph");
    sgp.rect(r);
    sgp.follows.flags(FOLLOWS_BOTTOM | FOLLOWS_RIGHT);
    sgp.mouse_opaque(false);
    sgp.stat.count_stat_float(&LLStatViewer::ACTIVE_MESSAGE_DATA_RECEIVED);
    sgp.units("Kbps");
    sgp.precision(0);
    sgp.per_sec(true);
    mSGBandwidth = LLUICtrlFactory::create<LLStatGraph>(sgp);
    addChild(mSGBandwidth);
    x -= SIM_STAT_WIDTH + 2;

    r.set( x-SIM_STAT_WIDTH, y+MENU_BAR_HEIGHT-1, x, y+1);
    //these don't seem to like being reused
    LLStatGraph::Params pgp;
    pgp.name("PacketLossPercent");
    pgp.rect(r);
    pgp.follows.flags(FOLLOWS_BOTTOM | FOLLOWS_RIGHT);
    pgp.mouse_opaque(false);
    pgp.stat.sample_stat_float(&LLStatViewer::PACKETS_LOST_PERCENT);
    pgp.units("%");
    pgp.min(0.f);
    pgp.max(5.f);
    pgp.precision(1);
    pgp.per_sec(false);
    LLStatGraph::Thresholds thresholds;
    thresholds.threshold.add(LLStatGraph::ThresholdParams().value(0.1f).color(LLColor4::green))
                        .add(LLStatGraph::ThresholdParams().value(0.25f).color(LLColor4::yellow))
                        .add(LLStatGraph::ThresholdParams().value(0.6f).color(LLColor4::red));

    pgp.thresholds(thresholds);

    mSGPacketLoss = LLUICtrlFactory::create<LLStatGraph>(pgp);
    addChild(mSGPacketLoss);

    mPanelPresetsCameraPulldown = new LLPanelPresetsCameraPulldown();
    addChild(mPanelPresetsCameraPulldown);
    mPanelPresetsCameraPulldown->setFollows(FOLLOWS_TOP|FOLLOWS_RIGHT);
    mPanelPresetsCameraPulldown->setVisible(false);

    mPanelPresetsPulldown = new LLPanelPresetsPulldown();
    addChild(mPanelPresetsPulldown);
    mPanelPresetsPulldown->setFollows(FOLLOWS_TOP|FOLLOWS_RIGHT);
    mPanelPresetsPulldown->setVisible(false);

    mPanelVolumePulldown = new LLPanelVolumePulldown();
    addChild(mPanelVolumePulldown);
    mPanelVolumePulldown->setFollows(FOLLOWS_TOP|FOLLOWS_RIGHT);
    mPanelVolumePulldown->setVisible(false);

    mPanelNearByMedia = new LLPanelNearByMedia();
    addChild(mPanelNearByMedia);
    mPanelNearByMedia->setFollows(FOLLOWS_TOP|FOLLOWS_RIGHT);
    mPanelNearByMedia->setVisible(false);

    updateBalancePanelPosition();

    // Hook up and init for filtering
    mFilterEdit = getChild<LLSearchEditor>( "search_menu_edit" );
    mSearchPanel = getChild<LLPanel>( "menu_search_panel" );

    bool search_panel_visible = gSavedSettings.getBOOL("MenuSearch");
    mSearchPanel->setVisible(search_panel_visible);
    mFilterEdit->setKeystrokeCallback(boost::bind(&LLStatusBar::onUpdateFilterTerm, this));
    mFilterEdit->setCommitCallback(boost::bind(&LLStatusBar::onUpdateFilterTerm, this));
    collectSearchableItems();
    gSavedSettings.getControl("MenuSearch")->getCommitSignal()->connect(boost::bind(&LLStatusBar::updateMenuSearchVisibility, this, _2));

    if (search_panel_visible)
    {
        updateMenuSearchPosition();
    }

    return true;
}

// Per-frame updates of visibility
void LLStatusBar::refresh()
{
    static LLCachedControl<bool> show_net_stats(gSavedSettings, "ShowNetStats", false);
    bool net_stats_visible = show_net_stats;

    if (net_stats_visible)
    {
        // Adding Net Stat Meter back in
        F32 bwtotal = gViewerThrottle.getMaxBandwidth() / 1000.f;
        mSGBandwidth->setMin(0.f);
        mSGBandwidth->setMax(bwtotal*1.25f);
        //mSGBandwidth->setThreshold(0, bwtotal*0.75f);
        //mSGBandwidth->setThreshold(1, bwtotal);
        //mSGBandwidth->setThreshold(2, bwtotal);
    }

    // update clock every 10 seconds
    if(mClockUpdateTimer.getElapsedTimeF32() > 10.f)
    {
        mClockUpdateTimer.reset();

        // Get current UTC time, adjusted for the user's clock
        // being off.
        time_t utc_time;
        utc_time = time_corrected();

        static bool use_24h = gSavedSettings.getBOOL("Use24HourClock");
        std::string timeStr = use_24h ? getString("time") : getString("time_ampm");

        LLSD substitution;
        substitution["datetime"] = (S32) utc_time;
        LLStringUtil::format (timeStr, substitution);
        mTextTime->setText(timeStr);

        // set the tooltip to have the date
        std::string dtStr = getString("timeTooltip");
        LLStringUtil::format (dtStr, substitution);
        mTextTime->setToolTip (dtStr);
    }

    if (mBalanceClicked && mBalanceClickTimer.getElapsedTimeF32() > 1.f)
    {
        mBalanceClicked = false;
        sendMoneyBalanceRequest();
    }

    LLRect r;
    const S32 MENU_RIGHT = gMenuBarView->getRightmostMenuEdge();

    // reshape menu bar to its content's width
    if (MENU_RIGHT != gMenuBarView->getRect().getWidth())
    {
        gMenuBarView->reshape(MENU_RIGHT, gMenuBarView->getRect().getHeight());
    }

    mSGBandwidth->setVisible(net_stats_visible);
    mSGPacketLoss->setVisible(net_stats_visible);

    // update the master volume button state
    bool mute_audio = LLAppViewer::instance()->getMasterSystemAudioMute();
    mBtnVolume->setToggleState(mute_audio);

    LLViewerMedia* media_inst = LLViewerMedia::getInstance();

    // Disable media toggle if there's no media, parcel media, and no parcel audio
    // (or if media is disabled)
    bool button_enabled = (gSavedSettings.getBOOL("AudioStreamingMusic")||gSavedSettings.getBOOL("AudioStreamingMedia")) &&
                          (media_inst->hasInWorldMedia() || media_inst->hasParcelMedia() || media_inst->hasParcelAudio());
    mMediaToggle->setEnabled(button_enabled);
    // Note the "sense" of the toggle is opposite whether media is playing or not
    bool any_media_playing = (media_inst->isAnyMediaPlaying() ||
                              media_inst->isParcelMediaPlaying() ||
                              media_inst->isParcelAudioPlaying());
    mMediaToggle->setValue(!any_media_playing);
}

void LLStatusBar::setVisibleForMouselook(bool visible)
{
    mTextTime->setVisible(visible);
    getChild<LLUICtrl>("balance_bg")->setVisible(visible);
    mBoxBalance->setVisible(visible);
    mBtnVolume->setVisible(visible);
    mMediaToggle->setVisible(visible);
    mSGBandwidth->setVisible(visible);
    mSGPacketLoss->setVisible(visible);
    mSearchPanel->setVisible(visible && gSavedSettings.getBOOL("MenuSearch"));
    setBackgroundVisible(visible && !gViewerWindow->isTopStripClear());    // [S24] an island strip stays see-through
    mIconPresetsCamera->setVisible(visible);
    mIconPresetsGraphic->setVisible(visible);
}

void LLStatusBar::debitBalance(S32 debit)
{
    setBalance(getBalance() - debit);
}

void LLStatusBar::creditBalance(S32 credit)
{
    setBalance(getBalance() + credit);
}

void LLStatusBar::setBalance(S32 balance)
{
    if (balance > getBalance() && getBalance() != 0)
    {
        LLFirstUse::receiveLindens();
    }

    std::string money_str = LLResMgr::getInstance()->getMonetaryString( balance );

    LLStringUtil::format_map_t string_args;
    if (mObscureBalance)
    {
        string_args["[AMT]"] = "****";
    }
    else
    {
    string_args["[AMT]"] = llformat("%s", money_str.c_str());
    }
    std::string label_str = getString("buycurrencylabel", string_args);
    mBoxBalance->setValue(label_str);
    mBoxBalance->setToolTipArg(LLStringExplicit("[AMT]"), llformat("%s", money_str.c_str()));

    updateBalancePanelPosition();

    // If the search panel is shown, move this according to the new balance width. Parcel text will reshape itself in setParcelInfoText
    if (mSearchPanel && mSearchPanel->getVisible())
    {
        updateMenuSearchPosition();
    }

    if (mBalance && (fabs((F32)(mBalance - balance)) > gSavedSettings.getF32("UISndMoneyChangeThreshold")))
    {
        if (mBalance > balance)
            make_ui_sound("UISndMoneyChangeDown");
        else
            make_ui_sound("UISndMoneyChangeUp");
    }

    if( balance != mBalance )
    {
        mBalance = balance;
    }
}


// static
void LLStatusBar::sendMoneyBalanceRequest()
{
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_MoneyBalanceRequest);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_MoneyData);
    msg->addUUIDFast(_PREHASH_TransactionID, LLUUID::null );

    if (gDisconnected)
    {
        LL_DEBUGS() << "Trying to send message when disconnected, skipping balance request!" << LL_ENDL;
        return;
    }
    if (!gAgent.getRegion())
    {
        LL_DEBUGS() << "LLAgent::sendReliableMessage No region for agent yet, skipping balance request!" << LL_ENDL;
        return;
    }
    // Double amount of retries due to this request initially happening during busy stage
    // Ideally this should be turned into a capability
    gMessageSystem->sendReliable(gAgent.getRegionHost(), LL_DEFAULT_RELIABLE_RETRIES * 2, true, LL_PING_BASED_TIMEOUT_DUMMY, NULL, NULL);
}


void LLStatusBar::setHealth(S32 health)
{
    if( mHealth > health )
    {
        if (mHealth > (health + gSavedSettings.getF32("UISndHealthReductionThreshold")))
        {
            if (isAgentAvatarValid())
            {
                if (gAgentAvatarp->getSex() == SEX_FEMALE)
                {
                    make_ui_sound("UISndHealthReductionF");
                }
                else
                {
                    make_ui_sound("UISndHealthReductionM");
                }
            }
        }
    }

    mHealth = health;
}

S32 LLStatusBar::getBalance() const
{
    return mBalance;
}


S32 LLStatusBar::getHealth() const
{
    return mHealth;
}

void LLStatusBar::setLandCredit(S32 credit)
{
    mSquareMetersCredit = credit;
}
void LLStatusBar::setLandCommitted(S32 committed)
{
    mSquareMetersCommitted = committed;
}

bool LLStatusBar::isUserTiered() const
{
    return (mSquareMetersCredit > 0);
}

S32 LLStatusBar::getSquareMetersCredit() const
{
    return mSquareMetersCredit;
}

S32 LLStatusBar::getSquareMetersCommitted() const
{
    return mSquareMetersCommitted;
}

S32 LLStatusBar::getSquareMetersLeft() const
{
    return mSquareMetersCredit - mSquareMetersCommitted;
}

void LLStatusBar::onClickBuyCurrency()
{
    // open a currency floater - actual one open depends on
    // value specified in settings.xml
    LLBuyCurrencyHTML::openCurrencyFloater();
    LLFirstUse::receiveLindens(false);
}

void LLStatusBar::onClickShop()
{
    LLFloaterReg::showInstanceOrBringToFront("marketplace");
    if (LLFloaterMarketplace* marketplace = LLFloaterReg::getTypedInstance<LLFloaterMarketplace>("marketplace"))
    {
        marketplace->openMarketplace();
    }
}

// [S24] opens under its control
void LLStatusBar::onMouseEnterPresetsCamera()
{
    mPanelPresetsCameraPulldown->openUnder(getChildView("presets_icon_camera"));

    LLUI::getInstance()->clearPopups();
    LLUI::getInstance()->addPopup(mPanelPresetsCameraPulldown);

    mPanelNearByMedia->setVisible(false);
    mPanelVolumePulldown->setVisible(false);
    mPanelPresetsPulldown->setVisible(false);
    mPanelPresetsCameraPulldown->setVisible(true);
}

// [S24] opens under its control
void LLStatusBar::onMouseEnterPresets()
{
    mPanelPresetsPulldown->openUnder(getChildView("presets_icon_graphic"));

    LLUI::getInstance()->clearPopups();
    LLUI::getInstance()->addPopup(mPanelPresetsPulldown);

    mPanelNearByMedia->setVisible(false);
    mPanelVolumePulldown->setVisible(false);
    mPanelPresetsCameraPulldown->setVisible(false);
    mPanelPresetsPulldown->setVisible(true);
}

// [S24] opens under its control
void LLStatusBar::onMouseEnterVolume()
{
    mPanelVolumePulldown->openUnder(getChildView("volume_btn"));

    LLUI::getInstance()->clearPopups();
    LLUI::getInstance()->addPopup(mPanelVolumePulldown);

    mPanelPresetsCameraPulldown->setVisible(false);
    mPanelPresetsPulldown->setVisible(false);
    mPanelNearByMedia->setVisible(false);
    mPanelVolumePulldown->setVisible(true);
}

// [S24] opens under its control
void LLStatusBar::onMouseEnterNearbyMedia()
{
    mPanelNearByMedia->openUnder(getChildView("media_toggle_btn"));

    LLUI::getInstance()->clearPopups();
    LLUI::getInstance()->addPopup(mPanelNearByMedia);

    mPanelPresetsCameraPulldown->setVisible(false);
    mPanelPresetsPulldown->setVisible(false);
    mPanelVolumePulldown->setVisible(false);
    mPanelNearByMedia->setVisible(true);
}


static void onClickVolume(void* data)
{
    // toggle the master mute setting
    bool mute_audio = LLAppViewer::instance()->getMasterSystemAudioMute();
    LLAppViewer::instance()->setMasterSystemAudioMute(!mute_audio);
}

//static
void LLStatusBar::onClickRefreshBalance(void* data)
{
    LLStatusBar* status_bar = (LLStatusBar*)data;

    if (!status_bar->mBalanceClicked)
    {
    // Force a balance request message:
        status_bar->mBalanceClicked = true;
        status_bar->mBalanceClickTimer.reset();
    }
    // The refresh of the display (call to setBalance()) will be done by process_money_balance_reply()
}

void LLStatusBar::onClickToggleBalance()
{
    mObscureBalance = !mObscureBalance;
    gSavedSettings.setBOOL("ObscureBalanceInStatusBar", mObscureBalance);
    setBalance(mBalance);
    mBalanceClicked = false; // supress click
}

//static
void LLStatusBar::onClickMediaToggle(void* data)
{
    LLStatusBar *status_bar = (LLStatusBar*)data;
    // "Selected" means it was showing the "play" icon (so media was playing), and now it shows "pause", so turn off media
    bool pause = status_bar->mMediaToggle->getValue();
    LLViewerMedia::getInstance()->setAllMediaPaused(pause);
}

bool can_afford_transaction(S32 cost)
{
    return((cost <= 0)||((gStatusBar) && (gStatusBar->getBalance() >=cost)));
}

void LLStatusBar::onVolumeChanged(const LLSD& newvalue)
{
    refresh();
}

void LLStatusBar::onVoiceChanged(const LLSD& newvalue)
{
    if (newvalue.asBoolean())
    {
        // Second instance starts with "VoiceMute_Off" icon, fix it
        mBtnVolume->setImageUnselected(LLUI::getUIImage("Audio_Off"));
    }
    refresh();
}

void LLStatusBar::onObscureBalanceChanged(const LLSD& newvalue)
{
    mObscureBalance = newvalue.asBoolean();
    setBalance(mBalance);
}

void LLStatusBar::onUpdateFilterTerm()
{
    LLWString searchValue = utf8str_to_wstring( mFilterEdit->getValue() );
    LLWStringUtil::toLower( searchValue );

    if( !mSearchData || mSearchData->mLastFilter == searchValue )
        return;

    mSearchData->mLastFilter = searchValue;

    mSearchData->mRootMenu->hightlightAndHide( searchValue );
    gMenuBarView->needsArrange();
}

void collectChildren( LLMenuGL *aMenu, ll::statusbar::SearchableItemPtr aParentMenu )
{
    for( U32 i = 0; i < aMenu->getItemCount(); ++i )
    {
        LLMenuItemGL *pMenu = aMenu->getItem( i );

        ll::statusbar::SearchableItemPtr pItem = std::make_shared<ll::statusbar::SearchableItem>();
        pItem->mCtrl = pMenu;
        pItem->mMenu = pMenu;
        pItem->mLabel = utf8str_to_wstring( pMenu->ll::ui::SearchableControl::getSearchText() );
        LLWStringUtil::toLower( pItem->mLabel );
        aParentMenu->mChildren.push_back( pItem );

        LLMenuItemBranchGL *pBranch = dynamic_cast< LLMenuItemBranchGL* >( pMenu );
        if( pBranch )
            collectChildren( pBranch->getBranch(), pItem );
    }

}

void LLStatusBar::collectSearchableItems()
{
    mSearchData = std::make_unique<ll::statusbar::SearchData>();
    ll::statusbar::SearchableItemPtr pItem = std::make_shared<ll::statusbar::SearchableItem>();
    mSearchData->mRootMenu = pItem;
    collectChildren( gMenuBarView, pItem );
}

void LLStatusBar::updateMenuSearchVisibility(const LLSD& data)
{
    bool visible = data.asBoolean();
    mSearchPanel->setVisible(visible);
    if (!visible)
    {
        mFilterEdit->setText(LLStringUtil::null);
        onUpdateFilterTerm();
    }
    else
    {
        updateMenuSearchPosition();
    }
}

void LLStatusBar::updateMenuSearchPosition()
{
    const S32 HPAD = mIslandStyle == 2 ? 12 + ISLAND_APART : 12;
    LLRect balanceRect = getChildView("balance_bg")->getRect();
    LLRect searchRect = mSearchPanel->getRect();
    S32 w = searchRect.getWidth();
    // [S24] placed as the icon or the whole box; opened from the icon it keeps the icon's left edge
    searchRect.mLeft = balanceRect.mLeft - (mSearchIcon ? ISLAND_SEARCH_ICON : w) - HPAD;
    searchRect.mRight = searchRect.mLeft + w;
    mSearchPanel->setShape( searchRect );
}

void LLStatusBar::updateBalancePanelPosition()
{
    // Resize the L$ balance background to be wide enough for your balance plus the buy button
    const S32 HPAD = 24;
    LLRect balance_rect = mBoxBalance->getTextBoundingRect();
    LLRect buy_rect = getChildView("buyL")->getRect();
    LLRect shop_rect = getChildView("goShop")->getRect();
    LLView* balance_bg_view = getChildView("balance_bg");
    LLRect balance_bg_rect = balance_bg_view->getRect();
    balance_bg_rect.mLeft = balance_bg_rect.mRight - (buy_rect.getWidth() + shop_rect.getWidth() + balance_rect.getWidth() + HPAD);
    balance_bg_view->setShape(balance_bg_rect);
}

void LLStatusBar::setBalanceVisible(bool visible)
{
    mBoxBalance->setVisible(visible);
}

// Implements secondlife:///app/balance/request to request a L$ balance
// update via UDP message system. JC
class LLBalanceHandler : public LLCommandHandler
{
public:
    // Requires "trusted" browser/URL source
    LLBalanceHandler() : LLCommandHandler("balance", UNTRUSTED_BLOCK) { }
    bool handle(const LLSD& tokens, const LLSD& query_map, const std::string& grid, LLMediaCtrl* web)
    {
        if (tokens.size() == 1
            && tokens[0].asString() == "request")
        {
            LLStatusBar::sendMoneyBalanceRequest();
            return true;
        }
        return false;
    }
};
// register with command dispatch system
LLBalanceHandler gBalanceHandler;
