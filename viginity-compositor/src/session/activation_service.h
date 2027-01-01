// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

#include "base/dbus.h"

#include <functional>
#include <memory>
#include <string>
#include <sys/types.h>

namespace viginity::session {

// org.viginity.Activation1 at /org/viginity/Activation1: mints an
// xdg-activation token for the desktop portal. The portal launches the
// browser on an application's behalf when a link is opened, and the browser
// needs a token to bring an existing window forward. Only the portal may ask:
// a token handed to anything else would let it take the focus whenever it
// liked.
class ActivationService
{
public:
    using TokenSource = std::function<std::string()>;

    // `portalExecutable` is the only program allowed to call; empty is the
    // installed portal. The session bus when no connection is given.
    explicit ActivationService(TokenSource createToken, std::string portalExecutable = {},
                               base::dbus::Connection *bus = nullptr);
    ~ActivationService();

    ActivationService(const ActivationService &) = delete;
    ActivationService &operator=(const ActivationService &) = delete;

    bool registerService();

    // The program allowed to create tokens, as /proc/<pid>/exe reports it.
    static std::string installedPortal();

    // True when `pid` runs the trusted program: its executable resolves to
    // the path, and that file belongs to root and no one else may write it.
    bool isTrusted(pid_t pid) const;

private:
    void createToken(base::dbus::MethodCall &call);

    TokenSource m_createToken;
    std::string m_portalExecutable;
    base::dbus::Connection *m_bus;
    std::unique_ptr<base::dbus::Object> m_object;
    bool m_registered = false;
};

} // namespace viginity::session
