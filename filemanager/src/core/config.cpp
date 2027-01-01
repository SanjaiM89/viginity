// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/config.h"

#include "base/paths.h"

#include <fstream>

namespace fm {

static std::string& overridden()
{
    static std::string path;
    return path;
}

std::string settingsFile()
{
    return overridden().empty() ? viginity::base::paths::viginityConfig("filemanager") : overridden();
}

void setSettingsFile(std::string path)
{
    overridden() = std::move(path);
}

static bool readIsViginitySystem()
{
    for (const char* path : {"/etc/os-release", "/usr/lib/os-release"}) {
        std::ifstream file(path);
        if (!file)
            continue;
        std::string line;
        while (std::getline(file, line)) {
            if (line == "ID=viginity" || line == "ID=\"viginity\"" || line == "ID='viginity'")
                return true;
        }
        return false;
    }
    return false;
}

static bool& viginitySystem()
{
    static bool viginity = readIsViginitySystem();
    return viginity;
}

bool isViginitySystem()
{
    return viginitySystem();
}

void setViginitySystem(bool viginity)
{
    viginitySystem() = viginity;
}

} // namespace fm
