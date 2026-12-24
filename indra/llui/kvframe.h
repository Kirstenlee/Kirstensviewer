/**
 * @file kvframe.h
 * @brief S24 drawn window frames: which look each window has, and drawing it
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

#ifndef KV_FRAME_H
#define KV_FRAME_H

#include "llrect.h"
#include "llsd.h"
#include "v4color.h"

#include <string>

class LLFloater;
class LLView;

// +--------------------------------------------------------------------------+
// | Legend                                                                   |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   hooks      what the viewer supplies                                    |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   choices    the look of each window, kept in KVWindowFrames             |
// +--------------------------------------------------------------------------+
// +--------------------------------------------------------------------------+
// |   drawing    the frame, and grounds laid inside it                       |
// +--------------------------------------------------------------------------+

namespace kvframe
{
    // hooks
    typedef void (*ColourFunc)(const LLView* view, LLColor4& accent, LLColor4& second, LLColor4& ground);
    typedef bool (*FlatFunc)(const LLView* view);    // true where a frame cannot spill past the window (desktop pop-outs)
    typedef void (*MenuFunc)(LLFloater* floater, S32 x, S32 y);
    void setHooks(ColourFunc colours, FlatFunc flat, MenuFunc menu);
    bool openMenu(LLFloater* floater, S32 x, S32 y);    // false when this window has no frame choices

    // choices; an element is design, corner, shadow, outline, focus, header, title, blur or opacity
    std::string windowKey(const LLView* view);
    std::string value(const std::string& window, const std::string& element);    // what the window is drawn with
    bool hasOwnDesign(const std::string& window);
    void choose(const std::string& window, const std::string& element, const std::string& value);
    void reset(const std::string& window);
    void useForAll(const std::string& window);

    // drawing
    struct Context
    {
        LLFloater* floater = nullptr;    // the framed floater being drawn, if any
        F32 origin_x = 0.f, origin_y = 0.f;
        F32 ground_scale = 1.f;
        bool merged = false;    // the name is in the title bar, so the window leaves out its own
    };
    Context current();
    void restore(const Context& context);
    // separate, merged or none; empty for windows that keep the skin's picture
    std::string titleMode(LLFloater* floater);
    // the name or the grip, drawn over the window's children
    void overlay(LLFloater* floater);
    // true while drawing a window whose title bar already carries its "S24" name
    bool mergedTitle();
    // the default frame round a rect of the view being drawn (inspectors, notifications); false for Classic
    bool drawPanel(const LLRect& rect, F32 alpha);
    // whether any frosted window was drawn since the last call: the screen is then copied for this frame
    bool takeBlurRequest();
    // draws the frame in place of the skin's picture; false for windows that keep it
    bool draw(LLFloater* floater, F32 transparency);
    // a window ground inside a framed floater, cut to the frame's corners; false outside one
    bool ground(const LLRect& rect, const LLColor4& top, const LLColor4& middle, const LLColor4& bottom);
}

#endif
