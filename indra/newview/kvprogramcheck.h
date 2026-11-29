/**
 * @file kvprogramcheck.h
 * @brief Digital signature and SHA-256 of the running program, for the About window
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

#include "llmutex.h"
#include "llthread.h"

#include <string>

// What is known about the running program file.
struct KVProgramInfo
{
    enum class Signature
    {
        Checking,       // not worked out yet
        Verified,       // signed, and Windows verifies the signature
        Unsigned,       // the file carries no digital signature
        Invalid         // signed, but Windows does not accept the signature (changed file, untrusted certificate...)
    };

    Signature signature = Signature::Checking;
    std::string publisher;      // who the certificate was issued to
    std::string issuer;         // who issued the certificate
    std::string validFrom;      // the certificate's start date
    std::string validUntil;     // the certificate's end date
    S32 daysLeft = 0;           // days until the certificate ends; negative once it has ended
    bool haveDaysLeft = false;
    std::string keyInfo;        // for example "RSA, 3072 bits"
    std::string serial;         // the certificate's serial number, in hex groups
    std::string note;           // for an invalid or unsigned file: what Windows said
    std::string sha256;         // lower-case hex, empty until the hash is finished
    F32 hashProgress = 0.f;     // 0 to 1
    bool finished = false;      // both the signature check and the hash are done (or failed)
};

// +--------------------------------------------------------------------------+
// | KVProgramCheck - looks at the running .exe on a worker thread: checks    |
// | its Authenticode signature with the Windows trust functions, then works  |
// | out its SHA-256 in chunks so the window can show progress. The finished  |
// | result is kept for the rest of the session. Nothing here touches the     |
// | network or the file.                                                     |
// +--------------------------------------------------------------------------+
class KVProgramCheck : public LLThread
{
public:
    KVProgramCheck();
    ~KVProgramCheck() override;

    void run() override;

    // [S24] what is known so far; safe to call from the main thread while the thread works
    KVProgramInfo snapshot();

    // [S24] the result of an earlier, finished check this session; false when there is none yet
    static bool cachedResult(KVProgramInfo& out);

private:
    void checkSignature(const std::wstring& path);
    void hashFile(const std::wstring& path);

    LLMutex mMutex;
    KVProgramInfo mInfo;
};
