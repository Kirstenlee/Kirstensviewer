/** 
 * @file llaudiodecodemgr.h
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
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

#ifndef LL_LLAUDIODECODEMGR_H
#define LL_LLAUDIODECODEMGR_H

#include "stdtypes.h"

#include "lluuid.h"

#include "llassettype.h"
#include "llframetimer.h"
#include "llsingleton.h"

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llaudiodecodemgr: turns cached ogg vorbis sounds into .dsf WAV files.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: DECODE MANAGER

// +-------------------------------------------------------------------------+
// | DECODE MANAGER                                                          |
// +-------------------------------------------------------------------------+

template<class T> class LLPointer;
class LLVorbisDecodeState;

// [LL] Main thread queue of sounds waiting to be decoded.
class LLAudioDecodeMgr : public LLSingleton<LLAudioDecodeMgr>
{
	LLSINGLETON(LLAudioDecodeMgr);
	~LLAudioDecodeMgr();
public:
	// [LL] Called each audio idle.
	void processQueue();

	// [LL] Queue a cached sound; false if there is no file yet.
	bool addDecodeRequest(const LLUUID &uuid);

protected:
	class Impl;
	Impl* mImpl;
};

#endif
