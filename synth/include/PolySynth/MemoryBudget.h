#pragma once

#include <cstddef>

namespace polysynth::budget
{

/**
 * External-SDRAM budgets for the .psyn host, per product.
 *
 * Total pool = arena (plugin code/data images) + synth sample pool + misc (sequencer,
 * grid mapper, stores). The host-side pool itself is a static array owned by core/synth/Synth.cpp,
 * sized from kPoolBytes.
 *
 * Tracker+/Mini values are unchanged from before this header existed (6 MB total).
 * Original (MK66) has ~1 MB of free SDRAM, so its budget is much smaller; see
 * docs/original_psyn.md.
 */
#if defined(PRODUCT_TRACKER_ORIGINAL)
inline constexpr std::size_t kArenaBytes = 512 * 1024;
inline constexpr std::size_t kMaxPreloadBytes = 256 * 1024;
inline constexpr std::size_t kSynthSamplePoolBytes = 256 * 1024;
inline constexpr std::size_t kMiscBytes = 128 * 1024;
#else
inline constexpr std::size_t kArenaBytes = 3 * 640 * 1024; // 1,920 KB
inline constexpr std::size_t kMaxPreloadBytes = 1024 * 1024;
inline constexpr std::size_t kSynthSamplePoolBytes = 4 * 1024 * 1024;
inline constexpr std::size_t kMiscBytes = 128 * 1024;
#endif
inline constexpr std::size_t kPoolBytes = kArenaBytes + kSynthSamplePoolBytes + kMiscBytes;

} // namespace polysynth::budget
