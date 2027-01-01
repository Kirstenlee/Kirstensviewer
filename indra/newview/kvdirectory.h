/**
 * @file kvdirectory.h
 * @brief S24 Search: the drawn layout of the classic search window, and its group and advert card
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

#ifndef LL_KVDIRECTORY_H
#define LL_KVDIRECTORY_H

#include "llavatarpropertiesprocessor.h"
#include "llgroupmgr.h"
#include "llpanel.h"

class LLButton;
class LLFloater;
class LLTabContainer;

// the details of a group or a classified advert, beside the search results
class KVSearchCard : public LLPanel, public LLGroupMgrObserver, public LLAvatarPropertiesObserver
{
public:
    ~KVSearchCard() override;
    bool postBuild() override;

    void showGroup(const LLUUID& group_id);
    void showClassified(const LLUUID& classified_id);

    void changed(LLGroupChange gc) override;
    void processProperties(void* data, EAvatarProcessorType type) override;

private:
    enum EKind { NOTHING, GROUP, CLASSIFIED };

    void clear(EKind kind, const LLUUID& id);
    void fillGroup();
    void press(S32 button);

    EKind mKind = NOTHING;
    bool mWatchingGroup = false;
    LLVector3d mPosition;       // of the advert shown
    LLButton* mButtons[3] = {};
};

namespace kvdirectory
{
    // Draws the S24 look behind the search window. Call once, from postBuild.
    void dress(LLFloater* floater, LLTabContainer* tabs);
}

#endif
