// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/network_glyphs.h"

#include "ui/icon.h"

namespace viginity::shell {

namespace {

// A display with its cable plugged in: the wired network symbol macOS and
// the desktops share. ViginityUI carries only the Wi-Fi glyphs, so the bar drew
// nothing for Ethernet until these were registered.
constexpr auto kWiredSvg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16"><g fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round" stroke-linejoin="round"><rect x="1.95" y="2.5" width="12.1" height="8.2" rx="1.7"/><path d="M8 10.7v1.45"/><path d="M5.6 13.9h4.8"/></g></svg>)svg";

// The same with the connection light on, for a row that is up.
constexpr auto kWiredActivatedSvg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16"><g fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round" stroke-linejoin="round"><rect x="1.95" y="2.5" width="12.1" height="8.2" rx="1.7"/><path d="M8 10.7v1.45"/><path d="M5.6 13.9h4.8"/></g><circle cx="12.35" cy="4.65" r="1.15" fill="currentColor"/></svg>)svg";

// No cable: the same symbol faded, struck through.
constexpr auto kWiredDisconnectedSvg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16" viewBox="0 0 16 16"><g fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round" stroke-linejoin="round" opacity=".5"><rect x="1.95" y="2.5" width="12.1" height="8.2" rx="1.7"/><path d="M8 10.7v1.45"/><path d="M5.6 13.9h4.8"/></g><path d="M2.3 13.7 13.7 2.3" fill="none" stroke="currentColor" stroke-width="1.3" stroke-linecap="round"/></svg>)svg";

} // namespace

void ensureNetworkGlyphs()
{
    static const bool registered = [] {
        ui::Icon::registerGlyph("network-wired", kWiredSvg);
        ui::Icon::registerGlyph("network-wired-activated", kWiredActivatedSvg);
        ui::Icon::registerGlyph("network-wired-disconnected", kWiredDisconnectedSvg);
        return true;
    }();
    (void)registered;
}

} // namespace viginity::shell
