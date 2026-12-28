/**
 * @file kvlipsync.h
 * @brief Lip sync for bone-rigged mesh heads, from voice chat, the microphone or the computer's sound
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

#include "lluuid.h"
#include "stdtypes.h"

class LLMotion;
class LLVOAvatar;

// +-------------------------------------------------------------------------+
// | KVLipSync - moves the jaw and lip corners of a speaking avatar with a   |
// | motion above every animation priority. Seen only by this viewer. Audio  |
// | is only measured: nothing is recorded or sent. Main thread only.        |
// +-------------------------------------------------------------------------+
namespace KVLipSync
{
    // LipSyncSource: voice chat moves everyone speaking; the other two move your own avatar only
    enum ESource { SOURCE_VOICE = 0, SOURCE_MICROPHONE = 1, SOURCE_PLAYBACK = 2 };

    extern const LLUUID MOTION_ID;
    LLMotion* createMotion(const LLUUID& id);

    // once a frame for each avatar in detail
    void update(LLVOAvatar* avatar);

    // for the settings window: how far your own mouth is open now, 0 to 1, and whether the chosen device failed
    F32 selfOpen();
    bool captureFailed();

    void shutdown();
}
