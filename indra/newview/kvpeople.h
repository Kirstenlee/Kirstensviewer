/**
 * @file kvpeople.h
 * @brief S24 People: nearby, friends, groups, recent and blocked in one narrow window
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

#ifndef LL_KVPEOPLE_H
#define LL_KVPEOPLE_H

#include "llfloater.h"

// what the floater asks of its view
class KVPeopleHost
{
public:
    virtual ~KVPeopleHost() {}
    virtual void showTab(const std::string& tab, const LLUUID& select) = 0;
    virtual std::string currentTab() const = 0;
};

// One window for the people around you, your friends, your groups, the people you met lately and the people you blocked.
// The window is a single custom-drawn view (KVPeopleView in kvpeople.cpp).
class LLFloaterKVPeople : public LLFloater
{
public:
    LLFloaterKVPeople(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the text box it had last: a text box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    // tab is one of nearby_panel, friends_panel, groups_panel, recent_panel and blocked_panel; a resident or group to select is optional
    static void showTab(const std::string& tab, const LLUUID& select = LLUUID::null);
    // the Communicate menu toggles a tab: it closes the window when that tab is showing, and shows it otherwise
    static void toggleTab(const std::string& tab);
    static bool isTabShown(const std::string& tab);
};

#endif  // LL_KVPEOPLE_H
