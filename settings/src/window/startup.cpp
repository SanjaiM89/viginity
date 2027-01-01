// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "window/startup.h"

#include <utility>
#include <vector>

namespace settings {

namespace {

// A function-local static, so a page registering during static initialisation
// cannot run before it exists.
std::vector<std::function<void()>>& callbacks()
{
    static std::vector<std::function<void()>> list;
    return list;
}

bool ran = false;

} // namespace

void addStartupCallback(std::function<void()> callback)
{
    if (callback)
        callbacks().push_back(std::move(callback));
}

void runStartupCallbacks()
{
    if (ran)
        return;
    ran = true;
    // Copy, so a callback that adds another does not invalidate the walk.
    const auto list = callbacks();
    for (const auto& callback : list)
        callback();
}

} // namespace settings
