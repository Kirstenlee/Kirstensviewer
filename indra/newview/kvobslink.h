/**
 * @file kvobslink.h
 * @brief A small client for OBS Studio's built-in WebSocket server (obs-websocket 5)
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

#include <memory>
#include <string>
#include <vector>

// +-------------------------------------------------------------------------+
// | KVObsLink - talks to OBS on this computer from a thread of its own and  |
// | tries again every few seconds until it answers. A refused password is   |
// | not retried. Every call here returns at once.                           |
// +-------------------------------------------------------------------------+
class KVObsLink
{
public:
    enum EState { OFF, SEARCHING, CONNECTED, REFUSED };

    struct Event
    {
        bool recording = false;     // true: recording began. false: it ended
        std::string path;           // the finished file, when it ended
    };

    KVObsLink();
    ~KVObsLink();

    void start(int port, const std::string& password);
    void stop();

    EState state() const;
    bool recording() const;
    void startRecord();
    void stopRecord();

    // recordings begun and ended since the last call, however they were begun
    std::vector<Event> takeEvents();

private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};
