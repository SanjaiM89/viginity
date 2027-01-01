// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_WAYLAND_PROTOCOLS_VIGINITY_SHELL_H_
#define VIGINITY_WAYLAND_PROTOCOLS_VIGINITY_SHELL_H_

#include <wayland-server-core.h>

#include <cstdint>

namespace viginity::wm {
class WindowManager;
}

namespace viginity::wayland {

class PrivilegedClients;

constexpr uint32_t kViginityShellVersion = 1;

class WaylandViginityShell
{
public:
    WaylandViginityShell(wm::WindowManager* windowManager, PrivilegedClients* privileged);
    WaylandViginityShell(const WaylandViginityShell&) = delete;
    WaylandViginityShell& operator=(const WaylandViginityShell&) = delete;

    wm::WindowManager* windowManager() const { return m_windowManager; }
    PrivilegedClients* privileged() const { return m_privileged; }

private:
    wm::WindowManager* m_windowManager = nullptr;
    PrivilegedClients* m_privileged = nullptr;
};

// `shell` must outlive the global; registering it with the privileged registry hides it from ordinary clients.
wl_global* createViginityShellGlobal(wl_display* display, WaylandViginityShell* shell);

} // namespace viginity::wayland

#endif // VIGINITY_WAYLAND_PROTOCOLS_VIGINITY_SHELL_H_
