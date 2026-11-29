/**
 * @file kvprefsdata.h
 * @brief The settings S24 Preferences shows: groups, sections, cards and one row per setting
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

namespace kvprefs
{
    enum Kind : unsigned char { K_CHECK = 0, K_RANGE, K_SELECT, K_SEG, K_TEXT, K_COLOR, K_ACTION };

    // where a setting lives: the viewer's settings, the per-account settings, or the UI colour table
    enum Store : unsigned char { S_GLOBAL = 0, S_ACCOUNT, S_COLOR };

    // a card with a widget draws its rows its own way; the rows are still listed in order
    enum Widget : unsigned char { W_NONE = 0, W_QUALITY, W_MIXER, W_MATRIX, W_FX, W_BRIDGE, W_FOLDERS, W_VOICEDEV, W_ACCOUNT, W_CLICKS };

    enum Action : unsigned char
    {
        A_NONE = 0,
        A_FLOATER,          // open a window by its name; arg is "name" or "name|key"
        A_CLASSIC,          // open the classic Preferences on the tab named in arg
        A_ENGINE,           // open the S24 Engine on the group whose number is in arg
        A_HWDEFAULTS,       // the recommended graphics settings
        A_AUTOADJUST,       // the automatic adjustments panel
        A_BLOCKLIST,        // the block list
        A_PAGE,             // show a page of this window; the number is in arg (8 the keyboard, 9 the game controller, 10 the pop-up messages)
        A_CLEARCACHE,       // ask, then clear the viewer cache
        A_MOVECACHE,        // pick a new cache folder
        A_RESETCACHE,       // the cache goes back to its default folder
        A_CLEARWEB,         // ask, then clear the web history and caches
        A_LOGFOLDER,        // pick a new folder for the conversation logs and transcripts
        A_CLEARLOG,         // ask, then clear the conversation log
        A_DELTRANSCRIPTS    // ask, then delete the chat transcripts
    };

    constexpr unsigned char kFlagSkins = 1;         // the choices are the installed skins
    constexpr unsigned char kFlagReadOnly = 2;      // a text row that is only shown
    constexpr unsigned char kFlagInDevices = 4;     // the choices are the voice input devices
    constexpr unsigned char kFlagOutDevices = 8;    // the choices are the voice output devices

    struct Choice
    {
        const char* label;
        const char* value;
    };

    struct Item
    {
        const char* key;            // the setting (or colour); empty for an action
        const char* label;
        const char* tip;
        unsigned char kind;
        unsigned char store;
        unsigned char decimals;
        unsigned char flags;
        short choiceFirst;
        short choiceCount;
        float minVal;
        float maxVal;
        const char* enabledBy;      // a setting that has to be on for this row to be usable, or empty
        unsigned char action;
        const char* arg;
    };

    struct Card
    {
        const char* title;
        unsigned char widget;
        unsigned char span;         // 1 card wide, 2, or 3 = the full width
        short firstItem;
        short itemCount;
        const char* text;           // the words of a bridge card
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
