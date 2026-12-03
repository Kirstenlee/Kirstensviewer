/**
 * @file kvdpapi.cpp
 * @brief Windows data protection (DPAPI) for the saved-login store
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

#include <windows.h>
#include <wincrypt.h>

#include "kvdpapi.h"

namespace
{
    // Mixed into the protection so another program's DPAPI blob cannot be handed to the store as its own.
    const BYTE kEntropy[] = { 'K', 'S', '2', '4', ':', 's', 'a', 'v', 'e', 'd', '-', 'l', 'o', 'g', 'i', 'n', 's' };

    DATA_BLOB entropyBlob()
    {
        DATA_BLOB entropy;
        entropy.pbData = const_cast<BYTE*>(kEntropy);
        entropy.cbData = (DWORD)sizeof(kEntropy);
        return entropy;
    }
}

bool KVDpapi::protect(const std::string& plain, std::string& blob, unsigned long& error)
{
    error = 0;
    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()));
    in.cbData = (DWORD)plain.size();
    DATA_BLOB entropy = entropyBlob();
    DATA_BLOB out = {};

    // never prompt: a login store must not raise a dialog
    if (!CryptProtectData(&in, L"Kirstens S24 saved logins", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        error = GetLastError();
        return false;
    }
    blob.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool KVDpapi::unprotect(const std::string& blob, std::string& plain, unsigned long& error)
{
    error = 0;
    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(blob.data()));
    in.cbData = (DWORD)blob.size();
    DATA_BLOB entropy = entropyBlob();
    DATA_BLOB out = {};

    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        error = GetLastError();
        return false;
    }
    plain.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}
