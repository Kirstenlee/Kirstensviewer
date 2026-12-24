/**
 * @file dxbc7jobqueue.h
 * @brief Queue for BC7 compression and upload
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

// [S24] Waiting BC7 jobs: largest first with a turn for the oldest, cancellable, and capped by the bytes
// of source pixels held. Plain data only, so nothing here can touch a reference count off the main thread.
class DXBC7JobQueue
{
public:
    struct Job
    {
        uint64_t id = 0;                 // unique and increasing, so also the age
        uint32_t generation = 0;
        int components = 0;
        int width = 0;
        int height = 0;
        std::vector<uint8_t> source;     // width * height * components bytes (empty when gpu is set)
        std::shared_ptr<void> gpu;       // [S24] decoded mips kept in GPU memory (KVJ2KGpuHold), instead of source
        size_t gpuBytes = 0;             // device memory that handle keeps alive, counted against the waiting cap
        std::atomic<bool> dead{ false }; // cancelled after a worker took it
    };
    using JobPtr = std::shared_ptr<Job>;

    struct Result
    {
        uint64_t jobId = 0;
        uint32_t generation = 0;
        std::vector<std::vector<uint8_t>> mipBytes; // empty: the job failed
        std::vector<int> mipWidths;
        std::vector<int> mipHeights;
    };

    // every kOldestTurn-th take() serves the oldest job, so small textures cannot wait for ever
    static constexpr unsigned kOldestTurn = 4;

    explicit DXBC7JobQueue(size_t max_waiting_bytes) : mMaxBytes(max_waiting_bytes) {}

    // Returns the ids dropped to get back under the byte cap, smallest first. At least one job is kept.
    std::vector<uint64_t> push(const JobPtr& job)
    {
        std::vector<uint64_t> dropped;
        std::lock_guard<std::mutex> lock(mMutex);
        mBytes += job->source.size() + job->gpuBytes;
        mWaiting[job->id] = job;
        mBySize.insert(sizeKey(*job));
        while (mBytes > mMaxBytes && mWaiting.size() > 1)
        {
            const uint64_t id = mBySize.begin()->second;
            removeLocked(id);
            dropped.push_back(id);
        }
        return dropped;
    }

    // the next job for a worker, or null
    JobPtr take()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mWaiting.empty())
        {
            return JobPtr();
        }
        const uint64_t id = (++mTakes % kOldestTurn == 0) ? mWaiting.begin()->first : mBySize.rbegin()->second;
        return removeLocked(id);
    }

    // drops a waiting job and frees its pixels; false if a worker already has it
    bool cancel(uint64_t id)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return removeLocked(id) != nullptr;
    }

    void clear()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mWaiting.clear();
        mBySize.clear();
        mBytes = 0;
    }

    void pushResult(Result&& result)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mResults.emplace(result.jobId, std::move(result));
    }

    // oldest finished result first
    bool popResult(Result& out)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mResults.empty())
        {
            return false;
        }
        out = std::move(mResults.begin()->second);
        mResults.erase(mResults.begin());
        return true;
    }

    size_t waitingCount()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mWaiting.size();
    }

    size_t waitingBytes()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mBytes;
    }

private:
    using SizeKey = std::pair<uint64_t, uint64_t>; // texels, id

    static SizeKey sizeKey(const Job& job)
    {
        return SizeKey((uint64_t)job.width * (uint64_t)job.height, job.id);
    }

    JobPtr removeLocked(uint64_t id)
    {
        auto it = mWaiting.find(id);
        if (it == mWaiting.end())
        {
            return JobPtr();
        }
        JobPtr job = std::move(it->second);
        mWaiting.erase(it);
        mBySize.erase(sizeKey(*job));
        mBytes -= job->source.size() + job->gpuBytes; // the size cannot change while the job waits
        return job;
    }

    std::mutex mMutex;
    std::map<uint64_t, JobPtr> mWaiting;  // by id, so begin() is the oldest
    std::set<SizeKey> mBySize;
    std::map<uint64_t, Result> mResults;
    const size_t mMaxBytes;
    size_t mBytes = 0;
    unsigned mTakes = 0;
};
