/**
 * @file kvobs.cpp
 * @brief See kvobs.h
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

#include "kvobs.h"

#include "kvtimecode.h"
#include "lltimer.h"
#include "llviewercontrol.h"
#include "llwin32headers.h"
#include <filesystem>

namespace
{
    std::unique_ptr<KVObsLink> sLink;
    int sPort = 0;
    std::string sPassword;

    std::string sFinished;      // a recording still to be renamed, UTF-8
    std::string sName;          // without extension
    F64 sNextTry = 0.0;
    S32 sTries = 0;

    std::string takeName()
    {
        std::string name = gSavedSettings.getString("KVTimecodeScene");
        for (char& c : name)
        {
            if ((unsigned char)c < 32 || std::string("\\/:*?\"<>|").find(c) != std::string::npos) { c = '-'; }
        }
        if (!name.empty()) { name += "_"; }
        return name + llformat("Take%02d", gSavedSettings.getS32("KVTimecodeTake"));
    }

    // OBS may hold the file a moment longer, or still be remuxing it, so a refusal is tried again
    void rename()
    {
        if (sFinished.empty() || LLTimer::getElapsedSeconds() < sNextTry) { return; }
        namespace fs = std::filesystem;
        std::error_code error;
        const fs::path from = fs::u8path(sFinished);
        const std::string ext = from.extension().string();
        fs::path to = from.parent_path() / fs::u8path(sName + ext);
        for (S32 n = 2; fs::exists(to, error) && n < 100; ++n)
        {   // never over an earlier take
            to = from.parent_path() / fs::u8path(sName + llformat("_%d", n) + ext);
        }
        if (!fs::exists(to, error)) { fs::rename(from, to, error); }
        else { error = std::make_error_code(std::errc::file_exists); }

        if (!error || ++sTries >= 10)
        {
            if (error) { LL_WARNS("OBS") << "Could not rename " << sFinished << ": " << error.message() << LL_ENDL; }
            sFinished.clear();
            return;
        }
        sNextTry = LLTimer::getElapsedSeconds() + 1.0;
    }
}

void KVOBS::update()
{
    static LLCachedControl<bool> enabled(gSavedSettings, "KVOBSEnabled", false);
    static LLCachedControl<std::string> port_text(gSavedSettings, "KVOBSPort", "4455");
    static LLCachedControl<std::string> password(gSavedSettings, "KVOBSPassword", "");

    const S32 typed = atoi(((std::string)port_text).c_str());
    const S32 port = typed > 0 && typed < 65536 ? typed : 4455;

    if (!enabled)
    {
        sLink.reset();
    }
    else if (!sLink || sPort != port || sPassword != (std::string)password)
    {
        sPort = port;
        sPassword = password;
        if (!sLink) { sLink = std::make_unique<KVObsLink>(); }
        sLink->start(sPort, sPassword);
    }

    if (sLink)
    {
        for (const KVObsLink::Event& event : sLink->takeEvents())
        {
            const bool follow = gSavedSettings.getBOOL("KVOBSTimecode");
            if (event.recording)
            {
                if (follow)
                {   // the clapper sounds once OBS says it is rolling, so it is on the recording
                    KVTimecode::reset();
                    KVTimecode::startStop();
                }
                else
                {
                    gSavedSettings.setS32("KVTimecodeTake", gSavedSettings.getS32("KVTimecodeTake") + 1);
                }
            }
            else
            {
                if (follow && KVTimecode::running()) { KVTimecode::startStop(); }
                if (!event.path.empty() && gSavedSettings.getBOOL("KVOBSNameTakes"))
                {
                    sFinished = event.path;
                    sName = takeName();
                    sTries = 0;
                    sNextTry = LLTimer::getElapsedSeconds() + 0.5;
                }
            }
        }
    }
    rename();
}

void KVOBS::shutdown() { sLink.reset(); }

KVObsLink::EState KVOBS::state() { return sLink ? sLink->state() : KVObsLink::OFF; }

bool KVOBS::connected() { return state() == KVObsLink::CONNECTED; }

bool KVOBS::recording() { return sLink && sLink->recording(); }

bool KVOBS::installed()
{
    static const bool found = []
    {
        for (REGSAM view : { KEY_WOW64_64KEY, KEY_WOW64_32KEY })
        {
            HKEY key = nullptr;
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\OBS Studio", 0, KEY_READ | view, &key) == ERROR_SUCCESS)
            {
                RegCloseKey(key);
                return true;
            }
        }
        return false;
    }();
    return found;
}

void KVOBS::toggleRecord()
{
    if (!connected()) { return; }
    if (sLink->recording()) { sLink->stopRecord(); }
    else { sLink->startRecord(); }
}
