/**
 * @file kvfloaterquickchat.cpp
 * @brief KV Quick Chat - Compact chat bar for immersive in-world chatting
 *
 * Copyright (c) 2025 Kirstenlee Cinquetti (Lee Quick)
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

#include "kvfloaterquickchat.h"
#include "kvchat.h"
#include "lllineeditor.h"
#include "llfocusmgr.h"
#include "llagent.h"
#include "llviewercontrol.h"
#include "llgesturemgr.h"
#include "llstring.h"
#include "llbutton.h"
#include "llemojihelper.h"
#include "lltoolbarview.h"
#include "llfloaterreg.h"
#include "llfloaterimnearbychat.h"
#include "llchat.h"
#include "krlvhandler.h" // KRLV_TOUCHPOINT: @version/@getblacklist's manual form from this chat bar too, see krlv/README.md
#include "krlvchat.h"    // KRLV_TOUCHPOINT: @sendchat/@emote/@redirchat/@rediremote/@sendchannel* gates, see krlv/README.md
#include "krlvsafeword.h" // KRLV safeword check on outgoing quick chat
#include "llnotificationsutil.h"

extern void send_chat_from_viewer(const std::string& utf8_out_text, EChatType type, S32 channel);

KVFloaterQuickChat::KVFloaterQuickChat(const LLSD& key)
:   LLDockableFloater(NULL, false, key),
    mInputEditor(NULL),
    mEmojiPickerBtn(NULL)
{
}

KVFloaterQuickChat::~KVFloaterQuickChat()
{
}

bool KVFloaterQuickChat::postBuild()
{
    if (!LLDockableFloater::postBuild() || !gToolBarView)
        return false;

    // Get the chat input field
    mInputEditor = getChild<LLLineEditor>("chat_box");

    if (mInputEditor)
    {
        mInputEditor->setKeystrokeCallback(&KVFloaterQuickChat::onInputEditorKeystroke, this);
        // [S24] as loudly as the buttons beside it say (the same choice as the conversations window)
        mInputEditor->setCommitCallback([this](LLUICtrl*, const LLSD&) { sendChat(kvchat::sayMode()); });
        mInputEditor->setCommitOnFocusLost(false);
        mInputEditor->setRevertOnEsc(false);
        mInputEditor->setIgnoreTab(true);
        mInputEditor->setPassDelete(true);
        mInputEditor->setReplaceNewlinesWithSpaces(false);
        mInputEditor->setEnableLineHistory(true);
    }

    // Get the emoji picker button
    mEmojiPickerBtn = getChild<LLButton>("emoji_picker_btn");
    if (mEmojiPickerBtn)
    {
        mEmojiPickerBtn->setClickedCallback(boost::bind(&KVFloaterQuickChat::onEmojiPickerClicked, this));
        mEmojiPickerBtn->setMouseDownCallback(boost::bind(&KVFloaterQuickChat::onEmojiPickerClicked, this));
    }

    // Lock the height - floater should only resize horizontally
    // Height: 8px top grab strip (no title bar, but see floater_kv_quick_chat.xml's comment -
    // this is a real drag-handle hit area, not decorative) + controls (23px) + 5px bottom padding
    setResizeLimits(kvchat::enabled() ? 380 : 200, quickHeight());  // min_width=200, min_height=36 (same as XML)

    // Prevent vertical resizing by making min and max height the same
    LLRect rect = getRect();
    rect.mTop = rect.mBottom + quickHeight();  // Force height to exactly quickHeight()
    setRect(rect);
    setCanResize(true);  // Allow horizontal resize only

    // Dock against whichever toolbar (left/right/bottom) currently hosts
    // the "kvquickchat" button, instead of floating freely on screen.
    dockToToolbarButton("kvquickchat");
    setDocked(true);

    return true;
}

void KVFloaterQuickChat::onOpen(const LLSD& key)
{
    LLFloater::onOpen(key);

    // Focus the chat input field when opened
    if (mInputEditor)
    {
        mInputEditor->setFocus(true);
        mInputEditor->selectAll();
    }
}

void KVFloaterQuickChat::setVisible(bool visible)
{
    LLDockableFloater::setVisible(visible);

    if (visible && mInputEditor)
    {
        // Focus the chat input when made visible
        mInputEditor->setFocus(true);
    }
}

void KVFloaterQuickChat::dockToToolbarButton(const std::string& toolbarButtonName)
{
    LLDockControl::DocAt dock_pos = getDockControlPos(toolbarButtonName);
    LLView* anchor_panel = gToolBarView->findChildView(toolbarButtonName);

    if (!anchor_panel)
    {
        // S24: anchor button not found (removed from all toolbars, or not yet placed) - undock
        // and recenter rather than silently leaving the floater wherever its last saved/docked
        // position happened to be. Docked position is normally recomputed live relative to the
        // anchor every time, so a stale saved rect from before undocking (or before the anchor
        // moved) could otherwise leave this floater sitting behind other chrome with no drag
        // handle reachable to pull it back out.
        setDocked(false);
        center();
        return;
    }

    // No dock tongue (arrow): keeps the flyout flush against the toolbar
    // instead of leaving a gap for the arrow to draw in.
    setUseTongue(false);
    setDockControl(new LLDockControl(anchor_panel, this, getDockTongue(dock_pos), dock_pos));
}

LLDockControl::DocAt KVFloaterQuickChat::getDockControlPos(const std::string& toolbarButtonName)
{
    LLCommandId command_id(toolbarButtonName);
    S32 toolbar_loc = gToolBarView->hasCommand(command_id);

    // Default (bottom toolbar, or button not yet placed on any toolbar):
    // dock above the button, pointing down at it.
    LLDockControl::DocAt doc_at = LLDockControl::TOP;

    switch (toolbar_loc)
    {
        case LLToolBarEnums::TOOLBAR_LEFT:
            doc_at = LLDockControl::RIGHT;
            break;

        case LLToolBarEnums::TOOLBAR_RIGHT:
            doc_at = LLDockControl::LEFT;
            break;
    }

    return doc_at;
}

void KVFloaterQuickChat::reshape(S32 width, S32 height, bool called_from_parent)
{
    // Always force height to fixed value - only allow horizontal resizing
    LLFloater::reshape(width, quickHeight(), called_from_parent);
}

bool KVFloaterQuickChat::handleKeyHere(KEY key, MASK mask)
{
    bool handled = false;

    if (KEY_RETURN == key)
    {
        if (mask == MASK_CONTROL)
        {
            // Ctrl+Enter = shout
            sendChat(CHAT_TYPE_SHOUT);
            handled = true;
        }
        else if (mask == MASK_NONE)
        {
            // Enter = normal chat (but let the line editor handle it via commit callback)
            handled = false; // Let line editor's commit callback handle it
        }
    }
    else if (KEY_ESCAPE == key && mask == MASK_NONE)
    {
        // ESC closes the floater
        closeFloater();
        handled = true;
    }

    if (!handled)
    {
        handled = LLFloater::handleKeyHere(key, mask);
    }

    return handled;
}

void KVFloaterQuickChat::sendChat(EChatType type)
{
    if (!mInputEditor)
        return;

    LLWString text = mInputEditor->getConvertedText();
    if (text.empty())
        return;

    // Check for channel number (e.g., /20 message)
    S32 channel = 0;
    LLWString out_text = text;

    // Strip channel number if present
    if (!text.empty() && text[0] == '/')
    {
        size_t pos = 1;
        while (pos < text.length() && isdigit(text[pos]))
        {
            pos++;
        }
        if (pos > 1 && (pos >= text.length() || isspace(text[pos])))
        {
            std::string channel_str = wstring_to_utf8str(text.substr(1, pos - 1));
            channel = atoi(channel_str.c_str());
            if (pos < text.length())
            {
                out_text = text.substr(pos + 1);
            }
            else
            {
                out_text.clear();
            }
        }
    }

    std::string utf8_text = wstring_to_utf8str(out_text);

    // KRLV safeword: checked on every outgoing line, quick chat included. The message
    // still goes out.
    if (KRlv::checkOutgoingSafeword(utf8_text))
    {
        LLNotificationsUtil::add("KRLVSafewordUsed");
    }

    // KRLV_TOUCHPOINT: @version/@getblacklist's bare "manual" form,
    // also invokable from this quick chat bar - same gate as
    // LLFloaterIMNearbyChat::sendChat() (this is a SEPARATE widget/send
    // path with its own sendChat(), so it needs its own copy of the
    // check). See krlv/README.md's "IM subsystem" section.
    bool krlvHandled = false;
    if (channel == 0)
    {
        std::string krlvReply;
        if (gKRlv.processSelfChatCommand(utf8_text, krlvReply))
        {
            krlvHandled = true;
            if (!krlvReply.empty())
            {
                LLFloaterIMNearbyChat* nearby_chat = LLFloaterReg::getTypedInstance<LLFloaterIMNearbyChat>("nearby_chat");
                if (nearby_chat)
                {
                    LLChat krlvChat;
                    krlvChat.mFromName = "KRLV";
                    krlvChat.mFromID = LLUUID::null;
                    krlvChat.mSourceType = CHAT_SOURCE_SYSTEM;
                    krlvChat.mText = krlvReply;
                    nearby_chat->addMessage(krlvChat, true, LLSD());
                }
            }
        }
    }

    std::string utf8_revised_text;

    if (!krlvHandled)
    {
        // Try to trigger a gesture if on channel 0
        if (channel == 0)
        {
            // Process gestures - returns true if gesture found
            if (!LLGestureMgr::instance().triggerAndReviseString(utf8_text, &utf8_revised_text))
            {
                utf8_revised_text = utf8_text;
            }
        }
        else
        {
            utf8_revised_text = utf8_text;
        }

        utf8_revised_text = utf8str_trim(utf8_revised_text);

        if (!utf8_revised_text.empty())
        {
            // KRLV_TOUCHPOINT: @sendchat/@emote/@redirchat/@rediremote
            // (channel 0) / @sendchannel/@sendchannel_sec/
            // @sendchannel_except (any other channel) - this widget
            // calls send_chat_from_viewer() directly, bypassing
            // LLFloaterIMNearbyChat::sendChatFromViewer()'s own gate
            // entirely (the same class of gap already found and fixed
            // for the self-chat manual commands), so it needs its own
            // copy here too. See krlv/README.md and krlvchat.cpp's file
            // header for the full filtering/redirect rule.
            bool krlvBlocked = false;
            if (channel == 0)
            {
                const bool isEmote = (utf8_revised_text.rfind("/me ", 0) == 0) || (utf8_revised_text.rfind("/me'", 0) == 0);

                std::vector<S32> redirectChannels;
                if (KRlv::getChatRedirectChannels(isEmote, redirectChannels))
                {
                    for (S32 redirectChannel : redirectChannels)
                    {
                        send_chat_from_viewer(utf8_revised_text, type, redirectChannel);
                    }
                    krlvBlocked = true;
                }
                else if (gKRlv.isRestricted("sendchat"))
                {
                    const bool isSlashMessage = !utf8_revised_text.empty() && utf8_revised_text[0] == '/';
                    if (!isSlashMessage || !KRlv::filterSendChatText(utf8_revised_text, isEmote))
                    {
                        krlvBlocked = true;
                    }
                }
            }
            else if (gKRlv.isRestrictedWithException("sendchannel", "sendchannel_exception", std::to_string(channel))
                     || KRlv::isChannelSendBlocked(channel))
            {
                krlvBlocked = true;
            }

            if (!krlvBlocked)
            {
                // KRLV_TOUCHPOINT: @chatshout/@chatnormal/@chatwhisper -
                // same gap class as above, this widget never clamped
                // volume either.
                type = KRlv::getClampedChatType(type);

                // Send the chat with animation
                send_chat_from_viewer(utf8_revised_text, type, channel);
            }
        }
    }

    // Clear the input and add to history
    mInputEditor->updateHistory();
    mInputEditor->setText(LLStringUtil::null);

    // Stop typing indicator
    gAgent.stopTyping();
}

void KVFloaterQuickChat::onEmojiPickerClicked()
{
    if (!mInputEditor || !mEmojiPickerBtn)
        return;

    // Toggle emoji helper
    if (LLEmojiHelper::instance().isActive(mInputEditor))
    {
        // Hide if already showing
        LLEmojiHelper::instance().hideHelper(mInputEditor);
    }
    else
    {
        // Show emoji helper positioned near the button
        // The helper will automatically insert emojis into the focused line editor
        LLRect button_rect = mEmojiPickerBtn->getRect();
        S32 local_x = button_rect.mLeft;
        S32 local_y = button_rect.mBottom;

        // Create commit callback that inserts emoji into our input editor
        // LLLineEditor doesn't have insertEmoji() and handleUnicodeCharHere() requires focus,
        // so we manually insert the emoji at cursor position
        auto commit_cb = [this](llwchar emoji)
        {
            if (mInputEditor)
            {
                // Ensure the editor has focus
                mInputEditor->setFocus(true);

                // Get current text and cursor position
                LLWString text = mInputEditor->getWText();
                S32 cursor_pos = mInputEditor->getCursor();

                // Insert emoji at cursor position
                text.insert(cursor_pos, 1, emoji);

                // Set the new text
                mInputEditor->setText(wstring_to_utf8str(text));

                // Move cursor after the inserted emoji
                mInputEditor->setCursor(cursor_pos + 1);
            }
        };

        // Show the helper with empty short code (shows all emojis)
        LLEmojiHelper::instance().showHelper(mInputEditor, local_x, local_y, "", commit_cb);
    }
}

// static
void KVFloaterQuickChat::onInputEditorKeystroke(LLLineEditor* caller, void* userdata)
{
    // Handle typing indicator
    KVFloaterQuickChat* self = (KVFloaterQuickChat*)userdata;

    if (self && self->mInputEditor)
    {
        // Start typing if there's text
        std::string text = self->mInputEditor->getText();
        if (!text.empty())
        {
            gAgent.startTyping();
        }
        else
        {
            gAgent.stopTyping();
        }
    }
}

S32 KVFloaterQuickChat::quickHeight()
{
    return kvchat::enabled() ? 52 : 36;
}

bool KVFloaterQuickChat::handleMouseDown(S32 x, S32 y, MASK mask)
{
    // taking hold of the top bar lets go of the toolbar at once: docked, only a firm up or down pull would
    if (kvchat::enabled() && y >= getRect().getHeight() - 18 && isDocked())
    {
        setDocked(false, false);
    }
    return LLDockableFloater::handleMouseDown(x, y, mask);
}
