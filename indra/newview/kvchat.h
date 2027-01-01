/**
 * @file kvchat.h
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

#ifndef LL_KVCHAT_H
#define LL_KVCHAT_H

#include "llchat.h"
#include "llview.h"
#include "lluuid.h"
#include "v4color.h"

#include "llframetimer.h"

#include <functional>
#include <string>
#include <vector>

class LLFloaterIMContainer;
class LLFloaterIMSessionTab;
// one saved conversation: from the conversation log, Nearby chat, or a transcript with no log entry
struct KVLogEntry
{
    LLUUID session_id;      // null for Nearby chat
    LLUUID participant_id;  // the person, for one-to-one
    std::string name;
    std::string account;    // transcript name, only for a person with no log entry
    std::string when;
    std::string kind;
    F64 time = 0.0;
    bool logged = false;
    bool offline = false;

    // tells two entries apart
    std::string key() const { return session_id.asString() + participant_id.asString(); }
};

// The message engine, history files and the text display are the classic ones: these views are the face on them.
// The classic window comes back with the KVChatNew setting off (and a restart).
namespace kvchat
{
    // read once: the layouts are chosen at start up
    bool enabled();
    // how the nearby chat box sends on Enter and Send; kept for this session only, never saved
    EChatType sayMode();
    void setSayMode(EChatType type);
}

// shared drawing and clicking for the three views: boxes to press are collected while drawing
class KVChatView : public LLView
{
public:
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleToolTip(S32 x, S32 y, MASK mask) override;

protected:
    KVChatView(const LLView::Params& p) : LLView(p) {}

    struct Hit { LLRect rect; std::function<void()> press; std::string tip; };
    std::vector<Hit> mHits;

    bool over(const LLRect& rc);
    void fillParent();
};

// the list of conversations down the left of the window
class KVChatRail : public KVChatView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleMouseUp(S32 x, S32 y, MASK mask) override;
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;
    bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
                           EAcceptance* accept, std::string& tooltip_msg) override;

    // the conversations in the order they are shown, for the keyboard
    const std::vector<LLUUID>& order() const { return mOrder; }

protected:
    friend class LLUICtrlFactory;
    KVChatRail(const Params& p);

private:
    struct Row { LLRect rect; LLUUID id; };

    LLFloaterIMContainer* container();
    const Row* rowAt(S32 x, S32 y) const;

    std::vector<Row> mRows;

    // the log, when that is what is listed: read again now and then, not every frame
    std::vector<KVLogEntry> mLog;
    std::vector<std::pair<LLRect, size_t>> mLogRows;
    LLFrameTimer mLogAge;
    S32 mLogScroll = 0;
    S32 mLogScrollMax = 0;
    S32 mLogContent = 0;
    void drawLog(LLFloaterIMContainer* im, S32 width, S32 height, bool slim, const std::string& wanted);
    std::vector<LLUUID> mOrder;
    LLHandle<LLView> mFilter;
    LLHandle<LLView> mLogView;
    bool mNoLogView = false;
    LLRect mSpeakRect;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    S32 mContent = 0;
    bool mSpeaking = false;
};

// the top of one conversation: who it is with, and what can be done
class KVChatHead : public KVChatView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVChatHead(const Params& p) : KVChatView(p) {}

private:
    LLFloaterIMSessionTab* tab();

    // [S24] the classic buttons the drawn ones stand for, searched for once
    enum EClassic { CLASSIC_CLOSE, CLASSIC_TEAR_OFF, CLASSIC_VIEW_OPTIONS, CLASSIC_GEAR, CLASSIC_ADD, CLASSIC_CALL, CLASSIC_COUNT };
    LLHandle<LLView> mClassic[CLASSIC_COUNT];
    bool mClassicSought = false;
};

// beside the typing box: how loudly (nearby chat, name "say_bar") or translate and send (name "send_bar")
class KVChatBar : public KVChatView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVChatBar(const Params& p) : KVChatView(p) {}
};

// the ground of the emoji picker: backdrop and the lines between its parts
class KVEmojiGround : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;
    static LLColor4 accent(const LLView* view);

protected:
    friend class LLUICtrlFactory;
    KVEmojiGround(const Params& p) : LLView(p) {}
};

// the backdrop of a conversation in its own window (nothing inside the main window, which has its own)
class KVChatBack : public LLView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;

protected:
    friend class LLUICtrlFactory;
    KVChatBack(const Params& p) : LLView(p) {}
};

#endif
