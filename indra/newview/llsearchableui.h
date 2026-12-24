/**
* @file llsearchableui.h
*
* $LicenseInfo:firstyear=2019&license=viewerlgpl$
* Second Life Viewer Source Code
* Copyright (C) 2019, Linden Research, Inc.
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

#ifndef LL_SEARCHABLE_UI_H
#define LL_SEARCHABLE_UI_H

class LLMenuItemGL;
class LLView;

#include "llsearchablecontrol.h"

namespace ll
{
    namespace statusbar
    {
        struct SearchableItem;

        typedef std::shared_ptr< SearchableItem > SearchableItemPtr;

        typedef std::vector< SearchableItemPtr > tSearchableItemList;

        struct SearchableItem
        {
            LLWString mLabel;
            LLMenuItemGL *mMenu;
            tSearchableItemList mChildren;
            ll::ui::SearchableControl const *mCtrl;
            bool mWasHiddenBySearch;

            SearchableItem();

            void setNotHighlighted( );
            bool hightlightAndHide( LLWString const &aFilter, bool hide = true );
        };

        struct SearchData
        {
            SearchableItemPtr mRootMenu;
            LLWString mLastFilter;
        };
    }
}

#endif
