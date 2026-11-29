/**
 * @file kvloginbackdrop.cpp
 * @brief Animated night-sky backdrop behind the login panel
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

#include "DXRender2DUtils.h"
#include "DXRenderTarget.h"
#include "llappviewer.h"
#include "llaudioengine.h"
#include "llcallbacklist.h"
#include "lldir.h"
#include "llgl.h"
#include "llrender.h"
#include "llstartup.h"
#include "lltimer.h"
#include "llui.h"
#include "llvertexbuffer.h"
#include "llviewercontrol.h"
#include "llviewershadermgr.h"
#include "llviewerwindow.h"
#include "llwindow.h"
#include "pipeline.h"

// +--------------------------------------------------------------------------+
// | KVLoginBackdrop - northern lights and stars behind the login panel       |
// |                                                                          |
// | Origin tags:  [S24] S24-original                                         |
// | Sections:     STATE | LIFETIME | SKY PASS | PANEL PASS | MUSIC           |
// +--------------------------------------------------------------------------+

// +--------------------------------------------------------------------------+
// | STATE                                                                    |
// +--------------------------------------------------------------------------+

namespace
{
    constexpr F64 SKY_INTERVAL = 1.0 / 30.0; // seconds of animation between sky redraws
    constexpr F32 MAX_FRAME_STEP = 0.1f;     // a longer gap (window inactive or minimised, a stall) does not jump

    DXRenderTarget sSky;       // the sky and curtains, smaller than the panel
    F64 sLastUpdate = 0.0;     // LLTimer::getElapsedSeconds() at the last update()
    F64 sTime = 40.0;          // animation time in seconds; only advances in update()
    F64 sSkyTime = 0.0;        // sTime when sSky was last drawn
    S32 sPanelWidth = 0;       // the panel in pixels, as last seen by draw()
    S32 sPanelHeight = 0;
    S32 sFailedWidth = 0;      // a sky size that could not be allocated; not tried again until the size changes
    S32 sFailedHeight = 0;
    bool sAttached = false;    // the login panel exists
    bool sReady = false;       // update() left a sky that draw() may use

    // [S24] half the panel's width and a quarter of its height: the rays are fine across and soft up and down. Small
    // panels keep more, where it costs next to nothing.
    void skySize(S32& width, S32& height)
    {
        width = llmax(sPanelWidth / 2, llmin(sPanelWidth, 960));
        height = llmax(sPanelHeight / 4, llmin(sPanelHeight, 360));
    }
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

// [S24] the login panel was destroyed: nothing is drawn or held from here on
void KVLoginBackdrop::detach()
{
    sAttached = false;
    sReady = false;
    sPanelWidth = 0;
    sPanelHeight = 0;
    sFailedWidth = 0;
    sFailedHeight = 0;
    sSky.release();
}

// +--------------------------------------------------------------------------+
// | SKY PASS - before the UI, into the off-screen target                     |
// +--------------------------------------------------------------------------+

// [S24] advances the animation and redraws the sky target when it is due
void KVLoginBackdrop::update()
{
    if (!sAttached)
    {
        return;
    }

    // this runs only on frames that are drawn, so an inactive or minimised window freezes the sky by itself
    const F64 now = LLTimer::getElapsedSeconds();
    sTime += llclamp((F32)(now - sLastUpdate), 0.f, MAX_FRAME_STEP);
    sLastUpdate = now;

    static LLCachedControl<bool> enabled(gSavedSettings, "LoginBackdrop", true);
    if (!enabled
        || !gLoginBackdropSkyProgram.isComplete()
        || !gLoginBackdropProgram.isComplete()
        || gPipeline.mScreenTriangleVB.isNull())
    {
        sReady = false;
        sSky.release();
        return;
    }

    if (sPanelWidth <= 0 || sPanelHeight <= 0)
    {
        // draw() has not reported a size yet (the panel's first frame)
        sReady = false;
        return;
    }

    S32 width = 0;
    S32 height = 0;
    skySize(width, height);

    bool redraw = false;
    if (!sSky.isComplete() || (S32)sSky.getWidth() != width || (S32)sSky.getHeight() != height)
    {
        sReady = false;
        if (width == sFailedWidth && height == sFailedHeight)
        {
            return;
        }
        // half-float colour: the dark gradients need more steps than 8 bits before the panel pass dithers them
        if (!sSky.allocate(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT))
        {
            sSky.release();
            sFailedWidth = width;
            sFailedHeight = height;
            LL_WARNS("LoginBackdrop") << "No sky target at " << width << "x" << height << ", the login panel keeps its plain ground" << LL_ENDL;
            return;
        }
        redraw = true;
    }

    if (redraw || sTime - sSkyTime >= SKY_INTERVAL)
    {
        gDX.flush();
        {
            DXStateDisable blend(DX_BLEND);
            DXDepthTest depth(false, false);

            sSky.bindTarget(false);
            gLoginBackdropSkyProgram.bind();

            static LLStaticHashedString sky_param("sky_param");
            gLoginBackdropSkyProgram.uniform4f(sky_param, (F32)sTime, (F32)sPanelWidth / (F32)sPanelHeight, 0.f, 0.f);

            gPipeline.mScreenTriangleVB->setBuffer();
            gPipeline.mScreenTriangleVB->drawArrays(LLRender::TRIANGLES, 0, 3);

            gLoginBackdropSkyProgram.unbind();
            // back to the target that was bound (the back buffer) and its viewport
            sSky.flush();
        }
        sSkyTime = sTime;
    }

    sReady = true;
}

// +--------------------------------------------------------------------------+
// | PANEL PASS - inside the UI draw, as an ordinary textured quad            |
// +--------------------------------------------------------------------------+

// [S24] paints the panel's ground from the sky target; false when there is nothing to paint with
bool KVLoginBackdrop::draw(S32 width, S32 height)
{
    // the size in real pixels, for the next update()
    const LLVector2& scale = LLUI::getScaleFactor();
    sPanelWidth = ll_round((F32)width * scale.mV[VX]);
    sPanelHeight = ll_round((F32)height * scale.mV[VY]);

    if (!sReady || !sSky.isComplete() || !gLoginBackdropProgram.isComplete() || width <= 0 || height <= 0)
    {
        return false;
    }

    // geometry queued so far belongs to the shader bound now
    gDX.flush();
    LLHLSLShader* prev_shader = LLHLSLShader::sCurBoundShaderPtr;

    gLoginBackdropProgram.bind();

    static LLStaticHashedString backdrop_param("backdrop_param");
    gLoginBackdropProgram.uniform4f(backdrop_param, (F32)sTime, (F32)sPanelHeight, 0.f, 0.f);

    gDX.getTexUnit(0)->bind(&sSky);
    gDX.color4f(1.f, 1.f, 1.f, 1.f);
    dx_rect_2d_simple_tex(width, height);
    // submits the quad while the sky is still bound, and leaves the unit as the UI expects it
    gDX.getTexUnit(0)->unbind(LLTexUnit::TT_TEXTURE);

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
