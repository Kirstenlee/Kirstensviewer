/** 
 * @file llpluginmessagepipe.cpp
 * @brief Classes that implement connections from the plugin system to pipes/pumps.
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
#include "llapp.h"
#include "llpluginmessagepipe.h"
#include "llbufferstream.h"


static const char MESSAGE_DELIMITER = '\0';

LLPluginMessagePipeOwner::LLPluginMessagePipeOwner() :
	mMessagePipe(NULL),
	mSocketError(LLSocket::IO::OK)
{
}

// virtual 
LLPluginMessagePipeOwner::~LLPluginMessagePipeOwner()
{
	killMessagePipe();
}

// virtual 
void LLPluginMessagePipeOwner::socketError(LLSocket::IO error)
{
	mSocketError = error;
}

//virtual 
void LLPluginMessagePipeOwner::setMessagePipe(LLPluginMessagePipe *read_pipe)
{
	// Save a reference to this pipe
	mMessagePipe = read_pipe;
}

bool LLPluginMessagePipeOwner::canSendMessage(void)
{
	return (mMessagePipe != NULL);
}

bool LLPluginMessagePipeOwner::writeMessageRaw(const std::string &message)
{
	bool result = true;
	if(mMessagePipe != NULL)
	{
		result = mMessagePipe->addMessage(message);
	}
	else
	{
		LL_WARNS("Plugin") << "dropping message: " << message << LL_ENDL;
		result = false;
	}
	
	return result;
}

void LLPluginMessagePipeOwner::killMessagePipe(void)
{
	if(mMessagePipe != NULL)
	{
		delete mMessagePipe;
		mMessagePipe = NULL;
	}
}

LLPluginMessagePipe::LLPluginMessagePipe(LLPluginMessagePipeOwner *owner, LLSocket::ptr_t socket):
	mInputMutex(),
	mOutputMutex(),
	mOutputStartIndex(0),
	mOwner(owner),
	mSocket(socket)
{
	mOwner->setMessagePipe(this);
}

LLPluginMessagePipe::~LLPluginMessagePipe()
{
	if(mOwner != NULL)
	{
		mOwner->setMessagePipe(NULL);
	}
}

bool LLPluginMessagePipe::addMessage(const std::string &message)
{
	// queue the message for later output
	LLMutexLock lock(&mOutputMutex);

	// If we're starting to use up too much memory, clear
	if (mOutputStartIndex > 1024 * 1024)
	{
		mOutput = mOutput.substr(mOutputStartIndex);
		mOutputStartIndex = 0;
	}
		
	mOutput.reserve(mOutput.size() + message.size() + 1);
	mOutput += message;
	mOutput.push_back(MESSAGE_DELIMITER);	// message separator
	
	return true;
}

void LLPluginMessagePipe::clearOwner(void)
{
	// The owner is done with this pipe.  The next call to process_impl should send any remaining data and exit.
	mOwner = NULL;
}

bool LLPluginMessagePipe::pump(F64 timeout)
{
	if (LLApp::instance()->isExiting())
	{
		if (mOutput.empty())
			return true; // App exiting, nothing left to write � don't poll input either.
	}

	bool result = pumpOutput();
	
	if(result)
	{
		result = pumpInput(timeout);
	}
	
	return result;
}

bool LLPluginMessagePipe::pumpOutput()
{
	if (LLApp::instance()->isExiting() && mOutput.empty())
		return true;

	bool result = true;
	
	if(mSocket)
	{
		LLMutexLock lock(&mOutputMutex);

		const char * output_data = &(mOutput.data()[mOutputStartIndex]);
		if(*output_data != '\0')
		{
			// write any outgoing messages
			const S32 in_size = (S32)(mOutput.size() - mOutputStartIndex);
			S32 out_size = in_size;

			const LLSocket::IO status = mSocket->send(output_data, out_size);

			if(status == LLSocket::IO::OK || status == LLSocket::IO::WOULD_BLOCK)
			{
				// Success or Socket buffer is full...

				// If we've pumped the entire string, clear it
				if (out_size == in_size)
				{
					mOutputStartIndex = 0;
					mOutput.clear();
				}
				else
				{
					llassert(in_size > out_size);

					// Remove the written part from the buffer and try again later.
					mOutputStartIndex += out_size;
				}
			}
			else
			{
				// Treat this as fatal.
				if(mOwner)
				{
					mOwner->socketError(status);
				}
				result = false;
			}
		}
	}

	return result;
}

bool LLPluginMessagePipe::pumpInput(F64 timeout)
{
	bool result = true;

	if(mSocket)
	{
		if(timeout != 0.0f)
		{
			if (LLApp::instance()->isExiting())
			{
				LL_INFOS("PluginSocket") << "Skip sleep: viewer quitting" << LL_ENDL;
				return false;
			}

			S32 sleep_ms = llclamp((S32)(timeout * 1000.0f), 1, 250);  // Cap at quarter second
			ms_sleep(sleep_ms);
		}

		// Check for incoming messages
		char input_buf[1024];
		while(1)
		{
			S32 size = sizeof(input_buf);
			const LLSocket::IO status = mSocket->recv(input_buf, size);

			if(size > 0)
			{
				LLMutexLock lock(&mInputMutex);
				mInput.append(input_buf, size);
			}

			if(status == LLSocket::IO::OK)
			{
				LL_DEBUGS("PluginSocket") << "success, read " << size << LL_ENDL;

				if(size != (S32)sizeof(input_buf))
				{
					// This was a short read, so we're done.
					break;
				}
			}
			else if(status == LLSocket::IO::WOULD_BLOCK)
			{
				// S24 not logged: hit on most pumps
				break;
			}
			else
			{
				// CLOSED is what we normally expect when a plugin exits. Anything else is fatal too.
				if(mOwner)
				{
					mOwner->socketError(status);
				}
				result = false;
				break;
			}
		}

		processInput();
	}

	return result;
}

void LLPluginMessagePipe::processInput(void)
{
	// Look for input delimiter(s) in the input buffer.
    size_t delim;
	mInputMutex.lock();
	while((delim = mInput.find(MESSAGE_DELIMITER)) != std::string::npos)
	{	
		// Let the owner process this message
		if (mOwner)
		{
			// Pull the message out of the input buffer before calling receiveMessageRaw.
			// It's now possible for this function to get called recursively (in the case where the plugin makes a blocking request)
			// and this guarantees that the messages will get dequeued correctly.
			std::string message(mInput, 0, delim);
			mInput.erase(0, delim + 1);
			mInputMutex.unlock();
			mOwner->receiveMessageRaw(message);
			mInputMutex.lock();
		}
		else
		{
			// S24 : no owner to deliver this message to - drop it and keep
			// consuming the buffer anyway, otherwise this delimiter is
			// found again next iteration and the loop spins forever.
			LL_WARNS("Plugin") << "!mOwner" << LL_ENDL;
			mInput.erase(0, delim + 1);
		}
	}
	mInputMutex.unlock();
}

