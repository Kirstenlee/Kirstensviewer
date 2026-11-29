/**
 * @file kvloginlive.h
 * @brief Live information on the login screen: grid figures, grid status, Second Life time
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

#include "llrect.h"
#include "stdtypes.h"

#include <string>

// +--------------------------------------------------------------------------+
// | KVLoginLive - what the login screen shows besides the sign-in card       |
// |                                                                          |
// | A strip of figures (residents in world, L$ rate, sign-ups, grid status,  |
// | Second Life time) and, where the panel has height to spare, a short list |
// | of grid notices. The figures come from Linden Lab's public data feed and |
// | the status from LLFloaterGridStatus's own fetch. Everything is optional: |
// | nothing here is waited for, a value that could not be got is not drawn,  |
// | and with LoginLiveInfo off or another grid chosen no request is made.    |
// | What was fetched is kept in statics, never in the panel, so a reply that |
// | arrives after the panel has gone has nowhere wrong to land.              |
// +--------------------------------------------------------------------------+
class KVLoginLive
{
public:
    // [S24] the login panel was created / destroyed. Fetched values outlive the panel and are used again.
    static void attach();
    static void detach();

    // [S24] the grid chosen on the login panel: the figures are the main grid's and shown for no other
    static void setGrid(const std::string& grid);

    // [S24] 0 nothing (switched off, or not a Linden grid), 1 Second Life time only (beta grid), 2 everything
    static S32 level();

    // [S24] once a frame from the login panel's draw(): the clock, and a fetch when one is due
    static void update();

    // [S24] draws into the two rectangles the panel's layout kept free (panel coordinates); either may be empty
    static void draw(const LLRect& strip, const LLRect& notices, S32 notice_rows, S32 mouse_x, S32 mouse_y);

    // [S24] a click on the grid status or the notices opens the Grid Status window; false when it was elsewhere
    static bool handleClick(S32 x, S32 y);
};
