/**
 * @file kvloginbackdrop.cpp
 * @brief Animated backdrop behind the login panel, and its music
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

#include "kvloginbackdrop.h"

#include "DXDraw2D.h"
#include "llappviewer.h"
#include "llaudioengine.h"
#include "llcallbacklist.h"
#include "lldir.h"
#include "DXRender.h"
#include "llstartup.h"
#include "lltimer.h"
#include "llui.h"
#include "llviewercontrol.h"
#include "llviewershadermgr.h"
#include "llviewerwindow.h"
#include "llwindow.h"

// +--------------------------------------------------------------------------+
// | KVLoginBackdrop - the Eldr ember grid behind the login panel             |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | LIFETIME | ANIMATION | PANEL PASS | MUSIC          |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr F32 MAX_FRAME_STEP = 0.1f;     // a longer gap (window inactive or minimised, a stall) does not jump

    F64 sLastUpdate = 0.0;     // LLTimer::getElapsedSeconds() at the last update()
    F64 sTime = 40.0;          // animation time in seconds; only advances in update()
    bool sAttached = false;    // the login panel exists
    bool sReady = false;       // update() found draw() may paint
}

// +--------------------------------------------------------------------------+
// | LIFETIME                                                                 |
// +--------------------------------------------------------------------------+

// [S24] the login panel was created
void KVLoginBackdrop::attach()
{
    sAttached = true;
    sReady = false;
    sLastUpdate = LLTimer::getElapsedSeconds();
}

// [S24] the login panel was destroyed: nothing is drawn from here on
void KVLoginBackdrop::detach()
{
    sAttached = false;
    sReady = false;
}

// +--------------------------------------------------------------------------+
// | ANIMATION - once a frame, before the UI                                  |
// +--------------------------------------------------------------------------+

// [S24] advances the animation
void KVLoginBackdrop::update()
{
    if (!sAttached)
    {
        return;
    }

    // this runs only on frames that are drawn, so an inactive or minimised window freezes the grid by itself
    const F64 now = LLTimer::getElapsedSeconds();
    sTime += llclamp((F32)(now - sLastUpdate), 0.f, MAX_FRAME_STEP);
    sLastUpdate = now;

    static LLCachedControl<bool> enabled(gSavedSettings, "LoginBackdrop", true);
    sReady = enabled && gLoginBackdropProgram.isComplete();
}

// +--------------------------------------------------------------------------+
// | PANEL PASS - inside the UI draw, as an ordinary quad                     |
// +--------------------------------------------------------------------------+

// [S24] paints the panel's ground; false when there is nothing to paint with
bool KVLoginBackdrop::draw(S32 width, S32 height)
{
    if (!sReady || !gLoginBackdropProgram.isComplete() || width <= 0 || height <= 0)
    {
        return false;
    }

    // geometry queued so far belongs to the shader bound now
    gDX.flush();
    DXShaderProgram* prev_shader = DXShaderProgram::sCurBoundShaderPtr;

    gLoginBackdropProgram.bind();

    // the size in real pixels, which the lines are drawn to
    const LLVector2& scale = LLUI::getScaleFactor();
    static LLStaticHashedString backdrop_param("backdrop_param");
    gLoginBackdropProgram.uniform4f(backdrop_param, (F32)sTime, (F32)height * scale.mV[VY], (F32)width * scale.mV[VX], 0.f);

    gDX.color4f(1.f, 1.f, 1.f, 1.f);
    dx_rect_2d_simple_tex(width, height);
    // submits the quad while this shader is still bound
    gDX.flush();

    if (prev_shader)
    {
        prev_shader->bind();
    }
    else
    {
        gLoginBackdropProgram.unbind();
    }
    return true;
}
// +--------------------------------------------------------------------------+
// | MUSIC - an idle callback, only while the panel exists or the loop plays  |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr F32 MUSIC_FADE_IN = 4.f;      // seconds from silence to full
    constexpr F32 MUSIC_FADE_OUT = 2.f;
    constexpr F32 MUSIC_MUTE_TIME = 0.3f;   // a mute or unmute glides rather than clicks
    constexpr F32 MUSIC_MAX_STEP = 0.25f;   // a stall does not skip the fade

    bool sMusicAttached = false;   // the login panel exists
    bool sMusicTicking = false;    // musicTick() is in the idle callbacks
    bool sMusicHeld = false;       // the engine holds the loop
    bool sMusicFailed = false;     // the loop could not start: not tried again for this panel
    F32 sMusicFade = 0.f;          // 0 to 1, the fade in and out
    F32 sMusicOpen = 0.f;          // 0 to 1, follows the mutes
    F64 sMusicLast = 0.0;

    F32 stepTowards(F32 value, F32 target, F32 step)
    {
        return value < target ? llmin(value + step, target) : llmax(value - step, target);
    }

    // [S24] true while the loop is still needed; false once it is freed, which removes the callback
    bool musicTick()
    {
        if (!gAudiop)
        {
            // no engine (-noaudio, failed, or shut down): nothing is held here
            sMusicHeld = false;
            sMusicFade = 0.f;
            sMusicTicking = false;
            return true;
        }

        const F64 now = LLTimer::getElapsedSeconds();
        const F32 dt = llclamp((F32)(now - sMusicLast), 0.f, MUSIC_MAX_STEP);
        sMusicLast = now;

        static LLCachedControl<bool> enabled(gSavedSettings, "LoginMusic", true);
        const bool want = sMusicAttached && enabled
                       && LLStartUp::getStartupState() <= STATE_LOGIN_WAIT
                       && !LLApp::isExiting() && !LLAppViewer::instance()->quitRequested();

        if (want && !sMusicHeld && !sMusicFailed)
        {
            const std::string file = gDirUtilp->getExpandedFilename(LL_PATH_APP_SETTINGS, "ui_sounds", "ambient_login.ogg");
            sMusicHeld = gAudiop->startLocalLoop(file);
            sMusicFailed = !sMusicHeld;
            sMusicFade = 0.f;
            if (sMusicFailed)
            {
                LL_WARNS("LoginMusic") << "Login music could not start from " << file << LL_ENDL;
            }
        }

        if (sMusicHeld)
        {
            sMusicFade = stepTowards(sMusicFade, want ? 1.f : 0.f, dt / (want ? MUSIC_FADE_IN : MUSIC_FADE_OUT));
            if (!want && sMusicFade <= 0.f)
            {
                gAudiop->stopLocalLoop();
                sMusicHeld = false;
            }
            else
            {
                static LLCachedControl<F32> master(gSavedSettings, "AudioLevelMaster");
                static LLCachedControl<F32> music(gSavedSettings, "AudioLevelMusic");
                static LLCachedControl<bool> mute_all(gSavedSettings, "MuteAudio");
                static LLCachedControl<bool> mute_music(gSavedSettings, "MuteMusic");
                static LLCachedControl<bool> mute_inactive(gSavedSettings, "MuteWhenMinimized");
                // always silent when minimised; merely losing focus follows the user's setting
                const bool minimised = gViewerWindow && gViewerWindow->getWindow()->getMinimized();
                const bool muted = mute_all || mute_music || minimised || (mute_inactive && gViewerWindow && !gViewerWindow->getActive());
                sMusicOpen = stepTowards(sMusicOpen, muted ? 0.f : 1.f, dt / MUSIC_MUTE_TIME);

                // eased, so the start and the end of a fade are both soft
                const F32 eased = sMusicFade * sMusicFade * (3.f - 2.f * sMusicFade);
                gAudiop->setLocalLoopGain(llclamp(master() * music(), 0.f, 1.f) * eased * sMusicOpen);
            }
        }

        if (!sMusicHeld && !sMusicAttached)
        {
            sMusicTicking = false;
            return true;
        }
        return false;
    }
}

// [S24] a new panel tries the loop again, even if the last one could not start it
void KVLoginMusic::attach()
{
    sMusicAttached = true;
    sMusicFailed = false;
    if (!sMusicTicking && gAudiop)
    {
        sMusicTicking = true;
        sMusicLast = LLTimer::getElapsedSeconds();
        doOnIdleRepeating(musicTick);
    }
}

// [S24] the callback fades a playing loop out, frees it and then removes itself
void KVLoginMusic::detach()
{
    sMusicAttached = false;
}

// [S24]
bool KVLoginMusic::available()
{
    return gAudiop != nullptr;
}
