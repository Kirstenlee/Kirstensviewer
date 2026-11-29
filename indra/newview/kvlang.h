/**
 * @file kvlang.h
 * @brief S24 words for the drawn windows: one dictionary per language, keyed by the English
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

#ifndef LL_KVLANG_H
#define LL_KVLANG_H

#include <initializer_list>
#include <string>
#include <utility>

// Text drawn by code asks for its words here, giving the English: kvtr("Cancel"). The words of the current language
// come from skins/default/xui/<language>/s24_words.xml, built by scripts/l10n from scripts/l10n/dict/<language>.tsv.
// Anything not in it is shown in English. Main thread only.
//
// Rules, which the build tool depends on:
//   - pass a string literal; for words kept in a table, mark them KVTR_NOOP("...") and call kvtr(table[i])
//   - one English meaning per key; where it needs two translations, give a context: kvtr("Open", "state")
//   - values go in as [NAME] placeholders (kvtrf), never glued into the middle of a sentence

#define KVTR_NOOP(english) english

const std::string& kvtr(const char* english);
const std::string& kvtr(const char* english, const char* context);

// the words with their [PLACEHOLDERS] filled: kvtrf("Page [PAGE] of [COUNT]", { { "[PAGE]", "1" }, { "[COUNT]", "3" } })
std::string kvtrf(const char* english, std::initializer_list<std::pair<const char*, std::string>> values);

#endif
