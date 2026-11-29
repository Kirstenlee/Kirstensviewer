/**
 * @file kvplaces.h
 * @brief S24 Places: your landmarks, the places you have visited and the place you are in, in one window that can pop out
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

#ifndef LL_KVPLACES_H
#define LL_KVPLACES_H

#include "llfloater.h"

// The Places window: the landmark folders of the inventory, the teleport history and the place you are in. The window is a
// single custom-drawn view (KVPlacesView in kvplaces.cpp); the data and the actions are the classic ones.
class LLFloaterKVPlaces : public LLFloater
{
public:
    LLFloaterKVPlaces(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the filter box it had last: a box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    // tab: 0 Landmarks, 1 Visited, 2 Here; -1 keeps the one that is open
    static void showTab(S32 tab = -1);
    // opens the window on the tab, or closes it when that tab is already showing
    static void toggleTab(S32 tab);

    // opens the profile page of a place with the keys the classic Places window took: "type" agent (where you are), landmark
    // ("id" the inventory item), remote_place ("id" a parcel, or "x", "y", "z"), teleport_history ("id" the index),
    // open_landmark_tab, open_teleport_history_tab and list
    static void showProfile(const LLSD& params);

    // the estate and the covenant the server sent for the region you are in
    static void setEstateInfo(const std::string& name, const LLUUID& owner_id);
    static void setCovenant(const std::string& text);
};

#endif  // LL_KVPLACES_H
