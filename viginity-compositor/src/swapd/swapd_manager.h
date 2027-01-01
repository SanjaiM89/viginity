// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SWAPD_MANAGER_H
#define VIGINITY_SWAPD_MANAGER_H

#include "swapd/swapd_config.h"

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace viginity::swapd {

// Owns the swapfiles in Config::directory. It only touches files matching
// "swapfile.<number>", so it can never delete an unrelated file.
class Manager {
public:
    explicit Manager(Config config);

    bool prepare(std::string *error);

    // Removes files left behind by a previous boot. Active paths from
    // /proc/swaps are never touched.
    std::vector<std::string> removeStale(const std::set<std::string> &activePaths);

    bool addChunk(std::string *error);
    bool removeFile(const std::string &path, const std::set<std::string> &activePaths,
                    std::string *error);

    const std::string &lastPath() const { return m_lastPath; }

private:
    std::vector<std::filesystem::path> files() const;
    std::uint64_t nextIndex() const;
    bool isSwapfileName(const std::string &name) const;
    bool run(const std::vector<std::string> &command, std::string *error) const;

    Config m_config;
    std::string m_mkswap;
    std::string m_swapon;
    std::string m_swapoff;
    std::string m_lastPath;
};

} // namespace viginity::swapd

#endif // VIGINITY_SWAPD_MANAGER_H
