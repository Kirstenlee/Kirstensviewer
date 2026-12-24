/**
 * @file llkvtheme.h
 * @brief The S24 accent colour, for the llui widgets that draw in the S24 style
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

#ifndef LL_LLKVTHEME_H
#define LL_LLKVTHEME_H

#include "kvbuttonpaint.h"
#include "llcontrol.h"
#include "llui.h"
#include "v4color.h"

// [S24] the theme's accent (Match Skin: the skin's emphasis colour), as windows on Auto use
inline LLColor4 ll_kv_accent()
{
    LLColor4 accent, ground;
    kvbutton::theme(accent, ground);
    accent.mV[3] = 1.f;
    return accent;
}

// true in the S24 Inventory mode (KVInventoryNew): popup menus and the Inventory scroll bars draw in the S24 style
inline bool ll_kv_style_on()
{
    return LLUI::getInstance()->mSettingGroups["config"]->getBOOL("KVInventoryNew");
}

#endif  // LL_LLKVTHEME_H
