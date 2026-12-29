/**
 * @file llsys.cpp
 * @brief Implementation of the basic system query functions.
 *
 * $LicenseInfo:firstyear=2002&license=viewerlgpl$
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

#include "llwin32headers.h"
#include <vector>

#include "linden_common.h"

#include "llsys.h"

#include "zlib/zlib.h"

#include "llprocessor.h"
#include "llformat.h"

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

LLCPUInfo gSysCPU;
LLMemoryInfo gSysMemory;

// +-------------------------------------------------------------------------+
// | OPERATING SYSTEM                                                        |
// +-------------------------------------------------------------------------+

namespace
{
    const wchar_t* const WINDOWS_VERSION_KEY = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

    // [S24] A text value from the Windows version key, empty if it is not there.
    std::string readVersionString(const wchar_t* name)
    {
        wchar_t value[64] = {};
        DWORD size = sizeof(value);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, WINDOWS_VERSION_KEY, name, RRF_RT_REG_SZ,
                         nullptr, value, &size) != ERROR_SUCCESS)
        {
            return std::string();
        }
        return ll_convert<std::string>(std::wstring(value));
    }

    // [S24] A number from the Windows version key, or the fallback.
    DWORD readVersionNumber(const wchar_t* name, DWORD fallback)
    {
        DWORD value = 0;
        DWORD size = sizeof(value);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, WINDOWS_VERSION_KEY, name, RRF_RT_REG_DWORD,
                         nullptr, &value, &size) != ERROR_SUCCESS)
        {
            return fallback;
        }
        return value;
    }

    // [LL] Build number of kernel32.dll, used only if the registry gives none.
    S32 kernelFileBuild()
    {
        const auto system = L"kernel32.dll";
        DWORD dummy;
        const auto info_size = ::GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, system, &dummy);
        if (info_size == 0)
        {
            return 0;
        }

        std::vector<char> buffer(info_size);
        ::GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, system, dummy, info_size, buffer.data());

        void* info = nullptr;
        UINT size = 0;
        ::VerQueryValueW(buffer.data(), L"\\", &info, &size);
        if (info == nullptr || size < sizeof(VS_FIXEDFILEINFO))
        {
            return 0;
        }
        return HIWORD(static_cast<const VS_FIXEDFILEINFO*>(info)->dwFileVersionLS);
    }
}

// [S24] Names Windows from its own version key, so new releases need no table here.
LLOSInfo::LLOSInfo()
{
    mMajorVer = readVersionNumber(L"CurrentMajorVersionNumber", 10);
    mMinorVer = readVersionNumber(L"CurrentMinorVersionNumber", 0);
    mBuild = atoi(readVersionString(L"CurrentBuildNumber").c_str());
    if (mBuild == 0)
    {
        mBuild = kernelFileBuild();
    }

    // The first word must stay "Microsoft": the locale string is named from it.
    mOSStringSimple = "Microsoft Windows ";
    if (mBuild >= 10240)
    {
        // Windows 11 still reports version 10.0, only the build tells them apart.
        mOSStringSimple += mBuild >= 22000 ? "11 " : "10 ";

        // ProductName is not used: on Windows 11 it can still say Windows 10.
        std::string release = readVersionString(L"DisplayVersion");
        if (release.empty())
        {
            release = readVersionString(L"ReleaseId"); // releases before 20H2
        }
        if (!release.empty())
        {
            mOSStringSimple += release + " ";
        }
    }
    mOSStringSimple += "64-bit";

    // The update revision is shown to the user only, it is not part of the strings sent to servers.
    mOSString = mOSStringSimple;
    if (mBuild > 0)
    {
        const DWORD revision = readVersionNumber(L"UBR", 0);
        mOSString += revision > 0 ? llformat(" (Build %d.%u)", mBuild, (U32)revision)
                                  : llformat(" (Build %d)", mBuild);
    }

    mOSVersionString = llformat("%d.%d.%d", mMajorVer, mMinorVer, mBuild);
}

// [LL] Name, release, architecture and build.
const std::string& LLOSInfo::getOSString() const
{
    return mOSString;
}

// [LL] The same without the build.
const std::string& LLOSInfo::getOSStringSimple() const
{
    return mOSStringSimple;
}

// [LL] major.minor.build
const std::string& LLOSInfo::getOSVersionString() const
{
    return mOSVersionString;
}

// [S24] The viewer is 64-bit only.
const S32 LLOSInfo::getOSBitness() const
{
    return 64;
}

// +-------------------------------------------------------------------------+
// | PROCESSOR                                                               |
// +-------------------------------------------------------------------------+

// [LL] Reads the processor once, at start-up.
LLCPUInfo::LLCPUInfo()
{
    std::ostringstream out;
    LLProcessorInfo proc;
    mHasSSE = proc.hasSSE();
    mHasSSE2 = proc.hasSSE2();
    mCPUMHz = (F64)proc.getCPUFrequency();
    mFamily = proc.getCPUFamilyName();
    mCPUString = "Unknown";

    out << proc.getCPUBrandName();
    if (200 < mCPUMHz && mCPUMHz < 10000)           // *NOTE: cpu speed is often way wrong, do a sanity check
    {
        out << " (" << mCPUMHz << " MHz)";
    }
    mCPUString = out.str();
    LLStringUtil::trim(mCPUString);

    if (mHasSSE)
    {
        mSSEVersions.append("1");
    }
    if (mHasSSE2)
    {
        mSSEVersions.append("2");
    }
    if (proc.hasSSE3())
    {
        mSSEVersions.append("3");
    }
    if (proc.hasSSE3S())
    {
        mSSEVersions.append("3S");
    }
    if (proc.hasSSE41())
    {
        mSSEVersions.append("4.1");
    }
    if (proc.hasSSE42())
    {
        mSSEVersions.append("4.2");
    }
    if (proc.hasSSE4a())
    {
        mSSEVersions.append("4a");
    }

    // [S24] AVX is a fixed baseline requirement, not detected.
    mSIMDVersions.append("AVX");
}

// [LL]
bool LLCPUInfo::hasSSE() const
{
    return mHasSSE;
}

// [LL]
bool LLCPUInfo::hasSSE2() const
{
    return mHasSSE2;
}

// [LL]
F64 LLCPUInfo::getMHz() const
{
    return mCPUMHz;
}

// [LL] Brand name and clock speed.
std::string LLCPUInfo::getCPUString() const
{
    return mCPUString;
}

// [LL] For viewer statistics.
const LLSD& LLCPUInfo::getSSEVersions() const
{
    return mSSEVersions;
}

// [S24] For viewer statistics.
const LLSD& LLCPUInfo::getSIMDVersions() const
{
    return mSIMDVersions;
}

// +-------------------------------------------------------------------------+
// | MEMORY                                                                  |
// +-------------------------------------------------------------------------+

namespace
{
    // [S24] Current system memory figures, all zero if Windows cannot say.
    MEMORYSTATUSEX systemMemory()
    {
        MEMORYSTATUSEX state = {};
        state.dwLength = sizeof(state);
        GlobalMemoryStatusEx(&state);
        return state;
    }
}

// [S24] Installed memory does not change, so it is read once.
LLMemoryInfo::LLMemoryInfo()
:   mPhysicalKB((U32)(systemMemory().ullTotalPhys / 1024))
{
}

// [LL] Installed memory. Windows reports slightly less than is fitted, hence the extra megabyte.
U32Kilobytes LLMemoryInfo::getPhysicalMemoryKB() const
{
    U32Kilobytes physical = mPhysicalKB;
    physical += U32Megabytes(1);
    return physical;
}

// [S24] Free physical memory now. Called several times a second, so it reads only that.
//static
void LLMemoryInfo::getAvailableMemoryKB(U32Kilobytes& avail_mem_kb)
{
    avail_mem_kb = U32Kilobytes((U32)(systemMemory().ullAvailPhys / 1024));
}

// +-------------------------------------------------------------------------+
// | FILE COMPRESSION                                                        |
// +-------------------------------------------------------------------------+

// [LL] Unpacks to a temporary file, which replaces dstfile only if every byte arrived.
bool gunzip_file(const std::string& srcfile, const std::string& dstfile)
{
    const S32 UNCOMPRESS_BUFFER_SIZE = 32768;
    const std::string tmpfile = dstfile + ".t";
    bool retval = false;
    bool made_tmp = false;
    int zip_error = Z_OK;
    gzFile src = NULL;
    U8 buffer[UNCOMPRESS_BUFFER_SIZE];
    LLFILE *dst = NULL;
    S32 bytes = 0;

    std::wstring utf16filename = ll_convert<std::wstring>(srcfile);
    src = gzopen_w(utf16filename.c_str(), "rb");

    if (! src) goto err;
    dst = LLFile::fopen(tmpfile, "wb");     /* Flawfinder: ignore */
    if (! dst) goto err;
    made_tmp = true;
    do
    {
        bytes = gzread(src, buffer, UNCOMPRESS_BUFFER_SIZE);
        if (bytes < 0) // [S24] damaged data
        {
            LL_WARNS() << "Cannot unpack " << srcfile << ": " << gzerror(src, &zip_error) << LL_ENDL;
            goto err;
        }
        size_t nwrit = fwrite(buffer, sizeof(U8), bytes, dst);
        if (nwrit < (size_t) bytes)
        {
            LL_WARNS() << "Short write on " << tmpfile << ": Wrote " << nwrit << " of " << bytes << " bytes." << LL_ENDL;
            goto err;
        }
    } while(gzeof(src) == 0);

    // [S24] a cut off or checksum failed file still returns data, only the error state shows it
    gzerror(src, &zip_error);
    if (zip_error != Z_OK)
    {
        LL_WARNS() << "Incomplete or damaged file " << srcfile << LL_ENDL;
        goto err;
    }
    {
        // [S24] a full disk can first show here
        const int closed = fclose(dst);
        dst = NULL;
        if (closed != 0)
        {
            LL_WARNS() << "Error writing " << tmpfile << LL_ENDL;
            goto err;
        }
    }
    if (LLFile::rename(tmpfile, dstfile) == -1) goto err;       /* Flawfinder: ignore */
    retval = true;
err:
    if (src != NULL) gzclose(src);
    if (dst != NULL) fclose(dst);
    if (!retval && made_tmp) LLFile::remove(tmpfile, ENOENT);
    return retval;
}

// [LL] Compresses to a temporary file, which replaces dstfile only if every byte was written.
bool gzip_file(const std::string& srcfile, const std::string& dstfile)
{
    const S32 COMPRESS_BUFFER_SIZE = 32768;
    const std::string tmpfile = dstfile + ".t";
    bool retval = false;
    bool made_tmp = false;
    U8 buffer[COMPRESS_BUFFER_SIZE];
    gzFile dst = NULL;
    LLFILE *src = NULL;
    S32 bytes = 0;

    std::wstring utf16filename = ll_convert<std::wstring>(tmpfile);
    dst = gzopen_w(utf16filename.c_str(), "wb");

    if (! dst) goto err;
    made_tmp = true;
    src = LLFile::fopen(srcfile, "rb");     /* Flawfinder: ignore */
    if (! src) goto err;

    while ((bytes = (S32)fread(buffer, sizeof(U8), COMPRESS_BUFFER_SIZE, src)) > 0)
    {
        if (gzwrite(dst, buffer, bytes) <= 0)
        {
            LL_WARNS() << "gzwrite failed: " << gzerror(dst, NULL) << LL_ENDL;
            goto err;
        }
    }

    if (ferror(src))
    {
        LL_WARNS() << "Error reading " << srcfile << LL_ENDL;
        goto err;
    }

    {
        // [S24] the last of the data is written by the close
        const int closed = gzclose(dst);
        dst = NULL;
        if (closed != Z_OK)
        {
            LL_WARNS() << "Error writing " << tmpfile << LL_ENDL;
            goto err;
        }
    }
    if (LLFile::rename(tmpfile, dstfile) == -1) goto err;       /* Flawfinder: ignore */
    retval = true;
 err:
    if (src != NULL) fclose(src);
    if (dst != NULL) gzclose(dst);
    if (!retval && made_tmp) LLFile::remove(tmpfile, ENOENT);
    return retval;
}
