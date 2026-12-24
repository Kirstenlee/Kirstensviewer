/**
 * @file kvpalette.cpp
 * @brief S24 theme - the named colours drawn views and widgets share
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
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

#include "linden_common.h"

#include "kvpalette.h"

// +-------------------------------------------------------------------------+
// | TONES                                                                   |
// +-------------------------------------------------------------------------+
namespace
{
    struct Tone { const char* name; float dark[3]; float light[3]; };

    const Tone kTones[kvpalette::T_COUNT] = {
        { "Text",    { 0.91f, 0.93f, 0.97f },    { 0.09f, 0.11f, 0.17f } },
        { "TextDim", { 0.59f, 0.64f, 0.71f },    { 0.27f, 0.32f, 0.41f } },
        { "TextMute",{ 0.37f, 0.42f, 0.49f },    { 0.45f, 0.50f, 0.58f } },
        { "Good",    { 0.24f, 0.86f, 0.59f },    { 0.04f, 0.47f, 0.28f } },
        { "Warn",    { 1.f, 0.706f, 0.329f },    { 0.62f, 0.36f, 0.00f } },
        { "Bad",     { 1.f, 0.42f, 0.506f },     { 0.74f, 0.12f, 0.22f } },
        { "Ink",     { 0.016f, 0.027f, 0.047f }, { 1.f, 1.f, 1.f } },
        { "Overlay", { 1.f, 1.f, 1.f },          { 0.06f, 0.10f, 0.20f } },
    };

    // [S24] function-local, so a view's file-scope reference is good at static initialisation
    struct State
    {
        LLColor4 colors[kvpalette::T_COUNT];
        bool light = false;
        State() { for (int i = 0; i < kvpalette::T_COUNT; ++i) { colors[i] = kvpalette::defaultTone(i, false); } }
    };

    State& state()
    {
        static State sState;
        return sState;
    }

    int clamped(int tone) { return tone < 0 ? 0 : tone >= kvpalette::T_COUNT ? kvpalette::T_COUNT - 1 : tone; }
}

const LLColor4& kvpalette::tone(int tone) { return state().colors[clamped(tone)]; }

LLColor4 kvpalette::veil(float alpha)
{
    const LLColor4& c = state().colors[T_OVERLAY];
    return LLColor4(c.mV[0], c.mV[1], c.mV[2], alpha);
}

bool kvpalette::light() { return state().light; }

const char* kvpalette::toneName(int tone) { return kTones[clamped(tone)].name; }

LLColor4 kvpalette::defaultTone(int tone, bool light)
{
    const Tone& t = kTones[clamped(tone)];
    const float* c = light ? t.light : t.dark;
    return LLColor4(c[0], c[1], c[2], 1.f);
}

void kvpalette::setTone(int tone, const LLColor4& color) { state().colors[clamped(tone)] = color; }

void kvpalette::setLight(bool light)
{
    state().light = light;
    for (int i = 0; i < T_COUNT; ++i) { state().colors[i] = defaultTone(i, light); }
}
