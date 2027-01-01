// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "swapd/swapd_policy.h"

#include <algorithm>

namespace viginity::swapd {

namespace {

// swapoff has to page every used block back into RAM. Only reclaim files that
// are almost empty: pulling a full 8 GiB file back in could stall the desktop
// that this service exists to keep responsive.
constexpr std::uint64_t kMaxReclaimUsedKb = 512 * 1024;

} // namespace

Decision decide(const Config &config, const MemoryInfo &memory, const SwapInfo &swap,
                std::uint64_t disk_available_mb)
{
    const std::uint64_t swap_free_mb = memory.swap_free_kb / 1024;

    if (swap_free_mb < config.min_free_swap_mb) {
        if (disk_available_mb < config.reserve_mb + config.chunk_mb) {
            return {Action::None,
                    "free swap " + std::to_string(swap_free_mb) + " MiB is below "
                            + std::to_string(config.min_free_swap_mb) + " MiB, but only "
                            + std::to_string(disk_available_mb) + " MiB is free on disk"};
        }
        return {Action::Grow,
                "free swap " + std::to_string(swap_free_mb) + " MiB is below "
                        + std::to_string(config.min_free_swap_mb) + " MiB"};
    }

    const bool plenty_of_swap = swap_free_mb > config.shrink_free_swap_mb;
    const bool redundant_file = swap.disk_files > 1;
    const bool comfortable_memory =
            memory.mem_total_kb > 0 && memory.mem_available_kb > memory.mem_total_kb / 4;
    if (plenty_of_swap && redundant_file && comfortable_memory) {
        const auto victim = std::min_element(
                swap.disk_used_kb.begin(), swap.disk_used_kb.end(),
                [](const auto &left, const auto &right) { return left.second < right.second; });
        if (victim != swap.disk_used_kb.end() && victim->second <= kMaxReclaimUsedKb) {
            return {Action::Shrink,
                    "free swap " + std::to_string(swap_free_mb) + " MiB is above "
                            + std::to_string(config.shrink_free_swap_mb)
                            + " MiB and " + victim->first + " holds only "
                            + std::to_string(victim->second / 1024) + " MiB",
                    victim->first};
        }
    }

    return {Action::None,
            "free swap " + std::to_string(swap_free_mb) + " MiB is within limits"};
}

} // namespace viginity::swapd
