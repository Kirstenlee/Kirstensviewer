/**
 * @file kvchatpeople.h
 * @brief S24 Conversations: who is in a conversation, moderation, and the card for one-to-one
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

#ifndef LL_KVCHATPEOPLE_H
#define LL_KVCHATPEOPLE_H

#include "kvchat.h"
#include "llframetimer.h"

#include <map>
#include <set>

class LLFloaterIMContainer;

// Stands in front of the classic participant list. Actions and permission checks stay in the conversations
// window: the person picked here is picked in its (unseen) list first, so they apply to the right one.
class KVChatPeople : public KVChatView
{
public:
    struct Params : public LLInitParam::Block<Params, LLView::Params> { Params() {} };

    void draw() override;
    bool handleMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleDoubleClick(S32 x, S32 y, MASK mask) override;
    bool handleRightMouseDown(S32 x, S32 y, MASK mask) override;
    bool handleScrollWheel(S32 x, S32 y, S32 clicks) override;

protected:
    friend class LLUICtrlFactory;
    KVChatPeople(const Params& p) : KVChatView(p) {}

private:
    LLFloaterIMSessionTab* tab();
    // makes these the selection the classic actions work on
    bool select(const uuid_vec_t& ids);
    const LLUUID* rowAt(S32 x, S32 y) const;
    void drawCard(LLFloaterIMContainer* im, const LLUUID& other, const std::string& name);
    void drawList(LLFloaterIMContainer* im, LLFloaterIMSessionTab* floater, const LLUUID& session_id);

    std::vector<std::pair<LLRect, LLUUID>> mRows;
    std::set<LLUUID> mPicked;
    std::map<LLUUID, F32> mDistances;
    LLFrameTimer mDistanceAge;
    S32 mScroll = 0;
    S32 mScrollMax = 0;
    S32 mContent = 0;
};

#endif
