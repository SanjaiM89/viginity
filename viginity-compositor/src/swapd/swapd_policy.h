// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SWAPD_POLICY_H
#define VIGINITY_SWAPD_POLICY_H

#include "swapd/swapd_config.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace viginity::swapd {

struct MemoryInfo {
    std::uint64_t mem_total_kb = 0;
    std::uint64_t mem_available_kb = 0;
    std::uint64_t swap_total_kb = 0;
    std::uint64_t swap_free_kb = 0;
};

struct SwapInfo {
    // Disk-backed swap only; zram is deliberately excluded.
    std::uint64_t disk_swap_kb = 0;
    std::size_t disk_files = 0;
    // Used space per disk-backed file, so a shrink never has to page in a
    // file that is still holding a lot of swapped memory.
    std::map<std::string, std::uint64_t> disk_used_kb;
    // Every path currently in /proc/swaps, used to avoid deleting a live file.
    std::set<std::string> active_paths;
};

enum class Action {
    None,
    Grow,
    Shrink,
};

struct Decision {
    Action action = Action::None;
    std::string reason;
    // For Shrink: the file to reclaim. Always inside Config::directory.
    std::string path;
};

// The policy is pure so it can be tested without touching swap. Growth stops
// before the root filesystem would drop below Config::reserve_mb; shrinking
// only ever removes a redundant file and only when RAM is comfortable.
Decision decide(const Config &config, const MemoryInfo &memory, const SwapInfo &swap,
                std::uint64_t disk_available_mb);

} // namespace viginity::swapd

#endif // VIGINITY_SWAPD_POLICY_H
