// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SHELL_MENUBAR_NETWORK_GLYPHS_H_
#define VIGINITY_SHELL_MENUBAR_NETWORK_GLYPHS_H_

namespace viginity::shell {

// Registers the wired-network glyphs ViginityUI does not carry, so the bar and
// the network panel can draw an Ethernet icon. Safe to call more than once.
void ensureNetworkGlyphs();

} // namespace viginity::shell

#endif // VIGINITY_SHELL_MENUBAR_NETWORK_GLYPHS_H_
