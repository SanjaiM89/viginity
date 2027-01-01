// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SWAPD_CONFIG_H
#define VIGINITY_SWAPD_CONFIG_H

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace viginity::swapd {

// Defaults chosen for a 16 GiB laptop: zram (4 GiB, priority 100) is used
// first, disk swap is added in 8 GiB files only when free swap is low, and the
// root filesystem always keeps 20 GiB free.
struct Config {
    std::filesystem::path directory = "/var/lib/viginity-swap";
    std::uint64_t chunk_mb = 8192;
    std::uint64_t min_free_swap_mb = 2048;
    std::uint64_t shrink_free_swap_mb = 16384;
    std::uint64_t reserve_mb = 20480;
    std::uint64_t interval_seconds = 10;
    int priority = 10;
};

inline constexpr const char *kDefaultConfigPath = "/etc/viginity/swapd.conf";

// Parses the small key=value configuration format used by viginity-swapd.
// Unknown keys and malformed values are errors so a typo cannot silently
// disable the service.
std::optional<Config> parseConfig(std::istream &input, std::string *error);

std::optional<Config> loadConfig(const std::filesystem::path &path, std::string *error);

} // namespace viginity::swapd

#endif // VIGINITY_SWAPD_CONFIG_H
