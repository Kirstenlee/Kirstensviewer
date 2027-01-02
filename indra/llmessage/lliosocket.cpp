/**
 * @file lliosocket.cpp
 * @author Phoenix
 * @date 2005-07-31
 * @brief Sockets declarations for use with the io pipes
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

#include "linden_common.h"
#include "lliosocket.h"

#include "llhost.h"
#include "llwin32headers.h"

static const S32 LL_DEFAULT_LISTEN_BACKLOG = 10;
// [S24] Raised from 40 KB to 128 KB for high-throughput fiber connections
static const S32 LL_SEND_BUFFER_SIZE = 131072;  // 128 KB (was 40 KB)
static const S32 LL_RECV_BUFFER_SIZE = 131072;  // 128 KB (was 40 KB)

// static
LLSocket::ptr_t LLSocket::create()
{
	// SLPlugin has no other Winsock user to start it. Held for the life of the process.
	static const bool sStarted = []
	{
		WSADATA data;
		return WSAStartup(MAKEWORD(2, 2), &data) == 0;
	}();

	SOCKET handle = sStarted ? WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0,
										  WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT) : INVALID_SOCKET;
	if (handle == INVALID_SOCKET)
	{
		LL_WARNS("Socket") << "Couldn't create a socket, error " << WSAGetLastError() << LL_ENDL;
		return ptr_t();
	}

	ptr_t result(new LLSocket(handle));
	return result->prepare() ? result : ptr_t();
}

LLSocket::LLSocket(uintptr_t socket) :
	mSocket(socket)
{
}

LLSocket::~LLSocket()
{
	closesocket(mSocket);
}

bool LLSocket::failed(const char* what)
{
	mError = WSAGetLastError();
	LL_WARNS("Socket") << what << " failed, error " << mError << LL_ENDL;
	return false;
}

bool LLSocket::prepare()
{
	// accept() hands out inheritable sockets
	SetHandleInformation((HANDLE)mSocket, HANDLE_FLAG_INHERIT, 0);

	u_long non_blocking = 1;
	if (ioctlsocket(mSocket, FIONBIO, &non_blocking))
	{
		return failed("Setting non-blocking");
	}
	if (setsockopt(mSocket, SOL_SOCKET, SO_SNDBUF, (const char*)&LL_SEND_BUFFER_SIZE, sizeof(S32)) ||
		setsockopt(mSocket, SOL_SOCKET, SO_RCVBUF, (const char*)&LL_RECV_BUFFER_SIZE, sizeof(S32)))
	{
		failed("Setting buffer sizes");
	}
	return true;
}

bool LLSocket::listenLoopback(U16& port)
{
	// no other program may bind the same port
	const BOOL exclusive = TRUE;
	if (setsockopt(mSocket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&exclusive, sizeof(exclusive)))
	{
		return failed("Claiming the port");
	}

	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int length = sizeof(address);
	if (bind(mSocket, (const sockaddr*)&address, length))
	{
		return failed("bind");
	}
	if (getsockname(mSocket, (sockaddr*)&address, &length))
	{
		return failed("getsockname");
	}
	if (listen(mSocket, LL_DEFAULT_LISTEN_BACKLOG))
	{
		return failed("listen");
	}
	port = ntohs(address.sin_port);
	return true;
}

LLSocket::ptr_t LLSocket::accept(IO& status)
{
	SOCKET handle = ::accept(mSocket, nullptr, nullptr);
	if (handle == INVALID_SOCKET)
	{
		if (WSAGetLastError() == WSAEWOULDBLOCK)
		{
			status = IO::WOULD_BLOCK;
		}
		else
		{
			failed("accept");
			status = IO::FAILED;
		}
		return ptr_t();
	}

	ptr_t result(new LLSocket(handle));
	status = result->prepare() ? IO::OK : IO::FAILED;
	return (status == IO::OK) ? result : ptr_t();
}

bool LLSocket::blockingConnect(const LLHost& host)
{
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = host.getAddress();    // already in network order
	address.sin_port = htons((U16)host.getPort());

	u_long non_blocking = 0;
	if (ioctlsocket(mSocket, FIONBIO, &non_blocking))
	{
		return failed("Setting blocking");
	}
	if (connect(mSocket, (const sockaddr*)&address, sizeof(address)))
	{
		return failed("connect");
	}
	non_blocking = 1;
	return ioctlsocket(mSocket, FIONBIO, &non_blocking) ? failed("Setting non-blocking") : true;
}

LLSocket::IO LLSocket::send(const char* data, S32& size)
{
	const int sent = ::send(mSocket, data, size, 0);
	if (sent >= 0)
	{
		size = sent;
		return IO::OK;
	}
	size = 0;
	if (WSAGetLastError() == WSAEWOULDBLOCK)
	{
		return IO::WOULD_BLOCK;
	}
	failed("send");
	return IO::FAILED;
}

LLSocket::IO LLSocket::recv(char* data, S32& size)
{
	const int received = ::recv(mSocket, data, size, 0);
	if (received > 0)
	{
		size = received;
		return IO::OK;
	}
	size = 0;
	if (received == 0)
	{
		return IO::CLOSED;
	}
	if (WSAGetLastError() == WSAEWOULDBLOCK)
	{
		return IO::WOULD_BLOCK;
	}
	failed("recv");
	return IO::FAILED;
}

bool LLSocket::waitForInput(S32 timeout_ms)
{
	WSAPOLLFD poll_fd = { mSocket, POLLRDNORM, 0 };
	return WSAPoll(&poll_fd, 1, timeout_ms) > 0;
}
