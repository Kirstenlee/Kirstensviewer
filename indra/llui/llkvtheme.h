/**
 * @file llkvtheme.h
 * @brief The S24 DISP accent colour, for the llui widgets that draw in the S24 style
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

#include "llcontrol.h"
#include "llui.h"
#include "lluicolortable.h"
#include "v4color.h"

// the first colour of the DISP scheme (KVPrefsTheme); the same table as kvui::themeColors in the viewer
inline LLColor4 ll_kv_accent()
{
    const S32 index = LLUI::getInstance()->mSettingGroups["config"]->getS32("KVPrefsTheme");
    switch (index)
    {
    case 1: return LLColor4(1.f, 0.706f, 0.329f, 1.f);
    case 2: return LLColor4(0.31f, 0.89f, 0.64f, 1.f);
    case 3: return LLColor4(1.f, 0.478f, 0.722f, 1.f);
    case 4: return LLColor4(0.80f, 0.84f, 0.89f, 1.f);
    default:
    {
        LLColor4 a = LLUIColorTable::instance().getColor("EmphasisColor").get();
        a.mV[3] = 1.f;
        return a;
    }
    }
}

// true in the S24 Inventory mode (KVInventoryNew): popup menus and the Inventory scroll bars draw in the S24 style
inline bool ll_kv_style_on()
{
    return LLUI::getInstance()->mSettingGroups["config"]->getBOOL("KVInventoryNew");
}

#endif  // LL_LLKVTHEME_H
