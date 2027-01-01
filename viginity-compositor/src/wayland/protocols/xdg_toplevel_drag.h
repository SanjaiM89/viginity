// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_WAYLAND_PROTOCOLS_XDG_TOPLEVEL_DRAG_H_
#define VIGINITY_WAYLAND_PROTOCOLS_XDG_TOPLEVEL_DRAG_H_

#include <wayland-server-core.h>

#include <cstdint>

namespace viginity::wm {
class WindowManager;
}

namespace viginity::wayland {

constexpr uint32_t kXdgToplevelDragManagerVersion = 1;

wl_global *createXdgToplevelDragGlobal(wl_display *display, wm::WindowManager *windowManager);

} // namespace viginity::wayland

#endif // VIGINITY_WAYLAND_PROTOCOLS_XDG_TOPLEVEL_DRAG_H_
