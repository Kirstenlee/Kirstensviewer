/**
 * @file llpanelvolumepulldown.cpp
 * @author Tofu Linden
 * @brief A floater showing the master volume pull-down
 *
 * $LicenseInfo:firstyear=2008&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

/**
 * [S24] drawn drop-down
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

#include "llpanelvolumepulldown.h"

#include "kvlang.h"
#include "llviewercontrol.h"

// [S24] XUI is the shell only; everything inside is drawn
LLPanelVolumePulldown::LLPanelVolumePulldown()
:   KVDropPanel(290)
{
    buildFromFile("panel_volume_pulldown.xml");
}

// [S24] one channel: its name (click to mute), its level and the figure
void LLPanelVolumePulldown::channel(const std::string& name, const char* level, const char* mute, bool master)
{
    const bool all_muted = gSavedSettings.getBOOL("MuteAudio");
    const bool muted = gSavedSettings.getBOOL(mute);
    const bool enabled = master || !all_muted;
    const bool silent = muted || all_muted;
    const F32 value = gSavedSettings.getF32(level);

    const LLRect r = take(24, 1);
    const DXFont* font = master ? DXFont::getFontSansSerifBold() : DXFont::getFontSansSerif();
    const LLRect label(r.mLeft, r.mTop, r.mLeft + 68, r.mBottom);
    if (enabled && hovering(label)) { fill(label, LLColor4(1.f, 1.f, 1.f, 0.08f)); }
    text(name, font, label.mLeft + 4, r.getCenterY(), ink(silent ? 0.40f : 1.f), label.getWidth() - 6);
    if (muted)
    {
        const S32 width = llmin(font->getWidth(name), label.getWidth() - 6);
        const S32 mid = r.getCenterY();
        fill(LLRect(label.mLeft + 3, mid + 1, label.mLeft + 5 + width, mid - 1), ink(0.55f));
    }
    const std::string level_name = level;
    const std::string mute_name = mute;
    if (enabled)
    {
        hit(label, [mute_name]() { gSavedSettings.setBOOL(mute_name, !gSavedSettings.getBOOL(mute_name)); },
            kvtr("Click to mute or unmute"));
    }

    const LLRect bar(label.mRight + 6, r.mTop, r.mRight - 40, r.mBottom);
    slider(bar, value, enabled,
           [level_name, mute_name](F32 t)
           {
               // moving a level unmutes it
               gSavedSettings.setF32(level_name, (F32)ll_round(t / 0.025f) * 0.025f);
               gSavedSettings.setBOOL(mute_name, false);
           });
    text(silent ? kvtr("off") : llformat("%d%%", ll_round(value * 100.f)), DXFont::getFontSansSerifSmall(),
         r.mRight, r.getCenterY(), ink(silent ? 0.40f : 0.65f), 36, DXFont::RIGHT);
}

// [S24] the levels, then the switches that used to sit beside them
void LLPanelVolumePulldown::layout()
{
    header(kvtr("VOLUME"));
    channel(kvtr("Master"), "AudioLevelMaster", "MuteAudio", true);
    separator();
    channel(kvtr("Buttons"), "AudioLevelUI", "MuteUI", false);
    channel(kvtr("Ambient"), "AudioLevelAmbient", "MuteAmbient", false);
    channel(kvtr("Sounds"), "AudioLevelSFX", "MuteSounds", false);
    channel(kvtr("Music"), "AudioLevelMusic", "MuteMusic", false);
    channel(kvtr("Media"), "AudioLevelMedia", "MuteMedia", false);
    channel(kvtr("Voice"), "AudioLevelVoice", "MuteVoice", false);
    separator();

    auto toggle = [](const std::string& label, const char* setting, bool enabled)
    {
        const std::string name = setting;
        const bool on = gSavedSettings.getBOOL(setting);
        return Pill{ label, enabled, on && enabled,
                     [name]() { gSavedSettings.setBOOL(name, !gSavedSettings.getBOOL(name)); } };
    };
    const bool all_muted = gSavedSettings.getBOOL("MuteAudio");
    pills({ toggle(kvtr("Gesture sounds"), "EnableGestureSounds", !all_muted && !gSavedSettings.getBOOL("MuteSounds")),
            toggle(kvtr("Streaming music"), "AudioStreamingMusic", true) });
    pills({ toggle(kvtr("Media"), "AudioStreamingMedia", true),
            toggle(kvtr("Voice chat"), "EnableVoiceChat", !gSavedSettings.getBOOL("CmdLineDisableVoice")) });
    note(kvtr("Click a name to mute it."));
}
