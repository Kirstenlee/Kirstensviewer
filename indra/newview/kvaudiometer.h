/**
 * @file kvaudiometer.h
 * @brief Peak level of one process's Windows audio session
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

#include "stdtypes.h"

struct IAudioMeterInformation;

// +--------------------------------------------------------------------------+
// | KVAudioMeter - the left and right peak level of what one process is      |
// | playing, from the meter Windows keeps for each program's audio session.  |
// | No capture and no signal processing: it reads two numbers. Main thread   |
// | only. Used by the media player for the plugin process that decodes and   |
// | plays the music.                                                         |
// +--------------------------------------------------------------------------+
class KVAudioMeter
{
public:
    KVAudioMeter() = default;
    ~KVAudioMeter();
    KVAudioMeter(const KVAudioMeter&) = delete;
    KVAudioMeter& operator=(const KVAudioMeter&) = delete;

    // [S24] peak of the process's session, 0 to 1 per channel. False when the process has no audio session yet or the
    // meter is unavailable; a failed lookup is not retried more than about once a second. Only an active session is
    // used, and a meter that reads exact silence for a couple of seconds is looked up again, because the player makes
    // a new audio session for each track and an old, ended one would otherwise be kept and read as silent.
    bool peaks(U32 pid, F32& left, F32& right);

    // [S24] drops the cached meter (the player stopped, or the output device changed)
    void reset();

private:
    bool resolve(U32 pid);

    IAudioMeterInformation* mMeter = nullptr;
    U32 mPid = 0;
    F64 mNextTry = 0.0;
    F64 mZeroSince = 0.0;   // when the meter started reading exactly zero, 0 while it reads anything else
};
