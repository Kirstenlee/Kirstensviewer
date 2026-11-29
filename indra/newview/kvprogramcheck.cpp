/**
 * @file kvprogramcheck.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvprogramcheck.h"

#include "llwin32headers.h"
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <vector>

#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")

// +--------------------------------------------------------------------------+
// | KVProgramCheck                                                           |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr DWORD kChunkBytes = 1024 * 1024;

    // the result of the last finished check this session
    LLMutex sCacheMutex;
    KVProgramInfo sCached;
    bool sCachedValid = false;

    std::string dateText(const FILETIME& ft)
    {
        SYSTEMTIME st = {};
        if (!FileTimeToSystemTime(&ft, &st))
        {
            return std::string();
        }
        static const char* const kMonths[] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
        return llformat("%d %s %d", (S32)st.wDay, kMonths[std::min<S32>(std::max<S32>(st.wMonth, 0), 12)], (S32)st.wYear);
    }

    // "42 A6 B2 AF ..." - the serial number as the certificate dialog shows it (the bytes are stored the other way round)
    std::string serialText(const CRYPT_INTEGER_BLOB& blob)
    {
        static const char* const kHex = "0123456789ABCDEF";
        std::string s;
        for (DWORD i = blob.cbData; i > 0; --i)
        {
            const BYTE b = blob.pbData[i - 1];
            if (!s.empty()) { s += ' '; }
            s += kHex[b >> 4];
            s += kHex[b & 15];
        }
        return s;
    }

    std::string keyText(const CERT_INFO& ci)
    {
        const std::string oid = ci.SubjectPublicKeyInfo.Algorithm.pszObjId ? ci.SubjectPublicKeyInfo.Algorithm.pszObjId : "";
        const char* name = oid == "1.2.840.113549.1.1.1" ? "RSA" : (oid == "1.2.840.10045.2.1" ? "ECC" : nullptr);
        const DWORD bits = CertGetPublicKeyLength(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, const_cast<PCERT_PUBLIC_KEY_INFO>(&ci.SubjectPublicKeyInfo));
        return llformat("%s, %u bits", name ? name : oid.c_str(), (unsigned)bits);
    }

    // whole days from now to a moment (negative when it has passed)
    S32 daysUntil(const FILETIME& ft)
    {
        FILETIME now_ft;
        GetSystemTimeAsFileTime(&now_ft);
        ULARGE_INTEGER a, b;
        a.LowPart = now_ft.dwLowDateTime; a.HighPart = now_ft.dwHighDateTime;
        b.LowPart = ft.dwLowDateTime; b.HighPart = ft.dwHighDateTime;
        const LONGLONG diff = (LONGLONG)b.QuadPart - (LONGLONG)a.QuadPart;
        return (S32)(diff / (864000000000LL));   // 100 ns ticks in a day
    }

    std::string nameOf(PCCERT_CONTEXT cert, DWORD flags)
    {
        const DWORD len = CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, flags, nullptr, nullptr, 0);
        if (len <= 1)
        {
            return std::string();
        }
        std::vector<wchar_t> buf(len);
        CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, flags, nullptr, buf.data(), len);
        return ll_convert_wide_to_string(std::wstring(buf.data()));
    }
}

KVProgramCheck::KVProgramCheck()
    : LLThread("KVProgramCheck")
{
}

KVProgramCheck::~KVProgramCheck()
{
}

KVProgramInfo KVProgramCheck::snapshot()
{
    LLMutexLock lock(&mMutex);
    return mInfo;
}

// static
bool KVProgramCheck::cachedResult(KVProgramInfo& out)
{
    LLMutexLock lock(&sCacheMutex);
    if (sCachedValid)
    {
        out = sCached;
    }
    return sCachedValid;
}

void KVProgramCheck::run()
{
    wchar_t path[MAX_PATH * 2] = {};
    if (!GetModuleFileNameW(nullptr, path, (DWORD)(sizeof(path) / sizeof(path[0]))))
    {
        LLMutexLock lock(&mMutex);
        mInfo.signature = KVProgramInfo::Signature::Invalid;
        mInfo.note = "the program file could not be found";
        mInfo.finished = true;
        return;
    }

    checkSignature(path);
    if (!isQuitting())
    {
        hashFile(path);
    }

    LLMutexLock lock(&mMutex);
    mInfo.finished = true;
    if (!isQuitting() && !mInfo.sha256.empty())
    {
        LLMutexLock cache_lock(&sCacheMutex);
        sCached = mInfo;
        sCachedValid = true;
    }
}

// [S24] asks Windows whether the file's signature verifies, then reads who signed it from the signature itself.
// No revocation lookup is made, so this never goes to the network.
void KVProgramCheck::checkSignature(const std::wstring& path)
{
    KVProgramInfo::Signature result;
    std::string note;

    WINTRUST_FILE_INFO file = {};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = path.c_str();

    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA data = {};
    data.cbStruct = sizeof(data);
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &file;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    data.dwProvFlags = WTD_REVOCATION_CHECK_NONE;

    const LONG status = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &data);
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &data);

    if (status == ERROR_SUCCESS)
    {
        result = KVProgramInfo::Signature::Verified;
    }
    else if (status == TRUST_E_NOSIGNATURE || status == TRUST_E_PROVIDER_UNKNOWN || status == TRUST_E_SUBJECT_FORM_UNKNOWN)
    {
        result = KVProgramInfo::Signature::Unsigned;
        note = "This build has no digital signature. Windows may warn when it is started.";
    }
    else
    {
        result = KVProgramInfo::Signature::Invalid;
        note = llformat("Windows does not accept the signature (0x%08X)", (unsigned)status);
    }

    // who signed it, from the signature in the file (a file with none simply has nothing to read)
    std::string publisher, issuer, valid_from, valid_until, key_info, serial;
    S32 days_left = 0;
    bool have_days = false;
    if (result != KVProgramInfo::Signature::Unsigned)
    {
        HCERTSTORE store = nullptr;
        HCRYPTMSG msg = nullptr;
        if (CryptQueryObject(CERT_QUERY_OBJECT_FILE, path.c_str(), CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
                CERT_QUERY_FORMAT_FLAG_BINARY, 0, nullptr, nullptr, nullptr, &store, &msg, nullptr))
        {
            DWORD size = 0;
            if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, nullptr, &size) && size > 0)
            {
                std::vector<BYTE> buf(size);
                if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, buf.data(), &size))
                {
                    const CMSG_SIGNER_INFO* signer = (const CMSG_SIGNER_INFO*)buf.data();
                    CERT_INFO ci = {};
                    ci.Issuer = signer->Issuer;
                    ci.SerialNumber = signer->SerialNumber;
                    PCCERT_CONTEXT cert = CertFindCertificateInStore(store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_SUBJECT_CERT, &ci, nullptr);
                    if (cert)
                    {
                        publisher = nameOf(cert, 0);
                        issuer = nameOf(cert, CERT_NAME_ISSUER_FLAG);
                        valid_from = dateText(cert->pCertInfo->NotBefore);
                        valid_until = dateText(cert->pCertInfo->NotAfter);
                        days_left = daysUntil(cert->pCertInfo->NotAfter);
                        have_days = true;
                        key_info = keyText(*cert->pCertInfo);
                        serial = serialText(cert->pCertInfo->SerialNumber);
                        CertFreeCertificateContext(cert);
                    }
                }
            }
            if (store) { CertCloseStore(store, 0); }
            if (msg) { CryptMsgClose(msg); }
        }
    }

    LLMutexLock lock(&mMutex);
    mInfo.signature = result;
    mInfo.publisher = publisher;
    mInfo.issuer = issuer;
    mInfo.validFrom = valid_from;
    mInfo.validUntil = valid_until;
    mInfo.daysLeft = days_left;
    mInfo.haveDaysLeft = have_days;
    mInfo.keyInfo = key_info;
    mInfo.serial = serial;
    mInfo.note = note;
}

// [S24] SHA-256 of the program file, read in one megabyte pieces so progress can be shown and the work can stop early
void KVProgramCheck::hashFile(const std::wstring& path)
{
    HCRYPTPROV prov = 0;
    HCRYPTHASH hash = 0;
    HANDLE file = INVALID_HANDLE_VALUE;
    bool ok = false;
    std::string hex;

    if (CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &hash))
    {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        LARGE_INTEGER size = {};
        if (file != INVALID_HANDLE_VALUE && GetFileSizeEx(file, &size) && size.QuadPart > 0)
        {
            std::vector<BYTE> buf(kChunkBytes);
            LONGLONG done = 0;
            ok = true;
            while (done < size.QuadPart && !isQuitting())
            {
                DWORD got = 0;
                if (!ReadFile(file, buf.data(), kChunkBytes, &got, nullptr) || got == 0)
                {
                    ok = false;
                    break;
                }
                if (!CryptHashData(hash, buf.data(), got, 0))
                {
                    ok = false;
                    break;
                }
                done += got;
                LLMutexLock lock(&mMutex);
                mInfo.hashProgress = (F32)((F64)done / (F64)size.QuadPart);
            }
            if (isQuitting()) { ok = false; }
        }
        if (ok)
        {
            BYTE digest[32] = {};
            DWORD len = sizeof(digest);
            if (CryptGetHashParam(hash, HP_HASHVAL, digest, &len, 0) && len == sizeof(digest))
            {
                static const char* const kHex = "0123456789abcdef";
                for (BYTE b : digest)
                {
                    hex += kHex[b >> 4];
                    hex += kHex[b & 15];
                }
            }
        }
    }
    if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); }
    if (hash) { CryptDestroyHash(hash); }
    if (prov) { CryptReleaseContext(prov, 0); }

    LLMutexLock lock(&mMutex);
    mInfo.sha256 = hex;
    if (!hex.empty()) { mInfo.hashProgress = 1.f; }
}
