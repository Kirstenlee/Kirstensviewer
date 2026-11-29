/**
 * @file ao.h
 * @brief Anything concerning the Viewer Side Animation Overrider GUI
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * Copyright (C) 2011, Zi Ree @ Second Life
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

#ifndef AO_H
#define AO_H

#include "lleventtimer.h"
#include "lltransientdockablefloater.h"
#include "aoset.h"

class KVAOView;

// The Animation Overrider window. The window holds the sets and the state being edited and does what the old controls did
// through the engine; the one custom-drawn view (KVAOView in ao.cpp) draws them and sends the clicks back.
class FloaterAO
	: public LLTransientDockableFloater,
	public LLEventTimer
{
	friend class LLFloaterReg;
	friend class KVAOView;

private:
	FloaterAO(const LLSD& key);
	~FloaterAO() = default;

public:
	bool postBuild() override;
	void onOpen(const LLSD& key) override;
	void onClose(bool app_quitting) override;
	void draw() override;
	// a window that comes to the front does not hand the keyboard back to the rename box it had last
	void setFocus(bool b) override;

	void updateList();
	void updateAnimationList();

	bool handleDragAndDrop(S32 x, S32 y, MASK mask, bool drop, EDragAndDropType cargo_type, void* cargo_data,
		EAcceptance* accept, std::string& tooltip_msg) override;

protected:
	void onSelectSetByName(const std::string& name, bool activate);
	void onSelectState(S32 state_index);
	void onRenameSet(const std::string& new_name);
	void onClickReload();
	void onClickAdd();
	void onClickRemove();
	void onClickActivate();
	void onCheckDefault();
	void onCheckOverrideSits(bool on);
	void onCheckSmart(bool on);
	void onCheckDisableStands(bool on);
	void onClickMoveUp();
	void onClickMoveDown();
	void onClickTrash();
	void onCheckCycle(bool on);
	void onCheckRandomize(bool on);
	void onChangeCycleTime(F32 seconds);
	void onClickPrevious();
	void onClickNext();
	void onClickMore();
	void onClickLess();
	// <AS:Chanayane> Double click on animation in AO
	void onDoubleClick();
	// </AS:Chanayane>
	void onAnimationChanged(const LLUUID& animation);
	void reloading(bool reload);
	void enableSetControls(bool enable);
	void enableStateControls(bool enable);
	bool newSetCallback(const LLSD& notification, const LLSD& response);
	bool removeSetCallback(const LLSD& notification, const LLSD& response);
	bool tick() override;

	std::vector<AOSet*> mSetList;
	AOSet* mSelectedSet;
	AOSet::AOState* mSelectedState;
	// the name is kept apart from the pointer: a reload replaces the sets, and the name finds the set again
	std::string mSetName;
	S32 mStateIndex;
	S32 mSelectedRow;
	LLUUID mPlayingId;

	bool mReloading;
	bool mSetControlsEnabled;
	bool mStateControlsEnabled;
	bool mCanDragAndDrop;
	bool mImportRunning;
	bool mMore;
	F64 mDropHotUntil;

	KVAOView* mView;
};

#endif // AO_H
