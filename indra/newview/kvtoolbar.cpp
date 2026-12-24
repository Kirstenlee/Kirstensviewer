/**
 * @file kvtoolbar.cpp
 * @brief S24 look of the three toolbars, drawn around the skin's own buttons, and the style chosen for each bar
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

#include "kvtoolbar.h"
#include "kvuidraw.h"
#include "kvbuttonpaint.h"

#include "llagent.h"
#include "llcommandmanager.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llmenugl.h"
#include "lltoolbarview.h"
#include "lltrans.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llvoiceclient.h"

#include <map>

using namespace kvui;

// +--------------------------------------------------------------------------+
// | THE STYLE OF EACH BAR                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    const char* barName(LLToolBarEnums::EToolBarLocation bar)
    {
        return bar == LLToolBarEnums::TOOLBAR_LEFT ? "Left" : (bar == LLToolBarEnums::TOOLBAR_RIGHT ? "Right" : "Bottom");
    }

    LLToolBar* toolbar(LLToolBarEnums::EToolBarLocation bar)
    {
        return gToolBarView ? gToolBarView->getToolbar(bar) : nullptr;
    }
}

// [S24] the style setting, unless icons-only was since turned off from the bar's own menu
kvtoolbar::EStyle kvtoolbar::style(LLToolBarEnums::EToolBarLocation bar)
{
    const EStyle set = (EStyle)std::clamp(gSavedSettings.getS32(std::string("KVToolbarStyle") + barName(bar)), 0, STYLE_COUNT - 1);
    LLToolBar* t = toolbar(bar);
    if (set == STYLE_ICONS && t && t->getButtonType() != LLToolBarEnums::BTNTYPE_ICONS_ONLY) { return STYLE_GLOW; }
    return set;
}

// [S24] choosing icons keeps a note of the labels so that leaving it puts them back
void kvtoolbar::setStyle(LLToolBarEnums::EToolBarLocation bar, EStyle next)
{
    LLToolBar* t = toolbar(bar);
    const std::string relabel = std::string("KVToolbarRelabel") + barName(bar);
    if (t)
    {
        const bool icons = t->getButtonType() == LLToolBarEnums::BTNTYPE_ICONS_ONLY;
        if (next == STYLE_ICONS && !icons)
        {
            gSavedSettings.setBOOL(relabel, true);
            t->setButtonType(LLToolBarEnums::BTNTYPE_ICONS_ONLY);
        }
        else if (next != STYLE_ICONS && style(bar) == STYLE_ICONS && gSavedSettings.getBOOL(relabel))
        {
            gSavedSettings.setBOOL(relabel, false);
            t->setButtonType(LLToolBarEnums::BTNTYPE_ICONS_WITH_TEXT);
        }
        gToolBarView->persist();
    }
    gSavedSettings.setS32(std::string("KVToolbarStyle") + barName(bar), next);
}

void kvtoolbar::resetStyles()
{
    for (const char* name : { "Left", "Right", "Bottom" })
    {
        gSavedSettings.setS32(std::string("KVToolbarStyle") + name, STYLE_GLOW);
        gSavedSettings.setBOOL(std::string("KVToolbarRelabel") + name, false);
    }
}

// +--------------------------------------------------------------------------+
// | STATE - what each bar is doing this frame                                |
// +--------------------------------------------------------------------------+

namespace
{
    struct Button
    {
        LLToolBarButton* button;
        LLRect rect;        // in toolbar view coordinates, as if the bar were awake
        bool under_mouse;
        F32 hover;
    };

    struct Bar
    {
        std::vector<Button> buttons;
        std::map<const LLView*, F32> glow;      // hover amount per button, kept between frames
        LLRect area;                            // around all the buttons
        F32 sleep{ 0.f };                       // 0 awake, 1 asleep
        F32 over{ 0.f };                        // the pointer is on the bar
        F64 awake_until{ -1.0 };
    };

    Bar sBars[LLToolBarEnums::TOOLBAR_COUNT];
    F64 sLast = 0.0;

    F32 approach(F32 value, F32 target, F32 step)
    {
        return value < target ? std::min(target, value + step) : std::max(target, value - step);
    }

    bool talking()
    {
        LLVoiceClient* voice = LLVoiceClient::getInstance();
        return voice && voice->voiceEnabled() && (voice->getUserPTTState() || voice->getIsSpeaking(gAgentID));
    }

    // anything that must keep a sleeping bar on screen
    bool heldAwake(LLToolBar* t, const Bar& bar, bool dragging)
    {
        if (dragging || LLFloaterReg::instanceVisible("toybox")) { return true; }
        LLView* captor = dynamic_cast<LLView*>(gFocusMgr.getMouseCapture());
        if (captor && captor->hasAncestor(t)) { return true; }
        LLView* focus = dynamic_cast<LLView*>(gFocusMgr.getKeyboardFocus());
        if (focus && focus->hasAncestor(t)) { return true; }
        // a menu opened from a bar that is up keeps it up
        if (bar.sleep < 1.f && LLMenuGL::sMenuContainer && LLMenuGL::sMenuContainer->hasVisibleMenu()) { return true; }
        return t->hasCommand(LLCommandId("speak")) && talking();
    }

    LLRect grow(const LLRect& r, S32 left, S32 top, S32 right, S32 bottom)
    {
        return LLRect(r.mLeft - left, r.mTop + top, r.mRight + right, r.mBottom - bottom);
    }

    void fill(const LLRect& r, const LLColor4& c)
    {
        dx_rect_2d(r, c, true);
    }

    // [S24] every bar is a glass dock under any of the drawn button styles
    bool docked(LLToolBarEnums::EToolBarLocation)
    {
        return kvbutton::style() != kvbutton::STYLE_CLASSIC;
    }
}

// +--------------------------------------------------------------------------+
// | UNDER THE BUTTONS - update, slide, tray and rail                         |
// +--------------------------------------------------------------------------+

void kvtoolbar::drawUnder(LLView* view, bool bars_shown, bool dragging)
{
    if (!gToolBarView) { return; }
    const F64 now = LLTimer::getElapsedSeconds().value();
    const F32 dt = sLast > 0.0 ? std::min(0.1f, (F32)(now - sLast)) : 0.f;
    sLast = now;
    const bool animate = gSavedSettings.getBOOL("KVToolbarAnimate");
    S32 mx = 0, my = 0;
    LLUI::getInstance()->getMousePositionLocal(view, &mx, &my);

    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);

    for (S32 loc = LLToolBarEnums::TOOLBAR_FIRST; loc <= LLToolBarEnums::TOOLBAR_LAST; ++loc)
    {
        const auto where = (LLToolBarEnums::EToolBarLocation)loc;
        LLToolBar* t = gToolBarView->getToolbar(where);
        Bar& bar = sBars[loc];
        bar.buttons.clear();
        if (!t) { continue; }
        t->setDock(docked(where));

        bool first = true;
        for (LLToolBarButton* button : t->getButtons())
        {
            LLRect r;
            button->localRectToOtherView(button->getLocalRect(), &r, view);
            if (first) { bar.area = r; first = false; }
            else { bar.area.unionWith(r); }
            bar.buttons.push_back({ button, r, false, 0.f });
        }
        if (!bars_shown || bar.buttons.empty())
        {
            t->setSlide(0, 0, false);
            bar.sleep = bar.over = 0.f;
            bar.glow.clear();
            bar.buttons.clear();
            continue;
        }

        // the pointer's zone: the whole bar when it is up, only the rail's edge when it is asleep
        const bool asleep = bar.sleep >= 1.f;
        LLRect zone;
        if (where == LLToolBarEnums::TOOLBAR_BOTTOM)
        {
            zone = LLRect(bar.area.mLeft - 12, asleep ? 14 : bar.area.mTop + 8, bar.area.mRight + 12, 0);
        }
        else if (where == LLToolBarEnums::TOOLBAR_LEFT)
        {
            zone = LLRect(0, bar.area.mTop + 12, asleep ? 14 : bar.area.mRight + 8, bar.area.mBottom - 12);
        }
        else
        {
            const S32 width = view->getRect().getWidth();
            zone = LLRect(asleep ? width - 14 : bar.area.mLeft - 8, bar.area.mTop + 12, width, bar.area.mBottom - 12);
        }
        const bool pointed = zone.pointInRect(mx, my);

        // sleep and rise: starts awake so that it is seen, and waits a moment before going
        if (bar.awake_until < 0.0) { bar.awake_until = now + 5.0; }
        if (pointed || heldAwake(t, bar, dragging)) { bar.awake_until = std::max(bar.awake_until, now + 0.6); }
        const F32 wanted = style(where) == STYLE_SLEEP && now > bar.awake_until ? 1.f : 0.f;
        bar.sleep = animate ? approach(bar.sleep, wanted, dt / 0.24f) : wanted;
        bar.over = animate ? approach(bar.over, pointed ? 1.f : 0.f, dt / 0.22f) : (pointed ? 1.f : 0.f);

        const F32 eased = bar.sleep * bar.sleep * (3.f - 2.f * bar.sleep);
        const bool upright = where != LLToolBarEnums::TOOLBAR_BOTTOM;
        const S32 travel = (upright ? bar.area.getWidth() : bar.area.mTop) + 8;
        const S32 slide = ll_round(eased * travel);
        t->setSlide(upright ? (where == LLToolBarEnums::TOOLBAR_LEFT ? -slide : slide) : 0, upright ? 0 : -slide, bar.sleep >= 1.f);

        for (Button& entry : bar.buttons)
        {
            entry.under_mouse = bar.sleep <= 0.f && entry.rect.pointInRect(mx, my);
            F32& glow = bar.glow[entry.button];
            glow = animate ? approach(glow, entry.under_mouse ? 1.f : 0.f, dt / 0.18f) : (entry.under_mouse ? 1.f : 0.f);
            entry.hover = glow;
        }

        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        // the glass tray behind the bar, while the pointer is on it; a dock keeps its tray
        const bool dock = docked(where);
        const F32 tray = (dock ? 0.82f + 0.18f * bar.over : bar.over) * (1.f - eased);
        if (tray > 0.01f)
        {
            const LLColor4 glass_top = kvtheme::themed(LLColor4(0.045f, 0.065f, 0.11f, 0.86f * tray));
            const LLColor4 glass_bottom = kvtheme::themed(LLColor4(0.03f, 0.045f, 0.08f, 0.94f * tray));
            // [S24] the drawn button styles give the tray the same ends, set far enough out to clear the end buttons
            const S32 shape = kvbutton::style();
            const bool shaped = shape != kvbutton::STYLE_CLASSIC;
            const S32 reach = shaped ? 20 : 10;
            const LLRect r = where == LLToolBarEnums::TOOLBAR_BOTTOM ? grow(bar.area, reach, dock ? 4 : 7, reach, dock ? 2 : 1)
                : grow(bar.area, where == LLToolBarEnums::TOOLBAR_LEFT ? (dock ? 3 : 1) : (dock ? 4 : 7), dock ? 16 : reach,
                       where == LLToolBarEnums::TOOLBAR_LEFT ? (dock ? 4 : 7) : (dock ? 3 : 1), dock ? 16 : reach);
            if (shaped)
            {
                if (dock) { kvbutton::tray(r, shape, glass_top, glass_bottom, kvpalette::veil(0.16f * tray), withAlpha(a, 0.45f * tray)); }
                else { kvbutton::tray(r, shape, glass_top, glass_bottom, withAlpha(a, tray), withAlpha(a, 0.35f * tray)); }
            }
            else
            {
                fillChamfer(r, 8, glass_top, glass_bottom);
                if (where == LLToolBarEnums::TOOLBAR_BOTTOM) { fill(LLRect(r.mLeft + 8, r.mTop, r.mRight - 8, r.mTop - 1), withAlpha(a, tray)); }
                else if (where == LLToolBarEnums::TOOLBAR_LEFT) { fill(LLRect(r.mRight - 1, r.mTop - 8, r.mRight, r.mBottom + 8), withAlpha(a, tray)); }
                else { fill(LLRect(r.mLeft, r.mTop - 8, r.mLeft + 1, r.mBottom + 8), withAlpha(a, tray)); }
            }
        }

        // the sleeping rail: one tick per button, taller for open ones, pulsing for ones that want attention
        if (eased > 0.01f)
        {
            const F32 pulse = animate ? 0.55f + 0.45f * (F32)std::sin(now * 6.0) : 1.f;
            for (const Button& entry : bar.buttons)
            {
                const bool flashing = entry.button->getFlashing();
                const bool running = entry.button->getToggleState();
                const S32 deep = flashing || running ? 5 : 3;
                const LLColor4 c = flashing ? withAlpha(b, pulse * eased) : (running ? withAlpha(a, eased) : (kvpalette::light() ? kvpalette::veil(0.42f * eased) : LLColor4(0.86f, 0.91f, 1.f, 0.42f * eased)));
                const LLRect& r = entry.rect;
                if (where == LLToolBarEnums::TOOLBAR_BOTTOM) { fill(LLRect(r.mLeft + 3, deep, r.mRight - 3, 0), c); }
                else if (where == LLToolBarEnums::TOOLBAR_LEFT) { fill(LLRect(0, r.mTop - 3, deep, r.mBottom + 3), c); }
                else
                {
                    const S32 width = view->getRect().getWidth();
                    fill(LLRect(width - deep, r.mTop - 3, width, r.mBottom + 3), c);
                }
            }
        }
    }
}

// +--------------------------------------------------------------------------+
// | OVER THE BUTTONS - glow lines, pulse, talking meter and floating names   |
// +--------------------------------------------------------------------------+

void kvtoolbar::drawOver(LLView* view, bool bars_shown)
{
    if (!gToolBarView || !bars_shown) { return; }
    const F64 now = LLTimer::getElapsedSeconds().value();
    const bool animate = gSavedSettings.getBOOL("KVToolbarAnimate");
    LLColor4 a, b;
    themeColors(std::clamp(gSavedSettings.getS32("KVToolbarTheme"), 0, kThemeCount - 1), a, b);
    DXFont* font = DXFont::getFontSansSerifSmall();
    const S32 line_h = (S32)std::lround(font->getLineHeight());
    TextList text;

    for (S32 loc = LLToolBarEnums::TOOLBAR_FIRST; loc <= LLToolBarEnums::TOOLBAR_LAST; ++loc)
    {
        const auto where = (LLToolBarEnums::EToolBarLocation)loc;
        LLToolBar* t = gToolBarView->getToolbar(where);
        Bar& bar = sBars[loc];
        if (!t || bar.sleep > 0.f) { continue; }

        for (const Button& entry : bar.buttons)
        {
            const LLRect& r = entry.rect;
            const bool running = entry.button->getToggleState();
            const bool flashing = entry.button->getFlashing();
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

            const bool dock = docked(where);
            if (!dock && entry.hover > 0.01f) { fill(grow(r, -1, -1, -1, -1), withAlpha(a, 0.10f * entry.hover)); }

            // the line along the screen edge: short for an open window, sweeping out to full on hover
            const F32 reach = std::max(running ? 0.56f : 0.f, entry.hover);
            if (!dock && reach > 0.01f)
            {
                const F32 alpha = std::max(running ? 0.9f : 0.f, entry.hover);
                if (where == LLToolBarEnums::TOOLBAR_BOTTOM)
                {
                    const S32 half = ll_round(reach * (r.getWidth() - 4) * 0.5f);
                    fill(LLRect(r.getCenterX() - half, r.mBottom + 2, r.getCenterX() + half, r.mBottom), withAlpha(a, alpha));
                    fill(LLRect(r.getCenterX() - half, r.mBottom + 4, r.getCenterX() + half, r.mBottom + 2), withAlpha(b, alpha * 0.35f));
                }
                else
                {
                    const S32 half = ll_round(reach * (r.getHeight() - 4) * 0.5f);
                    const S32 x = where == LLToolBarEnums::TOOLBAR_LEFT ? r.mLeft : r.mRight - 2;
                    fill(LLRect(x, r.getCenterY() + half, x + 2, r.getCenterY() - half), withAlpha(a, alpha));
                }
            }

            if (!dock && flashing)
            {
                const F32 pulse = animate ? 0.5f + 0.5f * (F32)std::sin(now * 6.0) : 1.f;
                const LLColor4 c = withAlpha(b, 0.35f + 0.65f * pulse);
                fill(LLRect(r.mLeft, r.mTop, r.mRight, r.mTop - 1), c);
                fill(LLRect(r.mLeft, r.mBottom + 1, r.mRight, r.mBottom), c);
                fill(LLRect(r.mLeft, r.mTop, r.mLeft + 1, r.mBottom), c);
                fill(LLRect(r.mRight - 1, r.mTop, r.mRight, r.mBottom), c);
            }

            // the talking meter on the Speak button, from the live voice level
            if (entry.button->getName() == "speak" && talking())
            {
                const F32 full = std::max(0.01f, LLVoiceClient::OVERDRIVEN_POWER_LEVEL);
                const F32 level = std::clamp(LLVoiceClient::getInstance()->getCurrentPower(gAgentID) / full, 0.f, 1.f);
                const S32 bars = 8;
                const S32 span = std::max(bars * 3, r.getWidth() - 6);
                const S32 step = span / bars;
                const S32 x0 = r.getCenterX() - span / 2;
                for (S32 k = 0; k < bars; ++k)
                {
                    const bool lit = (F32)k < level * bars + 0.5f;
                    fill(LLRect(x0 + k * step, r.mTop + 5, x0 + k * step + std::max(2, step - 2), r.mTop + 2), withAlpha(a, lit ? 1.f : 0.25f));
                }
            }

            // an icon-only button says its name beside itself, without moving its neighbours
            if (entry.hover > 0.01f && t->getButtonType() == LLToolBarEnums::BTNTYPE_ICONS_ONLY)
            {
                LLCommand* command = LLCommandManager::instance().getCommand(entry.button->getCommandId());
                if (!command) { continue; }
                const std::string name = LLTrans::getString(command->labelRef());
                const S32 w = font->getWidth(name) + 16;
                const S32 h = line_h + 8;
                const S32 lift = ll_round((1.f - entry.hover) * 6.f);
                S32 left = r.getCenterX() - w / 2;
                S32 bottom = r.mTop + 6 - lift;
                if (where != LLToolBarEnums::TOOLBAR_BOTTOM)
                {
                    left = where == LLToolBarEnums::TOOLBAR_LEFT ? r.mRight + 6 - lift : r.mLeft - 6 - w + lift;
                    bottom = r.getCenterY() - h / 2;
                }
                left = std::clamp(left, 2, std::max(2, view->getRect().getWidth() - w - 2));
                const LLRect bubble(left, bottom + h, left + w, bottom);
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                fill(bubble, kvtheme::themed(LLColor4(0.04f, 0.06f, 0.10f, 0.96f * entry.hover)));
                fill(LLRect(bubble.mLeft, bubble.mTop, bubble.mRight, bubble.mTop - 1), withAlpha(a, entry.hover));
                addText(text, name, font, bubble.getCenterX(), bubble.getCenterY(), withAlpha(kvpalette::tone(kvpalette::T_TEXT), entry.hover),
                        DXFont::HCENTER, DXFont::VCENTER);
            }
        }
    }
    flushText(text);
}
