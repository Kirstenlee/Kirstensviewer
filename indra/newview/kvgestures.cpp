/**
 * @file kvgestures.cpp
 * @brief S24 Gestures: the body of the Gestures window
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

#include "kvgestures.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "kvlang.h"
#include "llbutton.h"
#include "llclipboard.h"
#include "llfloater.h"
#include "DXFont.h"
#include "llgesturemgr.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llmultigesture.h"
#include "llscrolllistcell.h"
#include "llscrolllistctrl.h"
#include "llscrolllistitem.h"
#include "lltooltip.h"
#include "llviewercontrol.h"

#include <algorithm>
#include <map>

static LLDefaultChildRegistry::Register<KVGesturesView> r("kv_gestures_view");

namespace
{
    using namespace kvui;

    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const kvtheme::Themed kGlass(0.039f, 0.067f, 0.110f, 1.f);
    const LLColor4& kInk = kvpalette::tone(kvpalette::T_INK);
    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kOk = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kWarn = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);


    std::string lower(std::string s)
    {
        LLStringUtil::toLower(s);
        return s;
    }
}

template <class T> T* KVGesturesView::find(const char* name)
{
    LLFloater* fl = getParentByType<LLFloater>();
    return fl ? fl->findChild<T>(name) : nullptr;
}

// the rows as the classic list holds them, filtered and sorted for showing
void KVGesturesView::gather()
{
    mRows.clear();
    mTotal = mActiveCount = mClashCount = mPlayingCount = 0;
    LLScrollListCtrl* list = find<LLScrollListCtrl>("gesture_list");
    LLLineEditor* search = find<LLLineEditor>("kv_search");
    if (!list) { return; }
    const std::string wanted = search ? lower(search->getText()) : std::string();

    std::vector<Row> all;
    std::map<std::string, S32> triggers, keys;
    LLGestureMgr& mgr = LLGestureMgr::instance();
    for (LLScrollListItem* item : list->getAllData())
    {
        Row row;
        row.id = item->getUUID();
        auto cell = [item](S32 column) -> std::string
        {
            const LLScrollListCell* c = item->getColumn(column);
            return c ? c->getValue().asString() : std::string();
        };
        row.name = cell(1);
        row.trigger = cell(2);
        row.sortKey = cell(3);
        row.key = cell(4);
        if (row.key == "---") { row.key.clear(); }
        row.selected = item->getSelected();
        row.active = mgr.isGestureActive(row.id);
        row.playing = row.active && mgr.isGesturePlaying(row.id);
        if (row.active)
        {
            if (!row.trigger.empty()) { ++triggers[lower(row.trigger)]; }
            if (!row.key.empty()) { ++keys[row.key]; }
        }
        all.push_back(row);
    }
    mTotal = (S32)all.size();
    for (Row& row : all)
    {
        row.triggerClash = row.active && !row.trigger.empty() && triggers[lower(row.trigger)] > 1;
        row.keyClash = row.active && !row.key.empty() && keys[row.key] > 1;
        mActiveCount += row.active ? 1 : 0;
        mPlayingCount += row.playing ? 1 : 0;
        mClashCount += (row.triggerClash || row.keyClash) ? 1 : 0;
        const bool pass = (mFilter != 1 || row.active) && (mFilter != 2 || !row.key.empty())
            && (wanted.empty() || lower(row.name + " " + row.trigger + " " + row.key).find(wanted) != std::string::npos);
        if (pass) { mRows.push_back(row); }
    }
    const S32 by = mSort;
    std::stable_sort(mRows.begin(), mRows.end(), [by](const Row& a, const Row& b)
    {
        if (by == 1 && a.trigger != b.trigger)
        {
            // gestures without a trigger go last
            if (a.trigger.empty() != b.trigger.empty()) { return b.trigger.empty(); }
            return LLStringUtil::compareDict(a.trigger, b.trigger) < 0;
        }
        if (by == 2 && a.sortKey != b.sortKey) { return a.sortKey < b.sortKey; }
        return LLStringUtil::compareDict(a.name, b.name) < 0;
    });

    // what a filter hides is not left selected, or Delete would act on something that cannot be seen
    if (wanted != mSearch || (S32)mRows.size() != mTotal)
    {
        mSearch = wanted;
        bool dropped = false;
        for (LLScrollListItem* item : list->getAllData())
        {
            if (!item->getSelected()) { continue; }
            const LLUUID id = item->getUUID();
            if (std::none_of(mRows.begin(), mRows.end(), [&id](const Row& row) { return row.id == id; }))
            {
                item->setSelected(false);
                dropped = true;
            }
        }
        if (dropped) { list->onCommit(); }
    }
}

void KVGesturesView::select(S32 row, MASK mask)
{
    LLScrollListCtrl* list = find<LLScrollListCtrl>("gesture_list");
    if (!list || row < 0 || row >= (S32)mRows.size()) { return; }
    const bool toggle = (mask & MASK_CONTROL) != 0;
    const bool range = (mask & MASK_SHIFT) != 0 && mAnchor >= 0 && mAnchor < (S32)mRows.size();
    std::vector<LLUUID> wanted;
    if (range) { for (S32 i = std::min(mAnchor, row); i <= std::max(mAnchor, row); ++i) { wanted.push_back(mRows[i].id); } }
    else { wanted.push_back(mRows[row].id); }
    for (LLScrollListItem* item : list->getAllData())
    {
        const bool named = std::find(wanted.begin(), wanted.end(), item->getUUID()) != wanted.end();
        if (toggle) { if (named) { item->setSelected(!item->getSelected()); } }
        else { item->setSelected(named); }
    }
    if (!range) { mAnchor = row; }
    mShow = mRows[row].id;
    list->onCommit();
}

void KVGesturesView::press(const char* name)
{
    if (LLButton* b = find<LLButton>(name)) { b->onCommit(); }
}

bool KVGesturesView::listKey(KEY key, MASK mask)
{
    if (key == KEY_RETURN && mask == MASK_NONE) { press("play_btn"); return true; }
    if (key != KEY_UP && key != KEY_DOWN) { return false; }
    if (mRows.empty()) { return true; }
    S32 at = -1;
    for (S32 i = 0; i < (S32)mRows.size(); ++i) { if (mRows[i].selected) { at = i; break; } }
    select(llclamp(at + (key == KEY_UP ? -1 : 1), 0, (S32)mRows.size() - 1), MASK_NONE);
    return true;
}

// +--------------------------------------------------------------------------+
// | DRAW                                                                     |
// +--------------------------------------------------------------------------+

void KVGesturesView::draw()
{
    gather();
    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 lh = std::max(sm->getLineHeight(), 10);
    const LLRect rect = getLocalRect();
    const S32 W = rect.getWidth(), H = rect.getHeight();
    const S32 pad = 12;
    TextList text;
    mHits.clear();

    auto over = [&](const LLRect& rc) { return mInside && rc.pointInRect(mMouseX, mMouseY); };
    auto hit = [&](const LLRect& rc, Action a, S32 index, const std::string& tip)
    {
        Hit h;
        h.rect = rc;
        h.action = a;
        h.index = index;
        h.tip = tip;
        mHits.push_back(h);
    };
    auto box = [&](const LLRect& rc, const LLColor4& fill, const LLColor4& edge)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
        dx_rect_2d(rc, edge, false);
    };
    auto chip = [&](const LLRect& rc, const std::string& label, bool on, bool enabled, Action a, S32 index, const std::string& tip)
    {
        const bool hov = enabled && over(rc);
        if (!kvui::plate(rc, accent, enabled, hov, false, on))
        {
            box(rc, on ? withAlpha(accent, 0.24f) : (hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)),
                on || hov ? withAlpha(accent, 0.85f) : kvpalette::veil(enabled ? 0.16f : 0.08f));
        }
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (on || hov ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { hit(rc, a, index, tip); }
    };

    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);

    const S32 row_h = lh + 12;
    S32 y = H - pad;
    {
        addText(text, kvui::headTitle("S24 " + kvtr("GESTURES")), bold, pad, y - row_h / 2, accent, DXFont::LEFT, DXFont::VCENTER);
        const std::string disp = std::string("DISP: ") + themeName(kvui::windowTheme(this));
        const S32 w = sm->getWidth(disp) + 18;
        chip(LLRect(W - pad - w, y, W - pad, y - row_h), disp, false, true, A_DISP, 0, std::string());
        y -= row_h + 8;
    }
    // search and filters
    {
        static const char* const kFilters[3] = { KVTR_NOOP("ALL"), KVTR_NOOP("ACTIVE"), KVTR_NOOP("WITH A KEY") };
        S32 right = W - pad;
        for (S32 i = 2; i >= 0; --i)
        {
            const std::string& shown = i == 1 ? kvtr("ACTIVE", "gestures") : kvtr(kFilters[i]);
            const S32 w = sm->getWidth(shown) + 16;
            chip(LLRect(right - w, y, right, y - row_h), shown, mFilter == i, true, A_FILTER, i, std::string());
            right -= w + 3;
        }
        const LLRect field(pad, y, right - 3, y - row_h);
        box(field, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 1.f)), kvpalette::veil(0.16f));
        if (LLLineEditor* search = find<LLLineEditor>("kv_search"))
        {
            LLRect r_search;
            localRectToOtherView(LLRect(field.mLeft + 1, field.mTop - 1, field.mRight - 1, field.mBottom + 1), &r_search, search->getParent());
            if (!(search->getRect() == r_search)) { search->setShape(r_search); }
            if (search->getText().empty() && !gFocusMgr.childHasKeyboardFocus(search) && gFocusMgr.getKeyboardFocus() != search)
            {
                addText(text, fitText(sm, kvtr("Search name, chat trigger or key"), field.getWidth() - 16), sm, field.mLeft + 8, (field.mTop + field.mBottom) / 2, kMute, DXFont::LEFT, DXFont::VCENTER);
            }
        }
        y -= row_h + 8;
    }

    // from the bottom: status, the tool row, the three buttons; the list takes what is left
    const S32 foot = lh + 22;
    const S32 tools_top = foot + 8 + row_h;
    const S32 acts_h = lh * 2 + 16;
    const S32 acts_top = tools_top + 6 + acts_h;

    // the columns
    const S32 left = pad, right = W - pad;
    const S32 key_w = std::max(70, (right - left) / 5);
    const S32 chat_w = std::max(80, (right - left) / 4);
    const S32 key_x = right - key_w - 8;
    const S32 chat_x = key_x - chat_w - 6;
    const S32 name_x = left + 30;
    const LLRect table(left, y, right, acts_top + 8);
    box(table, kvtheme::themed(LLColor4(0.05f, 0.075f, 0.12f, 0.8f)), kvpalette::veil(0.14f));
    const S32 head_h = lh + 10;
    {
        static const char* const kHeads[3] = { KVTR_NOOP("Name"), KVTR_NOOP("Chat"), KVTR_NOOP("Key") };
        const S32 xs[3] = { name_x, chat_x, key_x };
        const S32 ends[3] = { chat_x - 6, key_x - 6, right - 4 };
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect rc(xs[i], table.mTop - 1, ends[i], table.mTop - head_h);
            addText(text, kvtr(kHeads[i]), sm, xs[i], (rc.mTop + rc.mBottom) / 2, mSort == i ? kText : (over(rc) ? accent : kDim), DXFont::LEFT, DXFont::VCENTER);
            if (mSort == i)
            {
                const F32 ax = (F32)(xs[i] + sm->getWidth(kvtr(kHeads[i])) + 8), ay = (F32)(rc.mTop + rc.mBottom) / 2.f;
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                gDX.begin(DXRender::TRIANGLES);
                gDX.color4fv(kText.mV);
                gDX.vertex2f(ax - 4.f, ay + 2.f);
                gDX.vertex2f(ax + 4.f, ay + 2.f);
                gDX.vertex2f(ax, ay - 3.f);
                gDX.end();
            }
            hit(rc, A_SORT, i, std::string());
        }
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(left, table.mTop - head_h, right, table.mTop - head_h, kvpalette::veil(0.14f));
    }
    mListRect = LLRect(left + 1, table.mTop - head_h - 1, right - 1, table.mBottom + 1);
    const S32 item_h = lh + 10;
    mPage = std::max(1, mListRect.getHeight() / item_h);
    if (mShow.notNull())
    {
        for (S32 i = 0; i < (S32)mRows.size(); ++i)
        {
            if (mRows[i].id != mShow) { continue; }
            if (i < mScroll) { mScroll = i; }
            if (i >= mScroll + mPage) { mScroll = i - mPage + 1; }
            break;
        }
        mShow.setNull();
    }
    mScroll = llclamp(mScroll, 0, std::max(0, (S32)mRows.size() - mPage));
    for (S32 n = 0; n < mPage && mScroll + n < (S32)mRows.size(); ++n)
    {
        const S32 i = mScroll + n;
        const Row& row = mRows[i];
        const LLRect rc(mListRect.mLeft, mListRect.mTop - n * item_h, mListRect.mRight, mListRect.mTop - (n + 1) * item_h);
        const S32 mid = (rc.mTop + rc.mBottom) / 2;
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (row.selected)
        {
            dx_rect_2d(rc, withAlpha(accent, 0.20f), true);
            dx_rect_2d(LLRect(rc.mLeft, rc.mTop, rc.mLeft + 3, rc.mBottom), accent, true);
        }
        else if (over(rc)) { dx_rect_2d(rc, kvpalette::veil(0.05f), true); }
        // the activate box
        const LLRect check(left + 9, mid + 7, left + 22, mid - 6);
        box(check, row.active ? accent : LLColor4(0.f, 0.f, 0.f, 0.3f), row.active ? accent : kMute);
        if (row.active)
        {
            dx_line_2d(check.mLeft + 3, mid, check.mLeft + 5, mid - 3, kInk);
            dx_line_2d(check.mLeft + 5, mid - 3, check.mLeft + 10, mid + 4, kInk);
        }
        DXFont* name_font = row.active ? bold : sm;
        const std::string playing = row.playing ? " " + kvtr("(playing)") : std::string();
        const S32 name_room = chat_x - name_x - 8 - (row.playing ? sm->getWidth(playing) : 0);
        const std::string name = fitText(name_font, row.name, name_room);
        addText(text, name, name_font, name_x, mid, kText, DXFont::LEFT, DXFont::VCENTER);
        if (row.playing) { addText(text, playing, sm, name_x + name_font->getWidth(name), mid, kOk, DXFont::LEFT, DXFont::VCENTER); }
        addText(text, fitText(sm, row.trigger.empty() ? std::string("-") : row.trigger, key_x - chat_x - 8), sm, chat_x, mid, row.triggerClash ? kWarn : (row.trigger.empty() ? kMute : accent), DXFont::LEFT, DXFont::VCENTER);
        addText(text, fitText(sm, row.key.empty() ? std::string("---") : row.key, key_w), sm, key_x, mid, row.keyClash ? kWarn : kDim, DXFont::LEFT, DXFont::VCENTER);
        // later hits are asked first: the row, then the box and the clash marks on it
        hit(rc, A_ROW, i, std::string());
        hit(LLRect(check.mLeft - 4, rc.mTop, check.mRight + 4, rc.mBottom), A_BOX, i, kvtr("Activate or deactivate"));
        if (row.triggerClash) { hit(LLRect(chat_x, rc.mTop, key_x - 6, rc.mBottom), A_ROW, i, kvtr("Another active gesture uses this trigger")); }
        if (row.keyClash) { hit(LLRect(key_x, rc.mTop, rc.mRight, rc.mBottom), A_ROW, i, kvtr("Another active gesture uses this key")); }
    }
    if (mRows.empty())
    {
        addText(text, mTotal ? kvtr("No gestures match.") : kvtr("No gestures yet."), sm, (table.mLeft + table.mRight) / 2, (table.mTop + table.mBottom) / 2, kMute, DXFont::HCENTER, DXFont::VCENTER);
    }
    if ((S32)mRows.size() > mPage)
    {
        const S32 h = std::max(16, mListRect.getHeight() * mPage / (S32)mRows.size());
        const S32 top = mListRect.mTop - (mListRect.getHeight() - h) * mScroll / std::max(1, (S32)mRows.size() - mPage);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(LLRect(right + 3, top, right + 6, top - h), withAlpha(accent, 0.6f), true);
    }

    // Play or Stop, Edit, Copy trigger
    const Row* first = nullptr;
    S32 selected = 0;
    for (const Row& row : mRows) { if (row.selected) { if (!first) { first = &row; } ++selected; } }
    {
        LLButton* stop = find<LLButton>("stop_btn");
        LLButton* edit_btn = find<LLButton>("edit_btn");
        const bool stopping = stop && stop->getVisible();
        const S32 gap = 6;
        const S32 w = (W - pad * 2 - gap * 2) / 3;
        auto button = [&](S32 i, const std::string& title, const std::string& sub, bool enabled, Action a, const LLColor4& tint)
        {
            const LLRect rc(pad + i * (w + gap), acts_top, pad + i * (w + gap) + w, acts_top - acts_h);
            const bool hov = enabled && over(rc);
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            if (!kvui::plate(rc, tint, enabled, hov, false, false, false))
            {
                fillChamfer(rc, 7, mix(kGlass, tint, hov ? 0.32f : (enabled ? 0.16f : 0.05f)), mix(kGlass, tint, hov ? 0.22f : (enabled ? 0.08f : 0.02f)));
                outlineChamfer(rc, 7, withAlpha(tint, enabled ? (hov ? 1.f : 0.55f) : 0.2f));
            }
            addText(text, fitText(bold, title, w - 20), bold, rc.mLeft + 10, rc.mTop - 6, enabled ? kText : kMute, DXFont::LEFT, DXFont::TOP);
            addText(text, fitText(sm, sub, w - 20), sm, rc.mLeft + 10, rc.mBottom + 6, enabled ? kDim : kMute, DXFont::LEFT, DXFont::BOTTOM);
            if (enabled) { hit(rc, a, 0, std::string()); }
        };
        button(0, stopping ? kvtr("STOP") : kvtr("PLAY"), stopping ? kvtr("stop this gesture") : kvtr("in world"), first != nullptr, A_PLAY, stopping ? kBad : accent);
        button(1, kvtr("EDIT"), kvtr("open the gesture editor"), first != nullptr && (!edit_btn || edit_btn->getEnabled()), A_EDIT, accent);
        const std::string trigger = first ? first->trigger : std::string();
        button(2, kvtr("COPY TRIGGER"), trigger.empty() ? kvtr("none set") : trigger, !trigger.empty(), A_COPY, accent);
    }
    // More, New, Activate, Delete
    {
        S32 x = pad;
        const S32 mw = sm->getWidth(kvtr("MORE")) + 30;
        const LLRect more(x, tools_top, x + mw, tools_top - row_h);
        chip(more, kvtr("MORE"), false, true, A_NONE, 0, std::string());
        // the real menu button lies over the drawn one and opens the menu
        if (LLButton* gear = find<LLButton>("gear_btn"))
        {
            gear->setImageColor(LLColor4::transparent);
            gear->setDisabledImageColor(LLColor4::transparent);
            gear->setHoverGlowStrength(0.f);
            LLRect r_gear;
            localRectToOtherView(more, &r_gear, gear->getParent());
            if (!(gear->getRect() == r_gear)) { gear->setShape(r_gear); }
        }
        x += mw + 4;
        const S32 nw = sm->getWidth(kvtr("+ NEW GESTURE")) + 18;
        chip(LLRect(x, tools_top, x + nw, tools_top - row_h), kvtr("+ NEW GESTURE"), false, true, A_NEW, 0, kvtr("Make new gesture"));
        x += nw + 4;
        const std::string& word = (first && first->active) ? kvtr("DEACTIVATE") : kvtr("ACTIVATE");
        const S32 aw = sm->getWidth(word) + 18;
        chip(LLRect(x, tools_top, x + aw, tools_top - row_h), word, false, selected > 0, A_ACTIVATE, 0, kvtr("Activate or deactivate the selected gestures"));
        const S32 dw = sm->getWidth(kvtr("DELETE")) + 18;
        LLButton* del = find<LLButton>("del_btn");
        chip(LLRect(W - pad - dw, tools_top, W - pad, tools_top - row_h), kvtr("DELETE"), false, selected > 0 && (!del || del->getEnabled()), A_DELETE, 0, kvtr("Delete the selected gestures"));
    }
    // the status line
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_line_2d(0, foot, W, foot, kvpalette::veil(0.10f));
        const S32 mid = foot / 2;
        const std::string total = llformat("%d", mTotal), active = llformat("%d", mActiveCount);
        std::string line = mTotal == 1 ? kvtrf("[COUNT] gesture, [ACTIVE] active", { { "[COUNT]", total }, { "[ACTIVE]", active } })
                                       : kvtrf("[COUNT] gestures, [ACTIVE] active", { { "[COUNT]", total }, { "[ACTIVE]", active } });
        if (selected > 1) { line += ", " + kvtrf("[COUNT] selected", { { "[COUNT]", llformat("%d", selected) } }); }
        addText(text, line, sm, pad, mid, kDim, DXFont::LEFT, DXFont::VCENTER);
        S32 x = pad + sm->getWidth(line) + 8;
        S32 stop_w = 0;
        if (mPlayingCount > 0)
        {
            const std::string all = kvtrf("STOP ALL ([COUNT])", { { "[COUNT]", llformat("%d", mPlayingCount) } });
            stop_w = sm->getWidth(all) + 18;
            chip(LLRect(W - pad - stop_w, foot - 4, W - pad, 4), all, true, true, A_STOPALL, 0, std::string());
        }
        if (mClashCount > 0)
        {
            const std::string n = llformat("%d", mClashCount);
            const std::string clash = mClashCount == 1 ? kvtrf("[COUNT] shares a trigger or key", { { "[COUNT]", n } })
                                                       : kvtrf("[COUNT] share a trigger or key", { { "[COUNT]", n } });
            addText(text, fitText(sm, clash, W - pad - stop_w - x - 8), sm, x, mid, kWarn, DXFont::LEFT, DXFont::VCENTER);
        }
    }

    flushText(text);
    LLView::draw();
}

// +--------------------------------------------------------------------------+
// | INPUT                                                                    |
// +--------------------------------------------------------------------------+

bool KVGesturesView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // a click in the window lets go of the search box, so that keys go back to the list and the world
    LLLineEditor* search = find<LLLineEditor>("kv_search");
    if (search && gFocusMgr.getKeyboardFocus() == search) { gFocusMgr.setKeyboardFocus(nullptr); }
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        const Hit h = *it;
        LLGestureMgr& mgr = LLGestureMgr::instance();
        switch (h.action)
        {
        case A_DISP: kvui::nextWindowTheme(this); break;
        case A_FILTER: mFilter = h.index; mScroll = 0; break;
        case A_SORT: mSort = h.index; break;
        case A_ROW:
            select(h.index, mask);
            if (LLFloater* fl = getParentByType<LLFloater>()) { fl->setFocus(true); }
            break;
        case A_BOX:
            if (h.index < (S32)mRows.size())
            {
                const LLUUID id = mRows[h.index].id;
                if (mgr.isGestureActive(id)) { mgr.deactivateGesture(id); }
                else { mgr.activateGesture(id); }
            }
            break;
        case A_PLAY: press("play_btn"); break;
        case A_EDIT: press("edit_btn"); break;
        case A_COPY:
            for (const Row& row : mRows)
            {
                if (!row.selected) { continue; }
                const LLWString wide = utf8str_to_wstring(row.trigger);
                LLClipboard::instance().copyToClipboard(wide, 0, static_cast<S32>(wide.size()));
                break;
            }
            break;
        case A_NEW: press("new_gesture_btn"); break;
        case A_ACTIVATE: press("activate_btn"); break;
        case A_DELETE: press("del_btn"); break;
        case A_STOPALL:
        {
            std::vector<LLUUID> playing;
            for (const auto& entry : mgr.getActiveGestures())
            {
                if (mgr.isGesturePlaying(entry.first)) { playing.push_back(entry.first); }
            }
            for (const LLUUID& id : playing) { mgr.stopGesture(id); }
            break;
        }
        default: break;
        }
        return true;
    }
    return LLView::handleMouseDown(x, y, mask);
}

bool KVGesturesView::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (!it->rect.pointInRect(x, y)) { continue; }
        if (it->action == A_ROW)
        {
            select(it->index, MASK_NONE);
            press("play_btn");
            return true;
        }
        break;
    }
    return handleMouseDown(x, y, mask);
}

bool KVGesturesView::handleHover(S32 x, S32 y, MASK mask)
{
    mMouseX = x;
    mMouseY = y;
    mInside = true;
    return true;
}

bool KVGesturesView::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = llclamp(mScroll + clicks * 3, 0, std::max(0, (S32)mRows.size() - mPage));
    return true;
}

void KVGesturesView::onMouseLeave(S32 x, S32 y, MASK mask)
{
    mInside = false;
    LLView::onMouseLeave(x, y, mask);
}

bool KVGesturesView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y) && !it->tip.empty())
        {
            LLRect screen;
            localRectToScreen(it->rect, &screen);
            LLToolTip::Params params;
            params.message = it->tip;
            params.sticky_rect = screen;
            LLToolTipMgr::instance().show(params);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}
