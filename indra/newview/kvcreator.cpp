/**
 * @file kvcreator.cpp
 * @brief S24 creator windows: material editor, object weights, grid options, media and permission windows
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

#include "kvcreator.h"

#include "DXRender2DUtils.h"
#include "kvpickers.h"
#include "kvlang.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfloater.h"
#include "llfontdx.h"
#include "lllayoutstack.h"
#include "llmaterialeditor.h"
#include "llpanel.h"
#include "llradiogroup.h"
#include "llscrollcontainer.h"
#include "llspinctrl.h"
#include "lltabcontainer.h"
#include "lltextbox.h"
#include "lluictrlfactory.h"

#include <algorithm>

namespace
{
    using namespace kvui;

    const S32 TITLE_BAR = 25;
    const S32 HEADING = 28;
    const LLColor4 kAmber(1.f, 0.706f, 0.329f, 1.f);

    void adopt(KVPickView* ground, LLView* view)
    {
        // a page that paints its own background would hide the buttons drawn behind it
        if (LLPanel* panel = dynamic_cast<LLPanel*>(view))
        {
            if (!dynamic_cast<LLFloater*>(view)) { panel->setBackgroundVisible(false); }
        }
        const bool tabs = dynamic_cast<LLTabContainer*>(view) != nullptr;
        for (LLView* child : *view->getChildList())
        {
            if (child == ground || dynamic_cast<KVPickView*>(child)) { continue; }
            // the floater's own title bar buttons are not from its XUI
            if (dynamic_cast<LLFloater*>(view) && !child->getFromXUI()) { continue; }
            if (LLCheckBoxCtrl* check = dynamic_cast<LLCheckBoxCtrl*>(child)) { ground->addCheck(check); }
            else if (LLButton* button = dynamic_cast<LLButton*>(child))
            {
                if (button->getLabelUnselected().empty()) { continue; }
                const std::string& name = button->getName();
                const bool main = name == "OK" || name == "ok" || name == "ok_btn" || name == "calculate_btn" || name == "save" || name == "copy_to_inventory_button";
                ground->addFace(button, tabs ? KVPickView::FACE_TAB : (main ? KVPickView::FACE_MONEY : KVPickView::FACE_PLAIN));
            }
            else if (dynamic_cast<LLRadioGroup*>(child)) { continue; }
            else if (dynamic_cast<LLPanel*>(child) || dynamic_cast<LLLayoutStack*>(child) || dynamic_cast<LLScrollContainer*>(child))
            {
                adopt(ground, child);
            }
        }
    }

    // grows the floater and moves what hangs from its top down, so the heading has a line of its own
    void makeRoom(LLFloater* floater, S32 extra_top, S32 extra_bottom)
    {
        S32 highest = 0;
        for (LLView* child : *floater->getChildList())
        {
            if (child->getFromXUI()) { highest = std::max(highest, child->getRect().mTop); }
        }
        const LLRect rect = floater->getRect();
        const S32 shift = std::max(0, highest - (rect.getHeight() - TITLE_BAR - HEADING - extra_top));
        const S32 grow = shift + extra_bottom;
        if (!grow) { return; }
        if (floater->isResizable())
        {
            floater->setResizeLimits(floater->getMinWidth(), floater->getMinHeight() + grow);
        }
        floater->reshape(rect.getWidth(), rect.getHeight() + grow);
        for (LLView* child : *floater->getChildList())
        {
            if (!child->getFromXUI()) { continue; }
            LLRect rc = child->getRect();
            const bool top = child->followsTop(), bottom = child->followsBottom();
            if (top && bottom)
            {
                // grew with the window: take the growth back off the top, and the room below off the bottom
                rc.mTop -= shift;
                rc.mBottom += extra_bottom;
            }
            else if (top)
            {
                rc.translate(0, -shift);
            }
            else
            {
                // hung from the bottom: stays above the new room
                rc.translate(0, extra_bottom);
            }
            child->setShape(rc);
        }
    }

    KVPickView* addGround(LLView* parent, const LLRect& rect, const std::string& name)
    {
        KVPickView::Params p;
        p.name(name);
        p.rect(rect);
        p.follows.flags(FOLLOWS_ALL);
        p.mouse_opaque(false);
        KVPickView* ground = LLUICtrlFactory::create<KVPickView>(p, parent);
        parent->sendChildToBack(ground);
        // a floater's drag handle covers all of it and takes every click it is offered: it has to be behind the ground,
        // or the ground's own buttons (DISP and the chips) never hear of a click
        if (dynamic_cast<LLFloater*>(parent))
        {
            if (LLView* handle = parent->findChildView("Drag Handle", false)) { parent->sendChildToBack(handle); }
        }
        return ground;
    }

    void frame(const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    }

    typedef std::vector<std::vector<LLHandle<LLView>>> boxes_t;

    // looked up once, drawn every frame
    boxes_t findBoxes(LLFloater* floater, const kvcreator::groups_t& groups)
    {
        boxes_t boxes;
        for (const auto& names : groups)
        {
            std::vector<LLHandle<LLView>> views;
            for (const std::string& name : names)
            {
                if (LLView* view = floater->findChild<LLView>(name)) { views.push_back(view->getHandle()); }
            }
            boxes.push_back(views);
        }
        return boxes;
    }

    // a box right across the window, as high as the controls of its group (only those on a showing page)
    void drawBoxes(LLView* ground, const boxes_t& boxes)
    {
        for (const auto& views : boxes)
        {
            S32 top = S32_MIN, bottom = S32_MAX;
            for (const LLHandle<LLView>& handle : views)
            {
                const LLView* view = handle.get();
                // hidden tab pages are skipped; the window itself is not asked, so this holds when popped out
                const LLView* up = view;
                while (up && up != ground->getParent() && up->getVisible()) { up = up->getParent(); }
                if (!view || up != ground->getParent()) { continue; }
                LLRect rc;
                view->localRectToOtherView(view->getLocalRect(), &rc, ground);
                top = std::max(top, rc.mTop);
                bottom = std::min(bottom, rc.mBottom);
            }
            if (top <= bottom) { continue; }
            frame(LLRect(5, top + 3, ground->getRect().getWidth() - 5, bottom - 3), LLColor4(1.f, 1.f, 1.f, 0.025f), LLColor4(1.f, 1.f, 1.f, 0.13f));
        }
    }

    F32 numberIn(const LLTextBox* box)
    {
        std::string s = box ? box->getText() : std::string();
        s.erase(std::remove(s.begin(), s.end(), ','), s.end());
        return s.empty() ? 0.f : (F32)std::atof(s.c_str());
    }
}

KVPickView* kvcreator::dress(LLFloater* floater, const std::string& title, const std::string& heading, int extra_top, int extra_bottom)
{
    if (!floater || floater->findChild<KVPickView>("creator_view")) { return nullptr; }
    if (!title.empty()) { floater->setTitle(title); }
    makeRoom(floater, extra_top, extra_bottom);
    const LLRect rect = floater->getRect();
    KVPickView* ground = addGround(floater, LLRect(0, rect.getHeight() - TITLE_BAR, rect.getWidth(), 0), "creator_view");
    ground->setTitleText(heading);
    adopt(ground, floater);
    return ground;
}

void kvcreator::addBoxes(LLFloater* floater, const groups_t& groups, std::function<void(const LLColor4&)> over)
{
    KVPickView* ground = floater ? floater->findChild<KVPickView>("creator_view") : nullptr;
    if (!ground) { return; }
    const boxes_t boxes = findBoxes(floater, groups);
    ground->setUnderlay([ground, boxes, over](const LLColor4& accent)
    {
        drawBoxes(ground, boxes);
        if (over) { over(accent); }
    });
}

void kvcreator::dressWeights(LLFloater* floater)
{
    KVPickView* ground = dress(floater, "S24 " + kvtr("Object Weights"), kvtr("ADVANCED"));
    if (!ground) { return; }

    // looked up once; the highest of the three is the one worth bringing down
    LLTextBox* values[3] = { floater->findChild<LLTextBox>("download"), floater->findChild<LLTextBox>("physics"), floater->findChild<LLTextBox>("server") };
    LLTextBox* labels[3] = { floater->findChild<LLTextBox>("download_label"), floater->findChild<LLTextBox>("physics_label"), floater->findChild<LLTextBox>("server_label") };
    if (!values[0] || !values[1] || !values[2] || !labels[0] || !labels[1] || !labels[2]) { return; }
    std::vector<LLHandle<LLView>> handles;
    for (S32 i = 0; i < 3; ++i) { handles.push_back(values[i]->getHandle()); handles.push_back(labels[i]->getHandle()); }
    const boxes_t boxes = findBoxes(floater, {
        { "weights_of_selected_text", "display_label" },
        { "land_impacts_text", "total_capacity_label" },
        { "rendering_info_text", "pixel_area_label" },
        { "lod_triangles_text", "lowest_lod_tris_label" } });
    ground->setUnderlay([ground, handles, boxes](const LLColor4&)
    {
        drawBoxes(ground, boxes);
        S32 best = -1;
        F32 most = 0.f;
        for (S32 i = 0; i < 3; ++i)
        {
            const LLTextBox* value = static_cast<const LLTextBox*>(handles[i * 2].get());
            if (value && value->getVisible() && numberIn(value) > most) { most = numberIn(value); best = i; }
        }
        if (best < 0) { return; }
        LLView* value = handles[best * 2].get();
        LLView* label = handles[best * 2 + 1].get();
        if (!value || !label) { return; }
        LLRect from, to;
        value->localRectToOtherView(value->getLocalRect(), &from, ground);
        label->localRectToOtherView(label->getLocalRect(), &to, ground);
        from.unionWith(to);
        from.stretch(2);
        frame(from, withAlpha(kAmber, 0.2f), withAlpha(kAmber, 0.9f));
    });
}

void kvcreator::dressGrid(LLFloater* floater)
{
    KVPickView* ground = dress(floater, "S24 " + kvtr("Grid Options"), kvtr("GRID OPTIONS"), 0, 32);
    if (!ground) { return; }
    addBoxes(floater, { { "GridResolution", "GridDrawSize", "GridSubUnit", "grid_opacity_label", "GridOpacity" } });
    LLSpinCtrl* units = floater->findChild<LLSpinCtrl>("GridResolution");
    if (!units) { return; }
    const LLHandle<LLView> handle = units->getHandle();
    static const F32 kUnits[5] = { 0.01f, 0.1f, 0.25f, 0.5f, 1.f };
    static const char* const kNames[5] = { "0.01", "0.1", "0.25", "0.5", "1" };
    const S32 width = (ground->getRect().getWidth() - 16 - 4 * 4) / 5;
    for (S32 i = 0; i < 5; ++i)
    {
        const F32 value = kUnits[i];
        ground->addChip(kNames[i], 8 + i * (width + 4), ground->getRect().getHeight() - 28, width, 20, [handle, value]()
        {
            if (LLSpinCtrl* spin = static_cast<LLSpinCtrl*>(handle.get()))
            {
                spin->setValue(value);
                spin->onCommit();
            }
        }, kvtrf("Grid units of [SIZE] m", { { "[SIZE]", kNames[i] } }),
        [handle, value]() -> S32
        {
            const LLSpinCtrl* spin = static_cast<const LLSpinCtrl*>(handle.get());
            return spin && fabsf((F32)spin->getValue().asReal() - value) < 0.0001f ? 1 : 0;
        });
    }
}

void kvcreator::dressMaterial(LLFloater* floater, bool live)
{
    // the editor sets its own window title (the material's name)
    KVPickView* ground = dress(floater, std::string(), "S24 " + kvtr("MATERIAL EDITOR"), 26, live ? 30 : 0);
    if (!ground) { return; }
    const LLSD key = floater->getKey();
    const bool inventory = !live && key.asUUID().notNull();

    // inside the scrolled page, so the four map boxes move with the maps
    if (LLView* page = floater->findChild<LLView>("panel_gltf_material"))
    {
        KVPickView* inner = addGround(page, page->getLocalRect(), "creator_inner");
        inner->setPlain(true);
        std::vector<LLHandle<LLView>> maps;
        for (const char* name : { "base_color_texture_pnl", "metallic_texture_pnl", "emissive_texture_pnl", "normal_texture_pnl" })
        {
            if (LLView* map = page->findChild<LLView>(name)) { maps.push_back(map->getHandle()); }
        }
        inner->setUnderlay([maps](const LLColor4& accent)
        {
            for (const LLHandle<LLView>& handle : maps)
            {
                if (const LLView* map = handle.get())
                {
                    const LLRect rc = map->getRect();
                    frame(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), LLColor4(1.f, 1.f, 1.f, 0.13f));
                    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
                    dx_rect_2d(LLRect(rc.mLeft + 1, rc.mTop - 18, rc.mRight - 1, rc.mTop - 19), withAlpha(accent, 0.35f), true);
                }
            }
        });
    }

    // which of the editor's three jobs this is
    ground->setUnderlay([ground, live, inventory](const LLColor4& accent)
    {
        const LLColor4 colour = live ? LLColor4(0.24f, 0.86f, 0.59f, 1.f) : (inventory ? accent : kAmber);
        const S32 top = ground->getLocalRect().mTop - HEADING;
        const LLRect rc(8, top, ground->getRect().getWidth() - 8, top - 22);
        frame(rc, withAlpha(colour, 0.14f), colour);
        fillCircle((F32)rc.mLeft + 10.f, (F32)(rc.mTop + rc.mBottom) / 2.f, 4.f, colour);
        TextList text;
        const std::string& line = live ? kvtr("LIVE  -  changes go straight onto the selected faces")
            : (inventory ? kvtr("MATERIAL IN INVENTORY  -  nothing in the world changes until you apply it")
                         : kvtr("NEW FROM FILE  -  nothing in the world changes until you apply it"));
        addText(text, fitText(LLFontDX::getFontSansSerifSmall(), line, rc.getWidth() - 28), LLFontDX::getFontSansSerifSmall(),
                rc.mLeft + 20, (rc.mTop + rc.mBottom) / 2, LLColor4(0.91f, 0.93f, 0.97f, 1.f), LLFontDX::LEFT, LLFontDX::VCENTER);
        flushText(text);
    });

    if (live)
    {
        ground->addChip(kvtr("SAVE TO INVENTORY..."), -168, ground->getRect().getHeight() - 28, 160, 22,
                        []() { LLMaterialEditor::saveObjectsMaterialAs(); }, kvtr("Keep a copy of this material in your inventory"),
                        []() -> S32 { return LLMaterialEditor::canSaveObjectsMaterial() ? 0 : 2; });
    }
    else if (LLTextBox* fee = floater->findChild<LLTextBox>("total_upload_fee"))
    {
        fee->setColor(kAmber);
    }
}
