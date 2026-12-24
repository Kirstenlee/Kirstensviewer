/**
 * @file llfloatertoybox.cpp
 * @brief The toybox for flexibilizing the UI.
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2011, Linden Research, Inc.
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
#include "kvpalette.h"

#include "llfloatertoybox.h"

#include "kvlang.h"
#include "kvtoolbar.h"
#include "kvuidraw.h"

#include "llbutton.h"
#include "llcommandmanager.h"
#include "lllineeditor.h"
#include "llnotifications.h"
#include "llnotificationsutil.h"
#include "lltoolbar.h"
#include "lltoolbarview.h"
#include "lltrans.h"
#include "llviewercontrol.h"

using namespace kvui;

namespace
{
    struct Group
    {
        const char* heading;
        const char* bar;
        const char* commands;       // space separated; anything not listed anywhere joins the last group
    };
    const Group kGroupTable[LLFloaterToybox::kGroups] =
    {
        { KVTR_NOOP("TALK"), "toybox_talk", " chat kvquickchat speak voice people " },
        { KVTR_NOOP("PLACES"), "toybox_places", " map minimap places destinations search aboutland " },
        { KVTR_NOOP("MY AVATAR"), "toybox_avatar", " appearance avatar inventory gestures ao profile picks move marketplacelistings " },
        { KVTR_NOOP("VIEW AND BUILD"), "toybox_view", " view snapshot build myenvironments performance " },
        { KVTR_NOOP("HELP AND SETTINGS"), "toybox_help", " preferences gridstatus reporter howto " },
    };

    S32 groupOf(const std::string& command)
    {
        for (S32 g = 0; g < LLFloaterToybox::kGroups; ++g)
        {
            if (std::string(kGroupTable[g].commands).find(" " + command + " ") != std::string::npos) { return g; }
        }
        return LLFloaterToybox::kGroups - 1;
    }
}

// +--------------------------------------------------------------------------+
// | THE GROUND - backdrop, header, group headings and the bar style choices  |
// +--------------------------------------------------------------------------+
// It sits in front of the drag handle (which covers the whole window) and is mouse_opaque="false", so a click it
// does not use reaches the drag handle and the title bar buttons.

class KVToyboxView : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> {};
    KVToyboxView(const Params& p) : LLView(p) {}

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;

private:
    enum EHit { H_NONE, H_THEME, H_BAR, H_STYLE, H_ANIMATE };
    struct Hit { LLRect rect; EHit kind; S32 value; };

    void chip(const LLRect& r, const std::string& label, bool on, EHit kind, S32 value, S32 mx, S32 my, const LLColor4& accent);

    std::vector<Hit> mHits;
    TextList mText;
    LLToolBarEnums::EToolBarLocation mBar{ LLToolBarEnums::TOOLBAR_BOTTOM };
};

static LLDefaultChildRegistry::Register<KVToyboxView> r_toybox_view("kv_toybox");

void KVToyboxView::chip(const LLRect& r, const std::string& label, bool on, EHit kind, S32 value, S32 mx, S32 my, const LLColor4& accent)
{
    const bool over = r.pointInRect(mx, my);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    if (!kvui::plate(r, accent, true, over, false, on, false))
    {
        fillChamfer(r, 5, withAlpha(accent, on ? 0.26f : (over ? 0.16f : 0.06f)), withAlpha(accent, on ? 0.14f : 0.03f));
        outlineChamfer(r, 5, withAlpha(accent, on || over ? 0.9f : 0.35f));
    }
    DXFont* sm = DXFont::getFontSansSerifSmall();
    addText(mText, fitText(sm, label, r.getWidth() - 8), sm, r.getCenterX(), r.getCenterY(), kvpalette::tone(kvpalette::T_TEXT),
            DXFont::HCENTER, DXFont::VCENTER);
    mHits.push_back({ r, kind, value });
}

void KVToyboxView::draw()
{
    LLFloaterToybox* floater = getParentByType<LLFloaterToybox>();
    if (!floater) { return; }
    mHits.clear();
    LLColor4 a, b;
    const S32 theme = std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1);
    themeColors(theme, a, b);
    S32 mx = 0, my = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &mx, &my);
    const S32 W = getRect().getWidth();
    const S32 H = getRect().getHeight();
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifBold();
    const LLColor4 muted(0.56f, 0.61f, 0.71f, 1.f);
    const S32 lh = (S32)std::lround(sm->getLineHeight());

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(LLRect(1, H - 24, W - 1, 1), kvtheme::themed(LLColor4(0.055f, 0.075f, 0.125f, 0.98f)), a, b);

    addText(mText, kvui::headTitle("S24 " + kvtr("Toolbar Buttons")), bold, 20, H - 39, a, DXFont::LEFT, DXFont::VCENTER);
    const std::string disp = std::string("DISP: ") + themeName(theme);
    const S32 dw = sm->getWidth(disp) + 20;
    chip(LLRect(W - 20 - dw, H - 28, W - 20, H - 50), disp, false, H_THEME, 0, mx, my, a);

    // a heading above each group that has something in it
    for (S32 g = 0; g < LLFloaterToybox::kGroups; ++g)
    {
        LLToolBar* bar = floater->groupBar(g);
        if (!bar || !bar->hasButtons()) { continue; }
        LLRect r;
        bar->localRectToOtherView(bar->getLocalRect(), &r, this);
        addText(mText, kvtr(LLFloaterToybox::groupHeading(g)), sm, r.mLeft + 2, r.mTop + 2, muted, DXFont::LEFT, DXFont::BOTTOM);
    }

    // the style of one bar at a time
    if (LLView* area = floater->findChild<LLView>("style_area"))
    {
        LLRect r;
        area->localRectToOtherView(area->getLocalRect(), &r, this);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(r.mLeft, r.mTop + 8, r.mRight, r.mTop + 7), withAlpha(a, 0.22f), true);
        addText(mText, kvtr("BAR STYLE"), sm, r.mLeft + 2, r.mTop - 11, muted, DXFont::LEFT, DXFont::VCENTER);

        const struct { const char* label; LLToolBarEnums::EToolBarLocation bar; } bars[3] =
        {
            { KVTR_NOOP("BOTTOM BAR"), LLToolBarEnums::TOOLBAR_BOTTOM },
            { KVTR_NOOP("LEFT BAR"), LLToolBarEnums::TOOLBAR_LEFT },
            { KVTR_NOOP("RIGHT BAR"), LLToolBarEnums::TOOLBAR_RIGHT },
        };
        S32 x = r.mRight;
        for (S32 i = 2; i >= 0; --i)
        {
            const std::string& label = kvtr(bars[i].label);
            const S32 w = sm->getWidth(label) + 22;
            chip(LLRect(x - w, r.mTop, x, r.mTop - 22), label, mBar == bars[i].bar, H_BAR, bars[i].bar, mx, my, a);
            x -= w + 6;
        }

        const char* const titles[kvtoolbar::STYLE_COUNT] =
            { KVTR_NOOP("Glow on hover"), KVTR_NOOP("Sleep and rise"), KVTR_NOOP("Icons, floating names") };
        const char* const notes[kvtoolbar::STYLE_COUNT] =
            { KVTR_NOOP("The standard look. Always on screen."), KVTR_NOOP("Shrinks to a thin rail until you approach."),
              KVTR_NOOP("Icons only. Names appear on hover.") };
        const kvtoolbar::EStyle current = kvtoolbar::style(mBar);
        const S32 cw = (r.getWidth() - 16) / 3;
        const S32 top = r.mTop - 30;
        for (S32 i = 0; i < kvtoolbar::STYLE_COUNT; ++i)
        {
            const LLRect card(r.mLeft + i * (cw + 8), top, r.mLeft + i * (cw + 8) + cw, top - 56);
            const bool on = current == i;
            const bool over = card.pointInRect(mx, my);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            fillChamfer(card, 6, withAlpha(a, on ? 0.20f : (over ? 0.12f : 0.05f)), withAlpha(a, on ? 0.08f : 0.02f));
            outlineChamfer(card, 6, withAlpha(a, on || over ? 0.9f : 0.28f));
            if (on) { dx_rect_2d(LLRect(card.mLeft + 6, card.mBottom + 2, card.mRight - 6, card.mBottom), a, true); }
            addText(mText, fitText(bold, kvtr(titles[i]), cw - 14), bold, card.mLeft + 8, card.mTop - 6, kvpalette::tone(kvpalette::T_TEXT));
            std::vector<std::string> lines = wrapUtf8(sm, kvtr(notes[i]), cw - 14);
            for (S32 k = 0; k < (S32)lines.size() && k < 2; ++k)
            {
                const std::string line = k == 1 && lines.size() > 2 ? fitText(sm, lines[k] + " " + lines[k + 1], cw - 14) : lines[k];
                addText(mText, line, sm, card.mLeft + 8, card.mTop - 24 - k * (lh + 1), muted);
            }
            mHits.push_back({ card, H_STYLE, i });
        }

        const bool animate = gSavedSettings.getBOOL("KVToolbarAnimate");
        const std::string& label = animate ? kvtr("ANIMATION: ON") : kvtr("ANIMATION: OFF");
        chip(LLRect(r.mLeft, top - 64, r.mLeft + sm->getWidth(label) + 22, top - 86), label, animate, H_ANIMATE, 0, mx, my, a);
        addText(mText, fitText(sm, kvtr("Drag a button to a bar, or off a bar to remove it."), r.getWidth() - sm->getWidth(label) - 34), sm,
                r.mRight, top - 75, muted, DXFont::RIGHT, DXFont::VCENTER);
    }
    flushText(mText);
}

bool KVToyboxView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    for (const Hit& hit : mHits)
    {
        if (!hit.rect.pointInRect(x, y)) { continue; }
        switch (hit.kind)
        {
        case H_THEME: gSavedSettings.setS32("KVToolbarTheme", (gSavedSettings.getS32("KVToolbarTheme") + 1) % kThemeCount); break;
        case H_BAR: mBar = (LLToolBarEnums::EToolBarLocation)hit.value; break;
        case H_STYLE: kvtoolbar::setStyle(mBar, (kvtoolbar::EStyle)hit.value); break;
        case H_ANIMATE: gSavedSettings.setBOOL("KVToolbarAnimate", !gSavedSettings.getBOOL("KVToolbarAnimate")); break;
        default: break;
        }
        make_ui_sound("UISndClick");
        return true;
    }
    return false;
}

// +--------------------------------------------------------------------------+
// | THE WINDOW                                                               |
// +--------------------------------------------------------------------------+

LLFloaterToybox::LLFloaterToybox(const LLSD& key)
    : LLFloater(key)
{
    mCommitCallbackRegistrar.add("Toybox.RestoreDefaults", boost::bind(&LLFloaterToybox::onBtnRestoreDefaults, this));
    mCommitCallbackRegistrar.add("Toybox.ClearAll", boost::bind(&LLFloaterToybox::onBtnClearAll, this));
}

LLFloaterToybox::~LLFloaterToybox()
{
}

const char* LLFloaterToybox::groupHeading(S32 group)
{
    return kGroupTable[group].heading;
}

bool compare_localized_command_labels(LLCommand * cmd1, LLCommand * cmd2)
{
    std::string lab1 = LLTrans::getString(cmd1->labelRef());
    std::string lab2 = LLTrans::getString(cmd2->labelRef());

    return (lab1 < lab2);
}

bool LLFloaterToybox::postBuild()
{
    for (S32 g = 0; g < kGroups; ++g)
    {
        LLToolBar* bar = getChild<LLToolBar>(kGroupTable[g].bar);
        bar->setStartDragCallback(boost::bind(LLToolBarView::startDragTool,_1,_2,_3));
        bar->setHandleDragCallback(boost::bind(LLToolBarView::handleDragTool,_1,_2,_3,_4));
        bar->setHandleDropCallback(boost::bind(LLToolBarView::handleDropTool,_1,_2,_3,_4,_5));
        bar->setButtonEnterCallback(boost::bind(&LLFloaterToybox::onToolBarButtonEnter,this,bar,_1));
        mBars[g] = bar;
    }
    mFind = getChild<LLLineEditor>("find");
    mFind->setLabel(LLStringExplicit(kvtr("Find a button")));
    mFind->setKeystrokeCallback([this](LLLineEditor*, void*) { fillBars(); }, nullptr);
    fillBars();
    return true;
}

// [S24] each group holds its commands in the order of their names, narrowed by the search box
void LLFloaterToybox::fillBars()
{
    std::string wanted = mFind ? mFind->getText() : std::string();
    LLStringUtil::toLower(wanted);

    std::list<LLCommand *> alphabetized_commands;
    LLCommandManager& cmdMgr = LLCommandManager::instance();
    for (U32 i = 0; i < cmdMgr.commandCount(); i++)
    {
        LLCommand * command = cmdMgr.getCommand(i);
        if (command->availableInToybox())
        {
            alphabetized_commands.push_back(command);
        }
    }
    alphabetized_commands.sort(compare_localized_command_labels);

    for (LLToolBar* bar : mBars)
    {
        bar->clearCommandsList();
    }
    for (LLCommand* command : alphabetized_commands)
    {
        std::string label = LLTrans::getString(command->labelRef());
        LLStringUtil::toLower(label);
        if (wanted.empty() || label.find(wanted) != std::string::npos || command->name().find(wanted) != std::string::npos)
        {
            mBars[groupOf(command->name())]->addCommand(command->id());
        }
    }
}

void LLFloaterToybox::draw()
{
    llassert(gToolBarView != NULL);

    for (LLToolBar* bar : mBars)
    {
        for (const LLCommandId& id : bar->getCommandsList())
        {
            bar->enableCommand(id, gToolBarView->hasCommand(id) == LLToolBarEnums::TOOLBAR_NONE);
        }
    }

    LLFloater::draw();

    // [S24] say which bar already holds a button
    if (isMinimized()) { return; }
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    TextList text;
    for (LLToolBar* bar : mBars)
    {
        for (LLToolBarButton* button : bar->getButtons())
        {
            const S32 where = gToolBarView->hasCommand(button->getCommandId());
            if (where == LLToolBarEnums::TOOLBAR_NONE) { continue; }
            const std::string& tag = where == LLToolBarEnums::TOOLBAR_BOTTOM ? kvtr("BOTTOM", "toolbar tag")
                : (where == LLToolBarEnums::TOOLBAR_LEFT ? kvtr("LEFT", "toolbar tag") : kvtr("RIGHT", "toolbar tag"));
            LLRect r;
            button->localRectToOtherView(button->getLocalRect(), &r, this);
            const S32 w = std::min(sm->getWidth(tag) + 8, r.getWidth() / 2);
            const LLRect box(r.mRight - w - 3, r.mTop - 4, r.mRight - 3, r.mBottom + 4);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(box, a, true);
            addText(text, fitText(sm, tag, w - 4), sm, box.getCenterX(), box.getCenterY(), LLColor4(0.03f, 0.05f, 0.09f, 1.f),
                    DXFont::HCENTER, DXFont::VCENTER);
        }
    }
    flushText(text);
}

static bool finish_restore_toybox(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (option == 0)
    {
        kvtoolbar::resetStyles();
        LLToolBarView::loadDefaultToolbars();
    }

    return false;
}

static bool finish_clear_all_toybox(const LLSD& notification, const LLSD& response)
{
    S32 option = LLNotificationsUtil::getSelectedOption(notification, response);

    if (option == 0)
    {
        LLToolBarView::clearAllToolbars();
    }

    return false;
}

static LLNotificationFunctorRegistration finish_restore_toybox_reg("ConfirmRestoreToybox", finish_restore_toybox);
static LLNotificationFunctorRegistration finish_clear_all_toybox_reg("ConfirmClearAllToybox", finish_clear_all_toybox);

void LLFloaterToybox::onBtnRestoreDefaults()
{
    LLNotificationsUtil::add("ConfirmRestoreToybox");
}

void LLFloaterToybox::onBtnClearAll()
{
    LLNotificationsUtil::add("ConfirmClearAllToybox");
}

bool LLFloaterToybox::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop,
    EDragAndDropType cargo_type,
    void* cargo_data,
    EAcceptance* accept,
    std::string& tooltip_msg)
{
    // a button dropped anywhere on this window leaves the bar it came from
    S32 local_x = x - mBars[0]->getRect().mLeft;
    S32 local_y = y - mBars[0]->getRect().mBottom;
    return mBars[0]->handleDragAndDrop(local_x, local_y, mask, drop, cargo_type, cargo_data, accept, tooltip_msg);
}

void LLFloaterToybox::onToolBarButtonEnter(LLToolBar* bar, LLView* button)
{
    std::string suffix = "";

    LLCommandId commandId(button->getName());
    LLCommand* command = LLCommandManager::instance().getCommand(commandId);

    if (command)
    {
        S32 command_loc = gToolBarView->hasCommand(commandId);

        switch(command_loc)
        {
        case LLToolBarEnums::TOOLBAR_BOTTOM:    suffix = LLTrans::getString("Toolbar_Bottom_Tooltip");  break;
        case LLToolBarEnums::TOOLBAR_LEFT:  suffix = LLTrans::getString("Toolbar_Left_Tooltip");    break;
        case LLToolBarEnums::TOOLBAR_RIGHT: suffix = LLTrans::getString("Toolbar_Right_Tooltip");   break;

        default:
            break;
        }
    }

    bar->setTooltipButtonSuffix(suffix);
}


// eof
