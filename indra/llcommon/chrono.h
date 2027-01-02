/**
 * @file   chrono.h
 * @author Nat Goodspeed
 * @date   2021-10-05
 * @brief  supplement <chrono> with utility functions
 * 
 * $LicenseInfo:firstyear=2021&license=viewerlgpl$
 * Copyright (c) 2021, Linden Research, Inc.
 * $/LicenseInfo$
 */

#if ! defined(LL_CHRONO_H)
#define LL_CHRONO_H

#include <chrono>
#include <type_traits>              // std::is_same_v

namespace LL
{

// std::chrono::time_point_cast() only works within one clock. This also converts
// between clocks, by the difference between what each calls now(); expect about
// a microsecond of error. See https://stackoverflow.com/a/35293183
template <typename DestTimePoint, typename SrcTimePoint>
DestTimePoint time_point_cast(const SrcTimePoint& time)
{
    using DestClock = typename DestTimePoint::clock;
    using SrcClock = typename SrcTimePoint::clock;

    if constexpr (std::is_same_v<DestClock, SrcClock>)
    {
        return std::chrono::time_point_cast<typename DestTimePoint::duration>(time);
    }
    else
    {
        // read the source clock either side of the destination clock and split the difference
        const auto src_before = SrcClock::now();
        const auto dest_now = DestClock::now();
        const auto src_after = SrcClock::now();
        const auto src_now = src_before + (src_after - src_before) / 2;
        return dest_now + (time - src_now);
    }
}

} // namespace LL

#endif /* ! defined(LL_CHRONO_H) */
