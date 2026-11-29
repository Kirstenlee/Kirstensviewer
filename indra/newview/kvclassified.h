/**
 * @file kvclassified.h
 * @brief S24 Classified: one window to write, publish and read classifieds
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

#ifndef LL_KVCLASSIFIED_H
#define LL_KVCLASSIFIED_H

#include "llfloater.h"

// what the floater asks of its view
class KVClassifiedHost
{
public:
    virtual ~KVClassifiedHost() {}
    virtual void openAd(const LLUUID& creator, const LLUUID& classified, bool from_search, bool edit) = 0;
    virtual void openList(const LLUUID& avatar) = 0;
    virtual void newAd() = 0;
};

// One window for every classified: your own as tabs that can be written and published, and anyone else's to read.
// The window is a single custom-drawn view (KVClassifiedView in kvclassified.cpp).
class LLFloaterKVClassified : public LLFloater
{
public:
    LLFloaterKVClassified(const LLSD& key);

    bool postBuild() override;
    // a window that comes to the front does not hand the keyboard back to the text box it had last: a text box takes it only when clicked
    void setFocus(bool b) override;
    void onOpen(const LLSD& key) override;

    // all of your classifieds, with this one in front
    static void showAd(const LLUUID& creator, const LLUUID& classified, bool from_search, bool edit);
    // the classifieds of one person
    static void showList(const LLUUID& avatar);
    // a new classified at the place you stand
    static void showNew();
};

#endif  // LL_KVCLASSIFIED_H
