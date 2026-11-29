/**
 * @file llfloaterkvramcachestats.h
 * @brief KVRAM Cache statistics display floater
 *
 * $LicenseInfo:firstyear=2024&license=viewerlgpl$
 * Kirstens S24 Viewer Source Code
 * $/LicenseInfo$
 */

#ifndef LL_LLFLOATERKVRAMCACHESTATS_H
#define LL_LLFLOATERKVRAMCACHESTATS_H

#include "llfloater.h"

// S24: the RAM cache statistics window. A shell around one custom-drawn view (KVRamStatsView, in the .cpp) that reads
// the cache directly and draws the dials, meters, tiles and the two-minute trend; the floater itself only places and
// resizes the window.
class LLFloaterKVRAMCacheStats : public LLFloater
{
public:
    LLFloaterKVRAMCacheStats(const LLSD& key);
    ~LLFloaterKVRAMCacheStats() override;

    bool postBuild() override;
    void onOpen(const LLSD& key) override;

    // grows or shrinks the window downward by dh pixels, its top edge staying put (used when compact mode is switched)
    void resizeBy(S32 dh);
};

#endif // LL_LLFLOATERKVRAMCACHESTATS_H
