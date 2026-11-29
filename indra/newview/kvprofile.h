/**
 * @file kvprofile.h
 * @brief S24 Profile: a compact, tabbed avatar profile that can hold many people in one window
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

#ifndef LL_KVPROFILE_H
#define LL_KVPROFILE_H

#include "llfloater.h"

struct LLPickData;

// what the floater asks of its view: show one more person (or bring a known one to the front)
class KVProfileHost
{
public:
    virtual ~KVProfileHost() {}
    virtual void openPerson(const LLUUID& id) = 0;
    virtual void createPick(const LLPickData& data) = 0;
    virtual S32 personCount() const = 0;
    // bring a person to the front on a tab (the Picks tab is 2), and ask whether that person is the one showing on that tab (-1: any tab)
    virtual void showTab(const LLUUID& id, S32 tab) = 0;
    virtual bool tabShown(const LLUUID& id, S32 tab) const = 0;
};

// One window for every profile. The window is a single custom-drawn view (KVProfileView in kvprofile.cpp) with a tab for
// each person; asking for a profile that is already open brings its tab to the front.
class LLFloaterKVProfile : public LLFloater
{
public:
    LLFloaterKVProfile(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the text box it had last: a text box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    static void showFor(const LLUUID& avatar_id);
    // a person on their Picks tab, and whether that is what the window shows now
    static void showPicks(const LLUUID& avatar_id);
    static bool isShowing(const LLUUID& avatar_id, S32 tab = -1);
    // the window, when this person is the one it shows (visible or not), else nothing
    static LLFloater* floaterFor(const LLUUID& avatar_id);
    // opens your own profile on the Picks tab with a new pick started at this place
    static void createPick(const LLPickData& data);
};

#endif  // LL_KVPROFILE_H
