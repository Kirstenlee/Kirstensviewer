/** 
 * @file llbase64.cpp
 * @brief Base64 encoding that returns a std::string
 * @author James Cook
 *
 * $LicenseInfo:firstyear=2007&license=viewerlgpl$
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

#include "llbase64.h"

#include <array>


namespace
{
    constexpr char ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    constexpr U8 NOT_BASE64 = 0xFF;

    // value of each character of the alphabet
    constexpr std::array<U8, 256> VALUES = []
    {
        std::array<U8, 256> values{};
        values.fill(NOT_BASE64);
        for (U8 i = 0; i < 64; ++i)
        {
            values[static_cast<U8>(ALPHABET[i])] = i;
        }
        return values;
    }();

    template <typename OUTPUT>
    OUTPUT decodeInto(const std::string& input)
    {
        OUTPUT output;
        output.reserve(input.size() / 4 * 3 + 2);
        U32 bits = 0;
        S32 held = 0; // bits not yet written out
        for (unsigned char c : input)
        {
            const U8 value = VALUES[c];
            if (value == NOT_BASE64)
            {
                break;
            }
            bits = (bits << 6) | value;
            held += 6;
            if (held >= 8)
            {
                held -= 8;
                output.push_back(static_cast<typename OUTPUT::value_type>(bits >> held));
            }
        }
        return output;
    }
}

// static
std::string LLBase64::encode(const U8* input, size_t input_size)
{
    if (!input || input_size == 0)
    {
        return std::string();
    }

    // three bytes become four characters; a short last group is padded with =
    std::string output((input_size + 2) / 3 * 4, '=');
    char* out = output.data();
    for (size_t i = 0; i < input_size; i += 3)
    {
        const size_t count = input_size - i;
        const U32 group = (U32(input[i]) << 16)
            | (count > 1 ? U32(input[i + 1]) << 8 : 0)
            | (count > 2 ? U32(input[i + 2]) : 0);
        out[0] = ALPHABET[group >> 18];
        out[1] = ALPHABET[(group >> 12) & 63];
        if (count > 1)
        {
            out[2] = ALPHABET[(group >> 6) & 63];
        }
        if (count > 2)
        {
            out[3] = ALPHABET[group & 63];
        }
        out += 4;
    }
    return output;
}

// static
std::string LLBase64::decodeAsString(const std::string& input)
{
    return decodeInto<std::string>(input);
}

// static
std::vector<U8> LLBase64::decode(const std::string& input)
{
    return decodeInto<std::vector<U8>>(input);
}
