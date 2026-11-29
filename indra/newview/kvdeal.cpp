/**
 * @file kvdeal.cpp
 * @brief S24 Buy Land and Sell Land: the look behind the classic windows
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
#include "kvlang.h"

#include "kvdeal.h"

#include "DXRender2DUtils.h"
#include "kvpickers.h"
#include "kvuidraw.h"
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "llfloater.h"
#include "llfontdx.h"
#include "lliconctrl.h"
#include "llpanel.h"
#include "lltextbox.h"

#include <algorithm>
#include <memory>

namespace
{
    using namespace kvui;

    typedef std::vector<LLHandle<LLView>> views_t;

    // looked up once: the frames are drawn every frame
    views_t find(LLView* root, std::initializer_list<const char*> names)
    {
        views_t found;
        for (const char* name : names)
        {
            if (LLView* view = root->findChild<LLView>(name)) { found.push_back(view->getHandle()); }
        }
        return found;
    }

    // the box round some controls, in the ground's coordinates; false when none are there (or, if asked, showing)
    bool around(const LLView* ground, const views_t& views, bool only_showing, LLRect& out)
    {
        bool any = false;
        for (const LLHandle<LLView>& handle : views)
        {
            LLView* view = handle.get();
            if (!view || (only_showing && !view->getVisible())) { continue; }
            LLRect rc;
            view->localRectToOtherView(view->getLocalRect(), &rc, const_cast<LLView*>(ground));
            if (!any) { out = rc; any = true; }
            else { out.unionWith(rc); }
        }
        if (any) { out.stretch(4); }
        return any;
    }

    void frame(const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    }

    void plainFrame(const LLView* ground, const views_t& views)
    {
        LLRect rc;
        if (around(ground, views, false, rc)) { frame(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), LLColor4(1.f, 1.f, 1.f, 0.13f)); }
    }

    // the left column of the buy window: fixed sides, whatever the controls in it measure
    void columnFrame(const LLView* ground, const views_t& views, S32 floor)
    {
        LLRect rc;
        if (!around(ground, views, false, rc)) { return; }
        rc.mLeft = 12;
        rc.mRight = 432;
        rc.mBottom = std::max(rc.mBottom, floor);
        frame(rc, LLColor4(1.f, 1.f, 1.f, 0.025f), LLColor4(1.f, 1.f, 1.f, 0.13f));
    }

    void faces(KVPickView* ground, LLView* root, std::initializer_list<const char*> names, KVPickView::EFace style)
    {
        for (const char* name : names)
        {
            if (LLButton* button = root->findChild<LLButton>(name)) { ground->addFace(button, style); }
        }
    }
}

void kvdeal::dressBuy(LLFloater* floater)
{
    KVPickView* ground = floater->findChild<KVPickView>("deal_view");
    if (!ground) { return; }
    floater->setTitle("S24 " + kvtr("Buy Land"));
    ground->setTitleText("S24 " + kvtr("BUY LAND"));

    faces(ground, floater, { "buy_btn" }, KVPickView::FACE_MONEY);
    faces(ground, floater, { "cancel_btn", "error_web" }, KVPickView::FACE_PLAIN);
    for (const char* name : { "agree_covenant", "remove_contribution" })
    {
        if (LLCheckBoxCtrl* check = floater->findChild<LLCheckBoxCtrl>(name)) { ground->addCheck(check); }
    }

    // the note pictures give way to numbered steps drawn in their place; they still decide which steps show
    const views_t steps = find(floater, { "step_error", "step_1", "step_2", "step_3" });
    for (const LLHandle<LLView>& handle : steps)
    {
        if (LLIconCtrl* icon = dynamic_cast<LLIconCtrl*>(handle.get())) { icon->setColor(LLColor4::transparent); }
    }

    const views_t parcel = find(floater, { "info_image", "info_price_label", "info_price", "info_size" });
    const views_t estate = find(floater, { "region_name_label", "covenant_editor", "agree_covenant" });
    const views_t todo = find(floater, { "step_error", "error_message", "account_action", "land_use_action", "purchase_action", "currency_balance" });
    const views_t money = find(floater, { "currency_action", "currency_amt", "currency_est" });

    const views_t buttons = find(floater, { "buy_btn" });
    ground->setUnderlay([ground, steps, parcel, estate, todo, money, buttons](const LLColor4& accent)
    {
        const LLView* buy = buttons.empty() ? nullptr : buttons[0].get();
        columnFrame(ground, parcel, 0);
        plainFrame(ground, estate);
        columnFrame(ground, todo, buy ? buy->getRect().mTop + 4 : 0);

        // buying L$ spends real money: it never looks like the rest
        LLRect rc;
        if (around(ground, money, true, rc))
        {
            const LLColor4 amber(1.f, 0.824f, 0.122f, 1.f);
            frame(rc, withAlpha(amber, 0.14f), amber);
        }

        TextList text;
        S32 number = 0;
        for (size_t i = 0; i < steps.size(); ++i)
        {
            const LLView* icon = steps[i].get();
            if (!icon || !icon->getVisible()) { continue; }
            const bool error = i == 0;
            const LLRect at = icon->getRect();
            const F32 x = (F32)at.mLeft + 34.f, y = (F32)at.mTop - 24.f;
            const LLColor4 ring = error ? LLColor4(1.f, 0.824f, 0.122f, 1.f) : accent;
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillCircle(x, y, 17.f, ring, 28);
            fillCircle(x, y, 15.f, kvtheme::themed(LLColor4(0.016f, 0.027f, 0.047f, 1.f)), 28);
            addText(text, error ? std::string("!") : llformat("%d", ++number), LLFontDX::getFontSansSerifBig(), (S32)x, (S32)y, ring,
                    LLFontDX::HCENTER, LLFontDX::VCENTER);
        }
        flushText(text);
    });
}

void kvdeal::dressSell(LLFloater* floater)
{
    KVPickView* ground = floater->findChild<KVPickView>("deal_view");
    LLPanel* content = floater->findChild<LLPanel>("scroll_content_panel");
    KVPickView* inner = content ? content->findChild<KVPickView>("deal_inner") : nullptr;
    if (!ground || !inner) { return; }
    floater->setTitle("S24 " + kvtr("Sell Land"));
    ground->setTitleText("S24 " + kvtr("SELL LAND"));
    content->setBackgroundVisible(false);

    // drawn inside the scrolled page, so it all moves and clips with it
    inner->setPlain(true);
    faces(inner, content, { "sell_btn" }, KVPickView::FACE_MONEY);
    faces(inner, content, { "cancel_btn", "show_objects", "sell_to_select_agent" }, KVPickView::FACE_PLAIN);
    if (LLTextBox* final_sales = content->findChild<LLTextBox>("nag_message_label"))
    {
        final_sales->setColor(LLColor4(1.f, 0.824f, 0.122f, 1.f));
    }

    const views_t parcel = find(content, { "info_image", "info_parcel_label", "info_parcel", "info_size" });
    const views_t price = find(content, { "price_label", "price_text", "price_per_m" });
    const views_t buyer = find(content, { "sell_to_label", "sell_to_text", "sell_to_select_agent" });
    const views_t objects = find(content, { "sell_objects_label", "sell_objects_text", "show_objects" });
    inner->setUnderlay([inner, parcel, price, buyer, objects](const LLColor4&)
    {
        plainFrame(inner, parcel);
        plainFrame(inner, price);
        plainFrame(inner, buyer);
        plainFrame(inner, objects);
    });
}
