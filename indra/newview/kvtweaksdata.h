/**
 * @file kvtweaksdata.h
 * @brief The settings KVTweaks shows: groups, sections, cards and one row per setting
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

namespace kvtweaks
{
    enum Kind : unsigned char { K_CHECK = 0, K_RANGE = 1, K_SELECT = 2, K_ACTION = 3 };

    // a card with a widget draws its rows its own way; the rows are still listed in order
    enum Widget : unsigned char
    {
        W_NONE = 0, W_EQ10, W_EQ3, W_TINT, W_PRESETS_WATER, W_GATES, W_RAM, W_MOVE, W_HUES, W_PRESETS_UI, W_THEME
    };

    enum Action : unsigned char
    {
        A_NONE = 0, A_PURGE_TEXTURE, A_PURGE_SHADER, A_PURGE_CEF, A_PURGE_LOGS, A_PURGE_RAM, A_FACTORY, A_RAM_STATS, A_RESET_ALL
    };

    constexpr unsigned char kFlagExpert = 1;    // debug and fine-tuning rows, shown only with Expert on

    struct Choice
    {
        const char* label;
        int value;
    };

    struct Item
    {
        const char* key;            // the setting; empty for an action
        const char* label;
        const char* tip;
        unsigned char kind;
        unsigned char decimals;
        unsigned char flags;
        short choiceFirst;
        short choiceCount;
        float minVal;
        float maxVal;
        const char* enabledBy;      // a boolean setting that has to be on for this row to be usable, or empty
        unsigned char action;
    };

    struct Card
    {
        const char* title;
        unsigned char widget;
        unsigned char span;         // 1 card wide, 2, or 3 = the full width
        short firstItem;
        short itemCount;
    };

    struct Section
    {
        const char* title;
        short firstCard;
        short cardCount;
    };

    struct Group
    {
        const char* title;
        unsigned int color;         // 0xRRGGBB
        short firstSection;
        short sectionCount;
    };

    extern const Choice kChoices[];
    extern const Item kItems[];
    extern const Card kCards[];
    extern const Section kSections[];
    extern const Group kGroups[];
    extern const int kItemCount;
    extern const int kCardCount;
    extern const int kSectionCount;
    extern const int kGroupCount;
}
