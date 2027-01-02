/**
 * @file   hexdump.h
 * @author Nat Goodspeed
 * @date   2023-10-03
 * @brief  iostream manipulators to stream hex, or string with nonprinting chars
 *
 * $LicenseInfo:firstyear=2023&license=viewerlgpl$
 * Copyright (c) 2023, Linden Research, Inc.
 * $/LicenseInfo$
 */

#if ! defined(LL_HEXDUMP_H)
#define LL_HEXDUMP_H

#include <cstddef>
#include <format>
#include <iterator>
#include <string>

namespace LL
{

// bytes as two lower case hex digits each, no separators
inline std::string hexdump(const unsigned char* data, size_t len)
{
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i)
    {
        std::format_to(std::back_inserter(out), "{:02x}", data[i]);
    }
    return out;
}

} // namespace LL

#endif /* ! defined(LL_HEXDUMP_H) */
