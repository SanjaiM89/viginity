// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/signal.h"

namespace settings {

// Client of the compositor's org.viginity.Desks service: the virtual desktops'
// names, which one is active, and the calls that add, remove, rename, reorder
// and switch them. The service sends Changed after every change.
class Desks
{
public:
    Desks();
    ~Desks();

    Desks(const Desks&) = delete;
    Desks& operator=(const Desks&) = delete;

    bool isAvailable() const { return m_available; }

    const std::vector<std::string>& names() const { return m_names; }
    int count() const { return int(m_names.size()); }
    int active() const { return m_active; }
    bool canAdd() const { return m_canAdd; }
    bool canRemove() const { return m_canRemove; }
    // A switch or removal is running; the compositor refuses changes meanwhile.
    bool isBusy() const { return m_busy; }
    int maximum() const { return m_maximum; }

    void addDesk();
    void removeDesk(int index);
    void activateDesk(int index);
    void renameDesk(int index, const std::string& name);
    void moveDesk(int from, int to);

    // The service came, went, or changed a desktop.
    viginity::base::Signal<> changed;

private:
    void reload();
    void apply(const viginity::base::dbus::VariantMap& properties);

    viginity::base::dbus::Proxy m_proxy;
    viginity::base::dbus::Match m_signals;
    viginity::base::dbus::NameWatch m_watch;
    viginity::base::dbus::PendingCall m_reload;
    std::vector<std::string> m_names;
    int m_active = 0;
    bool m_canAdd = false;
    bool m_canRemove = false;
    bool m_busy = false;
    int m_maximum = 8;
    bool m_available = false;
};

} // namespace settings
