/**
 * @file kvgroup.h
 * @brief S24 Group: the information about a group and its management in one window that can pop out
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

#ifndef LL_KVGROUP_H
#define LL_KVGROUP_H

#include "llfloater.h"

class LLOfferInfo;
class LLMessageSystem;

// what the floater asks of its view
class KVGroupHost
{
public:
    virtual ~KVGroupHost() {}
    virtual void showGroup(const LLUUID& group_id, S32 tab) = 0;
    virtual LLUUID currentGroup() const = 0;
    virtual bool showNotice(const LLUUID& group_id, const std::string& subject, const std::string& message, bool has_inventory, const std::string& inventory_name, LLOfferInfo* offer) = 0;
    virtual void refreshNotices(const LLUUID& group_id) = 0;
    virtual void refreshData(const LLUUID& group_id) = 0;
    virtual void invite(const uuid_vec_t& ids) = 0;
};

// The window for one group: its information, its people, its roles and (as they are rebuilt) its notices, land and experiences.
// The window is a single custom-drawn view (KVGroupView in kvgroup.cpp).
class LLFloaterKVGroup : public LLFloater
{
public:
    LLFloaterKVGroup(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the text box it had last: a text box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    // tab: 0 General, 1 People, 2 Notices, 3 Land and L$, 4 Experiences
    static void showGroup(const LLUUID& group_id, S32 tab = 0);
    // closes the window when it is showing this group (the agent left it)
    static void closeGroup(const LLUUID& group_id);
    static bool isShowing(const LLUUID& group_id);
    // a notice that was asked for has arrived: true when this window took it (it declines the attachment otherwise)
    static bool showNotice(const LLUUID& group_id, const std::string& subject, const std::string& message, bool has_inventory, const std::string& inventory_name, LLOfferInfo* offer);
    // a new notice was sent or has arrived: the list is asked for again (a null group means the one shown)
    static void refreshNotices(const LLUUID& group_id);
    // the group's data changed on the server: the open page asks for what it shows again
    static void refresh(const LLUUID& group_id);
    // opens the group's invite card with these people already chosen
    static void invite(const LLUUID& group_id, const uuid_vec_t& ids);

    // the server's replies for the notices, land and L$ pages
    static void processNoticesListReply(LLMessageSystem* msg, void** data);
    static void processPlacesReply(LLMessageSystem* msg, void** data);
    static void processAccountSummaryReply(LLMessageSystem* msg, void** data);
    static void processAccountDetailsReply(LLMessageSystem* msg, void** data);
    static void processAccountTransactionsReply(LLMessageSystem* msg, void** data);
};

#endif  // LL_KVGROUP_H
