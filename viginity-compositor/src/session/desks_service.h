// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "wm/desks/desks_controller.h"

namespace viginity::session {

// org.viginity.Desks at /org/viginity/Desks: the virtual desktops Settings
// manages. The properties carry the desks' names, which one is active and what
// the controller refuses right now; every change sends Changed.
class DesksService : public wm::DesksObserver
{
public:
    // The session bus when no connection is given.
    explicit DesksService(wm::DesksController *desks, base::dbus::Connection *bus = nullptr);
    ~DesksService() override;

    DesksService(const DesksService &) = delete;
    DesksService &operator=(const DesksService &) = delete;

    bool registerService();

    // --- DesksObserver ---
    void onDeskAdded(const wm::Desk *desk) override { notifyChanged(); }
    void onDeskRemoved(const wm::Desk *desk) override { notifyChanged(); }
    void onDeskReordered(int from, int to) override { notifyChanged(); }
    void onDeskActivationChanged(const wm::Desk *activated, const wm::Desk *deactivated) override
    {
        notifyChanged();
    }
    void onDeskNameChanged(const wm::Desk *desk) override { notifyChanged(); }
    void onDeskSwitchAnimationLaunching() override { notifyChanged(); }
    void onDeskSwitchAnimationFinished() override;

private:
    int32_t count() const;
    int32_t active() const;
    std::vector<std::string> names() const;
    bool canAdd() const;
    bool canRemove() const;
    bool busy() const;
    int32_t maximum() const;

    int32_t addDesk();
    bool removeDesk(int32_t index);
    bool activateDesk(int32_t index);
    bool setDeskName(int32_t index, const std::string &name);
    bool moveDesk(int32_t from, int32_t to);

    void notifyChanged();

    wm::DesksController *m_desks;
    base::dbus::Connection *m_bus;
    std::unique_ptr<base::dbus::Object> m_object;
    // Tells a posted notification whether this is still there.
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    bool m_registered = false;
};

} // namespace viginity::session
