/**
 * @file llprocess.h
 * @brief Utility class for launching, terminating, and tracking child processes.
 *
 * $LicenseInfo:firstyear=2008&license=viewerlgpl$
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

#ifndef LL_LLPROCESS_H
#define LL_LLPROCESS_H

#include "llinitparam.h"
#include "llwin32headers.h"
#include <iosfwd>                   // std::ostream
#include <memory>

class LLProcess;
typedef std::shared_ptr<LLProcess> LLProcessPtr;

/**
 * @class LLProcess
 * @brief Launches a child process, says whether it is still running, and can kill it.
 *
 * The child inherits no handles and shares none of the viewer's standard streams.
 */
class LL_COMMON_API LLProcess
{
	LOG_CLASS(LLProcess);
public:
	struct Params: public LLInitParam::Block<Params>
	{
		Params():
			executable("executable"),
			args("args"),
			cwd("cwd"),
			autokill("autokill", true),
			attached("attached", true),
			hide_console("hide_console", false)
		{}

		// a program, or a .bat/.cmd file (run through cmd.exe); PATH is searched
		Mandatory<std::string> executable;
		// passed to the child as given: quoting is done here, so don't add any
		Multiple<std::string> args;
		Optional<std::string> cwd;
		// the child dies with the viewer, however the viewer ends
		Optional<bool> autokill;
		// the child is killed when its LLProcess is destroyed (defaults to autokill)
		Optional<bool> attached;
		// programs never get a console window, batch files get one unless this is set
		Optional<bool> hide_console;
	};

	typedef int id;

	// an empty pointer if the child could not be launched
	static LLProcessPtr create(const Params& params);
	~LLProcess();

	bool isRunning() const;
	static bool isRunning(const LLProcessPtr& p) { return p && p->isRunning(); }

	// true if the process is no longer running when it returns; it may still exit shortly after
	bool kill(const std::string& who = "");
	static bool kill(const LLProcessPtr& p, const std::string& who = "") { return !p || p->kill(who); }

	// for a human reader to tell processes apart
	id getProcessID() const { return mProcessID; }

	LLProcess(const LLProcess&) = delete;
	LLProcess& operator=(const LLProcess&) = delete;

private:
	LLProcess() = default;          // use create()
	bool launch(const Params& params);

	std::string mDesc;              // executable name and process id
	HANDLE mProcess = nullptr;
	id mProcessID = 0;
	bool mAttached = false;
	mutable bool mRunning = false;  // cleared when the exit is first noticed
};

// for logging
LL_COMMON_API std::ostream& operator<<(std::ostream&, const LLProcess::Params&);

#endif // LL_LLPROCESS_H
