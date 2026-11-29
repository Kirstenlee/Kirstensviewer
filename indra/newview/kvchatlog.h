/**
 * @file kvchatlog.h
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

#ifndef LL_KVCHATLOG_H
#define LL_KVCHATLOG_H

#include "kvchat.h"
#include "llframetimer.h"
#include "llsd.h"

// Nearby chat first, then the logged conversations in the order chosen in the log settings
std::vector<KVLogEntry> kvLogEntries();
// the right-click actions of the log, for one of its entries
void kvLogMenu(const KVLogEntry& entry, LLView* from, S32 x, S32 y);
// shows the history of an open conversation inside the Conversations window; false if it cannot
bool kvOpenHistory(const LLUUID& session_id, const LLUUID& participant_id);

// the head and pager around the saved history; the history itself is a classic one placed over the middle
class KVChatLog : public KVChatView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    ~KVChatLog() override;
    void draw() override;

    void show(const KVLogEntry& entry);
    void refresh();         // on opening: what was last read, or Nearby chat
    void close();           // lets go of the loader
    const std::string& currentKey() const { return mKey; }

protected:
    friend class LLUICtrlFactory;
    KVChatLog(const Params& p) : KVChatView(p) {}

private:
    class LLFloaterConversationPreview* engine() const;
    // loads once the last reader of this history has let it go (it does so on a thread of its own)
    void start();

    KVLogEntry mEntry;
    std::string mKey;
    LLHandle<LLFloater> mEngine;
    LLFrameTimer mWaited;
    bool mWaiting = false;
};

#endif
