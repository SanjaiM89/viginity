// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>

namespace settings {

// A process-wide job that should run while the window exists, such as a
// monitor whose history must not stop when its page is left. A page's own
// source registers one, so a build that leaves the page out leaves the job
// out too.
void addStartupCallback(std::function<void()> callback);
// Runs each registered callback once, in the order they were registered.
void runStartupCallbacks();

} // namespace settings
