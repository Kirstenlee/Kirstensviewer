/**
 * @file kvtimecode.cpp
 * @brief See kvtimecode.h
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

#include "kvtimecode.h"

#include "DXDraw2D.h"
#include "DXRender.h"
#include "kvlang.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llviewershadermgr.h"
#include "llviewerwindow.h"
#include "llwin32headers.h"
#include <mmsystem.h>

namespace
{
    bool sRunning = false;
    F64 sStarted = 0.0;
    F64 sHeld = 0.0;            // the count while stopped
    F64 sFlashUntil = 0.0;

    // A short 1 kHz tone through the default output, apart from the viewer's volume controls, so a recorder hears it
    // even when the viewer is muted.
    void beep()
    {
        static std::vector<U8> wav;
        if (wav.empty())
        {
            constexpr U32 RATE = 48000;
            constexpr U32 SAMPLES = RATE / 10;
            constexpr U32 BYTES = SAMPLES * 2;
            auto put = [](U32 value, S32 bytes)
            {
                for (S32 i = 0; i < bytes; ++i) { wav.push_back((U8)(value >> (i * 8))); }
            };
            auto tag = [](const char* name) { wav.insert(wav.end(), name, name + 4); };
            tag("RIFF"); put(36 + BYTES, 4); tag("WAVE");
            tag("fmt "); put(16, 4); put(1, 2); put(1, 2); put(RATE, 4); put(RATE * 2, 4); put(2, 2); put(16, 2);
            tag("data"); put(BYTES, 4);
            for (U32 i = 0; i < SAMPLES; ++i)
            {
                const F32 edge = llmin(1.f, (F32)llmin(i, SAMPLES - i) / 240.f);    // no click at either end
                put((U32)(S16)(sinf(F_TWO_PI * 1000.f * (F32)i / (F32)RATE) * 16000.f * edge), 2);
            }
        }
        PlaySoundA((LPCSTR)wav.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }

    F64 elapsed() { return sRunning ? (F64)LLTimer::getElapsedSeconds() - sStarted : sHeld; }

    void box(F32 left, F32 bottom, F32 width, F32 height, const LLColor4& color)
    {
        dx_rect_2d(ll_round(left), ll_round(bottom + height), ll_round(left + width), ll_round(bottom), color, true);
    }

    // one seven-segment figure
    void figure(S32 value, F32 x, F32 y, F32 w, F32 h, F32 t, const LLColor4& ink)
    {
        //                             top 1, upper right 2, lower right 4, bottom 8, lower left 16, upper left 32, middle 64
        static const U8 kSegments[10] = { 63, 6, 91, 79, 102, 109, 125, 7, 127, 111 };
        const U8 s = kSegments[value % 10];
        const F32 half = h * 0.5f;
        if (s & 1) { box(x, y + h - t, w, t, ink); }
        if (s & 2) { box(x + w - t, y + half, t, half, ink); }
        if (s & 4) { box(x + w - t, y, t, half, ink); }
        if (s & 8) { box(x, y, w, t, ink); }
        if (s & 16) { box(x, y, t, half, ink); }
        if (s & 32) { box(x, y + half, t, half, ink); }
        if (s & 64) { box(x, y + half - t * 0.5f, w, t, ink); }
    }
}

bool KVTimecode::running() { return sRunning; }

void KVTimecode::startStop()
{
    if (sRunning)
    {
        sHeld = elapsed();
        sRunning = false;
        return;
    }
    gSavedSettings.setBOOL("KVTimecodeShow", true);
    gSavedSettings.setS32("KVTimecodeTake", gSavedSettings.getS32("KVTimecodeTake") + 1);
    sStarted = LLTimer::getElapsedSeconds();
    sRunning = true;
    if (gSavedSettings.getBOOL("KVTimecodeClapper"))
    {
        sFlashUntil = sStarted + 0.1;
        beep();
    }
}

void KVTimecode::reset()
{
    sRunning = false;
    sHeld = 0.0;
}

void KVTimecode::draw()
{
    static LLCachedControl<bool> show(gSavedSettings, "KVTimecodeShow", false);
    if (!show || !gViewerWindow) { return; }

    static LLCachedControl<S32> source(gSavedSettings, "KVTimecodeSource", 0);
    static LLCachedControl<S32> rate(gSavedSettings, "KVTimecodeFps", 25);
    static LLCachedControl<S32> position(gSavedSettings, "KVTimecodePosition", 4);
    static LLCachedControl<S32> size(gSavedSettings, "KVTimecodeSize", 1);
    static LLCachedControl<bool> slate(gSavedSettings, "KVTimecodeSlate", false);
    static LLCachedControl<std::string> scene(gSavedSettings, "KVTimecodeScene", "");
    static LLCachedControl<S32> take(gSavedSettings, "KVTimecodeTake", 0);

    const S32 fps = llclamp((S32)rate, 1, 60);
    S32 hours, minutes, seconds, frames;
    if (source == 1)
    {
        SYSTEMTIME now;
        GetLocalTime(&now);
        hours = now.wHour;
        minutes = now.wMinute;
        seconds = now.wSecond;
        frames = now.wMilliseconds * fps / 1000;
    }
    else
    {
        const F64 t = elapsed();
        const S64 whole = (S64)t;
        hours = (S32)(whole / 3600 % 100);
        minutes = (S32)(whole / 60 % 60);
        seconds = (S32)(whole % 60);
        frames = (S32)((t - (F64)whole) * fps);
    }
    const S32 figures[4] = { hours, minutes, seconds, frames };

    const F32 window_w = (F32)gViewerWindow->getWindowWidthRaw();
    const F32 window_h = (F32)gViewerWindow->getWindowHeightRaw();
    static const F32 kHeights[3] = { 0.024f, 0.036f, 0.056f };
    const F32 h = llmax(window_h * kHeights[llclamp((S32)size, 0, 2)], 14.f);
    const F32 w = h * 0.55f, t = llmax(h * 0.12f, 2.f), gap = h * 0.18f, colon = h * 0.36f;
    const F32 digits_w = 8.f * w + 4.f * gap + 3.f * colon;
    const F32 pad = h * 0.35f;

    DXFont* font = size == 0 ? DXFont::getFontSansSerif() : size == 1 ? DXFont::getFontSansSerifBig() : DXFont::getFontSansSerifHuge();
    std::string label;
    if (slate)
    {
        label = (std::string)scene;
        if (!label.empty()) { label += "   "; }
        label += kvtr("Take") + llformat(" %d", (S32)take);
    }
    const F32 label_w = label.empty() ? 0.f : (F32)font->getWidth(label) + pad * 1.5f;
    const F32 dot = sRunning ? h * 0.3f + pad : 0.f;

    const F32 width = pad * 2.f + dot + label_w + digits_w;
    const F32 height = llmax(h, (F32)font->getLineHeight()) + pad * 2.f;
    const F32 margin = window_h * 0.03f;
    const F32 left = position == 4 ? (window_w - width) * 0.5f : (position == 1 || position == 3) ? window_w - margin - width : margin;
    const F32 bottom = position <= 1 ? window_h - margin - height : margin;

    gUIProgram.bind();
    gDX.pushMatrix();
    gDX.pushUIMatrix();
    gDX.loadUIIdentity();
    gDX.setSceneBlendType(DXRender::BT_ALPHA);
    gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);

    if (LLTimer::getElapsedSeconds() < sFlashUntil)
    {
        box(0.f, 0.f, window_w, window_h, LLColor4::white);
    }

    const LLColor4 ink(1.f, 1.f, 1.f, 1.f);
    box(left, bottom, width, height, LLColor4(0.f, 0.f, 0.f, 1.f));    // solid, so a key behind cannot tint it
    const F32 y = bottom + (height - h) * 0.5f;
    F32 x = left + pad;
    if (sRunning)
    {
        box(x, y + h * 0.35f, h * 0.3f, h * 0.3f, LLColor4(1.f, 0.15f, 0.1f, 1.f));
        x += dot;
    }
    const F32 label_x = x;
    x += label_w;
    for (S32 i = 0; i < 4; ++i)
    {
        if (i > 0)
        {
            box(x + (colon - t) * 0.5f - gap * 0.5f, y + h * 0.28f, t, t, ink);
            box(x + (colon - t) * 0.5f - gap * 0.5f, y + h * 0.64f, t, t, ink);
            x += colon;
        }
        figure(figures[i] / 10, x, y, w, h, t, ink);
        x += w + gap;
        figure(figures[i] % 10, x, y, w, h, t, ink);
        x += w;
    }
    if (!label.empty())
    {
        font->renderUTF8(label, 0, label_x, bottom + height * 0.5f, ink, DXFont::LEFT, DXFont::VCENTER, DXFont::NORMAL, DXFont::NO_SHADOW);
    }

    gDX.popUIMatrix();
    gDX.popMatrix();
    gDX.flush();
    gUIProgram.unbind();
}
