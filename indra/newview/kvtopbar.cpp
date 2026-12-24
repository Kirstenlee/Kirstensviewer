/**
 * @file kvtopbar.cpp
 * @brief S24 top bar: the look of the navigation bar and where it sits - docked, floating glass or a pill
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

#include "kvtopbar.h"
#include "kvuidraw.h"
#include "kvbuttonpaint.h"

#include "krlvhandler.h"        // KRLV_TOUCHPOINT: @showloc, see krlv/README.md
#include "llagent.h"
#include "llbutton.h"
#include "llfocusmgr.h"
#include "llfavoritesbar.h"
#include "lllocationinputctrl.h"
#include "llmenugl.h"
#include "llnavigationbar.h"
#include "llparcel.h"
#include "llrootview.h"
#include "llstartup.h"
#include "llstatusbar.h"
#include "lltooldraganddrop.h"
#include "llui.h"
#include "DXUIImage.h"
#include "llviewercontrol.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llviewerwindow.h"

using namespace kvui;

// +--------------------------------------------------------------------------+
// | SETTINGS AND THE OPTIONS MENU                                            |
// +--------------------------------------------------------------------------+

kvtopbar::EStyle kvtopbar::style()
{
    static LLCachedControl<S32> set(gSavedSettings, "KVTopBarStyle", 0);
    return (EStyle)std::clamp((S32)set, 0, STYLE_COUNT - 1);
}

bool kvtopbar::floating()
{
    return style() != STYLE_DOCKED;
}

namespace
{
    // A search by name walks everything below, inventory rows and all, so it must never be repeated every frame.
    // Each view is looked up once and remembered.
    LLView* known(LLHandle<LLView>& handle, LLView* from, const char* name)
    {
        LLView* view = handle.get();
        if (!view && from && (view = from->findChild<LLView>(name)) != nullptr) { handle = view->getHandle(); }
        return view;
    }

    // menu parameters are "style:N" or "colour:N"
    bool split(const LLSD& param, std::string& what, S32& value)
    {
        const std::string text = param.asString();
        const size_t at = text.find(':');
        if (at == std::string::npos) { return false; }
        what = text.substr(0, at);
        value = atoi(text.c_str() + at + 1);
        return true;
    }

    void menuSet(const LLSD& param)
    {
        std::string what;
        S32 value = 0;
        if (!split(param, what, value)) { return; }
        if (what == "style")
        {
            gSavedSettings.setS32("KVTopBarStyle", value);
            // choosing a style shows the bar
            if (!gSavedSettings.getBOOL("ShowNavbarNavigationPanel")) { gSavedSettings.setBOOL("ShowNavbarNavigationPanel", true); }
        }
        else if (what == "colour")
        {
            gSavedSettings.setS32("KVToolbarTheme", value);
        }
    }

    bool menuIs(const LLSD& param)
    {
        std::string what;
        S32 value = 0;
        if (!split(param, what, value)) { return false; }
        if (what == "style") { return gSavedSettings.getS32("KVTopBarStyle") == value; }
        return gSavedSettings.getS32("KVToolbarTheme") == value;
    }
}

void kvtopbar::registerMenus()
{
    LLUICtrl::CommitCallbackRegistry::defaultRegistrar().add("KVTopBar.Set", [](LLUICtrl*, const LLSD& param) { menuSet(param); });
    LLUICtrl::EnableCallbackRegistry::defaultRegistrar().add("KVTopBar.Is", [](LLUICtrl*, const LLSD& param) { return menuIs(param); });
}

// +--------------------------------------------------------------------------+
// | THE KEEPER - places the bar, keeps the pill, watches the restrictions    |
// +--------------------------------------------------------------------------+
// A view in the world area that stays visible in every style. Behind the floaters, so a floating bar can never
// trap a window underneath it.

class KVTopBarView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> {};
    KVTopBarView(const Params& p) : LLView(p) {}

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;

private:
    void place(LLNavigationBar* bar, LLView* holder, LLView* dock);
    bool wanted(LLNavigationBar* bar);
    void drawPill();
    void setPillRect(S32 width, S32 height);

    // the pill itself, centred inside this view; 1 wide while there is none
    LLRect mPill{ 0, 1, 1, 0 };
    bool mExpanded{ false };
    bool mPointedPill{ false };
    bool mRestricted{ false };
    F64 mOpenUntil{ 0.0 };
    LLHandle<LLView> mDock, mFavourites, mLocation;
    S32 mTeleporting{ 0 };
};

static LLDefaultChildRegistry::Register<KVTopBarView> r_topbar_view("kv_topbar");

// the bar belongs to its strip above the world, or to a holder over it
void KVTopBarView::place(LLNavigationBar* bar, LLView* holder, LLView* dock)
{
    const bool over = kvtopbar::floating();
    const bool shown = gSavedSettings.getBOOL("ShowNavbarNavigationPanel");
    LLView* home = over ? holder : dock;
    if (bar->getParent() != home)
    {
        if (bar->getParent()) { bar->getParent()->removeChild(bar); }
        home->addChild(bar);
        bar->setShape(LLRect(0, home->getRect().getHeight(), home->getRect().getWidth(), 0));
        bar->LLPanel::setVisible(true);
        mExpanded = false;
        dock->setVisible(!over && shown);
        holder->setVisible(over && shown);
        gViewerWindow->reshapeStatusBarContainer();
    }

    // favourites can be left off the bar
    if (LLView* favourites = known(mFavourites, bar, "favorites_layout_panel"))
    {
        const bool want = gSavedSettings.getBOOL("ShowNavbarFavoritesPanel");
        if (favourites->getVisible() != want) { favourites->setVisible(want); }
    }

    if (!over) { return; }
    const LLRect area = holder->getParent()->getLocalRect();
    const bool favourites = gSavedSettings.getBOOL("ShowNavbarFavoritesPanel");
    const S32 least = favourites ? 790 : 460;
    const S32 width = std::min(std::max(least, area.getWidth() - 200), std::min(favourites ? 980 : 640, area.getWidth() - 8));
    const S32 height = holder->getRect().getHeight();
    const S32 left = (area.getWidth() - width) / 2;
    const LLRect rect(left, area.getHeight() - 6, left + width, area.getHeight() - 6 - height);
    if (holder->getRect() != rect)
    {
        holder->setShape(rect);
        bar->setShape(LLRect(0, height, width, 0));
    }
}

// everything that opens the pill, or holds the bar open
bool KVTopBarView::wanted(LLNavigationBar* bar)
{
    if (mPointedPill) { return true; }
    const F64 now = LLTimer::getElapsedSeconds().value();
    // open for a moment when a teleport ends, to say where you are
    const bool teleporting = gAgent.getTeleportState() != LLAgent::TELEPORT_NONE;
    if (teleporting) { mTeleporting = 1; return true; }
    if (mTeleporting) { mTeleporting = 0; mOpenUntil = now + 3.0; }
    if (mExpanded)
    {
        S32 x = 0, y = 0;
        LLUI::getInstance()->getMousePositionLocal(bar, &x, &y);
        if (bar->getLocalRect().pointInRect(x, y)) { return true; }
        if (LLMenuGL::sMenuContainer && LLMenuGL::sMenuContainer->hasVisibleMenu()) { return true; }
        LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
        if (focus && focus->hasAncestor(bar)) { return true; }
        LLView* captor = dynamic_cast<LLView*>(gFocusMgr.getMouseCapture());
        if (captor && captor->hasAncestor(bar)) { return true; }
    }
    // a landmark being dragged opens it, so it can be dropped on the favourites
    return LLToolDragAndDrop::getInstance()->hasMouseCapture();
}

void KVTopBarView::setPillRect(S32 width, S32 height)
{
    // this view stays the full width of the world: were it only as big as the pill, a narrower window could leave it
    // off the screen, where nothing is drawn, and its draw() is what keeps the bar and the pill centred
    const LLRect area = getParent()->getLocalRect();
    const LLRect rect(0, area.getHeight() - 6, area.getWidth(), area.getHeight() - 6 - height);
    if (getRect() != rect) { setShape(rect); }
    const S32 left = (area.getWidth() - width) / 2;
    mPill.set(left, height, left + width, 0);
}

void KVTopBarView::draw()
{
    mPointedPill = mPointedPill && kvtopbar::style() == kvtopbar::STYLE_PILL;
    if (LLStartUp::getStartupState() < STATE_STARTED || !gViewerWindow) { return; }
    LLNavigationBar* bar = LLNavigationBar::getInstance();
    LLView* root = gViewerWindow->getRootView();
    LLView* holder = getParent()->findChild<LLView>("nav_float_holder", false);
    LLView* dock = known(mDock, root, "nav_bar_container");
    if (!bar || !holder || !dock) { return; }

    place(bar, holder, dock);

    // KRLV_TOUCHPOINT: @showloc - the location box is rewritten when the restriction comes or goes
    const bool restricted = gKRlv.isRestricted("showloc");
    if (restricted != mRestricted)
    {
        mRestricted = restricted;
        if (LLLocationInputCtrl* location = dynamic_cast<LLLocationInputCtrl*>(known(mLocation, bar, "location_combo"))) { location->refreshForRestriction(); }
    }

    if (kvtopbar::style() != kvtopbar::STYLE_PILL)
    {
        if (mExpanded) { mExpanded = false; }
        bar->LLPanel::setVisible(true);
        setPillRect(1, 1);
        return;
    }

    // the pill: nothing while the bar is off, in mouselook or with the UI hidden
    if (!holder->getVisible() || !gViewerWindow->getUIVisibility())
    {
        mPointedPill = false;
        setPillRect(1, 1);
        return;
    }
    S32 x = 0, y = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &x, &y);
    mPointedPill = !mExpanded && mPill.getWidth() > 1 && mPill.pointInRect(x, y);

    const F64 now = LLTimer::getElapsedSeconds().value();
    if (wanted(bar))
    {
        mExpanded = true;
        mOpenUntil = std::max(mOpenUntil, now + 0.7);
    }
    else if (now > mOpenUntil)
    {
        mExpanded = false;
    }
    bar->LLPanel::setVisible(mExpanded);
    if (mExpanded) { setPillRect(1, 1); }
    else { drawPill(); }
}

void KVTopBarView::drawPill()
{
    LLViewerRegion* region = gAgent.getRegion();
    LLViewerParcelMgr* parcels = LLViewerParcelMgr::getInstance();
    // KRLV_TOUCHPOINT: @showloc hides the place name and position here too
    std::string here = mRestricted || !region ? std::string("???") : region->getName();
    const std::string parcel_name = mRestricted ? std::string() : parcels->getAgentParcelName();
    if (!parcel_name.empty()) { here += ", " + parcel_name; }
    if (!mRestricted && region && gSavedSettings.getBOOL("NavBarShowCoordinates"))
    {
        const LLVector3 at = gAgent.getPositionAgent();
        here += llformat(" (%d, %d, %d)", (S32)at.mV[VX], (S32)at.mV[VY], (S32)at.mV[VZ]);
    }
    const std::string rating = region ? region->getSimAccessString() : std::string();

    // what the land stops, and health where there is damage
    std::vector<DXUIImagePtr> marks;
    std::string health;
    LLParcel* parcel = parcels->getAgentParcel();
    if (region && parcel && gSavedSettings.getBOOL("NavBarShowParcelProperties"))
    {
        auto mark = [&marks](bool show, const char* name)
        {
            if (!show) { return; }
            DXUIImagePtr image = LLUI::getUIImage(name);
            if (image.notNull()) { marks.push_back(image); }
        };
        if (parcels->allowAgentDamage(region, parcel) && gStatusBar) { health = llformat("%d%%", (S32)gStatusBar->getHealth()); }
        mark(!health.empty(), "Parcel_Health_Dark");
        mark(!parcels->allowAgentVoice(region, parcel), "Parcel_VoiceNo_Light");
        mark(!parcels->allowAgentFly(region, parcel), "Parcel_FlyNo_Light");
        mark(!parcels->allowAgentPush(region, parcel), "Parcel_PushNo_Light");
        mark(!parcels->allowAgentBuild(parcel), "Parcel_BuildNo_Light");
        mark(!parcels->allowAgentScripts(region, parcel), "Parcel_ScriptsNo_Light");
        mark(!parcel->getSeeAVs(), "Parcel_SeeAVsOff_Light");
    }

    DXFont* bold = DXFont::getFontSansSerifBold();
    DXFont* thin = DXFont::getFontSansSerifSmall();
    const S32 icon = 16;
    const S32 rating_w = rating.empty() ? 0 : thin->getWidth(rating) + 10;
    const S32 text_w = std::min(bold->getWidth(here), 400);
    const S32 health_w = health.empty() ? 0 : bold->getWidth(health) + 6;
    const S32 marks_w = marks.empty() ? 0 : 8 + (S32)marks.size() * (icon + 2);
    setPillRect(22 + rating_w + (rating_w ? 8 : 0) + text_w + marks_w + health_w + 22, 24);

    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);
    const LLRect r = mPill;
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    const LLColor4 glass_top = kvtheme::themed(LLColor4(0.045f, 0.065f, 0.115f, 0.82f));
    const LLColor4 glass_bottom = kvtheme::themed(LLColor4(0.03f, 0.045f, 0.085f, 0.88f));
    const S32 shape = kvbutton::style();
    if (shape != kvbutton::STYLE_CLASSIC)
    {
        kvbutton::tray(r, shape, glass_top, glass_bottom, a, withAlpha(a, 0.25f));
    }
    else
    {
        fillChamfer(r, 6, glass_top, glass_bottom);
        dx_rect_2d(LLRect(r.mLeft + 6, r.mBottom + 2, r.mRight - 6, r.mBottom), a, true);
    }
    TextList text;
    S32 x = r.mLeft + 22;
    if (rating_w)
    {
        const LLRect tag(x, r.mTop - 5, x + rating_w, r.mBottom + 5);
        dx_rect_2d(tag, withAlpha(a, 0.24f), true);
        addText(text, rating, thin, tag.getCenterX(), tag.getCenterY(), kvpalette::tone(kvpalette::T_TEXT), DXFont::HCENTER, DXFont::VCENTER);
        x += rating_w + 8;
    }
    addText(text, fitText(bold, here, text_w), bold, x, r.getCenterY(), kvpalette::tone(kvpalette::T_TEXT), DXFont::LEFT, DXFont::VCENTER);
    x += text_w + (marks.empty() ? 0 : 8);
    for (const DXUIImagePtr& image : marks)
    {
        image->draw(x, r.getCenterY() - icon / 2, icon, icon);
        x += icon + 2;
    }
    if (health_w)
    {
        addText(text, health, bold, x + 4, r.getCenterY(), kvpalette::light() ? kvpalette::tone(kvpalette::T_BAD) : LLColor4(1.f, 0.55f, 0.5f, 1.f), DXFont::LEFT, DXFont::VCENTER);
    }
    flushText(text);
}

bool KVTopBarView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (kvtopbar::style() != kvtopbar::STYLE_PILL || mPill.getWidth() <= 1 || !mPill.pointInRect(x, y)) { return false; }
    mExpanded = true;
    mOpenUntil = LLTimer::getElapsedSeconds().value() + 2.0;
    return true;
}

// +--------------------------------------------------------------------------+
// | THE LOOK - drawn around the navigation bar's own controls               |
// +--------------------------------------------------------------------------+

F32 kvtopbar::alpha(LLView* bar)
{
    // a floating bar steps back while it is not being used
    if (style() != STYLE_FLOATING || !gSavedSettings.getBOOL("KVToolbarAnimate")) { return 1.f; }
    static F32 sShown = 1.f;
    S32 x = 0, y = 0;
    LLUI::getInstance()->getMousePositionLocal(bar, &x, &y);
    LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
    const bool used = bar->getLocalRect().pointInRect(x, y) || (focus && focus->hasAncestor(bar));
    sShown = lerp(sShown, used ? 1.f : 0.72f, LLSmoothInterpolation::getInterpolant(0.12f));
    return sShown;
}

void kvtopbar::drawUnder(LLView* bar)
{
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);
    const LLRect r = bar->getLocalRect();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (floating() && kvbutton::style() != kvbutton::STYLE_CLASSIC)
    {
        // [S24] same ends as the buttons, set a little outside the bar so its end controls stay clear
        const LLRect wide(r.mLeft - 12, r.mTop, r.mRight + 12, r.mBottom);
        kvbutton::tray(wide, kvbutton::style(), kvtheme::themed(LLColor4(0.050f, 0.075f, 0.135f, 0.76f)),
                       kvtheme::themed(LLColor4(0.030f, 0.048f, 0.092f, 0.82f)), a, withAlpha(a, 0.25f));
    }
    else if (floating())
    {
        fillChamfer(r, 10, kvtheme::themed(LLColor4(0.050f, 0.075f, 0.135f, 0.76f)), kvtheme::themed(LLColor4(0.030f, 0.048f, 0.092f, 0.82f)));
        dx_rect_2d(LLRect(r.mLeft + 10, r.mTop, r.mRight - 10, r.mTop - 1), a, true);
    }
    else
    {
        fillChamfer(r, 0, kvtheme::themed(LLColor4(0.064f, 0.094f, 0.158f, 1.f)), kvtheme::themed(LLColor4(0.036f, 0.056f, 0.102f, 1.f)));
        dx_rect_2d(LLRect(r.mLeft, r.mBottom + 1, r.mRight, r.mBottom), withAlpha(a, 0.8f), true);
    }
}

namespace
{
    // the line under whatever the pointer is on
    void hoverLine(LLView* bar, LLView* control, const LLColor4& a, const LLColor4& b)
    {
        if (!control || !control->isInVisibleChain() || !control->getEnabled()) { return; }
        S32 x = 0, y = 0;
        LLUI::getInstance()->getMousePositionLocal(control, &x, &y);
        if (!control->getLocalRect().pointInRect(x, y)) { return; }
        LLRect r;
        control->localRectToOtherView(control->getLocalRect(), &r, bar);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(r.mLeft + 1, r.mBottom, r.mRight - 1, r.mBottom - 2), a, true);
        dx_rect_2d(LLRect(r.mLeft + 1, r.mBottom - 2, r.mRight - 1, r.mBottom - 3), withAlpha(b, 0.45f), true);
    }
}

void kvtopbar::drawIsland(const LLRect& rect)
{
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);
    const LLColor4 top = kvtheme::themed(LLColor4(0.045f, 0.065f, 0.115f, 0.78f));
    const LLColor4 bottom = kvtheme::themed(LLColor4(0.03f, 0.045f, 0.085f, 0.84f));
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (kvbutton::style() != kvbutton::STYLE_CLASSIC)
    {
        kvbutton::tray(rect, kvbutton::style(), top, bottom, a, withAlpha(a, 0.25f));    // [S24] lit along the top, as the navigation pill
    }
    else
    {
        fillChamfer(rect, 6, top, bottom);
    }
}

void kvtopbar::drawOver(LLView* bar)
{
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);

    static const char* const names[] = { "back_btn", "forward_btn", "home_btn", "landmarks_btn", "kv_topbar_options" };
    static LLHandle<LLView> buttons[LL_ARRAY_SIZE(names)];
    static LLHandle<LLView> favorite_bar, location_box;
    for (size_t i = 0; i < LL_ARRAY_SIZE(names); ++i)
    {
        hoverLine(bar, known(buttons[i], bar, names[i]), a, b);
    }
    if (LLView* favourites = known(favorite_bar, bar, "favorite"))
    {
        for (LLView* child : *favourites->getChildList())
        {
            if (dynamic_cast<LLButton*>(child)) { hoverLine(bar, child, a, b); }
        }
    }

    // the location box: an accent frame while used, and a moving line while teleporting
    if (LLView* location = known(location_box, bar, "location_combo"))
    {
        LLRect r;
        location->localRectToOtherView(location->getLocalRect(), &r, bar);
        S32 x = 0, y = 0;
        LLUI::getInstance()->getMousePositionLocal(location, &x, &y);
        LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
        const bool used = location->getLocalRect().pointInRect(x, y) || (focus && focus->hasAncestor(location));
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        const LLColor4 edge = withAlpha(a, used ? 0.9f : 0.28f);
        dx_rect_2d(LLRect(r.mLeft - 1, r.mTop + 1, r.mRight + 1, r.mTop), edge, true);
        dx_rect_2d(LLRect(r.mLeft - 1, r.mBottom, r.mRight + 1, r.mBottom - 1), edge, true);
        dx_rect_2d(LLRect(r.mLeft - 1, r.mTop, r.mLeft, r.mBottom), edge, true);
        dx_rect_2d(LLRect(r.mRight, r.mTop, r.mRight + 1, r.mBottom), edge, true);

        if (gAgent.getTeleportState() != LLAgent::TELEPORT_NONE)
        {
            const S32 span = std::max(30, r.getWidth() / 4);
            const F64 phase = gSavedSettings.getBOOL("KVToolbarAnimate") ? fmod(LLTimer::getElapsedSeconds().value() * 0.9, 1.0) : 0.5;
            const S32 at = r.mLeft - span + (S32)(phase * (r.getWidth() + span));
            dx_rect_2d(LLRect(std::max(r.mLeft, at), r.mBottom + 2, std::min(r.mRight, at + span), r.mBottom), a, true);
        }
    }
}
