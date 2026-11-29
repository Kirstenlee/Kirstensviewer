/**
 * @file krlvrestriction.h
 * @brief KRLV active-restriction storage shape.
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * KRLV is a clean-room implementation, written entirely from the public
 * RLVa API specification (the command names, syntax and behaviour
 * described at
 * https://wiki.secondlife.com/wiki/LSL_Protocol/RestrainedLoveAPI), with
 * respect and thanks to Marine Kelley, who created the original
 * RestrainedLove API and viewer, and Kitty Barnett, who created RLVa
 * (Restrained Love Viewer - Advanced). No code from their viewers, or from
 * any RLV/RLVa source tree, was read, copied, or referenced in writing this
 * module - only the published API document.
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

#ifndef KRLV_KRLVRESTRICTION_H
#define KRLV_KRLVRESTRICTION_H

#include <charconv>
#include <string>
#include <unordered_map>
#include <vector>

// KRLV: LL headers assume stdtypes.h (S32/U8/F64/...) is already visible -
// llerror.h is the same "always include first" anchor dxrender's own
// headers use for exactly this reason.
#include "llerror.h"
#include "lluuid.h"

// KRLV: a real RLV restriction is reference-counted per SOURCE object, not
// a single bool - two different objects can each impose "@sendchat=n"
// independently, and it must stay active until the LAST one releases it.
// One entry = one object currently holding one behaviour active.
struct KRlvRestrictionEntry
{
    LLUUID sourceObjectId;
    std::string option;   // the ":option" part at the time this was added, if any

    // KRLV: true when this entry was added by a "_sec" ("secure") command
    // variant (@recvchat_sec, @share_sec, ...) rather than its plain
    // counterpart. The two share one restriction key (so one behaviour
    // can be satisfied or not as a whole), but the spec gives them
    // DIFFERENT exception rules: a plain entry is cleared by an exception
    // from ANY object, a secure entry only by one from the SAME object
    // that imposed it - see KRlvHandler::isRestrictedWithException() in
    // krlvhandler.h. Defaults false so every existing addRestriction()
    // call site (the overwhelming majority, which have no "_sec" variant
    // at all) is unaffected.
    bool isSecure = false;

    // [S24] Loaded from disk and not re-sent since. Not persisted.
    bool isRestored = false;
};

// KRLV: the whole active-restriction table. Keyed by behaviour name
// (lowercase, matches KRlvCommand::behaviour) rather than an enum for
// stage 1 - a behaviour whose handler hasn't been written yet can still be
// recorded here (e.g. from @clear bookkeeping) without every behaviour
// needing an enumerator up front. May move to an enum key later once the
// full behaviour set is implemented, purely as a perf/typo-safety
// refinement - the storage SHAPE (reference-counted, per-source) is the
// part that has to be right from day one.
using KRlvRestrictionTable = std::unordered_map<std::string, std::vector<KRlvRestrictionEntry>>;

// [S24] @notify subscription limits; see krlv/README.md.
constexpr size_t KRLV_NOTIFY_MAX_PER_OBJECT = 32;
constexpr size_t KRLV_NOTIFY_MAX_TOTAL = 256;
constexpr size_t KRLV_NOTIFY_MAX_WORD = 128;

// [S24] Subscriptions are keys "notify:<channel>[;word]".
inline bool krlvIsNotifyKey(const std::string& key)
{
    return key.rfind("notify:", 0) == 0;
}

// [S24] Channel is a non-zero S32; the word is bounded and holds no ';'.
inline bool krlvIsValidNotifyKey(const std::string& key)
{
    if (!krlvIsNotifyKey(key))
    {
        return false;
    }
    const char* const end = key.data() + key.size();
    S32 channel = 0;
    const auto [next, error] = std::from_chars(key.data() + 7, end, channel); // 7 = "notify:"
    if (error != std::errc() || channel == 0)
    {
        return false;
    }
    if (next == end)
    {
        return true;
    }
    const size_t wordStart = static_cast<size_t>(next - key.data()) + 1;
    return *next == ';' && key.size() - wordStart <= KRLV_NOTIFY_MAX_WORD
        && key.find(';', wordStart) == std::string::npos;
}

// [S24] Subscriptions held by `sourceId` and by all objects.
inline void krlvCountNotify(const KRlvRestrictionTable& table, const LLUUID& sourceId, size_t& fromSource, size_t& total)
{
    fromSource = 0;
    total = 0;
    for (const auto& [key, entries] : table)
    {
        if (!krlvIsNotifyKey(key))
        {
            continue;
        }
        total += entries.size();
        for (const KRlvRestrictionEntry& entry : entries)
        {
            if (entry.sourceObjectId == sourceId)
            {
                ++fromSource;
            }
        }
    }
}

// [S24] False if `sourceId` cannot add a subscription. At a limit, a restored one is dropped
// to make room, so entries left by objects that no longer exist cannot fill the table.
inline bool krlvMakeRoomForNotify(KRlvRestrictionTable& table, const LLUUID& sourceId)
{
    size_t fromSource = 0;
    size_t total = 0;
    krlvCountNotify(table, sourceId, fromSource, total);
    const bool sourceFull = fromSource >= KRLV_NOTIFY_MAX_PER_OBJECT;
    if (!sourceFull && total < KRLV_NOTIFY_MAX_TOTAL)
    {
        return true;
    }
    for (auto it = table.begin(); it != table.end(); ++it)
    {
        if (!krlvIsNotifyKey(it->first))
        {
            continue;
        }
        auto& entries = it->second;
        for (auto entryIt = entries.begin(); entryIt != entries.end(); ++entryIt)
        {
            if (entryIt->isRestored && (!sourceFull || entryIt->sourceObjectId == sourceId))
            {
                entries.erase(entryIt);
                if (entries.empty())
                {
                    table.erase(it);
                }
                return true;
            }
        }
    }
    return false;
}

#endif // KRLV_KRLVRESTRICTION_H
