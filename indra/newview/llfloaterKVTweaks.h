/**
 * @file llfloaterKVTweaks.h
 * @brief KVTweaks - S24 comprehensive settings and features panel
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

#ifndef LL_LLFLOATERKVTWEAKS_H
#define LL_LLFLOATERKVTWEAKS_H

#include "llfloater.h"

#include <boost/signals2.hpp>

class LLLineEditor;

// The window is one custom-drawn view (KVTweaksView in llfloaterKVTweaks.cpp) over the table in kvtweaksdata.cpp.
// The floater itself owns the two text fields the view positions, and the actions that need a notification.
class LLFloaterKVTweaks : public LLFloater
{
public:
    LLFloaterKVTweaks(const LLSD& key);
    ~LLFloaterKVTweaks();

    bool postBuild() override;
    void onOpen(const LLSD& key) override;

    // [S24] open with the named section at the top
    static void openAt(const std::string& section);

    LLLineEditor* searchEditor() const { return mSearch; }
    LLLineEditor* valueEditor() const { return mValue; }

    // the maintenance actions (purge caches and logs, factory reset), each asking first
    static void runAction(S32 action);

private:
    LLLineEditor* mSearch = nullptr;
    LLLineEditor* mValue = nullptr;
    boost::signals2::connection mPresetConnection;
};

#endif  // LL_LLFLOATERKVTWEAKS_H
