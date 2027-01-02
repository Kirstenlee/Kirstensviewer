/** 
 * @file lliosocket.h
 * @author Phoenix
 * @date 2005-07-31
 * @brief Declaration of the socket wrapper
 *
 * $LicenseInfo:firstyear=2005&license=viewerlgpl$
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

#ifndef LL_LLIOSOCKET_H
#define LL_LLIOSOCKET_H

#include <cstdint>
#include <memory>

class LLHost;

/**
 * @class LLSocket
 * @brief A TCP socket: the plugin link and the SOCKS 5 control channel.
 *
 * Always non-blocking, except inside blockingConnect(), and never inherited by child processes.
 */
class LLSocket
{
public:
	typedef std::shared_ptr<LLSocket> ptr_t;

	enum class IO
	{
		OK,
		WOULD_BLOCK,    // nothing to read, no room to write, or no one waiting to be accepted
		CLOSED,         // the other end closed the connection
		FAILED,         // see getError()
	};

	// an empty pointer on failure
	static ptr_t create();

	// listen on a free port of the loopback address, and say which one
	bool listenLoopback(U16& port);
	// an empty pointer if no one is waiting (status WOULD_BLOCK) or on failure
	ptr_t accept(IO& status);

	// waits as long as Windows takes to connect or give up
	bool blockingConnect(const LLHost& host);

	// size: bytes offered or room available, set to the bytes moved
	IO send(const char* data, S32& size);
	IO recv(char* data, S32& size);

	// false if there is still nothing to read after timeout_ms
	bool waitForInput(S32 timeout_ms);

	// the Winsock code of the last failure
	S32 getError() const { return mError; }

	~LLSocket();

private:
	explicit LLSocket(uintptr_t socket);
	bool prepare();                 // non-blocking, not inherited, buffer sizes
	bool failed(const char* what);  // records and logs the error, returns false

	uintptr_t mSocket;              // a SOCKET, without winsock2.h in this header
	S32 mError = 0;
};

#endif // LL_LLIOSOCKET_H
