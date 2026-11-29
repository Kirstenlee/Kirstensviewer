/** 
 * @file llfloaterhelpbrowser.h
 * @brief S24 Engine Guide floater
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * 
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 * 
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#ifndef LL_LLFLOATERHELPBROWSER_H
#define LL_LLFLOATERHELPBROWSER_H

#include "llfloater.h"

class LLLineEditor;

// The guide is one custom-drawn view (KVGuideView in llfloaterhelpbrowser.cpp); this floater owns its search box.
class LLFloaterHelpBrowser : public LLFloater
{
public:
    LLFloaterHelpBrowser(const LLSD& key);

    bool postBuild() override;
    void onClose(bool app_quitting) override;
    void onOpen(const LLSD& key) override;

    LLLineEditor* searchEditor() const { return mSearch; }

    // opens the guide on a page: 0 is Home, 1 the first group of the Engine window
    void showPage(S32 page);

private:
    LLLineEditor* mSearch = nullptr;
};

#endif  // LL_LLFLOATERHELPBROWSER_H
