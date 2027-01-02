/**
 * @file llprocess.cpp
 * @brief Utility class for launching, terminating, and tracking the state of processes.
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

#include "linden_common.h"
#include "llprocess.h"

#include "llstring.h"
#include "stringize.h"

#include <iostream>

// S24 : launched with CreateProcessW.

// Children in this job are ended by Windows when the viewer's last handle to it closes.
static HANDLE autokill_job()
{
	static const HANDLE sJob = []() -> HANDLE
	{
		HANDLE job = CreateJobObjectW(nullptr, nullptr);
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (job && !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
		{
			CloseHandle(job);
			job = nullptr;
		}
		if (!job)
		{
			LL_WARNS("LLProcess") << "Couldn't create the autokill job, error " << GetLastError() << LL_ENDL;
		}
		return job;
	}();
	return sJob;
}

// Append one argument, quoted so the child reads back exactly this string.
// batch: cmd.exe is reading the line, where & | < > ^ ( ) also need quotes and a quote is doubled.
static void append_arg(std::wstring& line, const std::wstring& arg, bool batch)
{
	const std::wstring special = ll_convert<std::wstring>(std::string(batch ? " \t\"&|<>^()" : " \t\n\v\""));
	if (!line.empty())
	{
		line += L' ';
	}
	if (!arg.empty() && arg.find_first_of(special) == std::wstring::npos)
	{
		line += arg;
		return;
	}

	line += L'"';
	size_t backslashes = 0;         // backslashes are only special before a quote
	for (wchar_t c : arg)
	{
		if (c == L'"')
		{
			line.append(backslashes, L'\\');
			line += batch ? L'"' : L'\\';
		}
		backslashes = (c == L'\\') ? backslashes + 1 : 0;
		line += c;
	}
	line.append(backslashes, L'\\');
	line += L'"';
}

// static
LLProcessPtr LLProcess::create(const Params& params)
{
	LLProcessPtr process(new LLProcess);
	return process->launch(params) ? process : LLProcessPtr();
}

bool LLProcess::launch(const Params& params)
{
	if (!params.validateBlock(true))
	{
		LL_WARNS("LLProcess") << "Not launched, bad parameters: " << params << LL_ENDL;
		return false;
	}

	const std::string executable = params.executable;
	std::string extension = executable.size() < 4 ? std::string() : executable.substr(executable.size() - 4);
	LLStringUtil::toLower(extension);
	const bool batch = extension == ".bat" || extension == ".cmd";

	std::wstring program = ll_convert<std::wstring>(executable);
	if (batch)
	{
		// cmd.exe needs the full path: a batch file found by a quoted bare name gets a wrong %~dp0
		wchar_t found[MAX_PATH];
		DWORD length = SearchPathW(nullptr, program.c_str(), nullptr, MAX_PATH, found, nullptr);
		if (!length || length >= MAX_PATH)
		{
			LL_WARNS("LLProcess") << "Not launched, batch file not found: " << params << LL_ENDL;
			return false;
		}
		program = found;
	}

	std::wstring line;
	append_arg(line, program, batch);
	for (const std::string& arg : params.args)
	{
		append_arg(line, ll_convert<std::wstring>(arg), batch);
	}
	if (batch)
	{
		wchar_t system[MAX_PATH];
		GetSystemDirectoryW(system, MAX_PATH);
		std::wstring command;
		append_arg(command, std::wstring(system) + ll_convert<std::wstring>(std::string("\\cmd.exe")), false);
		line = command + ll_convert<std::wstring>(std::string(" /d /s /c \"")) + line + L'"';
	}

	std::wstring cwd;
	if (params.cwd.isProvided())
	{
		cwd = ll_convert<std::wstring>(params.cwd());
	}

	STARTUPINFOW startup = {};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION info = {};
	// suspended, so that it is in the job before it can start children of its own
	DWORD flags = CREATE_SUSPENDED;
	if (!batch || params.hide_console)
	{
		flags |= CREATE_NO_WINDOW;
	}
	if (!CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE, flags, nullptr,
						params.cwd.isProvided() ? cwd.c_str() : nullptr, &startup, &info))
	{
		LL_WARNS("LLProcess") << "Not launched, error " << GetLastError() << ": " << params << LL_ENDL;
		return false;
	}

	mProcess = info.hProcess;
	mProcessID = (id)info.dwProcessId;
	mRunning = true;
	mAttached = params.attached.isProvided() ? params.attached : params.autokill;
	mDesc = STRINGIZE(executable.substr(executable.find_last_of("\\/") + 1) << " (" << mProcessID << ')');

	if (params.autokill)
	{
		HANDLE job = autokill_job();
		if (job && !AssignProcessToJobObject(job, mProcess))
		{
			LL_WARNS("LLProcess") << mDesc << " not added to the autokill job, error " << GetLastError() << LL_ENDL;
		}
	}
	ResumeThread(info.hThread);
	CloseHandle(info.hThread);

	LL_DEBUGS("LLProcess") << mDesc << ": launched " << params << LL_ENDL;
	return true;
}

LLProcess::~LLProcess()
{
	if (mProcess)
	{
		if (mAttached)
		{
			kill("destructor");
		}
		CloseHandle(mProcess);
	}
}

bool LLProcess::isRunning() const
{
	if (mRunning && WaitForSingleObject(mProcess, 0) == WAIT_OBJECT_0)
	{
		mRunning = false;
		DWORD code = 0;
		GetExitCodeProcess(mProcess, &code);
		// 0xC000xxxx is an unhandled exception, access violation and the like
		if ((code & 0xFFFF0000) == 0xC0000000)
		{
			LL_INFOS("LLProcess") << mDesc << " killed with exception " << std::hex << code << std::dec << LL_ENDL;
		}
		else
		{
			LL_INFOS("LLProcess") << mDesc << " exited with code " << (S32)code << LL_ENDL;
		}
	}
	return mRunning;
}

bool LLProcess::kill(const std::string& who)
{
	if (isRunning())
	{
		LL_INFOS("LLProcess") << who << " killing " << mDesc << LL_ENDL;
		// no check: failure here means it is already on the way out
		TerminateProcess(mProcess, (UINT)-1);
	}
	return !isRunning();
}

std::ostream& operator<<(std::ostream& out, const LLProcess::Params& params)
{
	if (params.cwd.isProvided())
	{
		out << "cd " << LLStringUtil::quote(params.cwd) << ": ";
	}
	out << LLStringUtil::quote(params.executable);
	for (const std::string& arg : params.args)
	{
		out << ' ' << LLStringUtil::quote(arg);
	}
	return out;
}
