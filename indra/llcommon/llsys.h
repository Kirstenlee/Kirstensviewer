/**
 * @file llsys.h
 * @brief System information debugging classes.
 *
 * $LicenseInfo:firstyear=2001&license=viewerlgpl$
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

#ifndef LL_SYS_H
#define LL_SYS_H

#include "llsd.h"
#include "llsingleton.h"
#include <string>

// +-------------------------------------------------------------------------+
// | LLSYS                                                                   |
// |   What the viewer is running on, and gzip file helpers.                 |
// |                                                                         |
// |   [LL] Linden code kept, [S24] written for S24                          |
// |                                                                         |
// |   OPERATING SYSTEM                                                      |
// |   PROCESSOR                                                             |
// |   MEMORY                                                                |
// |   FILE COMPRESSION                                                      |
// +-------------------------------------------------------------------------+

// +-------------------------------------------------------------------------+
// | OPERATING SYSTEM                                                        |
// +-------------------------------------------------------------------------+

class LL_COMMON_API LLOSInfo : public LLSingleton<LLOSInfo>
{
    LLSINGLETON(LLOSInfo);
public:
    // [LL] Name, release, architecture and build.
    const std::string& getOSString() const;
    // [LL] The same without the build.
    const std::string& getOSStringSimple() const;
    // [LL] major.minor.build
    const std::string& getOSVersionString() const;
    // [S24] Always 64.
    const S32 getOSBitness() const;

    S32 mMajorVer;
    S32 mMinorVer;
    S32 mBuild;

private:
    std::string mOSString;
    std::string mOSStringSimple;
    std::string mOSVersionString;
};

// +-------------------------------------------------------------------------+
// | PROCESSOR                                                               |
// +-------------------------------------------------------------------------+

class LL_COMMON_API LLCPUInfo
{
public:
    LLCPUInfo();

    // [LL] Brand name and clock speed.
    std::string getCPUString() const;
    // [LL] Instruction sets, for viewer statistics.
    const LLSD& getSSEVersions() const;
    const LLSD& getSIMDVersions() const;

    bool hasSSE() const;
    bool hasSSE2() const;
    F64 getMHz() const;

    // [LL] Family is "AMD Duron" or "Intel Pentium Pro".
    const std::string& getFamily() const { return mFamily; }

private:
    bool mHasSSE;
    bool mHasSSE2;
    F64 mCPUMHz;
    std::string mFamily;
    std::string mCPUString;
    LLSD mSSEVersions;
    LLSD mSIMDVersions;
};

// +-------------------------------------------------------------------------+
// | MEMORY                                                                  |
// +-------------------------------------------------------------------------+

class LL_COMMON_API LLMemoryInfo
{
public:
    LLMemoryInfo();

    // [LL] Installed memory.
    U32Kilobytes getPhysicalMemoryKB() const;
    // [LL] Free physical memory now.
    static void getAvailableMemoryKB(U32Kilobytes& avail_mem_kb);

private:
    U32Kilobytes mPhysicalKB;
};

// +-------------------------------------------------------------------------+
// | FILE COMPRESSION                                                        |
// +-------------------------------------------------------------------------+

// [LL] gunzip srcfile into dstfile.  Returns false on error.
bool LL_COMMON_API gunzip_file(const std::string& srcfile, const std::string& dstfile);
// [LL] gzip srcfile into dstfile.  Returns false on error.
bool LL_COMMON_API gzip_file(const std::string& srcfile, const std::string& dstfile);

extern LL_COMMON_API LLMemoryInfo gSysMemory;
extern LL_COMMON_API LLCPUInfo gSysCPU;

#endif // LL_LLSYS_H
