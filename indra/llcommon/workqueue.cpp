/**
 * @file   workqueue.cpp
 * @author Nat Goodspeed
 * @date   2021-10-06
 * @brief  Implementation for WorkQueue.
 * 
 * $LicenseInfo:firstyear=2021&license=viewerlgpl$
 * Copyright (c) 2021, Linden Research, Inc.
 * $/LicenseInfo$
 */

// Precompiled header
#include "linden_common.h"
// associated header
#include "workqueue.h"
// STL headers
// std headers
// external library headers
// other Linden headers
#include "llapp.h"
#include "llcoros.h"
#include LLCOROS_MUTEX_HEADER
#include "llerror.h"
#include "llevents.h"
#include "llexception.h"
#include "stringize.h"

using Mutex = LLCoros::Mutex;
using Lock  = LLCoros::LockType;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// workqueue: named queues that pass work between threads.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: QUEUE BASE, FAULT HANDLING, DISPATCH, WORK QUEUE,
//           WORK SCHEDULE

// +-------------------------------------------------------------------------+
// | QUEUE BASE - lifetime and run loops                                     |
// +-------------------------------------------------------------------------+

// [LL] Name the queue; auto_shutdown closes it when the app stops running.
LL::WorkQueueBase::WorkQueueBase(const std::string& name, bool auto_shutdown)
  : super(makeName(name))
{
    if (auto_shutdown)
    {
        // Register for "LLApp" events so we can implicitly close() on viewer shutdown
        std::string listener_name = "WorkQueue:" + getKey();
        LLEventPumps::instance().obtain("LLApp").listen(
            listener_name,
            [this](const LLSD& stat)
            {
                std::string status(stat["status"]);
                if (status != "running")
                {
                    // Viewer is shutting down, close this queue
                    LL_DEBUGS("WorkQueue") << getKey() << " closing on app shutdown" << LL_ENDL;
                    close();
                }
                return false;
            });

        // Store the listener name so we can unregister in the destructor
        mListenerName = listener_name;
    }
}

// [LL] Drop the shutdown listener.
LL::WorkQueueBase::~WorkQueueBase()
{
    if (!mListenerName.empty() && !LLEventPumps::wasDeleted())
    {
        LLEventPumps::instance().obtain("LLApp").stopListening(mListenerName);
    }
}

// [LL] Block and run work until closed and drained.
void LL::WorkQueueBase::runUntilClose()
{
    try
    {
        for (;;)
        {
            callWork(pop_());
        }
    }
    catch (const Closed&)
    {
    }
}

// [LL] Run everything ready now.
bool LL::WorkQueueBase::runPending()
{
    for (Work work; tryPop_(work); )
    {
        callWork(work);
    }
    return ! done();
}

// [LL] Run ready work until the deadline.
bool LL::WorkQueueBase::runUntil(const TimePoint& until)
{
    for (Work work; TimePoint::clock::now() < until && tryPop_(work); )
    {
        callWork(work);
    }
    return ! done();
}

// [LL] A unique name for anonymous queues.
std::string LL::WorkQueueBase::makeName(const std::string& name)
{
    if (! name.empty())
        return name;

    static U32 discriminator = 0;
    static Mutex mutex;
    U32 num;
    {
        // Protect discriminator from concurrent access by different threads.
        // It can't be thread_local, else two racing threads will come up with
        // the same name.
        Lock lk(mutex);
        num = discriminator++;
    }
    return STRINGIZE("WorkQueue" << num);
}

// +-------------------------------------------------------------------------+
// | FAULT HANDLING                                                          |
// +-------------------------------------------------------------------------+

namespace
{
    static const U32 STATUS_MSC_EXCEPTION = 0xE06D7363; // compiler specific

    // [S24] Which faults in queued work are caught. The fault address can only be read here.
    U32 exception_filter(U32 code, struct _EXCEPTION_POINTERS* exception_infop, void*& out_address)
    {
        // no _resetstkoflw, so the guard page is gone: let it crash
        if (code == EXCEPTION_STACK_OVERFLOW)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        if (code == STATUS_MSC_EXCEPTION)
        {
            // C++ exception, go on
            return EXCEPTION_CONTINUE_SEARCH;
        }
        // LL_ERRS crashes by writing to a non-canonical address, reported as ~0: keep it fatal
        if (code == EXCEPTION_ACCESS_VIOLATION && exception_infop && exception_infop->ExceptionRecord
            && exception_infop->ExceptionRecord->NumberParameters >= 2
            && exception_infop->ExceptionRecord->ExceptionInformation[1] == ~ULONG_PTR(0))
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        if (exception_infop && exception_infop->ExceptionRecord)
        {
            out_address = exception_infop->ExceptionRecord->ExceptionAddress;
        }
        return EXCEPTION_EXECUTE_HANDLER;
    }

    // [LL] Log and swallow LLContinueError. SEH and C++ handlers cannot share a function.
    void cpphandle(const LL::WorkQueueBase::Work& work)
    {
        try
        {
            work();
        }
        catch (const LLContinueError&)
        {
            // Any uncaught exception derived from LLContinueError will be caught
            // here and logged. This coroutine will terminate but the rest of the
            // viewer will carry on.
            LOG_UNHANDLED_EXCEPTION(STRINGIZE("LLContinue in work queue"));
        }
    }

    // [S24] Turn a structured exception into a std::exception.
    void sehandle(const LL::WorkQueueBase::Work& work)
    {
        U32 seh_code = 0;
        void* seh_address = nullptr;
        __try
        {
            cpphandle(work);
        }
        __except (seh_code = GetExceptionCode(), exception_filter(seh_code, GetExceptionInformation(), seh_address))
        {
            // convert to a C++ exception carrying the fault address
            char integer_string[512];
            snprintf(integer_string, sizeof(integer_string), "SEH exception 0x%08lX at address %p", seh_code, seh_address);
            throw std::exception(integer_string);
        }
    }
} // anonymous namespace

// +-------------------------------------------------------------------------+
// | DISPATCH                                                                |
// +-------------------------------------------------------------------------+

// [S24] A throwing or faulting item is logged and the loop carries on. Best effort:
// under /EHsc a fault skips destructors, so a lock held by the item can stay held.
void LL::WorkQueueBase::callWork(const Work& work)
{
    try
    {
        sehandle(work);
    }
    catch (const std::exception&)
    {
        LOG_UNHANDLED_EXCEPTION(STRINGIZE("queued work on \"" << getKey() << "\""));
    }
}

// [LL] Fatal error for header templates.
void LL::WorkQueueBase::error(const std::string& msg)
{
    LL_ERRS("WorkQueue") << msg << LL_ENDL;
}

// +-------------------------------------------------------------------------+
// | WORK QUEUE - first in, first out                                        |
// +-------------------------------------------------------------------------+

// [LL] Bounded queue.
LL::WorkQueue::WorkQueue(const std::string& name, size_t capacity, bool auto_shutdown):
    super(name, auto_shutdown),
    mQueue(capacity)
{
}

// [LL] Stop accepting work.
void LL::WorkQueue::close()
{
    mQueue.close();
}

// [LL] Items waiting.
size_t LL::WorkQueue::size()
{
    return mQueue.size();
}

// [LL] No longer accepting work.
bool LL::WorkQueue::isClosed()
{
    return mQueue.isClosed();
}

// [LL] Closed and drained.
bool LL::WorkQueue::done()
{
    return mQueue.done();
}

// [LL] Blocks while full; false once closed.
bool LL::WorkQueue::post(const Work& callable)
{
    try
    {
        return mQueue.pushIfOpen(callable);
    }
    catch (std::bad_alloc&)
    {
        LLError::LLUserWarningMsg::showOutOfMemory();
        LL_ERRS("WorkQueue") << "Bad memory allocation in WorkQueue::post" << LL_ENDL;
        return false;
    }
}

// [LL] False if full or closed.
bool LL::WorkQueue::tryPost(const Work& callable)
{
    try
    {
        return mQueue.tryPush(callable);
    }
    catch (std::bad_alloc&)
    {
        LLError::LLUserWarningMsg::showOutOfMemory();
        LL_ERRS("WorkQueue") << "Bad memory allocation in WorkQueue::tryPost" << LL_ENDL;
        return false;
    }
}

// [S24] Wait up to timeout for room.
bool LL::WorkQueue::tryPostFor(const Work& callable, std::chrono::milliseconds timeout)
{
    try
    {
        return mQueue.tryPushFor(timeout, callable);
    }
    catch (std::bad_alloc&)
    {
        LLError::LLUserWarningMsg::showOutOfMemory();
        LL_ERRS("WorkQueue") << "Bad memory allocation in WorkQueue::tryPostFor" << LL_ENDL;
        return false;
    }
}

// [S24] Post to the main loop without stalling the caller.
bool LL::WorkQueue::postToMainLoop(const Work& work)
{
    auto queue = getInstance("mainloop");
    return queue && queue->tryPostFor(work, std::chrono::milliseconds(20));
}

// [LL] Blocking pop.
LL::WorkQueue::Work LL::WorkQueue::pop_()
{
    return mQueue.pop();
}

// [LL] Non blocking pop.
bool LL::WorkQueue::tryPop_(Work& work)
{
    return mQueue.tryPop(work);
}

// +-------------------------------------------------------------------------+
// | WORK SCHEDULE - timestamped work                                        |
// +-------------------------------------------------------------------------+

// [LL] Bounded schedule.
LL::WorkSchedule::WorkSchedule(const std::string& name, size_t capacity, bool auto_shutdown):
    super(name, auto_shutdown),
    mQueue(capacity)
{
}

// [LL] Stop accepting work.
void LL::WorkSchedule::close()
{
    mQueue.close();
}

// [LL] Items waiting.
size_t LL::WorkSchedule::size()
{
    return mQueue.size();
}

// [LL] No longer accepting work.
bool LL::WorkSchedule::isClosed()
{
    return mQueue.isClosed();
}

// [LL] Closed and drained.
bool LL::WorkSchedule::done()
{
    return mQueue.done();
}

// [LL] Due now; ordered among past and future items.
bool LL::WorkSchedule::post(const Work& callable)
{
    // Use TimePoint::clock::now() instead of TimePoint's representation of
    // the epoch because this WorkSchedule may contain a mix of past-due
    // TimedWork items and TimedWork items scheduled for the future. Sift this
    // new item into the correct place.
    return post(callable, TimePoint::clock::now());
}

// [LL] Due at the given time.
bool LL::WorkSchedule::post(const Work& callable, const TimePoint& time)
{
    return mQueue.pushIfOpen(TimedWork(time, callable));
}

// [LL] False if full.
bool LL::WorkSchedule::tryPost(const Work& callable)
{
    return tryPost(callable, TimePoint::clock::now());
}

// [LL] False if full.
bool LL::WorkSchedule::tryPost(const Work& callable, const TimePoint& time)
{
    return mQueue.tryPush(TimedWork(time, callable));
}

// [LL] Blocking pop of the next due item.
LL::WorkSchedule::Work LL::WorkSchedule::pop_()
{
    return std::get<0>(mQueue.pop());
}

// [LL] Non blocking pop.
bool LL::WorkSchedule::tryPop_(Work& work)
{
    return mQueue.tryPop(work);
}
