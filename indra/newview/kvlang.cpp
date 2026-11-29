/**
 * @file kvlang.cpp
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

#include "llviewerprecompiledheaders.h"

#include "kvlang.h"

#include "lldir.h"
#include "llstring.h"
#include "llxmlnode.h"

#include <unordered_map>

namespace
{
    const char SEPARATOR = '\x04';   // between a context and the English in a key

    struct Words
    {
        std::unordered_map<std::string, std::string> translated;
        std::unordered_map<std::string, std::string> english;   // keeps untranslated results alive to hand out
        bool loaded = false;

        // read on first use, by which time the language has been chosen
        void load()
        {
            if (loaded || !gDirUtilp) { return; }
            loaded = true;

            // there is no English file: English is what the code already says
            const std::vector<std::string> paths = gDirUtilp->findSkinnedFilenames(LLDir::XUI, "s24_words.xml");
            if (paths.empty()) { return; }
            LLXMLNodePtr root;
            if (!LLXMLNode::parseFile(paths.back(), root, nullptr) || root.isNull())
            {
                LL_WARNS("Language") << "Cannot read " << paths.back() << LL_ENDL;
                return;
            }
            for (LLXMLNodePtr child = root->getFirstChild(); child.notNull(); child = child->getNextSibling())
            {
                std::string source, context, text;
                child->getAttributeString("en", source);
                child->getAttributeString("ctx", context);
                child->getAttributeString("to", text);
                if (source.empty() || text.empty()) { continue; }
                translated[context.empty() ? source : context + SEPARATOR + source] = text;
            }
        }

        const std::string& find(const std::string& key, const char* fallback)
        {
            load();
            const auto found = translated.find(key);
            if (found != translated.end()) { return found->second; }
            auto kept = english.find(key);
            if (kept == english.end()) { kept = english.emplace(key, fallback).first; }
            return kept->second;
        }
    };

    Words& words()
    {
        static Words sWords;
        return sWords;
    }
}

const std::string& kvtr(const char* english)
{
    return words().find(english, english);
}

const std::string& kvtr(const char* english, const char* context)
{
    return words().find(std::string(context) + SEPARATOR + english, english);
}

std::string kvtrf(const char* english, std::initializer_list<std::pair<const char*, std::string>> values)
{
    std::string text = kvtr(english);
    for (const auto& value : values)
    {
        LLStringUtil::replaceString(text, value.first, value.second);
    }
    return text;
}
