/**
 * @file kvloginbackdrop.h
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

#pragma once

#include "stdtypes.h"

// +--------------------------------------------------------------------------+
// | KVLoginBackdrop - northern lights and stars behind the login panel       |
// |                                                                          |
// | Two pixel passes. The sky and its curtains of light are drawn into a     |
// | target smaller than the window, at most 30 times a second. The login     |
// | panel then paints that target over its own area every frame, adding the  |
// | stars at full size. It exists only while the login panel does, and is    |
// | optional throughout: when it is switched off (LoginBackdrop), a program  |
// | did not build or the target cannot be made, draw() returns false and the |
// | panel keeps its plain opaque ground.                                     |
// +--------------------------------------------------------------------------+
class KVLoginBackdrop
{
public:
    // [S24] the login panel was created / destroyed; detach() frees the sky target
    static void attach();
    static void detach();

    // [S24] once a frame before the UI is drawn (display_startup()): advances the animation and redraws the sky
    // target when it is due. Does nothing unless the login panel exists.
    static void update();

    // [S24] from the login panel's draw(): paints width x height (UI units) from the panel's origin. False when
    // nothing was painted, and the caller must then draw its own ground.
    static bool draw(S32 width, S32 height);
};

// +--------------------------------------------------------------------------+
// | KVLoginMusic - the quiet loop under the northern lights                  |
// |                                                                          |
// | Plays app_settings/ui_sounds/ambient_login.ogg on the existing audio     |
// | engine while the login panel waits for sign-in, fading in and out. It    |
// | follows master volume, the music slider, Mute All, Mute Music and mute   |
// | when the window is inactive; without an audio engine it is silent. Once  |
// | sign-in goes ahead it fades out, then frees the stream and leaves the    |
// | idle loop, so it costs nothing in-world. LoginMusic switches it off.     |
// +--------------------------------------------------------------------------+
class KVLoginMusic
{
public:
    // [S24] the login panel was created / destroyed; detach() lets a playing loop fade out before it is freed
    static void attach();
    static void detach();

    // [S24] there is an audio engine to play it on, so the panel's switch means something
    static bool available();
};
