/**
 * @file kvlipsync.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvlipsync.h"
#include "kvlipanalysis.h"

#include "llappviewer.h"
#include "llmotion.h"
#include "llviewercontrol.h"
#include "llvoavatar.h"

#include <atomic>
#include <cmath>
#include <memory>
#include <thread>

#include <audioclient.h>
#include <mmdeviceapi.h>

// +-------------------------------------------------------------------------+
// | AUDIO CAPTURE                                                           |
// +-------------------------------------------------------------------------+
namespace
{
    // Listens to the default microphone, or to whatever the default output is playing, on its own thread and publishes
    // the mouth shape the sound asks for.
    class Capture
    {
    public:
        explicit Capture(bool playback) : mPlayback(playback), mThread([this]() { run(); }) {}
        ~Capture()
        {
            mStop = true;
            mThread.join();
        }

        bool playback() const { return mPlayback; }
        void setIsolation(F32 isolation) { mIsolation = isolation; }
        // each value is read on its own: one a hop stale does not show
        KVLipAnalysis::Shape shape() const
        {
            KVLipAnalysis::Shape s;
            s.level = mLevel;
            s.open = mOpen;
            s.round = mRound;
            s.spread = mSpread;
            s.hiss = mHiss;
            s.closed = mShut;
            s.tuck = mTuck;
            return s;
        }
        bool failed() const { return mFailed; }

    private:
        static constexpr U32 RATE = 48000;

        void publish(const KVLipAnalysis::Shape& s)
        {
            mLevel = s.level;
            mOpen = s.open;
            mRound = s.round;
            mSpread = s.spread;
            mHiss = s.hiss;
            mShut = s.closed;
            mTuck = s.tuck;
        }

        void run()
        {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            while (!mStop)
            {
                listen();   // returns when the device goes or changes
                publish(KVLipAnalysis::Shape());
                for (S32 i = 0; i < 50 && !mStop; ++i) { Sleep(20); }
            }
            if (SUCCEEDED(com)) { CoUninitialize(); }
        }

        static std::wstring deviceId(IMMDeviceEnumerator* devices, EDataFlow flow, IMMDevice** out)
        {
            std::wstring id;
            IMMDevice* device = nullptr;
            if (SUCCEEDED(devices->GetDefaultAudioEndpoint(flow, eConsole, &device)))
            {
                LPWSTR raw = nullptr;
                if (SUCCEEDED(device->GetId(&raw))) { id = raw; CoTaskMemFree(raw); }
                if (out) { *out = device; } else { device->Release(); }
            }
            return id;
        }

        void listen()
        {
            IMMDeviceEnumerator* devices = nullptr;
            IMMDevice* device = nullptr;
            IAudioClient* client = nullptr;
            IAudioCaptureClient* reader = nullptr;
            const EDataFlow flow = mPlayback ? eRender : eCapture;

            WAVEFORMATEX format = {};
            format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            format.nChannels = 2;
            format.nSamplesPerSec = RATE;
            format.wBitsPerSample = 32;
            format.nBlockAlign = 2 * sizeof(F32);
            format.nAvgBytesPerSec = RATE * 2 * sizeof(F32);

            const DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
                              | (mPlayback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0);

            std::wstring id;
            bool open = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&devices));
            if (open) { id = deviceId(devices, flow, &device); }
            open = open && device
                && SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client))
                && SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000 /* 200 ms */, 0, &format, nullptr))
                && SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), (void**)&reader))
                && SUCCEEDED(client->Start());
            mFailed = !open;

            auto analysis = std::make_unique<KVLipAnalysis>();
            const F32 silence[2 * 128] = {};
            S32 quiet = 0, since_check = 0;
            while (open && !mStop)
            {
                Sleep(10);
                U32 count = 0;
                bool fresh = false;
                UINT32 packet = 0;
                HRESULT hr = reader->GetNextPacketSize(&packet);
                while (SUCCEEDED(hr) && packet)
                {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD state = 0;
                    hr = reader->GetBuffer(&data, &frames, &state, nullptr, nullptr);
                    if (FAILED(hr)) { break; }
                    if (state & AUDCLNT_BUFFERFLAGS_SILENT)
                    {
                        for (UINT32 done = 0; done < frames; done += 128) { fresh |= analysis->push(silence, llmin(frames - done, (UINT32)128), mIsolation); }
                    }
                    else
                    {
                        fresh |= analysis->push((const F32*)data, frames, mIsolation);
                    }
                    count += frames;
                    reader->ReleaseBuffer(frames);
                    hr = reader->GetNextPacketSize(&packet);
                }
                if (FAILED(hr)) { break; }

                if (count)
                {
                    quiet = 0;
                    if (fresh) { publish(analysis->shape()); }
                }
                else if (++quiet > 5)
                {   // nothing playing sends no packets at all
                    publish(KVLipAnalysis::Shape());
                }

                if (++since_check >= 100)
                {   // follow a change of default device
                    since_check = 0;
                    if (deviceId(devices, flow, nullptr) != id) { break; }
                }
            }

            if (client) { client->Stop(); }
            if (reader) { reader->Release(); }
            if (client) { client->Release(); }
            if (device) { device->Release(); }
            if (devices) { devices->Release(); }
        }

        const bool mPlayback;
        std::atomic<bool> mStop{ false };
        std::atomic<bool> mFailed{ false };
        std::atomic<F32> mIsolation{ 0.5f };
        std::atomic<F32> mLevel{ 0.f };
        std::atomic<F32> mOpen{ 0.f };
        std::atomic<F32> mRound{ 0.f };
        std::atomic<F32> mSpread{ 0.f };
        std::atomic<F32> mHiss{ 0.f };
        std::atomic<F32> mShut{ 0.f };
        std::atomic<F32> mTuck{ 0.f };
        std::thread mThread;    // last, so everything it uses is already built
    };

    std::unique_ptr<Capture> sCapture;
    F32 sSelfOpen = 0.f;
    bool sFedShapes = false;    // the built-in head's shapes were last set from here

// +-------------------------------------------------------------------------+
// | FACE MOTION                                                             |
// +-------------------------------------------------------------------------+

    // Holds the jaw, and as far as they are asked for the lip corners and the lips, above every animation priority. The
    // targets are written between frames on the main thread; onUpdate reads them.
    class LipMotion : public LLMotion
    {
    public:
        enum EJoint { JAW, CORNER_LEFT, CORNER_RIGHT, UPPER_LEFT, UPPER_CENTER, UPPER_RIGHT, LOWER_LEFT, LOWER_CENTER, LOWER_RIGHT, JOINTS };

        explicit LipMotion(const LLUUID& id) : LLMotion(id)
        {
            mName = "s24_lip_sync";
            for (LLPointer<LLJointState>& state : mStates) { state = new LLJointState; }
        }

        bool getLoop() override { return true; }
        F32 getDuration() override { return 0.f; }
        F32 getEaseInDuration() override { return 0.08f; }
        F32 getEaseOutDuration() override { return 0.2f; }
        LLJoint::JointPriority getPriority() override { return LLJoint::ADDITIVE_PRIORITY; }
        LLMotionBlendType getBlendType() override { return NORMAL_BLEND; }
        F32 getMinPixelArea() override { return 200.f; }
        bool canDeprecate() override { return false; }   // restarted in place, so speech resuming mid fade keeps its shape
        bool onActivate() override { return true; }
        // a moved lip stays where it was put, so each one is handed back to the spot it was taken from
        void onDeactivate() override
        {
            for (S32 i = 0; i < JOINTS; ++i) { release(i); }
        }

        LLMotionInitStatus onInitialize(LLCharacter* character) override
        {
            static const char* const kNames[JOINTS] = { "mFaceJaw", "mFaceLipCornerLeft", "mFaceLipCornerRight",
                "mFaceLipUpperLeft", "mFaceLipUpperCenter", "mFaceLipUpperRight",
                "mFaceLipLowerLeft", "mFaceLipLowerCenter", "mFaceLipLowerRight" };
            for (S32 i = 0; i < JOINTS; ++i)
            {
                mStates[i]->setJoint(character->getJoint(std::string(kNames[i])));
                if (!mStates[i]->getJoint()) { return STATUS_FAILURE; }
                mStates[i]->setUsage(LLJointState::ROT);
                addJointState(mStates[i]);
            }
            return STATUS_SUCCESS;
        }

        bool onUpdate(F64, U8*) override
        {
            // radians. Pitch is positive downwards; a corner turned inwards also comes forward.
            set(JAW, true, mJawAngle, LLVector3::y_axis);
            set(CORNER_LEFT, mCorners, -mCornerAngle, LLVector3::z_axis);
            set(CORNER_RIGHT, mCorners, mCornerAngle, LLVector3::z_axis);
            for (S32 i = UPPER_LEFT; i <= UPPER_RIGHT; ++i) { set(i, mLips, -mUpperAngle, LLVector3::y_axis); }
            for (S32 i = LOWER_LEFT; i <= LOWER_RIGHT; ++i) { set(i, mLips, mLowerAngle, LLVector3::y_axis); }

            // metres. Turning a lip bone cannot bring a lip forward, so for "oo" the bones are moved as well; the sides
            // also close in on the middle.
            move(CORNER_LEFT, LLVector3(0.003f, 0.f, 0.f));
            move(CORNER_RIGHT, LLVector3(0.003f, 0.f, 0.f));
            move(UPPER_LEFT, LLVector3(0.004f, -0.002f, 0.f));
            move(UPPER_CENTER, LLVector3(0.005f, 0.f, 0.f));
            move(UPPER_RIGHT, LLVector3(0.004f, 0.002f, 0.f));
            move(LOWER_LEFT, LLVector3(0.004f, -0.002f, 0.f));
            move(LOWER_CENTER, LLVector3(0.005f, 0.f, 0.f));
            move(LOWER_RIGHT, LLVector3(0.004f, 0.002f, 0.f));
            return true;
        }

        // smoothed, 0 and up
        F32 mOpen = 0.f;
        F32 mRound = 0.f;
        F32 mSpread = 0.f;
        F32 mHiss = 0.f;
        F32 mClosed = 0.f;
        F32 mTuck = 0.f;
        F32 mEased[6] = {};     // the first of the two smoothing stages

        F32 mJawAngle = 0.f;
        F32 mCornerAngle = 0.f;     // positive inwards
        F32 mUpperAngle = 0.f;      // positive raises the upper lip
        F32 mLowerAngle = 0.f;      // positive drops the lower lip
        F32 mPucker = 0.f;          // how far the lips are pushed forward, 1 is normal
        bool mCorners = false;      // whether these joints are taken from the animations at all
        bool mLips = false;

    private:
        void set(S32 joint, bool used, F32 angle, const LLVector3& axis)
        {
            mStates[joint]->setUsage(used ? (U32)LLJointState::ROT : 0);
            mStates[joint]->setRotation(LLQuaternion(angle, axis));
        }

        void move(S32 index, const LLVector3& full)
        {
            if (mPucker < 0.02f)
            {
                release(index);
                return;
            }
            LLJoint* joint = mStates[index]->getJoint();
            if (!mHeld[index])
            {   // a mesh head states where its lips rest; otherwise they rest where they are
                LLUUID mesh;
                if (!joint->hasAttachmentPosOverride(mBase[index], mesh)) { mBase[index] = joint->getPosition(); }
                mHeld[index] = true;
            }
            mStates[index]->setUsage(mStates[index]->getUsage() | LLJointState::POS);
            mStates[index]->setPosition(mBase[index] + full * mPucker);
        }

        void release(S32 index)
        {
            if (!mHeld[index]) { return; }
            mHeld[index] = false;
            mStates[index]->setUsage(mStates[index]->getUsage() & ~(U32)LLJointState::POS);
            mStates[index]->getJoint()->setPosition(mBase[index]);
        }

        LLPointer<LLJointState> mStates[JOINTS];
        LLVector3 mBase[JOINTS];
        bool mHeld[JOINTS] = {};
    };

    F32 approach(F32 value, F32 target, F32 attack, F32 release)
    {
        const F32 tau = llmax(target > value ? attack : release, 0.001f);
        return value + (target - value) * (1.f - exp(-gFrameIntervalSeconds.value() / tau));
    }
}

// +-------------------------------------------------------------------------+
// | INTERFACE                                                               |
// +-------------------------------------------------------------------------+

const LLUUID KVLipSync::MOTION_ID("5b0e8c1a-7d24-4a53-9a57-52f4c1b6e0d9");

LLMotion* KVLipSync::createMotion(const LLUUID& id)
{
    return new LipMotion(id);
}

void KVLipSync::update(LLVOAvatar* avatar)
{
    static LLCachedControl<bool> priority(gSavedSettings, "LipSyncPriority", false);
    static LLCachedControl<S32> source(gSavedSettings, "LipSyncSource", SOURCE_VOICE);
    static LLCachedControl<F32> gain(gSavedSettings, "LipSyncGain", 1.f);
    static LLCachedControl<F32> gate(gSavedSettings, "LipSyncGate", 0.08f);
    static LLCachedControl<F32> jaw_degrees(gSavedSettings, "LipSyncJawDegrees", 10.f);
    static LLCachedControl<F32> isolation(gSavedSettings, "LipSyncIsolation", 0.5f);
    static LLCachedControl<F32> vowel_ah(gSavedSettings, "LipSyncAh", 1.f);
    static LLCachedControl<F32> vowel_ee(gSavedSettings, "LipSyncEe", 1.f);
    static LLCachedControl<F32> vowel_oo(gSavedSettings, "LipSyncOo", 1.f);
    static LLCachedControl<F32> hissed(gSavedSettings, "LipSyncHiss", 1.f);
    static LLCachedControl<F32> shut_lips(gSavedSettings, "LipSyncMbp", 1.f);
    static LLCachedControl<F32> teeth(gSavedSettings, "LipSyncFv", 1.f);
    static LLCachedControl<F32> lip_detail(gSavedSettings, "LipSyncLipDetail", 1.f);
    static LLCachedControl<F32> pucker(gSavedSettings, "LipSyncPucker", 1.f);
    static LLCachedControl<F32> attack(gSavedSettings, "LipSyncAttack", 0.04f);
    static LLCachedControl<F32> release(gSavedSettings, "LipSyncRelease", 0.18f);

    const bool self = avatar->isSelf();
    const bool external = self && priority && source != SOURCE_VOICE;
    if (self)
    {
        const bool playback = source == SOURCE_PLAYBACK;
        if (!external) { sCapture.reset(); sSelfOpen = 0.f; }
        else if (!sCapture || sCapture->playback() != playback)
        {
            sCapture.reset();
            sCapture = std::make_unique<Capture>(playback);
        }
    }

    LipMotion* motion = static_cast<LipMotion*>(avatar->findMotion(MOTION_ID));
    F32 open = 0.f;
    F32 round = 0.f;
    F32 spread = 0.f;
    F32 hiss = 0.f;
    F32 closed = 0.f;
    F32 tuck = 0.f;
    if (priority)
    {
        KVLipAnalysis::Shape heard;
        bool shaped = false;    // whether the sound itself says which vowel it is
        if (external && sCapture)
        {
            sCapture->setIsolation(llclamp((F32)isolation, 0.f, 1.f));
            heard = sCapture->shape();
            shaped = true;
        }
        else
        {   // voice chat tells only how loud
            F32 ooh = 0.f, aah = 0.f;
            if (avatar->getVoiceMouth(ooh, aah))
            {
                heard.level = llmax(ooh, aah);
                heard.round = heard.level > 0.f ? ooh / (ooh + aah) : 0.f;
            }
        }
        const F32 floor_level = llclamp((F32)gate, 0.f, 0.9f);
        const F32 loud = llclamp((heard.level * (F32)gain - floor_level) / (1.f - floor_level), 0.f, 1.f);
        const F32 hissing = llmin(heard.hiss * (F32)hissed, 1.f);
        const F32 lips = sqrtf(loud);     // lips form a quiet word fully, the jaw opens only as far as it is loud
        const F32 jaw = shaped ? llmin(0.35f + 0.65f * heard.open * (F32)vowel_ah, 1.3f) * (1.f - 0.7f * hissing) : 1.f;
        const F32 pursed = llmin(powf(heard.round, 0.7f) * (F32)vowel_oo, 1.f);   // a half heard "oo" still shows
        open = loud * jaw * (1.f - 0.55f * pursed);
        round = lips * llmin(powf(heard.round, 0.7f) * (F32)vowel_oo, 2.f);
        spread = lips * llmin(heard.spread * (F32)vowel_ee, 2.f);
        hiss = lips * hissing;
        // consonants are not scaled by loudness: they are the quiet moments
        closed = llmin(heard.closed * (F32)shut_lips, 2.f);
        tuck = llmin(heard.tuck * (F32)teeth, 2.f);
    }

    const bool shut = !motion || (motion->mOpen < 0.01f && motion->mRound < 0.01f && motion->mSpread < 0.01f && motion->mHiss < 0.01f && motion->mClosed < 0.01f && motion->mTuck < 0.01f);
    if (open <= 0.f && shut)
    {   // hand the face back to the animations
        if (motion && avatar->isMotionActive(MOTION_ID)) { avatar->stopMotion(MOTION_ID); }
        if (self)
        {
            sSelfOpen = 0.f;
            if (sFedShapes) { avatar->setMouthShapes(0.f, 0.f); sFedShapes = false; }
        }
        return;
    }

    if (!motion || motion->isStopped() || !avatar->isMotionActive(MOTION_ID))
    {
        avatar->startMotion(MOTION_ID);
        motion = static_cast<LipMotion*>(avatar->findMotion(MOTION_ID));
    }
    if (!motion) { return; }

    // A jaw is heavy, lips are quicker. Each target is eased twice, so a movement starts and stops gently instead of
    // jerking at every new estimate.
    const F32 lip_in = attack * 0.9f;
    const F32 lip_out = release * 0.9f;
    F32* const wanted[] = { &open, &round, &spread, &hiss, &closed, &tuck };
    const F32 rise[] = { attack * 1.5f, lip_in, lip_in, lip_in, 0.015f, 0.025f };
    const F32 fall[] = { release * 1.25f, lip_out, lip_out, lip_out, 0.05f, 0.07f };
    F32* const shown[] = { &motion->mOpen, &motion->mRound, &motion->mSpread, &motion->mHiss, &motion->mClosed, &motion->mTuck };
    for (S32 i = 0; i < 6; ++i)
    {
        motion->mEased[i] = approach(motion->mEased[i], *wanted[i], rise[i], fall[i]);
        *shown[i] = approach(*shown[i], motion->mEased[i], i < 4 ? 0.03f : 0.012f, i < 4 ? 0.03f : 0.012f);
    }

    // the lip bones are short: it takes many degrees to move a lip a few millimetres
    const F32 detail = llclamp((F32)lip_detail, 0.f, 2.f);
    const F32 parted = 1.f - llmin(motion->mClosed, 1.f);   // how much of the vowel shape the consonant leaves
    motion->mJawAngle = (motion->mOpen * (0.2f + 0.8f * parted) + 0.12f * llmin(motion->mTuck, 1.f)) * llclamp((F32)jaw_degrees, 0.f, 30.f) * DEG_TO_RAD;
    motion->mCorners = (F32)vowel_oo > 0.f || (F32)vowel_ee > 0.f;
    motion->mCornerAngle = llclamp(motion->mRound * 13.f - motion->mSpread * 6.5f, -14.f, 16.f) * parted * DEG_TO_RAD;
    motion->mLips = detail > 0.f;
    motion->mPucker = llclamp(motion->mRound, 0.f, 1.3f) * llclamp((F32)pucker, 0.f, 2.f) * parted;
    // a negative angle presses the lips together; for "f" the lower one rises behind the upper teeth
    motion->mUpperAngle = detail * (llmin(motion->mOpen + 2.5f * motion->mSpread + 3.f * motion->mHiss + 2.f * motion->mRound, 4.5f) * parted - 2.f * motion->mClosed + 2.f * motion->mTuck) * DEG_TO_RAD;
    motion->mLowerAngle = detail * (llmin(3.f * motion->mOpen + 5.f * motion->mSpread + 7.f * motion->mHiss + 5.f * motion->mRound, 11.f) * parted - 3.f * motion->mClosed - 8.f * motion->mTuck) * DEG_TO_RAD;
    if (self) { sSelfOpen = motion->mOpen; }

    // the built-in head has shapes of its own, which voice chat drives elsewhere
    if (external) { avatar->setMouthShapes(llmin(motion->mOpen, 1.f), llmin(motion->mRound, 1.f)); sFedShapes = true; }
    else if (self && sFedShapes) { avatar->setMouthShapes(0.f, 0.f); sFedShapes = false; }
}

F32 KVLipSync::selfOpen()
{
    return sSelfOpen;
}

bool KVLipSync::captureFailed()
{
    return sCapture && sCapture->failed();
}

void KVLipSync::shutdown()
{
    sCapture.reset();
}
