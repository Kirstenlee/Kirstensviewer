/** 
 * @file u64.cpp
 * @brief Utilities to deal with U64s.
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

#include "linden_common.h"

#include "u64.h"

#include <cstdlib>

U64 str_to_U64(const std::string& str)
{
    const char* digit = strpbrk(str.c_str(), "0123456789");
    if (!digit)
    {
        LL_WARNS() << "str_to_U64: no digits to convert" << LL_ENDL;
        return 0;
    }

    // not std::from_chars: too many digits wraps here rather than failing
    U64 result = 0;
    for (; *digit >= '0' && *digit <= '9'; ++digit)
    {
        result = result * 10 + (*digit - '0');
    }
    return result;
}

std::string U64_to_str(U64 value)
{
    return std::to_string(value);
}

char* U64_to_str(U64 value, char* result, S32 result_size)
{
    LLStringUtil::copy(result, U64_to_str(value).c_str(), result_size);
    return result;
}

F64 U64_to_F64(const U64 value)
{
    return static_cast<F64>(value);
}

U64 llstrtou64(const char* str, char** end, S32 base)
{
    return std::strtoull(str, end, base);
}
