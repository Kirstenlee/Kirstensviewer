/** 
 * @file llplugininstance.cpp
 * @brief LLPluginInstance handles loading the dynamic library of a plugin and setting up its entry points for message passing.
 *
 * @cond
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
 * @endcond
 */

#include "linden_common.h"

#include "llplugininstance.h"

#include "llwin32headers.h"

#include <direct.h> // _wchdir()
#include <filesystem>

// a UTF-8 path as Windows wants it. Converted here: SLPlugin's wchar_t differs from llcommon's helpers.
static std::filesystem::path native_path(const std::string& utf8)
{
	std::filesystem::path path(std::u8string(utf8.begin(), utf8.end()));
	return path.make_preferred();
}

/** Virtual destructor. */
LLPluginInstanceMessageListener::~LLPluginInstanceMessageListener()
{
}

/** 
 * S24 NOTE : name of the symbol every plugin exports; load() looks it up and calls it.
 */
const char *LLPluginInstance::PLUGIN_INIT_FUNCTION_NAME = "LLPluginInitEntryPoint";

/** 
 * Constructor.
 *
 * @param[in] owner S24 NOTE : listener that receives the messages the plugin sends (LLPluginProcessChild).
 */
LLPluginInstance::LLPluginInstance(LLPluginInstanceMessageListener *owner) :
	mPluginUserData(NULL),
	mPluginSendMessageFunction(NULL)
{
	mOwner = owner;
}

/** 
 * Destructor.
 */
LLPluginInstance::~LLPluginInstance()
{
}

/** 
 * Dynamically loads the plugin and runs the plugin's init function.
 *
 * @param[in] plugin_file S24 NOTE : path of the plugin DLL loaded into this process; plugin_dir is made current first.
 * @return 0 if successful, or the error code from the plugin's init function on failure.
 */
int LLPluginInstance::load(const std::string& plugin_dir, std::string &plugin_file)
{
	pluginInitFunction init_function = NULL;
	
	if ( plugin_dir.length() )
	{
		// VWR-21275:
		// *SOME* Windows systems fail to load the Qt plugins if the current working
		// directory is not the same as the directory with the Qt DLLs in.
		// This should not cause any run time issues since we are changing the cwd for the
		// plugin shell process and not the viewer.
		// Changing back to the previous directory is not necessary since the plugin shell
		// quits once the plugin exits.
		_wchdir(native_path(plugin_dir).c_str());
	}

	const std::filesystem::path path = native_path(plugin_file);

	// no system error boxes; the failure is logged instead
	DWORD previous_mode = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous_mode);
	// the usual search order first, then with the plugin's own folder searched for the DLLs it needs
	HMODULE module = LoadLibraryExW(path.c_str(), nullptr, 0);
	if (!module)
	{
		module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	}
	int result = module ? 0 : (int)GetLastError();
	SetThreadErrorMode(previous_mode, nullptr);

	if (result)
	{
		LL_WARNS("Plugin") << "Loading " << plugin_file << " failed with error " << result << LL_ENDL;
	}
	else
	{
		init_function = reinterpret_cast<pluginInitFunction>(GetProcAddress(module, PLUGIN_INIT_FUNCTION_NAME));
		if (!init_function)
		{
			result = (int)GetLastError();
			LL_WARNS("Plugin") << plugin_file << " has no " << PLUGIN_INIT_FUNCTION_NAME << ", error " << result << LL_ENDL;
		}
	}
	
	if(result == 0)
	{
		result = init_function(staticReceiveMessage, (void*)this, &mPluginSendMessageFunction, &mPluginUserData);

		if(result != 0)
		{
			LL_WARNS("Plugin") << "call to init function failed with error " << result << LL_ENDL;
		}
	}
	
	return result;
}

/** 
 * Sends a message to the plugin.
 *
 * @param[in] message Message
 */
void LLPluginInstance::sendMessage(const std::string &message)
{
	if(mPluginSendMessageFunction)
	{
		LL_DEBUGS("Plugin") << "sending message to plugin: \"" << message << "\"" << LL_ENDL;
		mPluginSendMessageFunction(message.c_str(), &mPluginUserData);
	}
	else
	{
		LL_WARNS("Plugin") << "dropping message: \"" << message << "\"" << LL_ENDL;
	}
}

// S24 FIX : removed the empty idle(); plugins get their idle time from the "base"/"idle" message.

// static
void LLPluginInstance::staticReceiveMessage(const char *message_string, void **user_data)
{
	// S24 WONTFIX (no benefit) : user_data is the instance pointer handed to the plugin at init; checking it guards no known fault.
	LLPluginInstance *self = (LLPluginInstance*)*user_data;
	self->receiveMessage(message_string);
}

/**
 * Plugin receives message from plugin loader shell.
 *
 * @param[in] message_string Message
 */
void LLPluginInstance::receiveMessage(const char *message_string)
{
	if(mOwner)
	{
		LL_DEBUGS("Plugin") << "processing incoming message: \"" << message_string << "\"" << LL_ENDL;		
		mOwner->receivePluginMessage(message_string);
	}
	else
	{
		LL_WARNS("Plugin") << "dropping incoming message: \"" << message_string << "\"" << LL_ENDL;		
	}	
}
