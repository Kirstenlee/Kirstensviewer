/**
 * @file kvenvironments.cpp
 * @brief S24 My Environments: inventory settings and the shipped Windlight presets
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

#include "kvenvironments.h"

#include "DXRender2DUtils.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "krlvhandler.h" // KRLV_TOUCHPOINT: @setenv gate for applying presets
#include "llbutton.h"
#include "llcheckboxctrl.h"
#include "lldir.h"
#include "lldiriterator.h"
#include "llenvironment.h"
#include "llfiltereditor.h"
#include "llfloatermyenvironment.h"
#include "llfontdx.h"
#include "llinventorypanel.h"
#include "llmenubutton.h"
#include "lluri.h"
#include "llviewercontrol.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVEnvironmentsView> r("kv_environments_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4 kText(0.91f, 0.93f, 0.97f, 1.f);
    const LLColor4 kDim(0.59f, 0.64f, 0.71f, 1.f);
    const LLColor4 kMute(0.37f, 0.42f, 0.49f, 1.f);
    const LLColor4 kWarn(1.f, 0.706f, 0.329f, 1.f);

    const char* const kKindCheck[3] = { "chk_skies", "chk_water", "chk_days" };
    const char* const kKindName[3] = { KVTR_NOOP("SKIES"), KVTR_NOOP("WATER"), KVTR_NOOP("DAYS") };
    const char* const kKindWord[3] = { KVTR_NOOP("sky"), KVTR_NOOP("water"), KVTR_NOOP("day") };
    const char* const kKindDir[3] = { "skies", "water", "days" };
    const LLColor4 kKindColor[3] = { LLColor4(0.353f, 0.82f, 1.f, 1.f), LLColor4(0.298f, 0.553f, 1.f, 1.f), LLColor4(1.f, 0.706f, 0.329f, 1.f) };

    S32 themeIndex() { return std::clamp(gSavedSettings.getS32("KVPrefsTheme"), 0, kThemeCount - 1); }
    bool locked() { return gKRlv.isRestricted("setenv"); }
}

void KVEnvironmentsView::loadPresets()
{
    if (mLoaded) { return; }
    mLoaded = true;
    const std::string base = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "windlight");
    for (S32 kind = 0; kind < 3; ++kind)
    {
        std::string dir = base;
        gDirUtilp->append(dir, kKindDir[kind]);
        LLDirIterator files(dir, "*.xml");
        std::string file;
        while (files.next(file))
        {
            Preset p;
            p.kind = kind;
            p.path = dir;
            gDirUtilp->append(p.path, file);
            p.name = LLURI::unescape(file.substr(0, file.size() - 4));
            mPresets.push_back(p);
        }
    }
    std::stable_sort(mPresets.begin(), mPresets.end(), [](const Preset& a, const Preset& b)
    {
        return a.kind != b.kind ? a.kind < b.kind : LLStringUtil::compareDict(a.name, b.name) < 0;
    });
}

void KVEnvironmentsView::gatherPresets()
{
    LLFloater* fl = getParentByType<LLFloater>();
    LLFilterEditor* search = fl ? fl->findChild<LLFilterEditor>("flt_search") : nullptr;
    std::string wanted = search ? search->getText() : std::string();
    LLStringUtil::toLower(wanted);
    bool kinds[3] = { true, true, true };
    for (S32 i = 0; i < 3; ++i)
    {
        if (LLCheckBoxCtrl* check = fl ? fl->findChild<LLCheckBoxCtrl>(kKindCheck[i]) : nullptr) { kinds[i] = check->get(); }
    }
    mShown.clear();
    for (S32 i = 0; i < (S32)mPresets.size(); ++i)
    {
        if (!kinds[mPresets[i].kind]) { continue; }
        if (!wanted.empty())
        {
            std::string name = mPresets[i].name;
            LLStringUtil::toLower(name);
            if (name.find(wanted) == std::string::npos) { continue; }
        }
        mShown.push_back(i);
    }
}

void KVEnvironmentsView::applyPreset()
{
    // KRLV_TOUCHPOINT: @setenv=n
    if (locked() || mSelected < 0 || mSelected >= (S32)mPresets.size()) { return; }
    const Preset& p = mPresets[mSelected];
    LLSD messages;
    LLSettingsBase::ptr_t settings;
    if (p.kind == 0) { settings = LLEnvironment::createSkyFromLegacyPreset(p.path, messages); }
    else if (p.kind == 1) { settings = LLEnvironment::createWaterFromLegacyPreset(p.path, messages); }
    else { settings = LLEnvironment::createDayCycleFromLegacyPreset(p.path, messages); }
    if (!settings)
    {
        mNote = kvtr("That preset could not be read.");
        return;
    }
    mNote.clear();
    LLEnvironment::instance().setEnvironment(LLEnvironment::ENV_LOCAL, settings);
    LLEnvironment::instance().setSelectedEnvironment(LLEnvironment::ENV_LOCAL);
    mSeeing = p.name;
}

void KVEnvironmentsView::choose(S32 shown, bool apply)
{
    if (shown < 0 || shown >= (S32)mShown.size()) { return; }
    mSelected = mShown[shown];
    if (shown < mScroll) { mScroll = shown; }
    if (shown >= mScroll + mPage) { mScroll = shown - mPage + 1; }
    if (apply) { applyPreset(); }
}

bool KVEnvironmentsView::listKey(KEY key, MASK mask)
{
    if (mTab != 1 || mask != MASK_NONE) { return false; }
    if (key == KEY_RETURN) { applyPreset(); return true; }
    if (key != KEY_UP && key != KEY_DOWN) { return false; }
    S32 at = -1;
    for (S32 i = 0; i < (S32)mShown.size(); ++i) { if (mShown[i] == mSelected) { at = i; break; } }
    choose(llclamp(at + (key == KEY_UP ? -1 : 1), 0, std::max(0, (S32)mShown.size() - 1)), mPreview);
    return true;
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVEnvironmentsView::draw()
{
    LLFloaterMyEnvironment* fl = getParentByType<LLFloaterMyEnvironment>();
    if (!fl) { return; }
    LLColor4 accent, accent2;
    themeColors(themeIndex(), accent, accent2);
    LLFontDX* sm = LLFontDX::getFontSansSerifSmall();
    LLFontDX* bold = LLFontDX::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    const bool lock = locked();
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index)
    {
        Hit h;
        h.rect = rc;
        h.action = a;
        h.index = index;
        mHits.push_back(h);
    };
    auto box = [&](const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled, Action a, S32 index)
    {
        const bool hov = enabled && over(rc);
        box(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)),
            on || hov ? withAlpha(accent, 0.85f) : LLColor4(1.f, 1.f, 1.f, enabled ? 0.16f : 0.08f));
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (on || hov ? kText : kDim) : kMute, LLFontDX::HCENTER, LLFontDX::VCENTER);
        if (enabled && a != A_NONE) { hit(rc, a, index); }
    };
    // a real control placed over something drawn
    auto place = [&](const char* name, const LLRect& rc, bool shown)
    {
        LLView* c = fl->findChild<LLView>(name);
        if (!c) { return c; }
        c->setVisible(shown);
        if (shown)
        {
            LLRect r_c;
            localRectToOtherView(rc, &r_c, c->getParent());
            if (!(c->getRect() == r_c)) { c->setShape(r_c); }
        }
        return c;
    };

    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    const S32 row = lh + 12;
    S32 y = H - pad;
    {
        addText(text, "S24 " + kvtr("ENVIRONMENTS"), bold, pad, y - row / 2, accent, LLFontDX::LEFT, LLFontDX::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(themeIndex());
        const S32 w = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - w, y, W - pad, y - row), disp, false, true, A_DISP, 0);
        y -= row + 8;
    }
    {
        const S32 w = (W - pad * 2 - 4) / 2;
        chip(LLRect(pad, y, pad + w, y - row), fitText(sm, kvtr("MY INVENTORY"), w - 6), mTab == 0, true, A_TAB, 0);
        chip(LLRect(pad + w + 4, y, W - pad, y - row), fitText(sm, kvtr("WINDLIGHT PRESETS"), w - 6), mTab == 1, true, A_TAB, 1);
        y -= row + 8;
    }
    if (mTab == 1)
    {
        loadPresets();
        gatherPresets();
    }
    // the filter box and the three types, which are the floater's own check boxes
    {
        S32 right = W - pad;
        for (S32 i = 2; i >= 0; --i)
        {
            LLCheckBoxCtrl* check = fl->findChild<LLCheckBoxCtrl>(kKindCheck[i]);
            const S32 w = sm->getWidth(kvtr(kKindName[i])) + 28;
            const LLRect rc(right - w, y, right, y - row);
            chip(rc, std::string(), check && check->get(), true, A_KIND, i);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillCircle((F32)rc.mLeft + 11.f, (F32)(rc.mTop + rc.mBottom) / 2.f, 4.f, kKindColor[i], 12);
            addText(text, kvtr(kKindName[i]), sm, rc.mLeft + 20, (rc.mTop + rc.mBottom) / 2, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            right -= w + 3;
        }
        const LLRect field(pad, y, right - 3, y - row);
        box(field, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 1.f)), LLColor4(1.f, 1.f, 1.f, 0.16f));
        place("flt_search", LLRect(field.mLeft + 1, field.mTop - 1, field.mRight - 1, field.mBottom + 1), true);
        y -= row + 8;
    }
    if (lock)
    {
        const LLRect bar(pad, y, W - pad, y - row);
        box(bar, withAlpha(kWarn, 0.12f), kWarn);
        addText(text, fitText(sm, kvtr("A restriction is stopping environment changes. You can browse, but not apply."), bar.getWidth() - 16), sm, bar.mLeft + 8, (bar.mTop + bar.mBottom) / 2, kWarn, LLFontDX::LEFT, LLFontDX::VCENTER);
        y -= row + 8;
    }

    const S32 foot = lh + 22;
    const S32 tools_top = foot + 8 + row;
    const S32 apply_h = lh * 2 + 16;
    const S32 apply_top = tools_top + 6 + apply_h;
    const S32 opt_top = apply_top + 8 + row;
    const LLRect list(pad, y, W - pad, opt_top + 8);
    box(list, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 0.8f)), LLColor4(1.f, 1.f, 1.f, 0.14f));

    LLInventoryPanel* inventory = fl->findChild<LLInventoryPanel>("pnl_settings");
    place("pnl_settings", LLRect(list.mLeft + 1, list.mTop - 1, list.mRight - 1, list.mBottom + 1), mTab == 0);
    if (mTab == 0 && inventory && inventory->getRootFolder()) { inventory->getRootFolder()->setKVStyle(true, 22, accent); }

    if (mTab == 1)
    {
        const S32 item_h = lh + 9;
        mPage = std::max(1, (list.getHeight() - 4) / item_h);
        mScroll = llclamp(mScroll, 0, std::max(0, (S32)mShown.size() - mPage));
        for (S32 n = 0; n < mPage && mScroll + n < (S32)mShown.size(); ++n)
        {
            const S32 i = mScroll + n;
            const Preset& p = mPresets[mShown[i]];
            const LLRect rc(list.mLeft + 1, list.mTop - 2 - n * item_h, list.mRight - 1, list.mTop - 2 - (n + 1) * item_h);
            const S32 mid = (rc.mTop + rc.mBottom) / 2;
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            if (mShown[i] == mSelected)
            {
                dx_rect_2d(rc, withAlpha(accent, 0.20f), true);
                dx_rect_2d(LLRect(rc.mLeft, rc.mTop, rc.mLeft + 3, rc.mBottom), accent, true);
            }
            else if (over(rc)) { dx_rect_2d(rc, LLColor4(1.f, 1.f, 1.f, 0.05f), true); }
            fillCircle((F32)rc.mLeft + 14.f, (F32)mid, 4.f, kKindColor[p.kind], 12);
            addText(text, fitText(sm, p.name, rc.getWidth() - 80), sm, rc.mLeft + 26, mid, kText, LLFontDX::LEFT, LLFontDX::VCENTER);
            addText(text, kvtr(kKindWord[p.kind]), sm, rc.mRight - 10, mid, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
            hit(rc, A_ROW, i);
        }
        if (mShown.empty()) { addText(text, mPresets.empty() ? kvtr("No presets were found.") : kvtr("Nothing matches."), sm, (list.mLeft + list.mRight) / 2, (list.mTop + list.mBottom) / 2, kMute, LLFontDX::HCENTER, LLFontDX::VCENTER); }
        if ((S32)mShown.size() > mPage)
        {
            const S32 h = std::max(16, list.getHeight() * mPage / (S32)mShown.size());
            const S32 top = list.mTop - (list.getHeight() - h) * mScroll / std::max(1, (S32)mShown.size() - mPage);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            dx_rect_2d(LLRect(list.mRight + 3, top, list.mRight + 6, top - h), withAlpha(accent, 0.6f), true);
        }
    }

    // show all folders, or preview as I browse
    {
        if (mTab == 0)
        {
            LLCheckBoxCtrl* folders = fl->findChild<LLCheckBoxCtrl>("chk_showfolders");
            const S32 w = sm->getWidth(kvtr("SHOW ALL FOLDERS")) + 18;
            chip(LLRect(pad, opt_top, pad + w, opt_top - row), kvtr("SHOW ALL FOLDERS"), folders && folders->get(), true, A_FOLDERS, 0);
        }
        else
        {
            const S32 w = sm->getWidth(kvtr("PREVIEW AS I BROWSE")) + 18;
            chip(LLRect(pad, opt_top, pad + w, opt_top - row), kvtr("PREVIEW AS I BROWSE"), mPreview, !lock, A_PREVIEW, 0);
            addText(text, kvtrf("[COUNT] shown of [TOTAL]", { { "[COUNT]", llformat("%d", (S32)mShown.size()) }, { "[TOTAL]", llformat("%d", (S32)mPresets.size()) } }), sm, W - pad, opt_top - row / 2, kMute, LLFontDX::RIGHT, LLFontDX::VCENTER);
        }
    }

    // apply to me, parcel, region
    {
        const S32 gap = 6;
        const S32 w = (W - pad * 2 - gap * 2) / 3;
        const bool preset = mTab == 1 && std::find(mShown.begin(), mShown.end(), mSelected) != mShown.end();
        const bool can_me = !lock && (mTab == 1 ? preset : fl->canApply("local"));
        const bool can_parcel = !lock && mTab == 0 && fl->canApply("parcel");
        const bool can_region = !lock && mTab == 0 && fl->canApply("region");
        const char* const titles[3] = { KVTR_NOOP("APPLY TO ME"), KVTR_NOOP("APPLY TO PARCEL"), KVTR_NOOP("APPLY TO REGION") };
        const std::string subs[3] = { kvtr("only you see it"),
            mTab == 1 ? kvtr("inventory items only") : (can_parcel ? kvtr("for the parcel") : kvtr("not available here")),
            mTab == 1 ? kvtr("inventory items only") : (can_region ? kvtr("for the region") : kvtr("not available here")) };
        const bool on[3] = { can_me, can_parcel, can_region };
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect rc(pad + i * (w + gap), apply_top, pad + i * (w + gap) + w, apply_top - apply_h);
            const bool hov = on[i] && over(rc);
            gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
            fillChamfer(rc, 7, mix(kGlass, accent, hov ? 0.32f : (on[i] ? 0.16f : 0.05f)), mix(kGlass, accent, hov ? 0.22f : (on[i] ? 0.08f : 0.02f)));
            outlineChamfer(rc, 7, withAlpha(accent, on[i] ? (hov ? 1.f : 0.55f) : 0.2f));
            addText(text, fitText(bold, kvtr(titles[i]), w - 16), bold, rc.mLeft + 10, rc.mTop - 6, on[i] ? kText : kMute, LLFontDX::LEFT, LLFontDX::TOP);
            addText(text, fitText(sm, subs[i], w - 16), sm, rc.mLeft + 10, rc.mBottom + 6, on[i] ? kDim : kMute, LLFontDX::LEFT, LLFontDX::BOTTOM);
            if (on[i]) { hit(rc, A_APPLY, i); }
        }
    }

    // the tools of the inventory tab: More and New are the real menu buttons under drawn chips
    {
        S32 x = pad;
        const char* const menus[2] = { "btn_gear", "btn_newsettings" };
        const char* const words[2] = { KVTR_NOOP("MORE"), KVTR_NOOP("NEW") };
        for (S32 i = 0; i < 2; ++i)
        {
            const S32 w = sm->getWidth(kvtr(words[i])) + 30;
            const LLRect rc(x, tools_top, x + w, tools_top - row);
            LLMenuButton* button = fl->findChild<LLMenuButton>(menus[i]);
            if (mTab == 0) { chip(rc, kvtr(words[i]), false, button && button->getEnabled(), A_NONE, 0); }
            if (button)
            {
                button->setImageColor(LLColor4::transparent);
                button->setDisabledImageColor(LLColor4::transparent);
                button->setHoverGlowStrength(0.f);
            }
            place(menus[i], rc, mTab == 0);
            x += w + 4;
        }
        if (mTab == 0)
        {
            const S32 ew = sm->getWidth(kvtr("EDIT")) + 18;
            chip(LLRect(x, tools_top, x + ew, tools_top - row), kvtr("EDIT"), false, fl->canAction("edit"), A_EDIT, 0);
            const S32 dw = sm->getWidth(kvtr("DELETE")) + 18;
            LLButton* del = fl->findChild<LLButton>("btn_del");
            chip(LLRect(W - pad - dw, tools_top, W - pad, tools_top - row), kvtr("DELETE"), false, del && del->getEnabled(), A_DELETE, 0);
        }
        else
        {
            addText(text, fitText(sm, kvtr("To keep a preset, import it in a New sky or water editor and save it."), W - pad * 2), sm, pad, tools_top - row / 2, kMute, LLFontDX::LEFT, LLFontDX::VCENTER);
        }
    }

    // what you are seeing, and the way back
    {
        gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, LLColor4(1.f, 1.f, 1.f, 0.10f));
        const S32 w = sm->getWidth(kvtr("USE SHARED ENVIRONMENT")) + 18;
        chip(LLRect(W - pad - w, foot - 4, W - pad, 4), kvtr("USE SHARED ENVIRONMENT"), false, !lock, A_SHARED, 0);
        const bool local = LLEnvironment::instance().getSelectedEnvironment() == LLEnvironment::ENV_LOCAL;
        std::string line = !local ? kvtr("You are seeing the shared environment.") : (mSeeing.empty() ? kvtr("You are seeing your own choice.") : kvtrf("You are seeing [NAME].", { { "[NAME]", mSeeing } }));
        if (!mNote.empty()) { line = mNote; }
        addText(text, fitText(sm, line, W - pad * 3 - w), sm, pad, foot / 2, mNote.empty() ? kDim : kWarn, LLFontDX::LEFT, LLFontDX::VCENTER);
    }

    flushText(text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

bool KVEnvironmentsView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    LLFloaterMyEnvironment* fl = getParentByType<LLFloaterMyEnvironment>();
    for (const Hit& h : mHits)
    {
        if (!fl || !h.rect.pointInRect(x, y)) { continue; }
        auto flip = [&](const char* name)
        {
            if (LLCheckBoxCtrl* check = fl->findChild<LLCheckBoxCtrl>(name))
            {
                check->set(!check->get());
                check->onCommit();
            }
        };
        switch (h.action)
        {
        case A_DISP: gSavedSettings.setS32("KVPrefsTheme", (themeIndex() + 1) % kThemeCount); break;
        case A_TAB: mTab = h.index; mScroll = 0; mNote.clear(); fl->setFocus(true); break;
        case A_KIND: flip(kKindCheck[h.index]); mScroll = 0; break;
        case A_FOLDERS: flip("chk_showfolders"); break;
        case A_PREVIEW: mPreview = !mPreview; break;
        case A_ROW:
            fl->setFocus(true);
            choose(h.index, mPreview);
            break;
        case A_APPLY:
            if (mTab == 1) { applyPreset(); }
            else
            {
                static const char* const kWhere[3] = { "local", "parcel", "region" };
                const std::string name = fl->selectedName();
                fl->applyTo(kWhere[std::clamp(h.index, 0, 2)]);
                if (h.index == 0) { mSeeing = name; }
            }
            break;
        case A_EDIT: fl->editSelected(); break;
        case A_DELETE:
            if (LLButton* del = fl->findChild<LLButton>("btn_del")) { del->onCommit(); }
            break;
        case A_SHARED:
            if (!locked())
            {
                LLEnvironment::instance().setSharedEnvironment();
                mSeeing.clear();
            }
            break;
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVEnvironmentsView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    for (const Hit& h : mHits)
    {
        if (h.action == A_ROW && h.rect.pointInRect(x, y))
        {
            choose(h.index, true);
            return true;
        }
    }
    return handleMouseDown(x, y, mask);
}

bool KVEnvironmentsView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

bool KVEnvironmentsView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    if (mTab != 1) { return LLView::handleScrollWheel(x, y, clicks); }
    mScroll = llclamp(mScroll + clicks * 3, 0, std::max(0, (S32)mShown.size() - mPage));
    return true;
}

void KVEnvironmentsView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}
