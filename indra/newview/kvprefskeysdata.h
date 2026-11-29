/**
 * @file kvprefskeysdata.h
 * @brief The key binding actions S24 Preferences lists, and the groups they fall into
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

namespace kvkeys
{
    // which of the actions a mode lists (the modes pick these sets, as the old table files did)
    constexpr unsigned char F_MOVEMENT = 1;
    constexpr unsigned char F_CAMERA = 2;
    constexpr unsigned char F_EDITING = 4;
    constexpr unsigned char F_MEDIA = 8;
    constexpr unsigned char F_FLYCAM = 16;

    struct Group
    {
        const char* title;
        unsigned int color;     // 0xRRGGBB
    };

    struct Cmd
    {
        const char* name;       // as in key_bindings.xml
        const char* label;
        const char* tip;
        unsigned char group;
        unsigned char files;
    };

    extern const Group kGroups[];
    extern const Cmd kCmds[];
    extern const int kGroupCount;
    extern const int kCmdCount;
}
