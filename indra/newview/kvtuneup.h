/**
 * @file kvtuneup.h
 * @brief S24 Tune-Up: a frame rate check with changes you can try, and what things cost to draw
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

#ifndef LL_KVTUNEUP_H
#define LL_KVTUNEUP_H

#include "llfloater.h"

// The "performance" floater. Its body is one custom-drawn view (KVTuneUpView in kvtuneup.cpp).
// Nothing is changed unless the user asks; a change still on trial is put back when the window closes.
class LLFloaterKVTuneUp : public LLFloater
{
public:
    LLFloaterKVTuneUp(const LLSD& key);

    void onClose(bool app_quitting) override;
};

#endif  // LL_KVTUNEUP_H
