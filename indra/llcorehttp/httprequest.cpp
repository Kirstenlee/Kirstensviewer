/**
 * @file httprequest.cpp
 * @brief Implementation of the HTTPRequest class
 *
 * $LicenseInfo:firstyear=2012&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2012-2013, Linden Research, Inc.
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

#include "httprequest.h"

#include "_httprequestqueue.h"
#include "_httpreplyqueue.h"
#include "_httpservice.h"
#include "_httppolicy.h"
#include "_httpoperation.h"
#include "_httpoprequest.h"
#include "_httpopcancel.h"
#include "_httpopsetget.h"

#include "lltimer.h"
#include "httpstats.h"

namespace
{

bool has_inited(false);

}

namespace LLCore
{

// ====================================
// HttpRequest Implementation
// ====================================


HttpRequest::HttpRequest()
	: mReplyQueue(),
	  mRequestQueue(NULL)
{
	mRequestQueue = HttpRequestQueue::instanceOf();
	mRequestQueue->addRef();

    mReplyQueue = std::make_shared<HttpReplyQueue>();

    HTTPStats::instance().recordHTTPRequest();
}


HttpRequest::~HttpRequest()
{
	if (mRequestQueue)
	{
		mRequestQueue->release();
		mRequestQueue = NULL;
	}

    mReplyQueue.reset();
}


// ====================================
// Policy Methods
// ====================================


HttpRequest::policy_t HttpRequest::createPolicyClass()
{
	if (HttpService::RUNNING == HttpService::instanceOf()->getState())
	{
		return 0;
	}
	return HttpService::instanceOf()->createPolicyClass();
}


HttpStatus HttpRequest::setStaticPolicyOption(EPolicyOption opt, policy_t pclass,
											  long value, long * ret_value)
{
	if (HttpService::RUNNING == HttpService::instanceOf()->getState())
	{
		return HttpStatus(HttpStatus::LLCORE, HE_OPT_NOT_DYNAMIC);
	}
	return HttpService::instanceOf()->setPolicyOption(opt, pclass, value, ret_value);
}


HttpStatus HttpRequest::setStaticPolicyOption(EPolicyOption opt, policy_t pclass,
											  const std::string & value, std::string * ret_value)
{
	if (HttpService::RUNNING == HttpService::instanceOf()->getState())
	{
		return HttpStatus(HttpStatus::LLCORE, HE_OPT_NOT_DYNAMIC);
	}
	return HttpService::instanceOf()->setPolicyOption(opt, pclass, value, ret_value);
}

HttpStatus HttpRequest::setStaticPolicyOption(EPolicyOption opt, policy_t pclass, policyCallback_t value, policyCallback_t * ret_value)
{
	if (HttpService::RUNNING == HttpService::instanceOf()->getState())
	{
		return HttpStatus(HttpStatus::LLCORE, HE_OPT_NOT_DYNAMIC);
	}

	return HttpService::instanceOf()->setPolicyOption(opt, pclass, value, ret_value);
}

HttpHandle HttpRequest::setPolicyOption(EPolicyOption opt, policy_t pclass,
										long value, HttpHandler::ptr_t handler)
{
	HttpStatus status;

    HttpOpSetGet::ptr_t op = std::make_shared<HttpOpSetGet>();
	if (! (status = op->setupSet(opt, pclass, value)))
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	op->setReplyPath(mReplyQueue, handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
	return op_handle;
}


HttpHandle HttpRequest::setPolicyOption(EPolicyOption opt, policy_t pclass,
										const std::string & value, HttpHandler::ptr_t handler)
{
	HttpStatus status;

    HttpOpSetGet::ptr_t op = std::make_shared<HttpOpSetGet>();
	if (! (status = op->setupSet(opt, pclass, value)))
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	op->setReplyPath(mReplyQueue, handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
	return op_handle;
}


// ====================================
// Request Methods
// ====================================


HttpStatus HttpRequest::getStatus() const
{
	return mLastReqStatus;
}


HttpHandle HttpRequest::requestGet(policy_t policy_id,
								   const std::string & url,
                                   const HttpOptions::ptr_t & options,
								   const HttpHeaders::ptr_t & headers,
								   HttpHandler::ptr_t user_handler)
{
	HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
	op->setupGet(policy_id, url, options, headers);
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
    return op_handle;
}


HttpHandle HttpRequest::requestGetByteRange(policy_t policy_id,
											const std::string & url,
											size_t offset,
											size_t len,
                                            const HttpOptions::ptr_t & options,
											const HttpHeaders::ptr_t & headers,
											HttpHandler::ptr_t user_handler)
{
	HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
	op->setupGetByteRange(policy_id, url, offset, len, options, headers);
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
	return op_handle;
}


HttpHandle HttpRequest::requestPost(policy_t policy_id,
									const std::string & url,
									BufferArray * body,
                                    const HttpOptions::ptr_t & options,
									const HttpHeaders::ptr_t & headers,
									HttpHandler::ptr_t user_handler)
{
	HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
	op->setupPost(policy_id, url, body, options, headers);
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
	return op_handle;
}


HttpHandle HttpRequest::requestPut(policy_t policy_id,
								   const std::string & url,
								   BufferArray * body,
                                   const HttpOptions::ptr_t & options,
								   const HttpHeaders::ptr_t & headers,
								   HttpHandler::ptr_t user_handler)
{
	HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
	op->setupPut(policy_id, url, body, options, headers);
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}
	
	mLastReqStatus = status;
    return op_handle;
}

HttpHandle HttpRequest::requestDelete(policy_t policy_id,
    const std::string & url,
    const HttpOptions::ptr_t & options,
    const HttpHeaders::ptr_t & headers,
    HttpHandler::ptr_t user_handler)
{
    HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
    op->setupDelete(policy_id, url, options, headers);
    op->setReplyPath(mReplyQueue, user_handler);
    // the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
    const HttpHandle op_handle = op->getHandle();
    if (!(status = mRequestQueue->addOp(op)))			// transfers refcount
    {
        mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
    }

    mLastReqStatus = status;
    return op_handle;
}

HttpHandle HttpRequest::requestPatch(policy_t policy_id,
    const std::string & url,
    BufferArray * body,
    const HttpOptions::ptr_t & options,
    const HttpHeaders::ptr_t & headers,
    HttpHandler::ptr_t user_handler)
{
    HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
    op->setupPatch(policy_id, url, body, options, headers);
    op->setReplyPath(mReplyQueue, user_handler);
    // the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
    const HttpHandle op_handle = op->getHandle();
    if (!(status = mRequestQueue->addOp(op)))			// transfers refcount
    {
        mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
    }

    mLastReqStatus = status;
    return op_handle;
}

HttpHandle HttpRequest::requestCopy(policy_t policy_id,
    const std::string & url,
    const HttpOptions::ptr_t & options,
    const HttpHeaders::ptr_t & headers,
    HttpHandler::ptr_t user_handler)
{
    HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
    op->setupCopy(policy_id, url, options, headers);
    op->setReplyPath(mReplyQueue, user_handler);
    // the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
    const HttpHandle op_handle = op->getHandle();
    if (!(status = mRequestQueue->addOp(op)))			// transfers refcount
    {
        mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
    }

    mLastReqStatus = status;
    return op_handle;

}

HttpHandle HttpRequest::requestMove(policy_t policy_id,
    const std::string & url,
    const HttpOptions::ptr_t & options,
    const HttpHeaders::ptr_t & headers,
    HttpHandler::ptr_t user_handler)
{
    HttpStatus status;

    HttpOpRequest::ptr_t op = std::make_shared<HttpOpRequest>();
    op->setupMove(policy_id, url, options, headers);
    op->setReplyPath(mReplyQueue, user_handler);
    // the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
    const HttpHandle op_handle = op->getHandle();
    if (!(status = mRequestQueue->addOp(op)))			// transfers refcount
    {
        mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
    }

    mLastReqStatus = status;
    return op_handle;
}


HttpStatus HttpRequest::update(long usecs)
{
	HttpOperation::ptr_t op;
	
	if (usecs)
	{
		// a local reference keeps the queue valid even if a handler callback destroys this HttpRequest
		HttpReplyQueue::ptr_t queue(mReplyQueue);
		const HttpTime limit(totalTime() + HttpTime(usecs));
		while (limit >= totalTime() && (op = queue->fetchOp()))
		{
			// Process operation
			op->visitNotifier(this);
			op->releaseReplyPath();
		
			// We're done with the operation
            op.reset();
		}
	}
	else
	{
		// Same as above, just no time limit
		HttpReplyQueue::OpContainer replies;
		mReplyQueue->fetchAll(replies);
		if (! replies.empty())
		{
			for (HttpReplyQueue::OpContainer::iterator iter(replies.begin());
				 replies.end() != iter;
				 ++iter)
			{
				// Swap op pointer for NULL;
                op.reset();
                op.swap(*iter);
			
				// Process operation
				op->visitNotifier(this);
				op->releaseReplyPath();
		
				// We're done with the operation
			}
		}
	}
	
	return HttpStatus();
}




// ====================================
// Request Management Methods
// ====================================

HttpHandle HttpRequest::requestCancel(HttpHandle request, HttpHandler::ptr_t user_handler)
{
	HttpStatus status;

    HttpOperation::ptr_t op = std::make_shared<HttpOpCancel>(request);
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
        return LLCORE_HTTP_HANDLE_INVALID;
	}

	mLastReqStatus = status;
	return op_handle;
}


// ====================================
// Utility Methods
// ====================================

HttpStatus HttpRequest::createService()
{
	HttpStatus status;

	if (! has_inited)
	{
		HttpRequestQueue::init();
		HttpRequestQueue * rq = HttpRequestQueue::instanceOf();
		HttpService::init(rq);
        HTTPStats::createInstance();
		has_inited = true;
	}
	
	return status;
}


HttpStatus HttpRequest::destroyService()
{
	HttpStatus status;

	if (has_inited)
	{
		// S24 : the worker thread calls HTTPStats::instance(), so stop it before
		// the stats singleton is deleted
		HttpService::term();
		HTTPStats::deleteSingleton();
		HttpRequestQueue::term();
		has_inited = false;
	}
	
	return status;
}


HttpStatus HttpRequest::startThread()
{
	HttpStatus status;

	HttpService::instanceOf()->startThread();
	
	return status;
}


HttpHandle HttpRequest::requestStopThread(HttpHandler::ptr_t user_handler)
{
	HttpStatus status;
	HttpHandle handle(LLCORE_HTTP_HANDLE_INVALID);

    HttpOperation::ptr_t op = std::make_shared<HttpOpStop>();
	op->setReplyPath(mReplyQueue, user_handler);
	// the handle is created before the op is visible to the worker thread; creating it afterwards races the worker
	const HttpHandle op_handle = op->getHandle();
	if (! (status = mRequestQueue->addOp(op)))			// transfers refcount
	{
		mLastReqStatus = status;
		return handle;
	}

	mLastReqStatus = status;
	handle = op_handle;

	return handle;
}


}   // end namespace LLCore

