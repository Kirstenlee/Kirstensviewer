/**
 * @file kvcreator.h
 * @brief S24 creator windows: material editor, object weights, grid options, media and permission windows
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

#ifndef LL_KVCREATOR_H
#define LL_KVCREATOR_H

#include <functional>
#include <string>
#include <vector>

class KVPickView;
class LLFloater;
class LLColor4;

// Gives a small classic window the S24 look at run time: room is made under the title bar, a ground is added behind
// the controls, and buttons, ticks and tabs are redrawn. Call at the end of postBuild; nothing else changes.
namespace kvcreator
{
    // extra_top: more room under the header line; extra_bottom: room added below the controls
    KVPickView* dress(LLFloater* floater, const std::string& title, const std::string& heading, int extra_top = 0, int extra_bottom = 0);

    // each group is the names of the controls one box goes round
    typedef std::vector<std::vector<std::string>> groups_t;
    // over: anything more to draw above the boxes
    void addBoxes(LLFloater* floater, const groups_t& groups, std::function<void(const LLColor4&)> over = {});

    void dressWeights(LLFloater* floater);
    void dressGrid(LLFloater* floater);
    void dressMaterial(LLFloater* floater, bool live);
}

#endif
