/**
 * @file kvchat.cpp
 * @brief S24 Conversations: the conversation list, the conversation header and the composer side bars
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

#include "kvchat.h"
#include "kvchatlog.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "krlvhandler.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llbutton.h"
#include "llcallingcard.h"
#include "llchatentry.h"
#include "llconversationmodel.h"
#include "llfloaterimcontainer.h"
#include "llfloaterimnearbychat.h"
#include "llfloaterimsession.h"
#include "llfloaterimsessiontab.h"
#include "llfloaterpopout.h"
#include "llfloaterreg.h"
#include "llfocusmgr.h"
#include "llfolderview.h"
#include "DXFont.h"
#include "llimview.h"
#include "lllineeditor.h"
#include "lllocalcliprect.h"
#include "llmenubutton.h"
#include "llmenugl.h"
#include "lltooltip.h"
#include "lltoggleablemenu.h"
#include "lltranslate.h"
#include "llframetimer.h"
#include "llviewercontrol.h"
#include "llvoicechannel.h"

#include <algorithm>
#include <map>

static LLDefaultChildRegistry::Register<KVChatRail> r_rail("kv_chat_rail");
static LLDefaultChildRegistry::Register<KVChatHead> r_head("kv_chat_head");
static LLDefaultChildRegistry::Register<KVChatBar> r_bar("kv_chat_bar");
static LLDefaultChildRegistry::Register<KVChatBack> r_back("kv_chat_back");
static LLDefaultChildRegistry::Register<KVEmojiGround> r_emoji("kv_emoji_ground");

namespace
{
    using namespace kvui;

    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kAmber = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kLive = kvpalette::tone(kvpalette::T_GOOD);
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);
    const LLColor4& kInk = kvpalette::tone(kvpalette::T_INK);

    const S32 ROW_H = 34;
    const S32 SECTION_H = 18;
    const S32 SLIM_WIDTH = 110;

    EChatType sSayMode = CHAT_TYPE_NORMAL;

    LLColor4 accentColor(const LLView* view)
    {
        LLColor4 accent, accent2;
        themeColors(kvui::windowTheme(view), accent, accent2);
        return accent;
    }

    void box(const LLRect& rc, const LLColor4& fill)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
    }

    void edge(const LLRect& rc, const LLColor4& colour)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, colour, false);
    }

    // initials on a disc whose colour stays with the id
    void disc(TextList& text, F32 x, F32 y, F32 radius, const LLUUID& id, const std::string& name)
    {
        static const LLColor4 kHues[8] = {
            LLColor4(0.16f, 0.36f, 0.42f, 1.f), LLColor4(0.30f, 0.18f, 0.42f, 1.f), LLColor4(0.42f, 0.16f, 0.28f, 1.f),
            LLColor4(0.42f, 0.28f, 0.14f, 1.f), LLColor4(0.24f, 0.40f, 0.16f, 1.f), LLColor4(0.16f, 0.40f, 0.28f, 1.f),
            LLColor4(0.16f, 0.26f, 0.44f, 1.f), LLColor4(0.38f, 0.36f, 0.14f, 1.f) };
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillCircle(x, y, radius, kHues[id.mData[0] & 7], 24);

        const LLWString wide = utf8str_to_wstring(name);
        LLWString initials;
        bool start = true;
        for (llwchar c : wide)
        {
            if (c == ' ') { start = true; continue; }
            if (start && (c > 127 || isalnum((int)c)))
            {
                initials += c > 127 ? c : (llwchar)toupper((int)c);
                if (initials.size() == 2) { break; }
            }
            start = false;
        }
        addText(text, wstring_to_utf8str(initials), DXFont::getFontSansSerifSmallBold(), (S32)x, (S32)y,
                kvpalette::light() ? kvpalette::defaultTone(kvpalette::T_TEXT, false) : kText,
                DXFont::HCENTER, DXFont::VCENTER);
    }

    // one line of a message for the list
    std::string oneLine(std::string s)
    {
        if (s.compare(0, 4, "/me ") == 0) { s.erase(0, 4); }
        for (size_t at = s.find("secondlife:///"); at != std::string::npos; at = s.find("secondlife:///", at))
        {
            size_t end = s.find_first_of(" \n\t", at);
            if (end == std::string::npos) { end = s.size(); }
            const bool mention = s.substr(at, end - at).find("/mention") != std::string::npos;
            s.replace(at, end - at, mention ? "@" + kvtr("mention") : "[" + kvtr("link") + "]");
        }
        std::replace(s.begin(), s.end(), '\n', ' ');
        if (s.size() > 120)
        {
            // cut between characters, not inside one
            size_t cut = 120;
            while (cut && (s[cut] & 0xC0) == 0x80) { --cut; }
            s.erase(cut);
        }
        return s;
    }

    bool isPinned(const LLUUID& id)
    {
        for (const LLSD& entry : llsd::inArray(gSavedPerAccountSettings.getLLSD("KVChatPinned")))
        {
            if (entry.asUUID() == id) { return true; }
        }
        return false;
    }

    void togglePinned(const LLUUID& id)
    {
        LLSD kept = LLSD::emptyArray();
        bool was = false;
        for (const LLSD& entry : llsd::inArray(gSavedPerAccountSettings.getLLSD("KVChatPinned")))
        {
            if (entry.asUUID() == id) { was = true; }
            else { kept.append(entry); }
        }
        if (!was) { kept.append(id); }
        gSavedPerAccountSettings.setLLSD("KVChatPinned", kept);
    }

    // when each of our menus was last closed, to tell a second click on its button from a first
    std::map<const LLView*, U32> sClosed;

    // A menu that opens on a click and stays open: x, y is where its top left goes, or its bottom left with `above`.
    void popMenu(LLView* from, LLView* button, S32 x, S32 y, bool above = false)
    {
        LLMenuButton* menu_button = dynamic_cast<LLMenuButton*>(button);
        LLToggleableMenu* menu = menu_button ? menu_button->getMenu() : nullptr;
        if (!menu) { return; }
        // the button keeps the mouse until it is let go, or letting go outside the menu would close it again
        gFocusMgr.setMouseCapture(from);

        if (sClosed.find(menu) == sClosed.end())
        {
            sClosed[menu] = 0;
            menu->setVisibilityChangeCallback([menu](LLUICtrl*, const LLSD& state)
            {
                if (!state["visibility"].asBoolean()) { sClosed[menu] = LLFrameTimer::getFrameCount(); }
            });
        }
        // this same click closed it: leave it closed
        if (menu->getVisible())
        {
            LLMenuGL::sMenuContainer->hideMenus();
            return;
        }
        if (sClosed[menu] == LLFrameTimer::getFrameCount()) { return; }

        menu->buildDrawLabels();
        menu->arrangeAndClear();
        menu->updateParent(LLMenuGL::sMenuContainer);
        LLMenuGL::showPopup(from, menu, x, above ? y + menu->getRect().getHeight() : y);
    }

    // a drawn button
    void chip(TextList& text, const LLRect& rc, const std::string& label, const LLColor4& accent, bool lit, bool hovered,
              bool enabled = true)
    {
        if (!kvui::plate(rc, accent, enabled, hovered, false, lit))
        {
            box(rc, lit ? withAlpha(accent, 0.28f) : (hovered && enabled ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f)));
            edge(rc, lit || (hovered && enabled) ? withAlpha(accent, 0.9f) : kvpalette::veil(0.12f));
        }
        DXFont* font = DXFont::getFontSansSerifSmall();
        addText(text, fitText(font, label, rc.getWidth() - 4), font, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                enabled ? (lit || hovered ? kText : kDim) : kMute, DXFont::HCENTER, DXFont::VCENTER);
    }
}

bool kvchat::enabled()
{
    static const bool on = gSavedSettings.getBOOL("KVChatNew");
    return on;
}

EChatType kvchat::sayMode()
{
    return enabled() ? sSayMode : CHAT_TYPE_NORMAL;
}

void kvchat::setSayMode(EChatType type)
{
    sSayMode = type;
}

//
// shared
//

bool KVChatView::over(const LLRect& rc)
{
    S32 x = 0, y = 0;
    LLUI::getInstance()->getMousePositionLocal(this, &x, &y);
    return rc.pointInRect(x, y);
}

void KVChatView::fillParent()
{
    if (const LLView* parent = getParent())
    {
        const LLRect all(0, parent->getRect().getHeight(), parent->getRect().getWidth(), 0);
        if (all != getRect()) { setShape(all); }
    }
}

bool KVChatView::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // the last drawn is on top
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y))
        {
            const std::function<void()> press = it->press;
            if (press) { press(); }
            return true;
        }
    }
    return false;
}

bool KVChatView::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (gFocusMgr.getMouseCapture() == this)
    {
        gFocusMgr.setMouseCapture(nullptr);
        return true;
    }
    return LLView::handleMouseUp(x, y, mask);
}

bool KVChatView::handleToolTip(S32 x, S32 y, MASK mask)
{
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->rect.pointInRect(x, y) && !it->tip.empty())
        {
            LLToolTipMgr::instance().show(it->tip);
            return true;
        }
    }
    return LLView::handleToolTip(x, y, mask);
}

//
// the list
//

KVChatRail::KVChatRail(const Params& p)
:   KVChatView(p)
{
}

LLFloaterIMContainer* KVChatRail::container()
{
    for (LLView* view = getParent(); view; view = view->getParent())
    {
        if (LLFloaterIMContainer* found = dynamic_cast<LLFloaterIMContainer*>(view)) { return found; }
    }
    return nullptr;
}

const KVChatRail::Row* KVChatRail::rowAt(S32 x, S32 y) const
{
    for (const Row& row : mRows)
    {
        if (row.rect.pointInRect(x, y)) { return &row; }
    }
    return nullptr;
}

void KVChatRail::draw()
{
    mHits.clear();
    mRows.clear();
    mOrder.clear();
    mLogRows.clear();
    LLFloaterIMContainer* im = container();
    if (!im) { return; }

    const LLColor4 accent = accentColor(this);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    fillParent();
    // a narrowed pane keeps its old size and lies under the conversation, so ask rather than measure
    const bool narrowed = im->mConversationsPane->isCollapsed();
    const S32 width = narrowed ? std::min(getRect().getWidth(), im->mConversationsPane->getMinDim()) : getRect().getWidth();
    const S32 height = getRect().getHeight();
    const bool slim = narrowed || width < SLIM_WIDTH;
    TextList text;

    if (!mFilter.get())
    {
        if (LLView* found = getParent()->findChild<LLView>("kv_filter")) { mFilter = found->getHandle(); }
    }
    LLLineEditor* filter = static_cast<LLLineEditor*>(mFilter.get());
    if (filter) { filter->setVisible(!slim); }
    std::string wanted = filter && !slim ? filter->getText() : std::string();
    LLStringUtil::toLower(wanted);

    box(LLRect(width - 1, height, width, 0), kvpalette::veil(0.12f));

    auto button = [&](const LLRect& rc, const std::string& label, bool lit, const std::string& tip, std::function<void()> press)
    {
        chip(text, rc, label, accent, lit, over(rc));
        mHits.push_back({ rc, press, tip });
    };

    // top: what the list shows, and its width
    LLView* collapse = im->mExpandCollapseBtn;
    auto narrow = [collapse]() { if (LLUICtrl* ctrl = dynamic_cast<LLUICtrl*>(collapse)) { ctrl->onCommit(); } };
    if (slim)
    {
        button(LLRect(6, height - 4, width - 6, height - 26), ">>", false, kvtr("Widen this list"), narrow);
    }
    else
    {
        const S32 half = (width - 12 - 30) / 2;
        button(LLRect(6, height - 4, 6 + half, height - 26), kvtr("ACTIVE"), !im->kvLogShown(), std::string(),
               [im]() { im->kvShowLog(false); });
        button(LLRect(6 + half, height - 4, 6 + half * 2, height - 26), kvtr("LOG"), im->kvLogShown(),
               kvtr("Conversation log and saved history"), [im]() { im->kvShowLog(true); });
        button(LLRect(width - 32, height - 4, width - 6, height - 26), "<<", false, kvtr("Narrow this list"), narrow);
    }

    if (im->kvLogShown())
    {
        flushText(text);
        drawLog(im, width, height, slim, wanted);
        LLView::draw();
        return;
    }

    // what there is, sorted into its parts
    struct Entry { LLUUID id; LLConversationItem* item; std::string name; F64 time; S32 section; };
    std::vector<Entry> entries;
    for (const auto& pair : im->mConversationsItems)
    {
        LLConversationItem* item = dynamic_cast<LLConversationItem*>(pair.second.get());
        if (!item) { continue; }
        Entry entry;
        entry.id = pair.first;
        entry.item = item;
        entry.name = item->getDisplayName();
        entry.time = 0.0;
        item->getTime(entry.time);
        const S32 type = item->getType();
        entry.section = isPinned(entry.id) && entry.id.notNull() ? 0
            : (entry.id.isNull() ? 1 : (type == LLConversationItem::CONV_SESSION_1_ON_1 ? 3 : 2));
        if (!wanted.empty())
        {
            std::string name = entry.name;
            LLStringUtil::toLower(name);
            if (name.find(wanted) == std::string::npos) { continue; }
        }
        entries.push_back(entry);
    }
    const bool by_name = im->mConversationViewModel.getSorter().getSortOrderSessions() == LLConversationFilter::SO_NAME;
    std::stable_sort(entries.begin(), entries.end(), [by_name](const Entry& a, const Entry& b)
    {
        if (a.section != b.section) { return a.section < b.section; }
        if (by_name) { return LLStringUtil::compareInsensitive(a.name, b.name) < 0; }
        return a.time > b.time;
    });

    const S32 list_top = height - (slim ? 30 : 56);
    const S32 list_bottom = slim ? 84 : 32;
    mScrollMax = std::max(0, mContent - (list_top - list_bottom));
    mScroll = std::clamp(mScroll, 0, mScrollMax);
    const LLUUID selected = im->getSelectedSession();
    // names, and who said what, stay out of the list while names are hidden
    const bool names_hidden = gKRlv.isRestricted("shownames");

    S32 y = list_top + mScroll;
    S32 section = -1;
    flushText(text);
    {
        LLLocalClipRect clip(LLRect(0, list_top, width - 1, list_bottom));
        for (const Entry& entry : entries)
        {
            if (!slim && entry.section != section)
            {
                section = entry.section;
                static const char* const kTitles[4] = { KVTR_NOOP("PINNED"), KVTR_NOOP("HERE"), KVTR_NOOP("GROUPS AND CONFERENCES"),
                                                    KVTR_NOOP("PEOPLE") };
                addText(text, kvtr(kTitles[section]), bold, 8, y - SECTION_H / 2 - 2, kMute, DXFont::LEFT, DXFont::VCENTER);
                y -= SECTION_H;
            }
            const LLRect rc(0, y, width - 1, y - ROW_H);
            y -= ROW_H;
            mOrder.push_back(entry.id);
            if (rc.mBottom > list_top || rc.mTop < list_bottom) { continue; }
            mRows.push_back({ LLRect(rc.mLeft, std::min(rc.mTop, list_top), rc.mRight, std::max(rc.mBottom, list_bottom)), entry.id });

            const S32 type = entry.item->getType();
            LLIMModel::LLIMSession* session = entry.id.notNull() ? LLIMModel::instance().findIMSession(entry.id) : nullptr;
            LLFloaterIMSessionTab* floater = LLFloaterIMSessionTab::findConversation(entry.id);
            const S32 unread = session ? std::max(0, session->mParticipantUnreadMessageCount)
                                       : (entry.id.isNull() && floater ? floater->mKvUnread : 0);
            auto widget = im->mConversationsWidgets.find(entry.id);
            const bool marked = widget != im->mConversationsWidgets.end() && widget->second->isSelected()
                && im->mConversationsRoot->getSelectedCount() > 1;
            const bool current = entry.id == selected;
            const bool hovered = over(rc);

            if (current || marked)
            {
                box(rc, withAlpha(accent, 0.16f));
                box(LLRect(rc.mLeft, rc.mTop, rc.mLeft + 2, rc.mBottom), accent);
            }
            else if (hovered) { box(rc, kvpalette::veil(0.04f)); }

            const F32 cx = slim ? (F32)width / 2.f : 20.f;
            const F32 cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
            disc(text, cx, cy, 13.f, entry.id, entry.name);
            if (type == LLConversationItem::CONV_SESSION_1_ON_1 && session)
            {
                // only friends tell us whether they are here
                const LLUUID other = session->mOtherParticipantID;
                if (LLAvatarTracker::instance().isBuddy(other))
                {
                    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                    fillCircle(cx + 9.f, cy - 9.f, 5.f, kBg, 14);
                    fillCircle(cx + 9.f, cy - 9.f, 3.5f, LLAvatarTracker::instance().isBuddyOnline(other) ? kLive : kMute, 14);
                }
            }

            // what was last said, or what is half written
            std::string under;
            LLColor4 under_colour = kMute;
            bool mentioned = !session && floater && floater->mKvMentioned;
            if (session)
            {
                // [S24] scan the unread rows only when they change, not every frame
                if (unread > 0)
                {
                    if (session->mKvMentionUnread != unread || session->mKvMentionSize != session->mMsgs.size())
                    {
                        session->mKvMentionUnread = unread;
                        session->mKvMentionSize = session->mMsgs.size();
                        session->mKvMentioned = false;
                        const std::string mention = gAgentID.asString() + "/mention";
                        S32 left = unread;
                        for (const LLSD& message : session->mMsgs)
                        {
                            if (left-- <= 0) { break; }
                            if (message["message"].asString().find(mention) != std::string::npos)
                            {
                                session->mKvMentioned = true;
                                break;
                            }
                        }
                    }
                    mentioned = session->mKvMentioned;
                }
                if (!names_hidden && !session->mMsgs.empty())
                {
                    const LLSD& last = session->mMsgs.front();
                    under = oneLine(last["message"].asString());
                    if (type != LLConversationItem::CONV_SESSION_1_ON_1) { under = last["from"].asString() + ": " + under; }
                }
            }
            else if (entry.id.isNull() && !names_hidden && !gKRlv.isRestricted("shownearby"))
            {
                const S32 here = std::max(0, (S32)entry.item->getChildrenCount() - 1);
                under = here == 1 ? kvtr("1 person nearby") : kvtrf("[COUNT] people nearby", { { "[COUNT]", llformat("%d", here) } });
            }
            if (floater && !current && floater->mInputEditor)
            {
                const std::string draft = floater->mInputEditor->getText();
                if (!draft.empty())
                {
                    under = kvtr("Draft:") + " " + oneLine(draft);
                    under_colour = kAmber;
                }
            }

            S32 right = width - 8;
            if (unread > 0)
            {
                const std::string count = (mentioned ? "@" : "") + (unread > 99 ? std::string("99+") : llformat("%d", unread));
                const S32 w = std::max(16, (S32)bold->getWidth(count) + 8);
                const LLRect badge = slim ? LLRect(width - w - 3, rc.mTop - 1, width - 3, rc.mTop - 15)
                                          : LLRect(right - w, (S32)cy + 8, right, (S32)cy - 8);
                box(badge, mentioned ? kAmber : accent);
                addText(text, count, bold, (badge.mLeft + badge.mRight) / 2, (badge.mTop + badge.mBottom) / 2, kInk,
                        DXFont::HCENTER, DXFont::VCENTER);
                right -= w + 4;
            }
            LLRect pin;
            if (!slim)
            {
                if (session && session->mVoiceChannel && session->mVoiceChannel->isActive())
                {
                    static const S32 kBars[3] = { 5, 11, 8 };
                    for (S32 i = 0; i < 3; ++i)
                    {
                        box(LLRect(right - 11 + i * 4, (S32)cy - 6 + kBars[i], right - 9 + i * 4, (S32)cy - 6), kLive);
                    }
                    right -= 16;
                }
                if (floater && !floater->getHost())
                {
                    addText(text, kvtr("OWN WINDOW"), sm, right, (S32)cy - 7, kMute, DXFont::RIGHT, DXFont::VCENTER);
                    right -= sm->getWidth(kvtr("OWN WINDOW")) + 4;
                }
                if (entry.id.notNull() && hovered)
                {
                    // as wide as the word needs in this language
                    const S32 w = std::max(38, (S32)sm->getWidth(isPinned(entry.id) ? kvtr("UNPIN") : kvtr("PIN")) + 10);
                    pin = LLRect(right - w, (S32)cy + 15, right, (S32)cy + 1);
                    right -= w + 4;
                }
                addText(text, fitText(bold, entry.name, right - 40), bold, 39, (S32)cy + 7, kText, DXFont::LEFT, DXFont::VCENTER);
                addText(text, fitText(sm, under, right - 40), sm, 39, (S32)cy - 7, under_colour, DXFont::LEFT, DXFont::VCENTER);
            }
            const LLUUID id = entry.id;
            if (pin.getWidth() > 0)
            {
                chip(text, pin, isPinned(id) ? kvtr("UNPIN") : kvtr("PIN"), accent, false, over(pin));
                mHits.push_back({ pin, [id]() { togglePinned(id); }, kvtr("Keep this conversation at the top of the list") });
            }
            if (slim) { mHits.push_back({ rc, nullptr, entry.name }); }
        }
        flushText(text);
    }
    mContent = list_top + mScroll - y;

    // foot: start one, talk, and the sort, preference and translation menu
    box(LLRect(0, list_bottom, width - 1, list_bottom - 1), kvpalette::veil(0.12f));
    auto add = [im]() { im->onAddButtonClicked(); };
    const S32 menu_left = slim ? 6 : std::max(6, width - 36);
    auto menu = [this, im, menu_left]() { popMenu(this, im->getChildView("sort_btn"), menu_left, 30, true); };
    const bool talking = im->mSpeakBtn && im->mSpeakBtn->getToggleState();
    if (slim)
    {
        button(LLRect(6, 78, width - 6, 56), "+", false, kvtr("Start a conversation"), add);
        mSpeakRect = LLRect(6, 52, width - 6, 30);
        button(LLRect(6, 26, width - 6, 4), "...", false, kvtr("Sort, preferences, log and translation"), menu);
    }
    else
    {
        button(LLRect(6, 27, 32, 5), "+", false, kvtr("Start a conversation"), add);
        mSpeakRect = LLRect(36, 27, width - 40, 5);
        button(LLRect(width - 36, 27, width - 6, 5), "...", false, kvtr("Sort, preferences, log and translation"), menu);
    }
    chip(text, mSpeakRect, slim ? kvtr("TALK") : kvtr("HOLD TO SPEAK"), mSpeaking || talking ? kLive : accent, mSpeaking || talking,
         over(mSpeakRect), im->mSpeakBtn && im->mSpeakBtn->getEnabled());
    mHits.push_back({ mSpeakRect, nullptr, kvtr("Speak with your microphone") });

    flushText(text);
    LLView::draw();
}

bool KVChatRail::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (childrenHandleMouseDown(x, y, mask)) { return true; }
    LLFloaterIMContainer* im = container();
    if (!im) { return false; }

    if (mSpeakRect.pointInRect(x, y))
    {
        if (im->mSpeakBtn && im->mSpeakBtn->getEnabled())
        {
            mSpeaking = true;
            gFocusMgr.setMouseCapture(this);
            im->onSpeakButtonPressed();
        }
        return true;
    }
    // the pin button first, then the row under it
    for (auto it = mHits.rbegin(); it != mHits.rend(); ++it)
    {
        if (it->press && it->rect.pointInRect(x, y))
        {
            const std::function<void()> press = it->press;
            press();
            return true;
        }
    }
    for (const auto& row : mLogRows)
    {
        if (row.first.pointInRect(x, y) && row.second < mLog.size())
        {
            if (KVChatLog* log = im->findChild<KVChatLog>("kv_log_view")) { log->show(mLog[row.second]); }
            return true;
        }
    }
    if (const Row* row = rowAt(x, y))
    {
        const LLUUID id = row->id;
        auto widget = im->mConversationsWidgets.find(id);
        if ((mask & MASK_CONTROL) && widget != im->mConversationsWidgets.end())
        {
            // several at once, to close them together from the right-click menu
            im->mConversationsRoot->changeSelection(widget->second, !widget->second->isSelected());
        }
        else
        {
            im->selectConversationPair(id, true, true, true);
            LLFloaterIMSessionTab* floater = LLFloaterIMSessionTab::findConversation(id);
            if (floater && !floater->getHost())
            {
                if (floater->isHostedElsewhere()) { LLFloaterPopoutManager::raiseFloater(floater); }
                else { floater->setVisible(true); floater->setFrontmost(true); }
            }
        }
        return true;
    }
    return false;
}

bool KVChatRail::handleMouseUp(S32 x, S32 y, MASK mask)
{
    if (mSpeaking)
    {
        mSpeaking = false;
        gFocusMgr.setMouseCapture(nullptr);
        if (LLFloaterIMContainer* im = container()) { im->onSpeakButtonReleased(); }
        return true;
    }
    return KVChatView::handleMouseUp(x, y, mask);
}

bool KVChatRail::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    if (childrenHandleRightMouseDown(x, y, mask)) { return true; }
    LLFloaterIMContainer* im = container();
    for (const auto& log_row : mLogRows)
    {
        if (log_row.first.pointInRect(x, y) && log_row.second < mLog.size())
        {
            kvLogMenu(mLog[log_row.second], this, x, y);
            return true;
        }
    }
    const Row* row = rowAt(x, y);
    if (!im || !row) { return false; }
    im->kvShowMenu(row->id, this, x, y);
    return true;
}

bool KVChatRail::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    LLFloaterIMContainer* im = container();
    S32& scroll = im && im->kvLogShown() ? mLogScroll : mScroll;
    const S32 limit = &scroll == &mLogScroll ? mLogScrollMax : mScrollMax;
    scroll = std::clamp(scroll + clicks * ROW_H, 0, limit);
    return true;
}

bool KVChatRail::handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                                   EAcceptance* accept, std::string& tooltip_msg)
{
    // giving something to someone by dropping it on their row
    LLFloaterIMContainer* im = container();
    const Row* row = rowAt(x, y);
    *accept = ACCEPT_NO;
    if (im && row)
    {
        auto found = im->mConversationsItems.find(row->id);
        if (found != im->mConversationsItems.end())
        {
            if (LLConversationItem* item = dynamic_cast<LLConversationItem*>(found->second.get()))
            {
                if (item->dragOrDrop(mask, drop, cargo_type, cargo_data, tooltip_msg)) { *accept = ACCEPT_YES_MULTI; }
            }
        }
    }
    return true;
}

//
// the top of a conversation
//

LLFloaterIMSessionTab* KVChatHead::tab()
{
    for (LLView* view = getParent(); view; view = view->getParent())
    {
        if (LLFloaterIMSessionTab* found = dynamic_cast<LLFloaterIMSessionTab*>(view)) { return found; }
    }
    return nullptr;
}

void KVChatHead::draw()
{
    mHits.clear();
    LLFloaterIMSessionTab* floater = tab();
    if (!floater) { return; }

    const LLColor4 accent = accentColor(this);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 width = getRect().getWidth(), height = getRect().getHeight();
    TextList text;

    const LLUUID id = floater->getKey().asUUID();
    LLIMModel::LLIMSession* session = id.notNull() ? LLIMModel::instance().findIMSession(id) : nullptr;
    std::string name = id.isNull() ? floater->getTitle() : LLIMModel::instance().getName(id);
    if (name.empty()) { name = floater->getTitle(); }
    std::string under = kvtr("Everyone within chat range");
    if (session)
    {
        if (session->isP2PSessionType())
        {
            const LLUUID other = session->mOtherParticipantID;
            under = !LLAvatarTracker::instance().isBuddy(other) ? kvtr("Private conversation")
                : (LLAvatarTracker::instance().isBuddyOnline(other) ? kvtr("Online") : kvtr("Offline"));
        }
        else
        {
            under = session->isGroupSessionType() ? kvtr("Group conversation") : kvtr("Conference");
        }
        if (session->mVoiceChannel && session->mVoiceChannel->isActive()) { under += "  -  " + kvtr("voice on"); }
    }

    disc(text, 18.f, (F32)height - 16.f, 12.f, id, name);
    box(LLRect(0, 1, width, 0), kvpalette::veil(0.12f));

    // the actions, from the right, wrapping up beside the name when the window is narrow;
    // each reads and presses the classic button it stands for
    S32 right = width - 4;
    S32 row_bottom = 4;
    S32 name_room = width - 4;
    auto action = [&](const std::string& label, const std::string& tip, bool lit, bool enabled, std::function<void()> press)
    {
        const S32 w = std::max(22, (S32)sm->getWidth(label) + 10);
        if (right - w < 2 && row_bottom == 4)
        {
            row_bottom = height - 24;
            right = width - 4;
        }
        const LLRect rc(right - w, row_bottom + 18, right, row_bottom);
        right -= w + 2;
        if (row_bottom != 4) { name_room = rc.mLeft - 4; }
        chip(text, rc, label, accent, lit, over(rc), enabled);
        if (enabled) { mHits.push_back({ rc, press, tip }); }
    };
    // [S24] no name search per frame: the layout alone creates these, with the conversation, so a miss is final
    if (!mClassicSought)
    {
        static const char* const kNames[CLASSIC_COUNT] = { "close_btn", "tear_off_btn", "view_options_btn", "gear_btn", "add_btn",
                                                          "voice_call_btn" };
        for (S32 i = 0; i < CLASSIC_COUNT; ++i)
        {
            if (LLButton* found = floater->findChild<LLButton>(kNames[i])) { mClassic[i] = found->getHandle(); }
        }
        mClassicSought = true;
    }
    auto classic = [this](EClassic which) { return static_cast<LLButton*>(mClassic[which].get()); };
    auto commit = [](LLButton* target)
    {
        const LLHandle<LLView> handle = target->getHandle();
        return [handle]() { if (LLUICtrl* ctrl = static_cast<LLUICtrl*>(handle.get())) { ctrl->onCommit(); } };
    };

    LLButton* close = classic(CLASSIC_CLOSE);
    if (close && close->getVisible()) { action("X", kvtr("End this conversation"), false, true, commit(close)); }
    if (LLButton* tear = classic(CLASSIC_TEAR_OFF))
    {
        action(floater->getHost() ? kvtr("OWN WINDOW") : kvtr("PUT BACK"), tear->getToolTip(), false, true, commit(tear));
    }
    const bool one_to_one = floater->isP2PSessionType();
    action(one_to_one ? kvtr("CARD") : kvtr("PEOPLE"), one_to_one ? kvtr("Show or hide the person's card") : kvtr("Show or hide the people in this conversation"),
           floater->mIsParticipantListExpanded, true, [floater]() { floater->kvTogglePeople(); });
    const bool direct = floater->isP2PSessionType() && session;
    const LLUUID other = direct ? session->mOtherParticipantID : LLUUID::null;
    const bool hosted = floater->getHost() != nullptr;
    action(kvtr("HISTORY"), kvtr("Saved history of this conversation"), false, true, [id, direct, other, hosted]()
    {
        // inside the main window it opens in place; a conversation in its own window gets the history window
        if (hosted && kvOpenHistory(id, other)) { return; }

        // one-to-one history is found by the person, the others by the conversation
        if (direct) { LLAvatarActions::viewChatHistory(other); }
        else { LLFloaterReg::showInstance("preview_conversation", LLSD(id), true); }
    });
    action(kvtr("FIND"), kvtr("Find in this conversation"), floater->kvFindShown(), true, [floater]() { floater->kvToggleFind(); });
    if (LLButton* view = classic(CLASSIC_VIEW_OPTIONS))
    {
        const S32 at = right;
        action(kvtr("VIEW"), kvtr("How messages are shown"), false, true,
               [this, floater, view, at]() { popMenu(this, view, std::max(0, at - 60), 4); });
    }
    // the classic gear is hidden inside the main window, but the person is just as much there
    if (LLButton* gear = classic(CLASSIC_GEAR))
    {
        if (floater->isP2PSessionType())
        {
            const S32 at = right;
            action(kvtr("PERSON"), kvtr("Actions on this person"), false, true,
                   [this, gear, at]() { popMenu(this, gear, std::max(0, at - 60), 4); });
        }
    }
    LLButton* add = classic(CLASSIC_ADD);
    if (add && add->getVisible() && add->getEnabled()) { action(kvtr("ADD"), kvtr("Add someone to this conversation"), false, true, commit(add)); }
    if (LLButton* call = classic(CLASSIC_CALL))
    {
        if (call->getVisible())
        {
            action(floater->mVoiceButtonHangUpMode ? kvtr("HANG UP") : kvtr("CALL"), call->getToolTip(), floater->mVoiceButtonHangUpMode,
                   call->getEnabled(), commit(call));
        }
    }

    addText(text, fitText(bold, name, name_room - 36), bold, 36, height - 10, kText, DXFont::LEFT, DXFont::VCENTER);
    addText(text, fitText(sm, under, name_room - 36), sm, 36, height - 24, kMute, DXFont::LEFT, DXFont::VCENTER);

    flushText(text);
    LLView::draw();
}

//
// beside the typing box
//

void KVChatBar::draw()
{
    mHits.clear();
    fillParent();
    const LLColor4 accent = accentColor(this);
    const S32 width = getRect().getWidth();
    TextList text;

    if (getName() == "say_bar")
    {
        static const char* const kLabels[3] = { KVTR_NOOP("WHISPER"), KVTR_NOOP("SAY"), KVTR_NOOP("SHOUT") };
        static const EChatType kTypes[3] = { CHAT_TYPE_WHISPER, CHAT_TYPE_NORMAL, CHAT_TYPE_SHOUT };
        static const char* const kTips[3] = { KVTR_NOOP("Enter whispers (also Shift+Enter)"), KVTR_NOOP("Enter says"),
                                              KVTR_NOOP("Enter shouts (also Ctrl+Enter)") };
        // each as wide as its word needs, the spare shared out
        DXFont* font = DXFont::getFontSansSerifSmall();
        S32 words[3];
        S32 total = 0;
        for (S32 i = 0; i < 3; ++i)
        {
            words[i] = (S32)font->getWidth(kvtr(kLabels[i]));
            total += words[i];
        }
        const S32 spare = std::max(0, width - 4 - total) / 3;
        S32 x = 2;
        for (S32 i = 0; i < 3; ++i)
        {
            const LLRect rc(x, 26, x + words[i] + spare, 4);
            x = rc.mRight;
            const EChatType type = kTypes[i];
            const bool lit = sSayMode == type;
            // shouting by mistake is worth noticing
            chip(text, rc, kvtr(kLabels[i]), lit && type == CHAT_TYPE_SHOUT ? kAmber : accent, lit, over(rc));
            mHits.push_back({ rc, [type]() { sSayMode = type; }, kvtr(kTips[i]) });
        }
    }
    else
    {
        const bool translating = gSavedSettings.getBOOL("TranslateChat");
        const LLRect translate(2, 26, width - 54, 4);
        chip(text, translate, translating ? kvtr("TRANSLATE: ON") : kvtr("TRANSLATE"), accent, translating, over(translate));
        mHits.push_back({ translate, []()
        {
            if (LLTranslate::isTranslationConfigured())
            {
                gSavedSettings.setBOOL("TranslateChat", !gSavedSettings.getBOOL("TranslateChat"));
            }
            else
            {
                LLFloaterReg::showInstance("prefs_translation");
            }
        }, kvtr("Translate incoming chat") });

        const LLRect send(width - 50, 26, width - 2, 4);
        chip(text, send, kvtr("SEND"), accent, true, over(send));
        LLView* start = getParent();
        mHits.push_back({ send, [start]()
        {
            for (LLView* view = start; view; view = view->getParent())
            {
                if (LLFloaterIMSessionTab* floater = dynamic_cast<LLFloaterIMSessionTab*>(view))
                {
                    floater->kvSend();
                    return;
                }
            }
        }, std::string() });
    }

    flushText(text);
    LLView::draw();
}

void KVChatBack::draw()
{
    LLFloater* floater = nullptr;
    for (LLView* view = getParent(); view && !floater; view = view->getParent())
    {
        floater = dynamic_cast<LLFloater*>(view);
    }
    if (floater && !floater->getHost())
    {
        LLColor4 accent, accent2;
        themeColors(kvui::windowTheme(this), accent, accent2);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        softBackdrop(getLocalRect(), kBg, accent, accent2);
        if (getName() == "complete_back") { edge(getLocalRect(), withAlpha(accent, 0.8f)); }
        // quick chat has no title bar: give it something to take hold of
        if (getName() == "quick_back")
        {
            const LLRect all = getLocalRect();
            const LLRect bar(0, all.mTop, all.mRight, all.mTop - 18);
            box(bar, withAlpha(accent, 0.22f));
            box(LLRect(0, bar.mBottom + 1, bar.mRight, bar.mBottom), withAlpha(accent, 0.8f));
            edge(all, withAlpha(accent, 0.5f));
            for (S32 row = 0; row < 2; ++row)
            {
                for (S32 dot = 0; dot < 9; ++dot)
                {
                    const S32 x = bar.mRight / 2 - 26 + dot * 6;
                    const S32 y = bar.mTop - 6 - row * 5;
                    box(LLRect(x, y, x + 2, y - 2), withAlpha(kText, 0.65f));
                }
            }
            TextList text;
            addText(text, kvui::headTitle("S24 " + kvtr("QUICK CHAT")), DXFont::getFontSansSerifSmallBold(), 8, bar.mTop - 9, kText, DXFont::LEFT,
                    DXFont::VCENTER);
            addText(text, kvtr("Esc closes"), DXFont::getFontSansSerifSmall(), bar.mRight - 8, bar.mTop - 9, kDim, DXFont::RIGHT,
                    DXFont::VCENTER);
            flushText(text);
        }
    }
    LLView::draw();
}

LLColor4 KVEmojiGround::accent(const LLView* view)
{
    return accentColor(view);
}

// sits under everything below the title bar; the group strip is 25 high at the top, the preview line at the bottom
void KVEmojiGround::draw()
{
    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    const LLRect rect = getLocalRect();
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
    softBackdrop(rect, kBg, accent, accent2);
    box(LLRect(0, rect.mTop - 25, rect.mRight, rect.mTop - 26), withAlpha(accent, 0.35f));
    box(LLRect(4, 44, rect.mRight - 4, 4), kvpalette::veil(0.035f));
    edge(LLRect(4, 44, rect.mRight - 4, 4), kvpalette::veil(0.12f));
    LLView::draw();
}

void KVChatRail::drawLog(LLFloaterIMContainer* im, S32 width, S32 height, bool slim, const std::string& wanted)
{
    const LLColor4 accent = accentColor(this);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    TextList text;

    if (mLog.empty() || mLogAge.getElapsedTimeF32() > 1.f)
    {
        mLog = kvLogEntries();
        mLogAge.reset();
    }
    // [S24] no name search per frame: refreshed only if it dies; the layout alone creates it, so a miss is final
    if (!mLogView.get() && !mNoLogView)
    {
        if (LLView* found = im->findChild<KVChatLog>("kv_log_view")) { mLogView = found->getHandle(); }
        else { mNoLogView = true; }
    }
    const KVChatLog* log = static_cast<KVChatLog*>(mLogView.get());
    const std::string shown = log ? log->currentKey() : std::string();

    const S32 list_top = height - (slim ? 30 : 56);
    const S32 list_bottom = slim ? 32 : 56;
    mLogScrollMax = std::max(0, mLogContent - (list_top - list_bottom));
    mLogScroll = std::clamp(mLogScroll, 0, mLogScrollMax);
    S32 y = list_top + mLogScroll;
    {
        LLLocalClipRect clip(LLRect(0, list_top, width - 1, list_bottom));
        for (size_t i = 0; i < mLog.size(); ++i)
        {
            const KVLogEntry& entry = mLog[i];
            if (!wanted.empty())
            {
                std::string name = entry.name;
                LLStringUtil::toLower(name);
                if (name.find(wanted) == std::string::npos) { continue; }
            }
            const LLRect rc(0, y, width - 1, y - ROW_H);
            y -= ROW_H;
            if (rc.mBottom > list_top || rc.mTop < list_bottom) { continue; }
            const LLRect hit(rc.mLeft, std::min(rc.mTop, list_top), rc.mRight, std::max(rc.mBottom, list_bottom));
            mLogRows.push_back({ hit, i });

            if (entry.key() == shown)
            {
                box(rc, withAlpha(accent, 0.16f));
                box(LLRect(rc.mLeft, rc.mTop, rc.mLeft + 2, rc.mBottom), accent);
            }
            else if (over(hit)) { box(rc, kvpalette::veil(0.04f)); }

            const F32 cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
            disc(text, slim ? (F32)width / 2.f : 20.f, cy, 13.f, entry.session_id, entry.name);
            if (slim)
            {
                mHits.push_back({ hit, nullptr, entry.name });
                continue;
            }
            std::string under = entry.when.empty() ? entry.kind : entry.when + "  -  " + entry.kind;
            if (entry.offline) { under += "  -  " + kvtr("offline message"); }
            addText(text, fitText(bold, entry.name, width - 46), bold, 39, (S32)cy + 7, kText, DXFont::LEFT, DXFont::VCENTER);
            addText(text, fitText(sm, under, width - 46), sm, 39, (S32)cy - 7, entry.offline ? kAmber : kMute,
                    DXFont::LEFT, DXFont::VCENTER);
        }
        flushText(text);
    }
    mLogContent = list_top + mLogScroll - y;

    // foot: the order, and the log's own window
    box(LLRect(0, list_bottom, width - 1, list_bottom - 1), kvpalette::veil(0.12f));
    const bool by_name = gSavedSettings.getU32("CallLogSortOrder") == 0;
    auto button = [&](const LLRect& rc, const std::string& label, const std::string& tip, std::function<void()> press)
    {
        chip(text, rc, label, accent, false, over(rc));
        mHits.push_back({ rc, press, tip });
    };
    auto sort = [this, by_name]()
    {
        gSavedSettings.setU32("CallLogSortOrder", by_name ? 1 : 0);
        mLog.clear();
    };
    if (slim)
    {
        button(LLRect(6, 26, width - 6, 4), "...", kvtr("Change the order"), sort);
    }
    else
    {
        button(LLRect(6, 27, width / 2 - 2, 5), by_name ? kvtr("SORT: NAME") : kvtr("SORT: DATE"), kvtr("Change the order"), sort);
        button(LLRect(width / 2 + 2, 27, width - 6, 5), kvtr("LOG WINDOW"), kvtr("The conversation log in its own window"),
               []() { LLFloaterReg::toggleInstanceOrBringToFront("conversation"); });
        auto toggle = [&](const LLRect& rc, const std::string& label, const char* setting, const std::string& tip)
        {
            chip(text, rc, label, accent, gSavedSettings.getBOOL(setting), over(rc));
            mHits.push_back({ rc, [this, setting]()
            {
                gSavedSettings.setBOOL(setting, !gSavedSettings.getBOOL(setting));
                mLog.clear();
            }, tip });
        };
        toggle(LLRect(6, 51, width / 2 - 2, 29), kvtr("FRIENDS TOP"), "SortFriendsFirst", kvtr("Friends listed before others"));
        toggle(LLRect(width / 2 + 2, 51, width - 6, 29), kvtr("BLOCKED"), "ShowBlockedConvHistory", kvtr("Show people you have blocked"));
    }
    flushText(text);
}
