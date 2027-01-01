// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SWAPD_PROC_H
#define VIGINITY_SWAPD_PROC_H

#include "swapd/swapd_policy.h"

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace viginity::swapd {

// The parse functions take a stream so the daemon's inputs can be tested with
// fixed /proc content.
std::optional<MemoryInfo> parseMemoryInfo(std::istream &input, std::string *error);
std::optional<MemoryInfo> readMemoryInfo(std::string *error);

std::optional<SwapInfo> parseSwapInfo(std::istream &input, std::string *error);
std::optional<SwapInfo> readSwapInfo(std::string *error);

// Available space in MiB, walking up to the nearest existing parent when the
// swap directory has not been created yet.
std::optional<std::uint64_t> diskAvailableMb(const std::filesystem::path &path, std::string *error);

} // namespace viginity::swapd

#endif // VIGINITY_SWAPD_PROC_H
