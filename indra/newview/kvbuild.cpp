/**
 * @file kvbuild.cpp
 * @brief S24 Build Tools: the frame, tool row, tool options, command row and selection bar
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

#include "kvbuild.h"

#include "DXRender2DUtils.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llcombobox.h"
#include "llfloatertools.h"
#include "llfontdx.h"
#include "llmenugl.h"
#include "llpanelland.h"
#include "llradiogroup.h"
#include "llslider.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "lltimer.h"
#include "lltooltip.h"
#include "llui.h"
#include "lluiimage.h"
#include "llviewercontrol.h"
#include "llviewermenu.h"

#include <algorithm>

// +--------------------------------------------------------------------------+
// | S24 Build Tools                                                          |
// |                                                                          |
// | All the offsets are measured down from the top of this view, which is    |
// | the floater's content area.                                              |
// +--------------------------------------------------------------------------+

static LLDefaultChildRegistry::Register<KVBuildView> r("kv_build_view");
static LLDefaultChildRegistry::Register<KVBuildSection> r_section("kv_build_section");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kInk(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);

    const S32 PAD = 8;
    const S32 HEAD_TOP = 4,  HEAD_H = 22;
    const S32 RAIL_TOP = 30, RAIL_H = 46;
    const S32 OPT_TOP = 82,  OPT_H = 86;
    const S32 CMD_TOP = 174, CMD_H = 34;
    const S32 SEL_TOP = 214, SEL_H = 66;
    const S32 TABS_TOP = 284;
    const S32 ROW_H = 24;                       // a row inside the options box
    const S32 PARKED = -4000;

    // the menu items behind the command row, the selection bar and the Select list
    enum
    {
        C_UNDO, C_REDO, C_DUPLICATE, C_TAKE, C_TAKE_COPY, C_FOCUS, C_ZOOM, C_PREV, C_NEXT, C_LINK, C_UNLINK,
        C_LIST_FIRST,
        C_COUNT = C_LIST_FIRST + 12
    };
    const char* const kItems[C_COUNT] = {
        "Undo", "Redo", "DuplicateObject", "Menu Object Take", "Take Copy", "Focus on Selection", "Zoom to Selection",
        "Select Previous Part or Face", "Select Next Part or Face", "Link", "Unlink",
        "Select Only My Objects", "Select Only Movable Objects", "Select Invisible Objects", "Select Reflection Probes",
        "Select By Surrounding", "Show Selection Outlines", "Show Hidden Selection", "Show Light Radius for Selection",
        "Show Selection Beam", "Snap to Grid", "Snap Object XY to Grid", "Use Selection for Grid" };
    // a line is drawn above these entries of the Select list
    bool listBreak(S32 index) { return index == C_LIST_FIRST + 5 || index == C_LIST_FIRST + 9; }
    const char* listShortcut(S32 index)
    {
        if (index == C_LIST_FIRST + 9) { return "G"; }
        if (index == C_LIST_FIRST + 10) { return "Shift+X"; }
        if (index == C_LIST_FIRST + 11) { return "Shift+G"; }
        return "";
    }

    const char* const kShapeButtons[15] = {
        "ToolCube", "ToolPrism", "ToolPyramid", "ToolTetrahedron", "ToolCylinder", "ToolHemiCylinder", "ToolCone",
        "ToolHemiCone", "ToolSphere", "ToolHemiSphere", "ToolTorus", "ToolTube", "ToolRing", "ToolTree", "ToolGrass" };
    const char* const kShapeImages[15] = {
        "Object_Cube", "Object_Prism", "Object_Pyramid", "Object_Tetrahedron", "Object_Cylinder", "Object_Hemi_Cylinder",
        "Object_Cone", "Object_Hemi_Cone", "Object_Sphere", "Object_Hemi_Sphere", "Object_Torus", "Object_Tube",
        "Object_Ring", "Object_Tree", "Object_Grass" };

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }

    // +----------------------------------------------------------------------+
    // | TOOL ICONS: line shapes in a 24 unit box, y downwards                |
    // +----------------------------------------------------------------------+
    void toolIcon(S32 tool, F32 cx, F32 cy, F32 size, const LLColor4& color)
    {
        const F32 unit = size / 24.f;
        auto line = [&](std::initializer_list<std::pair<F32, F32>> pts)
        {
            std::vector<LLVector2> p, dense;
            for (const auto& q : pts) { p.emplace_back(cx + (q.first - 12.f) * unit, cy - (q.second - 12.f) * unit); }
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            densify(p, dense, 1);
            ribbon(dense, 0.9f, color);
        };
        switch (tool)
        {
        case 0:     // focus
            line({ { 10, 4 }, { 14, 6 }, { 16, 10 }, { 14, 14 }, { 10, 16 }, { 6, 14 }, { 4, 10 }, { 6, 6 }, { 10, 4 } });
            line({ { 15, 15 }, { 20, 20 } });
            break;
        case 1:     // move
            line({ { 12, 3 }, { 12, 21 } });
            line({ { 3, 12 }, { 21, 12 } });
            line({ { 9, 6 }, { 12, 3 }, { 15, 6 } });
            line({ { 9, 18 }, { 12, 21 }, { 15, 18 } });
            line({ { 6, 9 }, { 3, 12 }, { 6, 15 } });
            line({ { 18, 9 }, { 21, 12 }, { 18, 15 } });
            break;
        case 2:     // edit
            line({ { 4, 8 }, { 12, 4 }, { 20, 8 }, { 20, 16 }, { 12, 20 }, { 4, 16 }, { 4, 8 }, { 12, 12 }, { 20, 8 } });
            line({ { 12, 12 }, { 12, 20 } });
            break;
        case 3:     // create
            line({ { 12, 4 }, { 12, 20 } });
            line({ { 4, 12 }, { 20, 12 } });
            break;
        default:    // land
            line({ { 3, 18 }, { 8, 10 }, { 12, 15 }, { 15, 11 }, { 21, 18 }, { 3, 18 } });
            break;
        }
    }
}

KVBuildSection::KVBuildSection(const Params& p)
    : LLView(p),
      mTitle(p.label())
{
}

void KVBuildSection::draw()
{
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    const LLRect rect = getLocalRect();
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(rect, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
    dx_rect_2d(rect, LLColor4(1.f, 1.f, 1.f, 0.13f), false);
    dx_rect_2d(LLRect(1, rect.mTop - 18, rect.mRight - 1, rect.mTop - 19), withAlpha(accent, 0.35f), true);
    TextList text;
    addText(text, mTitle, LLFontDX::getFontSansSerifSmallBold(), 8, rect.mTop - 9, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
    flushText(text);
}

KVBuildView::KVBuildView(const Params& p)
    : LLView(p)
{
    mCommands.resize(C_COUNT);
    for (S32 i = 0; i < C_COUNT; ++i) { mCommands[i].item = kItems[i]; }
}

// +--------------------------------------------------------------------------+
// | THE CLASSIC CONTROLS                                                     |
// +--------------------------------------------------------------------------+

// [S24] real sliders, grid box and selection texts are placed on the drawing; everything redrawn is parked off the
// side, where it keeps its name, translation and the state updatePopup() gives it
void KVBuildView::arrange(LLFloaterTools* floater)
{
    mFloater = floater;
    const S32 top = getRect().mTop;
    const S32 left = getRect().mLeft;
    const S32 width = getRect().getWidth();

    auto place = [&](LLView* view, S32 x, S32 from_top, S32 w, S32 h)
    {
        if (!view) { return; }
        view->reshape(w, h);
        view->setOrigin(left + x, top - from_top - h);
    };
    auto park = [&](const char* name)
    {
        if (LLView* view = floater->findChild<LLView>(name)) { view->setOrigin(PARKED, view->getRect().mBottom); }
    };

    for (const char* name : { "button focus", "button move", "button edit", "button create", "button land", "text status",
                              "focus_radio_group", "move_radio_group", "edit_radio_group", "land_radio_group",
                              "checkbox edit linked parts", "checkbox uniform", "checkbox stretch textures",
                              "checkbox snap to grid", "checkbox sticky", "checkbox copy selection", "checkbox copy centers",
                              "checkbox copy rotates", "link_btn", "unlink_btn", "Options...", "Bulldozer:", "Dozer Size:",
                              "Strength:", "button apply to selection", "cost_text_border" })
    {
        park(name);
    }
    for (const char* name : kShapeButtons) { park(name); }

    const S32 row2 = OPT_TOP + 6 + ROW_H;
    const S32 row3 = row2 + ROW_H;
    place(floater->mSliderZoom, PAD + 56, row2 + 4, width - PAD * 2 - 68, 16);
    place(floater->mSliderDozerSize, PAD + 44, row3 + 4, 146, 16);
    place(floater->mSliderDozerForce, PAD + 262, row3 + 4, 134, 16);
    place(floater->mComboGridMode, PAD + 116, row3 + 1, 134, 20);

    place(floater->mTextSelectionCount, PAD + 8, SEL_TOP + 6, width - PAD * 2 - 16, 16);
    place(floater->mTextSelectionEmpty, PAD + 8, SEL_TOP + 6, width - PAD * 2 - 16, 16);
    place(floater->mTextSelectionFaces, PAD + 8, SEL_TOP + 22, width - PAD * 2 - 16, 16);

    // the tab pages and the land page are still the classic layout, centred until they are redrawn
    for (LLView* page : { static_cast<LLView*>(floater->mTab), static_cast<LLView*>(floater->mPanelLandInfo) })
    {
        if (!page) { continue; }
        page->setOrigin(left + (width - page->getRect().getWidth()) / 2, top - TABS_TOP - page->getRect().getHeight());
    }

    mCheckBoxes.clear();
    adoptCheckBoxes(floater->mTab);
    adoptCheckBoxes(floater->mPanelLandInfo);
}

// [S24] the skin's tick art is cleared; the button underneath still does the work, label and all
void KVBuildView::adoptCheckBoxes(LLView* view)
{
    // radio buttons are check boxes underneath and keep their own art
    if (!view || dynamic_cast<LLRadioGroup*>(view)) { return; }
    if (dynamic_cast<LLCheckBoxCtrl*>(view))
    {
        for (LLView* child : *view->getChildList())
        {
            if (LLButton* button = dynamic_cast<LLButton*>(child))
            {
                button->setImageColor(LLColor4::transparent);
                button->setDisabledImageColor(LLColor4::transparent);
                button->setHoverGlowStrength(0.f);
                button->setDrawFocusBorder(false);     // or the last one clicked keeps a lit outline
                mCheckBoxes.push_back(view->getHandle());
            }
        }
        return;
    }
    for (LLView* child : *view->getChildList()) { adoptCheckBoxes(child); }
}

void KVBuildView::drawCheckBoxes()
{
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    for (const LLHandle<LLView>& handle : mCheckBoxes)
    {
        LLCheckBoxCtrl* check = static_cast<LLCheckBoxCtrl*>(handle.get());
        if (!check || !check->isInVisibleChain()) { continue; }
        for (LLView* child : *check->getChildList())
        {
            LLButton* button = dynamic_cast<LLButton*>(child);
            if (!button) { continue; }
            // the art sat at the button's top left corner
            LLRect rc;
            button->localRectToOtherView(button->getLocalRect(), &rc, mFloater);
            const LLRect tick(rc.mLeft, rc.mTop - 1, rc.mLeft + 12, rc.mTop - 13);
            const bool enabled = check->getEnabled() && button->getEnabled();
            const bool mixed = check->getTentative();
            const bool on = button->getToggleState();
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(tick, (on && !mixed) ? (enabled ? accent : withAlpha(accent, 0.35f)) : LLColor4(0.f, 0.f, 0.f, 0.45f), true);
            dx_rect_2d(tick, enabled ? (on || mixed ? accent : kDim) : kMute, false);
            const F32 x = (F32)tick.mLeft, mid = (F32)(tick.mTop + tick.mBottom) / 2.f;
            if (mixed)
            {
                // the selected objects differ
                dx_rect_2d(LLRect(tick.mLeft + 3, (S32)mid + 1, tick.mRight - 3, (S32)mid - 1), enabled ? accent : kMute, true);
            }
            else if (on)
            {
                const std::vector<LLVector2> mark = { LLVector2(x + 3.f, mid), LLVector2(x + 5.f, mid - 3.f), LLVector2(x + 10.f, mid + 3.f) };
                gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                ribbon(mark, 1.f, kInk);
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | THE MENU ITEMS                                                           |
// +--------------------------------------------------------------------------+

LLMenuItemGL* KVBuildView::menuItem(Command& command)
{
    if (LLView* known = command.handle.get()) { return static_cast<LLMenuItemGL*>(known); }
    if (!gMenuBarView) { return nullptr; }
    // the bar's own child of this name is the heading, not the menu; searching from the heading goes into its menu
    LLView* build = gMenuBarView->findChild<LLView>("BuildTools");
    LLMenuItemGL* item = build ? build->findChild<LLMenuItemGL>(command.item) : nullptr;
    if (item) { command.handle = item->getHandle(); }
    return item;
}

// a few times a second is plenty, and some of the menu's enable tests walk the whole selection
void KVBuildView::refreshCommands()
{
    const F64 now = LLTimer::getElapsedSeconds().value();
    if (now - mRefreshed < 0.2) { return; }
    mRefreshed = now;
    const S32 count = mListOpen ? (S32)C_COUNT : (S32)C_LIST_FIRST;
    for (S32 i = 0; i < count; ++i)
    {
        Command& command = mCommands[i];
        LLMenuItemGL* item = menuItem(command);
        if (!item)
        {
            command.enabled = command.checked = false;
            continue;
        }
        item->buildDrawLabel();
        // Take is hidden by the menu when the selection is for sale and would be bought instead
        command.enabled = item->getEnabled() && (i != C_TAKE || item->getVisible());
        command.checked = dynamic_cast<LLMenuItemCheckGL*>(item) && item->getValue().asBoolean();
    }
}

void KVBuildView::runCommand(S32 index)
{
    if (index < 0 || index >= C_COUNT) { return; }
    LLMenuItemGL* item = menuItem(mCommands[index]);
    if (!item) { return; }
    item->buildDrawLabel();
    if (!item->getEnabled() || (index == C_TAKE && !item->getVisible())) { return; }
    mRefreshed = 0.0;
    item->onCommit();
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVBuildView::draw()
{
    if (!mFloater)
    {
        LLView::draw();
        return;
    }
    refreshCommands();

    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    TextList text;
    mHits.clear();
    mSelectButton = LLRect();

    // a rect from its left edge, its distance down from the top and its size
    auto box = [&](S32 x, S32 from_top, S32 w, S32 h) { return LLRect(x, H - from_top, x + w, H - from_top - h); };
    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto plain = [&]() { gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE); };
    auto write = [&](const std::string& s, LLFontDX* font, S32 x, S32 y, const LLColor4& c, LLFontDX::HAlign align)
    {
        addText(text, s, font, x, y, c, align, LLFontDX::VCENTER);
    };
    auto hit = [&](const LLRect& rc, Action action, LLUICtrl* ctrl, const std::string& value, S32 index, const std::string& tip)
    {
        Hit h;
        h.rect = rc;
        h.action = action;
        h.ctrl = ctrl;
        h.value = value;
        h.index = index;
        h.tip = tip;
        mHits.push_back(h);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled)
    {
        const bool hov = enabled && over(rc);
        plain();
        dx_rect_2d(rc, on ? withAlpha(accent, 0.28f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)), true);
        dx_rect_2d(rc, on || hov ? withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
        if (!label.empty())
        {
            write(fitText(sm, label, rc.getWidth() - 4), sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                  enabled ? (on || hov ? kText : kDim) : kMute, LLFontDX::HCENTER);
        }
    };
    // a check box drawn for a parked one; returns the width it used
    auto check = [&](S32 x, S32 from_top, const char* name) -> S32
    {
        LLCheckBoxCtrl* ctrl = mFloater->findChild<LLCheckBoxCtrl>(name);
        if (!ctrl) { return 0; }
        const std::string label = ctrl->getLabel();
        const LLRect rc = box(x, from_top, 17 + sm->getWidth(label), ROW_H - 2);
        const bool enabled = ctrl->getEnabled();
        const bool on = ctrl->getValue().asBoolean();
        const S32 mid = (rc.mTop + rc.mBottom) / 2;
        const LLRect tick(x, mid + 6, x + 12, mid - 6);
        plain();
        dx_rect_2d(tick, on ? (enabled ? accent : withAlpha(accent, 0.35f)) : LLColor4(0.f, 0.f, 0.f, 0.35f), true);
        dx_rect_2d(tick, on || (enabled && over(rc)) ? accent : kMute, false);
        if (on)
        {
            const std::vector<LLVector2> mark = { LLVector2((F32)x + 3.f, (F32)mid), LLVector2((F32)x + 5.f, (F32)mid - 3.f), LLVector2((F32)x + 10.f, (F32)mid + 3.f) };
            plain();
            ribbon(mark, 1.f, kInk);
        }
        write(label, sm, x + 17, mid, enabled ? kText : kMute, LLFontDX::LEFT);
        if (enabled) { hit(rc, A_CHECK, ctrl, "", 0, ctrl->getToolTip()); }
        return rc.getWidth();
    };
    // a radio group drawn as a joined row of choices, with its own labels
    auto choices = [&](LLRadioGroup* group, std::initializer_list<const char*> names, S32 x, S32 from_top, S32 w)
    {
        if (!group || !names.size()) { return; }
        std::vector<std::pair<const char*, std::string>> items;
        S32 total = 0;
        for (const char* name : names)
        {
            LLCheckBoxCtrl* item = group->findChild<LLCheckBoxCtrl>(name);
            const std::string label = item ? item->getLabel() : std::string(name);
            total += sm->getWidth(label);
            items.emplace_back(name, label);
        }
        const std::string value = group->getValue().asString();
        const S32 extra = std::max(0, w - total) / (S32)items.size();
        S32 at = x;
        for (size_t i = 0; i < items.size(); ++i)
        {
            const S32 cw = (i + 1 == items.size()) ? x + w - at : sm->getWidth(items[i].second) + extra;
            const LLRect rc = box(at, from_top, cw, ROW_H - 3);
            chip(rc, items[i].second, value == items[i].first, true);
            hit(rc, A_RADIO, group, items[i].first, 0, items[i].second);
            at += cw - 1;
        }
    };

    plain();
    softBackdrop(rect, kBg, accent, accent2);

    // header
    {
        const S32 mid = H - HEAD_TOP - HEAD_H / 2;
        write("S24 " + kvtr("BUILD TOOLS"), bold, PAD, mid, accent, LLFontDX::LEFT);
        const std::string disp = std::string("DISP: ") + themeName(themeIndex());
        const S32 dw = sm->getWidth(disp) + 16;
        const LLRect rc = box(W - PAD - dw, HEAD_TOP, dw, HEAD_H - 2);
        chip(rc, disp, false, true);
        hit(rc, A_DISP, nullptr, "", 0, kvtr("Window colours"));
    }

    // the five tools
    const bool focusing = mFloater->mBtnFocus->getToggleState();
    const bool moving = mFloater->mBtnMove->getToggleState();
    const bool editing = mFloater->mBtnEdit->getToggleState();
    const bool creating = mFloater->mBtnCreate->getToggleState();
    const bool land = mFloater->mBtnLand->getToggleState();
    {
        LLButton* const buttons[5] = { mFloater->mBtnFocus, mFloater->mBtnMove, mFloater->mBtnEdit, mFloater->mBtnCreate, mFloater->mBtnLand };
        const bool lit[5] = { focusing, moving, editing, creating, land };
        const std::string kName[5] = { kvtr("Focus", "build tool"), kvtr("Move", "build tool"), kvtr("Edit", "build tool"),
                                       kvtr("Create", "build tool"), kvtr("Land", "build tool") };
        const std::string kTip[5] = { kvtr("Focus tool (Ctrl+1)"), kvtr("Move tool (Ctrl+2)"), kvtr("Edit tool (Ctrl+3)"),
                                      kvtr("Create tool (Ctrl+4)"), kvtr("Land tool (Ctrl+5)") };
        const S32 gap = 5;
        const S32 w = (W - PAD * 2 - gap * 4) / 5;
        for (S32 i = 0; i < 5; ++i)
        {
            const LLRect rc = box(PAD + i * (w + gap), RAIL_TOP, w, RAIL_H);
            const bool hov = over(rc);
            plain();
            if (lit[i])
            {
                fillChamfer(rc, 7, accent, accent);
                outlineChamfer(rc, 7, LLColor4::white);
            }
            else
            {
                fillChamfer(rc, 7, mix(kGlass, accent, hov ? 0.34f : 0.16f), mix(kGlass, accent, hov ? 0.22f : 0.09f));
                outlineChamfer(rc, 7, withAlpha(accent, hov ? 1.f : 0.5f));
            }
            const LLColor4 ink = lit[i] ? kInk : kText;
            toolIcon(i, (F32)(rc.mLeft + rc.mRight) / 2.f, (F32)rc.mTop - 15.f, 20.f, ink);
            write(fitText(bold, kName[i], rc.getWidth() - 4), bold, (rc.mLeft + rc.mRight) / 2, rc.mBottom + 10, ink, LLFontDX::HCENTER);
            hit(rc, A_BUTTON, buttons[i], "", 0, kTip[i]);
        }
    }

    // the options of the current tool
    {
        const LLRect panel = box(PAD, OPT_TOP, W - PAD * 2, OPT_H);
        plain();
        dx_rect_2d(panel, LLColor4(1.f, 1.f, 1.f, 0.025f), true);
        dx_rect_2d(panel, LLColor4(1.f, 1.f, 1.f, 0.13f), false);
        const S32 x = PAD + 8, w = W - PAD * 2 - 16;
        const S32 row1 = OPT_TOP + 6, row2 = row1 + ROW_H, row3 = row2 + ROW_H;
        const S32 mid2 = H - row2 - ROW_H / 2, mid3 = H - row3 - ROW_H / 2;
        if (focusing)
        {
            choices(mFloater->mRadioGroupFocus, { "radio zoom", "radio orbit", "radio pan" }, x, row1, w);
            write(fitText(sm, kvtr("Zoom"), 50), sm, x, mid2, kDim, LLFontDX::LEFT);
        }
        else if (moving)
        {
            choices(mFloater->mRadioGroupMove, { "radio move", "radio lift", "radio spin" }, x, row1, w);
            write(fitText(sm, kvtr("Drag to move an object in the world."), w), sm, x, mid2, kDim, LLFontDX::LEFT);
        }
        else if (editing)
        {
            choices(mFloater->mRadioGroupEdit, { "radio position", "radio rotate", "radio stretch", "radio select face" }, x, row1, w);
            S32 at = x;
            at += check(at, row2, "checkbox edit linked parts") + 12;
            at += check(at, row2, "checkbox uniform") + 12;
            check(at, row2, "checkbox stretch textures");
            check(x, row3, "checkbox snap to grid");
            write(fitText(sm, kvtr("Grid"), 30), sm, PAD + 84, mid3, kDim, LLFontDX::LEFT);
            const LLRect rc = box(PAD + 258, row3, W - PAD * 2 - 266, ROW_H - 3);
            chip(rc, kvtr("GRID OPTIONS"), false, true);
            hit(rc, A_BUTTON, mFloater->mBtnGridOptions, "", 0, kvtr("See more grid options"));
        }
        else if (creating)
        {
            const S32 columns = 8;
            const S32 cw = (w - (columns - 1) * 3) / columns;
            for (S32 i = 0; i < 15 && i < (S32)mFloater->mButtons.size(); ++i)
            {
                LLButton* button = mFloater->mButtons[i];
                const LLRect rc = box(x + (i % columns) * (cw + 3), row1 + (i / columns) * ROW_H, cw, ROW_H - 2);
                const bool on = button->getToggleState();
                chip(rc, "", on, true);
                LLPointer<LLUIImage> image = LLUI::getUIImage(std::string(kShapeImages[i]) + (on ? "_Selected" : ""));
                if (image.notNull())
                {
                    image->draw((rc.mLeft + rc.mRight) / 2 - 10, (rc.mTop + rc.mBottom) / 2 - 10, 20, 20);
                }
                hit(rc, A_BUTTON, button, "", 0, button->getToolTip());
            }
            S32 at = x;
            at += check(at, row3, "checkbox sticky") + 8;
            at += check(at, row3, "checkbox copy selection") + 8;
            at += check(at, row3, "checkbox copy centers") + 8;
            check(at, row3, "checkbox copy rotates");
        }
        else if (land)
        {
            choices(mFloater->mRadioGroupLand, { "radio select land", "radio flatten", "radio raise", "radio lower" }, x, row1, w);
            choices(mFloater->mRadioGroupLand, { "radio smooth", "radio noise", "radio revert" }, x, row2, w - 80);
            const bool can = mFloater->mBtnApplyToSelection->getEnabled();
            const LLRect rc = box(x + w - 72, row2, 72, ROW_H - 3);
            chip(rc, kvtr("APPLY"), false, can);
            if (can) { hit(rc, A_BUTTON, mFloater->mBtnApplyToSelection, "", 0, kvtr("Modify selected land")); }
            write(fitText(sm, kvtr("Size"), 34), sm, x, mid3, kDim, LLFontDX::LEFT);
            write(fitText(sm, kvtr("Strength"), 56), sm, PAD + 204, mid3, kDim, LLFontDX::LEFT);
        }
    }

    // the command row
    {
        struct Face { S32 command; const char* label; const char* key; const char* tip; bool gap; };
        static const Face kFaces[7] = {
            { C_UNDO, KVTR_NOOP("UNDO"), "Ctrl+Z", KVTR_NOOP("Undo"), false },
            { C_REDO, KVTR_NOOP("REDO"), "Ctrl+Y", KVTR_NOOP("Redo"), false },
            { C_DUPLICATE, KVTR_NOOP("DUPLICATE"), "Ctrl+D", KVTR_NOOP("Duplicate the selection"), true },
            { C_TAKE, KVTR_NOOP("TAKE"), "", KVTR_NOOP("Take into your inventory"), false },
            { C_TAKE_COPY, KVTR_NOOP("TAKE COPY"), "", KVTR_NOOP("Take a copy into your inventory"), false },
            { C_FOCUS, KVTR_NOOP("FOCUS"), "H", KVTR_NOOP("Focus on the selection"), true },
            { C_ZOOM, KVTR_NOOP("ZOOM"), "Shift+H", KVTR_NOOP("Zoom to the selection"), false } };
        auto natural = [&](const Face& f) { return std::max(sm->getWidth(kvtr(f.label)), sm->getWidth(std::string(f.key))); };
        S32 used = 0;
        for (S32 i = 0; i < 7; ++i) { used += natural(kFaces[i]) + (i ? (kFaces[i].gap ? 8 : 2) : 0); }
        // negative when the words are longer than the row: every key gives up the same and its label is cut
        const S32 extra = (W - PAD * 2 - used) / 7;
        const bool nothing = mFloater->mTextSelectionEmpty->getVisible();
        S32 x = PAD;
        for (S32 i = 0; i < 7; ++i)
        {
            const Face& f = kFaces[i];
            if (i) { x += f.gap ? 8 : 2; }
            const S32 w = (i == 6) ? W - PAD - x : natural(f) + extra;
            const LLRect rc = box(x, CMD_TOP, w, CMD_H);
            // Duplicate has no enable test in the menu
            const bool enabled = mCommands[f.command].enabled && !(f.command == C_DUPLICATE && nothing);
            const bool hov = enabled && over(rc);
            plain();
            dx_rect_2d(rc, hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f), true);
            dx_rect_2d(rc, hov ? withAlpha(accent, 0.9f) : LLColor4(1.f, 1.f, 1.f, 0.16f), false);
            const S32 centre = (rc.mLeft + rc.mRight) / 2;
            write(fitText(sm, kvtr(f.label), w), sm, centre, f.key[0] ? rc.mTop - 11 : (rc.mTop + rc.mBottom) / 2, enabled ? kText : kMute, LLFontDX::HCENTER);
            if (f.key[0]) { write(f.key, sm, centre, rc.mBottom + 9, enabled ? kDim : kMute, LLFontDX::HCENTER); }
            if (enabled) { hit(rc, A_MENU, nullptr, "", f.command, kvtr(f.tip)); }
            x += w;
        }
    }

    // the selection bar; its texts are the real ones, lying on it
    if (!land)
    {
        const LLRect bar = box(PAD, SEL_TOP, W - PAD * 2, SEL_H);
        plain();
        dx_rect_2d(bar, withAlpha(accent, 0.09f), true);
        dx_rect_2d(bar, withAlpha(accent, 0.4f), false);
        const S32 from_top = SEL_TOP + SEL_H - 25;
        auto arrow = [&](S32 x, bool forward, S32 command, const std::string& tip)
        {
            const LLRect rc = box(x, from_top, 30, 20);
            const bool enabled = mCommands[command].enabled;
            chip(rc, "", false, enabled);
            const F32 cx = (F32)(rc.mLeft + rc.mRight) / 2.f, cy = (F32)(rc.mTop + rc.mBottom) / 2.f, d = forward ? 4.f : -4.f;
            plain();
            gDX.begin(LLRender::TRIANGLES);
            gDX.color4fv((enabled ? kText : kMute).mV);
            gDX.vertex2f(cx + d, cy);
            gDX.vertex2f(cx - d, cy + (forward ? 5.f : -5.f));
            gDX.vertex2f(cx - d, cy - (forward ? 5.f : -5.f));
            gDX.end();
            if (enabled) { hit(rc, A_MENU, nullptr, "", command, tip); }
        };
        arrow(PAD + 8, false, C_PREV, kvtr("Previous part or face (Ctrl+,)"));
        arrow(PAD + 40, true, C_NEXT, kvtr("Next part or face (Ctrl+.)"));
        const LLRect link = box(PAD + 80, from_top, 74, 20);
        chip(link, kvtr("LINK"), false, mCommands[C_LINK].enabled);
        if (mCommands[C_LINK].enabled) { hit(link, A_MENU, nullptr, "", C_LINK, kvtr("Link (Ctrl+L)")); }
        const LLRect unlink = box(PAD + 156, from_top, 74, 20);
        chip(unlink, kvtr("UNLINK"), false, mCommands[C_UNLINK].enabled);
        if (mCommands[C_UNLINK].enabled) { hit(unlink, A_MENU, nullptr, "", C_UNLINK, kvtr("Unlink (Ctrl+Shift+L)")); }
        mSelectButton = box(W - PAD - 88, from_top, 80, 20);
        chip(mSelectButton, kvtr("SELECT..."), mListOpen, true);
        hit(mSelectButton, A_SELECT, nullptr, "", 0, kvtr("Selection and snapping options"));
    }
    else
    {
        mListOpen = false;
    }

    // the tool's own hint, as the status line had it
    write(fitText(sm, mFloater->mTextStatus->getText(), W - PAD * 2), sm, PAD, 11, kDim, LLFontDX::LEFT);

    flushText(text);
    LLView::draw();
}

void KVBuildView::drawOverlay()
{
    mListHits.clear();
    if (!mFloater || mFloater->isMinimized()) { return; }
    // after the floater, so they sit where the skin's boxes did, and before the list that may cover them
    drawCheckBoxes();
    if (!mListOpen || mSelectButton.isEmpty()) { return; }
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    const S32 row = std::max(sm->getLineHeight(), 10) + 7;
    LLRect button;
    localRectToOtherView(mSelectButton, &button, mFloater);
    const S32 width = 260;
    const S32 height = (C_COUNT - C_LIST_FIRST) * row + 2 * 7 + 8;
    const LLRect list(button.mRight - width, button.mBottom - 2, button.mRight, button.mBottom - 2 - height);
    TextList text;
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    dx_rect_2d(list, kvtheme::themed(LLColor4(0.05f, 0.08f, 0.125f, 0.98f)), true);
    dx_rect_2d(list, withAlpha(accent, 0.55f), false);
    S32 y = list.mTop - 4;
    for (S32 i = C_LIST_FIRST; i < C_COUNT; ++i)
    {
        if (listBreak(i))
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(list.mLeft + 8, y - 3, list.mRight - 8, y - 4), LLColor4(1.f, 1.f, 1.f, 0.16f), true);
            y -= 7;
        }
        const LLRect rc(list.mLeft + 3, y, list.mRight - 3, y - row);
        y -= row;
        Command& command = mCommands[i];
        LLMenuItemGL* item = menuItem(command);
        if (command.enabled && rc.pointInRect(mOverX, mOverY))
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, withAlpha(accent, 0.22f), true);
        }
        const S32 mid = (rc.mTop + rc.mBottom) / 2;
        if (command.checked)
        {
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillCircle((F32)rc.mLeft + 9.f, (F32)mid, 3.5f, accent);
        }
        const std::string key = listShortcut(i);
        addText(text, item ? item->getLabel() : std::string(command.item), sm, rc.mLeft + 20, mid, command.enabled ? kText : kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        if (!key.empty()) { addText(text, key, sm, rc.mRight - 8, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER); }
        Hit h;
        h.rect = rc;
        h.action = A_MENU;
        h.index = i;
        mListHits.push_back(h);
    }
    // the list itself swallows clicks between its entries
    Hit ground;
    ground.rect = list;
    mListHits.push_back(ground);
    flushText(text);
}

// +--------------------------------------------------------------------------+
// | MOUSE                                                                    |
// +--------------------------------------------------------------------------+

void KVBuildView::press(const Hit& h)
{
    switch (h.action)
    {
    case A_BUTTON:
        if (h.ctrl) { h.ctrl->onCommit(); }
        break;
    case A_CHECK:
        if (h.ctrl)
        {
            h.ctrl->setValue(!h.ctrl->getValue().asBoolean());
            h.ctrl->onCommit();
        }
        break;
    case A_RADIO:
        if (h.ctrl)
        {
            h.ctrl->setValue(h.value);
            h.ctrl->onCommit();
        }
        break;
    case A_MENU:
        runCommand(h.index);
        break;
    case A_SELECT:
        mListOpen = !mListOpen;
        mRefreshed = 0.0;
        break;
    case A_DISP:
        gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount);
        break;
    default:
        break;
    }
}

bool KVBuildView::overlayMouseDown(S32 x, S32 y)
{
    if (!mListOpen) { return false; }
    for (const Hit& h : mListHits)
    {
        if (!h.rect.pointInRect(x, y)) { continue; }
        if (h.action == A_MENU && mCommands[h.index].enabled)
        {
            const S32 index = h.index;
            mListOpen = false;
            runCommand(index);
        }
        return true;
    }
    // a click anywhere else shuts the list; on its own button the button does that
    LLRect button;
    localRectToOtherView(mSelectButton, &button, mFloater);
    if (!button.pointInRect(x, y)) { mListOpen = false; }
    return false;
}

void KVBuildView::overlayHover(S32 x, S32 y)
{
    mOverX = x;
    mOverY = y;
}

bool KVBuildView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // the real controls lie on top of this view and have first claim
    if (LLView::handleMouseDown(x, y, mask)) { return true; }
    for (const Hit& h : mHits)
    {
        if (h.rect.pointInRect(x, y))
        {
            const Hit chosen = h;
            press(chosen);
            return true;
        }
    }
    return false;
}

bool KVBuildView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    return handleMouseDown(x, y, mask);
}

bool KVBuildView::handleHover(S32 x, S32 y, MASK mask)
{
    mInside = true;
    mMouseX = x;
    mMouseY = y;
    return LLView::handleHover(x, y, mask);
}

void KVBuildView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVBuildView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (h.rect.pointInRect(x, y) && !h.tip.empty())
        {
            LLRect screen;
            localRectToScreen(h.rect, &screen);
            LLToolTip::Params params;
            params.message = h.tip;
            params.sticky_rect = screen;
            LLToolTipMgr::instance().show(params);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}
