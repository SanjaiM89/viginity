#ifndef VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_BRIDGE_H_
#define VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_BRIDGE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/signal.h"
#include "shell/notification/notification.h"
#include "shell/notification/notification_server.h"

namespace viginity::wm { class WindowManager; }

namespace viginity::shell {

class Applications;
class ApplicationLauncher;
class NotificationBanners;
class NotificationHistory;
class TaskManager;

// A small D-Bus bridge for the Rust+GPUI Dynamic Island.
// It keeps the compositor as the authoritative org.freedesktop.Notifications
// owner and forwards notification events to an out-of-process renderer.
class DynamicIslandBridge
{
public:
    DynamicIslandBridge(base::dbus::Connection *bus,
                        NotificationServer &server,
                        NotificationBanners &banners,
                        NotificationHistory &history,
                        wm::WindowManager *wm = nullptr,
                        Applications *applications = nullptr,
                        TaskManager *tasks = nullptr,
                        ApplicationLauncher *launcher = nullptr);
    ~DynamicIslandBridge();

    bool registerService();
    bool hasActiveClient() const { return m_clientActive; }
    void requestToggle();
    void requestCollapse();
    base::Signal<bool> clientActiveChanged;

private:
    void refreshClientState();
    struct Forwarded {
        uint32_t id = 0;
        std::string appName;
        std::string appIcon;
        std::string summary;
        std::string body;
        std::vector<std::string> actions;
        base::dbus::VariantMap hints;
        int32_t timeout = -1;
        std::string service;
    };

    using ForwardedTuple = std::tuple<uint32_t, std::string, std::string, std::string, std::string,
                                      std::vector<std::string>, base::dbus::VariantMap, int32_t, std::string>;

    static Forwarded fromNotification(const Notification &notification);
    ForwardedTuple tupleFor(const Forwarded &notification) const;
    void emitAdded(const Notification &notification);
    void emitReplaced(uint32_t id, const Notification &notification);
    void emitRemoved(uint32_t id, NotificationServer::CloseReason reason);

    void applyInputRegion(const base::Rect &rect);
    void clearInputRegion();
    void activateApp(const std::string &desktopEntry, const std::string &appName);

    base::dbus::Connection *m_bus = nullptr;
    NotificationServer &m_server;
    NotificationBanners &m_banners;
    NotificationHistory &m_history;
    wm::WindowManager *m_wm = nullptr;
    Applications *m_applications = nullptr;
    TaskManager *m_tasks = nullptr;
    ApplicationLauncher *m_launcher = nullptr;
    bool m_clientActive = false;
    bool m_expanded = false;
    std::optional<base::Rect> m_inputRegion;
    std::unique_ptr<base::dbus::Object> m_object;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace viginity::shell

#endif // VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_BRIDGE_H_
