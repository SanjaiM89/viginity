// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "swapd/swapd_proc.h"

#include <fstream>
#include <sstream>

#include <sys/statvfs.h>

namespace viginity::swapd {

namespace {

std::string trim(const std::string &text)
{
    const auto begin = text.find_first_not_of(" \t\r");
    if (begin == std::string::npos)
        return {};
    const auto end = text.find_last_not_of(" \t\r");
    return text.substr(begin, end - begin + 1);
}

} // namespace

std::optional<MemoryInfo> parseMemoryInfo(std::istream &input, std::string *error)
{
    MemoryInfo info;
    bool sawAvailable = false;
    std::string line;

    while (std::getline(input, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos)
            continue;

        const std::string key = trim(line.substr(0, colon));
        std::istringstream value(line.substr(colon + 1));
        std::uint64_t number = 0;
        if (!(value >> number))
            continue;

        if (key == "MemTotal")
            info.mem_total_kb = number;
        else if (key == "MemAvailable") {
            info.mem_available_kb = number;
            sawAvailable = true;
        } else if (key == "SwapTotal")
            info.swap_total_kb = number;
        else if (key == "SwapFree")
            info.swap_free_kb = number;
    }

    if (!info.mem_total_kb) {
        if (error)
            *error = "cannot read MemTotal from /proc/meminfo";
        return std::nullopt;
    }
    if (!sawAvailable) {
        if (error)
            *error = "cannot read MemAvailable from /proc/meminfo";
        return std::nullopt;
    }

    if (error)
        error->clear();
    return info;
}

std::optional<MemoryInfo> readMemoryInfo(std::string *error)
{
    std::ifstream input("/proc/meminfo");
    if (!input) {
        if (error)
            *error = "cannot open /proc/meminfo";
        return std::nullopt;
    }
    return parseMemoryInfo(input, error);
}

std::optional<SwapInfo> parseSwapInfo(std::istream &input, std::string *error)
{
    SwapInfo info;
    std::string line;
    bool header = true;

    while (std::getline(input, line)) {
        if (header) {
            header = false;
            continue;
        }
        if (line.empty())
            continue;

        std::istringstream fields(line);
        std::string path;
        std::string type;
        std::uint64_t size = 0;
        std::uint64_t used = 0;
        int priority = 0;
        if (!(fields >> path >> type >> size >> used >> priority))
            continue;

        info.active_paths.insert(path);
        if (path.rfind("/dev/zram", 0) == 0)
            continue;

        info.disk_swap_kb += size;
        info.disk_used_kb[path] = used;
        ++info.disk_files;
    }

    if (error)
        error->clear();
    return info;
}

std::optional<SwapInfo> readSwapInfo(std::string *error)
{
    std::ifstream input("/proc/swaps");
    if (!input) {
        if (error)
            *error = "cannot open /proc/swaps";
        return std::nullopt;
    }
    return parseSwapInfo(input, error);
}

std::optional<std::uint64_t> diskAvailableMb(const std::filesystem::path &path, std::string *error)
{
    std::filesystem::path existing = path;
    std::error_code ec;
    while (!existing.empty() && !std::filesystem::exists(existing, ec))
        existing = existing.parent_path();
    if (existing.empty())
        existing = "/";

    struct statvfs stats {};
    if (statvfs(existing.c_str(), &stats) != 0) {
        if (error)
            *error = "cannot stat " + existing.string();
        return std::nullopt;
    }

    if (error)
        error->clear();
    return (static_cast<std::uint64_t>(stats.f_bavail) * stats.f_frsize) / (1024 * 1024);
}

} // namespace viginity::swapd
