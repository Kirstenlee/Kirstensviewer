/**
 * @file kvaudiometer.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvaudiometer.h"

#include "lltimer.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>

// +--------------------------------------------------------------------------+
// | KVAudioMeter                                                             |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr F64 kRetrySeconds = 1.0;

    template <typename T>
    void releaseCom(T*& p)
    {
        if (p)
        {
            p->Release();
            p = nullptr;
        }
    }
}

KVAudioMeter::~KVAudioMeter()
{
    reset();
}

void KVAudioMeter::reset()
{
    releaseCom(mMeter);
    mPid = 0;
    mNextTry = 0.0;
    mZeroSince = 0.0;
}

// [S24] looks through the audio sessions on every active output device for the one that belongs to pid and keeps its
// meter. Every device, not just the default one: the program decoding the music may be on a different output than the
// viewer's default.
bool KVAudioMeter::resolve(U32 pid)
{
    // COM is normally up on the main thread already; this only makes sure, and an "already initialised in another
    // mode" answer is fine
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDeviceCollection* devices = nullptr;
    bool found = false;
    UINT device_count = 0;

    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&enumerator)) && enumerator
        && SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) && devices)
    {
        devices->GetCount(&device_count);
        for (UINT d = 0; d < device_count && !found; ++d)
        {
            IMMDevice* device = nullptr;
            IAudioSessionManager2* manager = nullptr;
            IAudioSessionEnumerator* sessions = nullptr;
            if (SUCCEEDED(devices->Item(d, &device)) && device
                && SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&manager)) && manager
                && SUCCEEDED(manager->GetSessionEnumerator(&sessions)) && sessions)
            {
                int count = 0;
                sessions->GetCount(&count);
                for (int i = 0; i < count && !found; ++i)
                {
                    IAudioSessionControl* control = nullptr;
                    if (FAILED(sessions->GetSession(i, &control)) || !control)
                    {
                        continue;
                    }
                    IAudioSessionControl2* control2 = nullptr;
                    AudioSessionState state = AudioSessionStateInactive;
                    control->GetState(&state);
                    if (state == AudioSessionStateActive
                        && SUCCEEDED(control->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&control2)) && control2)
                    {
                        DWORD session_pid = 0;
                        control2->GetProcessId(&session_pid);
                        if (session_pid == pid)
                        {
                            IAudioMeterInformation* meter = nullptr;
                            if (SUCCEEDED(control->QueryInterface(__uuidof(IAudioMeterInformation), (void**)&meter)) && meter)
                            {
                                mMeter = meter;
                                mPid = pid;
                                found = true;
                            }
                        }
                        control2->Release();
                    }
                    control->Release();
                }
            }
            releaseCom(sessions);
            releaseCom(manager);
            releaseCom(device);
        }
    }

    releaseCom(devices);
    releaseCom(enumerator);

    return found;
}

bool KVAudioMeter::peaks(U32 pid, F32& left, F32& right)
{
    left = right = 0.f;
    if (pid == 0)
    {
        reset();
        return false;
    }
    if (mMeter && mPid != pid)
    {
        reset();
    }

    if (!mMeter)
    {
        const F64 now = (F64)LLTimer::getElapsedSeconds();
        if (now < mNextTry)
        {
            return false;
        }
        mNextTry = now + kRetrySeconds;
        if (!resolve(pid))
        {
            return false;
        }
    }

    UINT channels = 0;
    float values[2] = { 0.f, 0.f };
    if (FAILED(mMeter->GetMeteringChannelCount(&channels)) || channels == 0)
    {
        reset();
        return false;
    }

    if (channels >= 2)
    {
        if (FAILED(mMeter->GetChannelsPeakValues(2, values)))
        {
            reset();
            return false;
        }
    }
    else
    {
        float peak = 0.f;
        if (FAILED(mMeter->GetPeakValue(&peak)))
        {
            reset();
            return false;
        }
        values[0] = values[1] = peak;
    }

    left = std::clamp(values[0], 0.f, 1.f);
    right = std::clamp(values[1], 0.f, 1.f);

    // exact silence for a couple of seconds: this may be an ended session, so look for the active one again
    const F64 now = (F64)LLTimer::getElapsedSeconds();
    if (left == 0.f && right == 0.f)
    {
        if (mZeroSince == 0.0) { mZeroSince = now; }
        else if (now - mZeroSince > 2.0) { reset(); }
    }
    else
    {
        mZeroSince = 0.0;
    }
    return true;
}
