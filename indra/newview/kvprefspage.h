/**
 * @file kvprefspage.h
 * @brief A whole page of S24 Preferences that is more than a list of settings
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

#pragma once

#include "llview.h"

// The keyboard and the game controller each have a page of their own in S24 Preferences. A page is a view that the
// Preferences window shows over its content area; the window asks it how many changes it holds and tells it when Done
// or Revert is pressed.
class KVPrefsPage : public LLView
{
public:
    KVPrefsPage(const LLView::Params& p) : LLView(p) {}

    // the text in the Preferences search box, for pages that filter what they show
    virtual void setQuery(const std::string& query) { (void)query; }
    // how many things on the page differ from what the window opened with
    virtual S32 changeCount() const { return 0; }
    // Done: keep the changes
    virtual void applyChanges() {}
    // Revert: put back what was there
    virtual void cancelChanges() {}
    // the narrowest the page can be drawn without its parts running into each other; the window will not go below it
    virtual S32 minWidth() const { return 0; }
    // the window has opened: remember how things stand, to count and to revert against
    virtual void snapshot() {}
};
