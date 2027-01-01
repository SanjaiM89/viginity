// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SHELL_NOTIFICATION_NOTIFICATIONS_H_
#define VIGINITY_SHELL_NOTIFICATION_NOTIFICATIONS_H_

#include <memory>
#include <string>

#include "base/dbus.h"
#include "base/signal.h"
#include "shell/notification/notification_models.h"
#include "shell/notification/notification_server.h"
#include "shell/notification/notification_settings.h"
#include "shell/notification/dynamic_island_bridge.h"

namespace viginity::shell {

class ApplicationLauncher;
class Applications;
class ApplicationLauncher;
class TaskManager;
} // namespace viginity::shell
namespace viginity::wm { class WindowManager; }
namespace viginity::shell {

// Exports org.viginity.Notification at /Notification, which Settings and the
// session call.
class Notifications
{
public:
    struct Files {
        std::string settings;
        std::string history;
        std::string images;

        static Files defaults();
    };

    // `launcher` starts a sender that has quit for an action on its
    // notification; may be null.
    Notifications(base::dbus::Connection *bus, Applications &applications, TaskManager *tasks,
                  Files files = Files::defaults(), wm::WindowManager *wm = nullptr,
                  ApplicationLauncher *launcher = nullptr);
    ~Notifications();

    Notifications(const Notifications &) = delete;
    Notifications &operator=(const Notifications &) = delete;

    // org.freedesktop.Notifications, then org.viginity.Notification.
    bool registerServices();

    NotificationSettings &settings() { return m_settings; }
    NotificationHistory &history() { return m_history; }
    NotificationBanners &banners() { return m_banners; }
    DynamicIslandBridge *bridge() const { return m_bridge.get(); }

private:
    base::dbus::Connection *m_bus;
    NotificationSettings m_settings;
    NotificationServer m_server;
    NotificationHistory m_history;
    NotificationBanners m_banners;
    std::unique_ptr<DynamicIslandBridge> m_bridge;
    Applications &m_applications;
    TaskManager *m_tasks = nullptr;
    wm::WindowManager *m_wm = nullptr;
    ApplicationLauncher *m_launcher = nullptr;
    std::unique_ptr<base::dbus::Object> m_object;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace viginity::shell

#endif // VIGINITY_SHELL_NOTIFICATION_NOTIFICATIONS_H_
