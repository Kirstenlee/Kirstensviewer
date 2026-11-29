/**
 * @file llfloatergetblockedobjectname.h
 * @brief The floater that asks for the name of an object to block
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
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

#ifndef LL_LLFLOATERGETBLOCKEDOBJECTNAME_H
#define LL_LLFLOATERGETBLOCKEDOBJECTNAME_H

#include "llfloater.h"

#include <functional>

// Class for handling mute object by name floater.
class LLFloaterGetBlockedObjectName : public LLFloater
{
    friend class LLFloaterReg;
public:
    typedef std::function<void(const std::string&)> get_object_name_callback_t;

    bool postBuild() override;

    bool handleKeyHere(KEY key, MASK mask) override;

    static LLFloaterGetBlockedObjectName* show(get_object_name_callback_t callback);

private:
    LLFloaterGetBlockedObjectName(const LLSD& key);
    virtual ~LLFloaterGetBlockedObjectName();

    // UI Callbacks
    void applyBlocking();
    void cancelBlocking();

    get_object_name_callback_t mGetObjectNameCallback;
};

#endif // LL_LLFLOATERGETBLOCKEDOBJECTNAME_H
