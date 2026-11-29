/**
 * @file kvgroupcreate.h
 * @brief S24 Create Group: one window to make a group, with nothing else opening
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

#ifndef LL_KVGROUPCREATE_H
#define LL_KVGROUPCREATE_H

#include "llfloater.h"

// what the floater asks of its view
class KVGroupCreateHost
{
public:
    virtual ~KVGroupCreateHost() {}
    virtual void reset() = 0;
    // [S24] false when the reply is not for the form on show
    virtual bool created(const LLUUID& group_id) = 0;
    virtual bool failed(const std::string& message) = 0;
};

// The window that creates a group. It is one custom-drawn view (KVGroupCreateView in kvgroupcreate.cpp): the name rule, the
// content rating, the cost and a refusal from the server all show on the page, so no pop-up or second window opens.
class LLFloaterKVGroupCreate : public LLFloater
{
public:
    LLFloaterKVGroupCreate(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the text box it had last: a text box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    static void show();
    // the server's answer to the request this window sent
    static void created(const LLUUID& group_id);
    // returns false when the window is not open, so the caller can tell the user another way
    static bool failed(const std::string& message);
};

#endif  // LL_KVGROUPCREATE_H
