/**
 * @file kvradialmenu.h
 * @brief S24 radial menu: a context menu drawn as up to three rings of segments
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

#ifndef KV_RADIALMENU_H
#define KV_RADIALMENU_H

#include "llframetimer.h"
#include "llhandle.h"
#include "llrect.h"
#include "v4color.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

class DXFont;
class LLMenuGL;
class LLView;

namespace kvradial
{
    // values of the KVMenuStyle setting
    enum EStyle { STYLE_CLASSIC = 0, STYLE_GLASS = 1, STYLE_STARSHIP = 2, STYLE_CYBER = 3 };

    // one fixed place on the inner ring. items: menu item names split by '|', a leading '*' lists that
    // submenu's entries in place of the submenu. The last slot also takes whatever no slot names.
    struct Slot
    {
        const char* label;
        const char* items;
    };

    // fills the name and second line shown in the middle
    typedef std::function<void(std::string& title, std::string& sub)> TitleFunc;

    struct Layout
    {
        std::vector<Slot> slots;
        TitleFunc title;
    };

    // the style in force; STYLE_CLASSIC means the ordinary drop-down menu
    S32 style();
}

// the rings of one open menu; the menu itself stays the owner of its items and of their state
class KVRadialMenu
{
public:
    explicit KVRadialMenu(const kvradial::Layout& layout) : mLayout(layout) {}

    // false if there is nothing to show; rect is in the parent's coordinates and centre is where the click was
    bool open(LLMenuGL* menu, S32 centre_x, S32 centre_y, const LLRect& bounds, LLRect& rect);

    // coordinates from here on are local to the rect open() returned
    void draw(LLMenuGL* menu);
    bool hover(S32 x, S32 y);
    bool contains(S32 x, S32 y) const;
    bool click(LLMenuGL* menu, S32 x, S32 y);       // false: outside the rings
    bool key(LLMenuGL* menu, KEY key, MASK mask);
    bool character(llwchar c);

private:
    struct Node
    {
        std::string label;
        std::string name;           // item name, empty for a group
        std::string path;           // for the search list
        LLHandle<LLView> item;
        std::vector<Node> kids;
        bool enabled = false;
        bool checked = false;
    };

    // an annular segment; angles in degrees clockwise from the top
    struct Seg
    {
        const Node* node;
        F32 r0, r1, a0, a1;
        S32 ring, index;
        const DXFont* font = nullptr;
        std::vector<std::string> lines;
    };

    void build(LLMenuGL* menu);
    void layoutSegments();
    void fitLabels();
    void matches(std::vector<const Node*>& found) const;
    const Seg* segmentAt(S32 x, S32 y) const;
    S32 foundAt(S32 x, S32 y) const;
    void activate(LLMenuGL* menu, const Node& node);

    const kvradial::Layout& mLayout;
    std::vector<Node> mSlots;
    std::vector<Seg> mSegs;
    std::string mQuery;
    std::map<std::string, std::pair<const DXFont*, std::vector<std::string>>> mFits;
    LLFrameTimer mAge;
    LLFrameTimer mRefresh;
    F32 mCentreX = 0.f;
    F32 mCentreY = 0.f;
    F32 mExtent = 0.f;
    S32 mOpen1 = -1;
    S32 mOpen2 = -1;
    S32 mHoverRing = 0;
    S32 mHoverIndex = -1;
    S32 mFoundHover = 0;
};

#endif
