/**
 * @file kvchatlog.cpp
 * @brief S24 Conversations: the conversation log and saved history inside the window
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
#include "kvpalette.h"
#include "kvlang.h"

#include "kvchatlog.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "llavataractions.h"
#include "llavatarnamecache.h"
#include "llchathistory.h"
#include "llchatservicehistory.h"
#include "llconversationlog.h"
#include "llconversationloglist.h"
#include "llfile.h"
#include "llfloaterconversationpreview.h"
#include "llfloaterimcontainer.h"
#include "llfloaterreg.h"
#include "DXFont.h"
#include "lllogchat.h"
#include "llmutelist.h"
#include "llmenugl.h"
#include "lltoggleablemenu.h"
#include "llviewermenu.h"
#include "lltrans.h"
#include "lluictrlfactory.h"
#include "llviewercontrol.h"

#include <shellapi.h>

#include <algorithm>

static LLDefaultChildRegistry::Register<KVChatLog> r_log("kv_chat_log");

namespace
{
    using namespace kvui;

    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);

    LLHandle<LLView> sLogMenu;
    // the entry the open menu is about
    KVLogEntry sMenuEntry;

    LLFloaterIMContainer* imContainer()
    {
        return LLFloaterReg::findTypedInstance<LLFloaterIMContainer>("im_container");
    }

    // the transcript's file, or nothing when there is none
    std::string transcriptOf(const KVLogEntry& entry)
    {
        std::string file = entry.account;
        if (entry.session_id.isNull() && entry.participant_id.isNull())
        {
            file = "chat";
        }
        else if (const LLConversation* conv = LLConversationLog::instance().getConversation(entry.session_id))
        {
            if (file.empty())
            {
                file = conv->getHistoryFileName();
                if (conv->getConversationType() == LLIMModel::LLIMSession::GROUP_SESSION
                    && !LLStringUtil::endsWith(file, GROUP_CHAT_SUFFIX))
                {
                    file += GROUP_CHAT_SUFFIX;
                }
            }
        }
        if (file.empty()) { return std::string(); }
        const std::string path = LLLogChat::makeLogFileName(file);
        return LLFile::isfile(path) ? path : std::string();
    }

    const LLConversation* conversationOf(const KVLogEntry& entry)
    {
        return entry.logged ? LLConversationLog::instance().getConversation(entry.session_id) : nullptr;
    }
}

std::vector<KVLogEntry> kvLogEntries()
{
    std::vector<KVLogEntry> entries;
    // the same two choices as the log's own window
    const bool show_blocked = gSavedSettings.getBOOL("ShowBlockedConvHistory");
    const bool friends_first = gSavedSettings.getBOOL("SortFriendsFirst");
    for (const LLConversation& conv : LLConversationLog::instance().getConversations())
    {
        if (!show_blocked && LLMuteList::getInstance()->isMuted(conv.getParticipantID())) { continue; }
        KVLogEntry entry;
        entry.session_id = conv.getSessionID();
        entry.participant_id = conv.getConversationType() == LLIMModel::LLIMSession::P2P_SESSION ? conv.getParticipantID() : LLUUID::null;
        entry.name = conv.getConversationName();
        entry.when = conv.getTimestamp();
        entry.time = conv.getTime().value();
        entry.kind = conv.getConversationType() == LLIMModel::LLIMSession::P2P_SESSION ? kvtr("IM")
            : (conv.getConversationType() == LLIMModel::LLIMSession::GROUP_SESSION ? kvtr("Group") : kvtr("Conference"));
        entry.logged = true;
        entry.offline = conv.hasOfflineMessages();
        entries.push_back(entry);
    }
    const bool by_name = gSavedSettings.getU32("CallLogSortOrder") == 0;
    std::stable_sort(entries.begin(), entries.end(), [by_name, friends_first](const KVLogEntry& a, const KVLogEntry& b)
    {
        if (friends_first)
        {
            const bool a_friend = a.participant_id.notNull() && LLAvatarActions::isFriend(a.participant_id);
            const bool b_friend = b.participant_id.notNull() && LLAvatarActions::isFriend(b.participant_id);
            if (a_friend != b_friend) { return a_friend; }
        }
        return by_name ? LLStringUtil::compareInsensitive(a.name, b.name) < 0 : a.time > b.time;
    });

    KVLogEntry nearby;
    nearby.name = LLTrans::getString("NearbyChatTitle");
    nearby.kind = kvtr("Local");
    entries.insert(entries.begin(), nearby);
    return entries;
}

void kvLogMenu(const KVLogEntry& entry, LLView* from, S32 x, S32 y)
{
    if (!entry.logged || !LLMenuGL::sMenuContainer) { return; }
    sMenuEntry = entry;

    // one registrar scope for the menu's life: it always acts on the entry last chosen
    LLUICtrl::CommitCallbackRegistry::ScopedRegistrar commit;
    LLUICtrl::EnableCallbackRegistry::ScopedRegistrar enable;
    commit.add("Calllog.Action", [](LLUICtrl*, const LLSD& command)
    {
        if (const LLConversation* conv = conversationOf(sMenuEntry))
        {
            // history opens in place rather than in its own window
            if (command.asString() == "chat_history")
            {
                if (LLFloaterIMContainer* im = imContainer())
                {
                    im->kvShowLog(true);
                    if (KVChatLog* log = im->findChild<KVChatLog>("kv_log_view")) { log->show(sMenuEntry); }
                }
            }
            else
            {
                LLConversationLogList::kvAct(*conv, command.asString());
            }
        }
    });
    enable.add("Calllog.Enable", [](LLUICtrl*, const LLSD& command)
    {
        const LLConversation* conv = conversationOf(sMenuEntry);
        return conv && LLConversationLogList::kvEnabled(*conv, command.asString());
    });
    enable.add("Calllog.Check", [](LLUICtrl*, const LLSD& command)
    {
        const LLConversation* conv = conversationOf(sMenuEntry);
        if (!conv) { return false; }
        if (conv->getConversationType() != LLIMModel::LLIMSession::P2P_SESSION) { return false; }
        const LLUUID id = conv->getParticipantID();
        const std::string what = command.asString();
        if (what == "is_blocked") { return LLAvatarActions::isBlocked(id); }
        if (what == "is_friend") { return LLAvatarActions::isFriend(id); }
        return what == "is_not_friend" && !LLAvatarActions::isFriend(id);
    });

    if (LLView* old = sLogMenu.get()) { old->die(); }
    LLToggleableMenu* menu = LLUICtrlFactory::getInstance()->createFromFile<LLToggleableMenu>(
        "menu_conversation_log_gear.xml", gMenuHolder, LLViewerMenuHolderGL::child_registry_t::instance());
    if (menu)
    {
        sLogMenu = menu->getHandle();
        menu->buildDrawLabels();
        menu->arrangeAndClear();
        menu->updateParent(LLMenuGL::sMenuContainer);
        LLMenuGL::showPopup(from, menu, x, y);
    }
}

bool kvOpenHistory(const LLUUID& session_id, const LLUUID& participant_id)
{
    LLFloaterIMContainer* im = imContainer();
    KVChatLog* log = im ? im->findChild<KVChatLog>("kv_log_view") : nullptr;
    if (!log) { return false; }

    const std::vector<KVLogEntry> entries = kvLogEntries();
    const KVLogEntry* found = nullptr;
    for (const KVLogEntry& entry : entries)
    {
        if (participant_id.notNull() ? entry.participant_id == participant_id : entry.session_id == session_id)
        {
            found = &entry;
            break;
        }
    }
    KVLogEntry direct;
    if (!found)
    {
        // a person with a transcript but no log entry
        if (participant_id.isNull() || !LLLogChat::isTranscriptExist(participant_id)) { return false; }
        LLAvatarName av_name;
        LLAvatarNameCache::get(participant_id, &av_name);
        direct.participant_id = participant_id;
        direct.name = av_name.getCompleteName();
        direct.account = av_name.getAccountName();
        direct.kind = kvtr("IM");
        found = &direct;
    }
    im->kvShowLog(true);
    log->show(*found);
    return true;
}

KVChatLog::~KVChatLog()
{
    // the history may already be gone with the window: just let the loader go
    mEngine.markDead();
}

LLFloaterConversationPreview* KVChatLog::engine() const
{
    return static_cast<LLFloaterConversationPreview*>(mEngine.get());
}

void KVChatLog::show(const KVLogEntry& entry)
{
    // already being read
    if (entry.key() == mKey && (mWaiting || mEngine.get())) { return; }

    close();
    mEntry = entry;
    mKey = entry.key();

    if (LLChatHistory* history = getParent() ? getParent()->findChild<LLChatHistory>("kv_log_history") : nullptr)
    {
        history->clear();
    }
    mWaiting = true;
    mWaited.reset();
    start();
}

void KVChatLog::start()
{
    LLChatHistory* history = getParent() ? getParent()->findChild<LLChatHistory>("kv_log_history") : nullptr;
    // asking while it is still held raises the "history is busy" notice
    if (!history || !LLLogChat::getInstance()->historyThreadsFinished(mEntry.session_id)) { return; }
    mWaiting = false;
    const KVLogEntry& entry = mEntry;

    // the history window's own loader, never shown
    LLSD key;
    key["kv_session"] = entry.session_id;
    if (!entry.account.empty())
    {
        key["participant_id"] = entry.participant_id;
        key["complete_name"] = entry.name;
        key["user_name"] = entry.account;
    }
    if (LLFloaterConversationPreview* loader = LLFloaterReg::getTypedInstance<LLFloaterConversationPreview>("preview_conversation", key))
    {
        mEngine = loader->getHandle();
        loader->kvBegin(history);
    }
}

void KVChatLog::refresh()
{
    // loading again picks up whatever was said since
    const std::vector<KVLogEntry> entries = kvLogEntries();
    for (const KVLogEntry& entry : entries)
    {
        if (entry.key() == mKey && !mKey.empty())
        {
            show(entry);
            return;
        }
    }
    show(entries.front());
}

void KVChatLog::close()
{
    mWaiting = false;
    if (LLFloaterConversationPreview* loader = engine())
    {
        mEngine.markDead();
        loader->kvEnd();
    }
}

void KVChatLog::draw()
{
    mHits.clear();
    fillParent();

    LLColor4 accent, accent2;
    themeColors(kvui::windowTheme(this), accent, accent2);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 width = getRect().getWidth(), height = getRect().getHeight();
    TextList text;

    if (mWaiting) { start(); }
    LLFloaterConversationPreview* loader = engine();
    if (loader) { loader->kvPump(); }
    const bool hidden = LLChatServiceHistory::historySuppressed();

    auto line = [](const LLRect& rc)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, kvpalette::veil(0.12f), true);
    };
    auto button = [&](const LLRect& rc, const std::string& label, bool enabled, const std::string& tip, std::function<void()> press)
    {
        const bool hov = enabled && over(rc);
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        if (!kvui::plate(rc, accent, true, hov, false, false, false))
        {
            dx_rect_2d(rc, hov ? withAlpha(accent, 0.18f) : LLColor4(0.f, 0.f, 0.f, 0.35f), true);
            dx_rect_2d(rc, hov ? withAlpha(accent, 0.9f) : kvpalette::veil(0.12f), false);
        }
        addText(text, label, sm, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2, enabled ? (hov ? kText : kDim) : kMute,
                DXFont::HCENTER, DXFont::VCENTER);
        if (enabled) { mHits.push_back({ rc, press, tip }); }
    };

    // head
    line(LLRect(0, height - 40, width, height - 41));
    S32 right = width - 6;
    const std::string path = transcriptOf(mEntry);
    button(LLRect(right - 70, height - 10, right, height - 30), kvtr("OPEN FILE"), !path.empty() && !hidden,
           kvtr("Open the saved transcript in your text editor"), [path]()
    {
        const llutf16string wide = utf8str_to_utf16str(path);
        ShellExecuteW(nullptr, L"open", reinterpret_cast<const wchar_t*>(wide.c_str()), nullptr, nullptr, SW_SHOWNORMAL);
    });
    right -= 74;
    const LLConversation* conv = conversationOf(mEntry);
    if (conv && LLConversationLogList::kvEnabled(*conv, "can_im"))
    {
        const KVLogEntry entry = mEntry;
        button(LLRect(right - 80, height - 10, right, height - 30), kvtr("REPLY (IM)"), true, kvtr("Open a conversation"), [entry]()
        {
            if (const LLConversation* chosen = conversationOf(entry))
            {
                // back to the open conversations first, so the new one can be seen
                if (LLFloaterIMContainer* im = imContainer()) { im->kvShowLog(false); }
                LLConversationLogList::kvAct(*chosen, "im");
            }
        });
        right -= 84;
    }
    addText(text, fitText(bold, mEntry.name, right - 12), bold, 8, height - 13, kText, DXFont::LEFT, DXFont::VCENTER);
    addText(text, kvtr("Saved history, read only"), sm, 8, height - 28, kMute, DXFont::LEFT, DXFont::VCENTER);

    // pager
    line(LLRect(0, 31, width, 30));
    const S32 pages = loader ? loader->kvPageCount() : 0;
    const S32 page = loader ? loader->kvPage() : 0;
    const LLHandle<LLFloater> handle = mEngine;
    auto go = [handle](S32 to)
    {
        return [handle, to]()
        {
            if (LLFloaterConversationPreview* preview = static_cast<LLFloaterConversationPreview*>(handle.get())) { preview->kvGoTo(to); }
        };
    };
    button(LLRect(6, 25, 76, 5), kvtr("< OLDER"), page > 0, std::string(), go(page - 1));
    button(LLRect(80, 25, 150, 5), kvtr("NEWER >"), page + 1 < pages, std::string(), go(page + 1));
    const std::string where = hidden ? std::string(kvtr("History is not available"))
        : (mWaiting ? std::string(mWaited.getElapsedTimeF32() > 3.f ? kvtr("Open in another history window: close that to read it here") : kvtr("Loading..."))
        : (loader && loader->kvLoading() ? std::string(kvtr("Loading..."))
        : (pages ? kvtrf("Page [PAGE] of [COUNT]", { { "[PAGE]", llformat("%d", page + 1) }, { "[COUNT]", llformat("%d", pages) } })
                 : kvtr("Nothing saved"))));
    addText(text, where, sm, 160, 15, kDim, DXFont::LEFT, DXFont::VCENTER);

    flushText(text);
    LLView::draw();
}
