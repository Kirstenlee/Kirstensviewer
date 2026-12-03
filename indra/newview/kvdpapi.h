/**
 * @file kvdpapi.h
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

#ifndef KV_DPAPI_H
#define KV_DPAPI_H

#include <string>

// The only user of Windows' crypto header: kept out of the OpenSSL files because wincrypt.h defines names that
// collide with OpenSSL's.
namespace KVDpapi
{
    // Wraps the data so only the current Windows user can unwrap it. Does not depend on the network or the hardware.
    // On failure returns false and sets error to the Win32 error code.
    bool protect(const std::string& plain, std::string& blob, unsigned long& error);

    // The reverse. A blob from another user, another profile or a damaged file fails with the Win32 error code.
    bool unprotect(const std::string& blob, std::string& plain, unsigned long& error);
}

#endif // KV_DPAPI_H
