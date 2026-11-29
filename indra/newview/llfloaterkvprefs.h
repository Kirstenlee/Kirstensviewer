/**
 * @file llfloaterkvprefs.h
 * @brief S24 Preferences - the redesigned Preferences window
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

#ifndef LL_LLFLOATERKVPREFS_H
#define LL_LLFLOATERKVPREFS_H

#include "llfloater.h"

class KVPrefsPage;
class LLColorSwatchCtrl;
class LLLineEditor;

// The window is one custom-drawn view (KVPrefsView in llfloaterkvprefs.cpp) over the table in kvprefsdata.cpp. It reads and
// writes the same settings as the classic Preferences window, which stays as it was and is kept alive behind it for the
// listeners it wires up and for the preset windows that talk to it.
class LLFloaterKVPrefs : public LLFloater
{
public:
    LLFloaterKVPrefs(const LLSD& key);
    ~LLFloaterKVPrefs();

    bool postBuild() override;
    void onOpen(const LLSD& key) override;
    void onClose(bool app_quitting) override;

    LLLineEditor* searchEditor() const { return mSearch; }
    LLLineEditor* valueEditor() const { return mValue; }
    LLColorSwatchCtrl* swatch() const { return mSwatch; }

    // the keyboard page (0) and the game controller page (1), when the window has them
    KVPrefsPage* page(S32 index) const;
    void applyPages();
    void cancelPages();

    // shows a group (0 is General); a name such as "graphic" or "voice" also works for the keys older code passes
    void showGroup(S32 group);
    void showGroup(const std::string& name);

    // opens the window on a group by name ("graphic", "audio", "chat", "privacy", "keyboard"...)
    static void openGroup(const std::string& name);

    // writes the settings files, as OK did in the classic window
    static void saveAll(bool app_quitting = false);

private:
    LLLineEditor* mSearch = nullptr;
    LLLineEditor* mValue = nullptr;
    LLColorSwatchCtrl* mSwatch = nullptr;
    bool mApplyPending = false;             // [S24] opened, and its changes not yet applied
    mutable LLHandle<LLView> mPages[3];     // [S24] the page views, found once by page()
};

#endif  // LL_LLFLOATERKVPREFS_H
