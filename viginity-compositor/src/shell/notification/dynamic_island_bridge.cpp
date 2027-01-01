#include "shell/notification/dynamic_island_bridge.h"

#include <algorithm>
#include <cctype>

#include "base/logging.h"
#include "compositor/surface.h"
#include "shell/common/app_launcher.h"
#include "shell/common/applications.h"
#include "shell/common/task_manager.h"
#include "shell/common/task_windows.h"
#include "shell/notification/notification_models.h"
#include "wm/activation.h"
#include "wm/window.h"
#include "wm/window_manager.h"
#include "wm/window_state.h"

namespace viginity::shell {

namespace dbus = base::dbus;

static const base::LogCategory cfIslandBridge("viginity.shell.notifications.island-bridge");

DynamicIslandBridge::DynamicIslandBridge(dbus::Connection *bus,
                                         NotificationServer &server,
                                         NotificationBanners &banners,
                                         NotificationHistory &history,
                                         wm::WindowManager *wm,
                                         Applications *applications,
                                         TaskManager *tasks,
                                         ApplicationLauncher *launcher)
    : m_bus(bus)
    , m_server(server)
    , m_banners(banners)
    , m_history(history)
    , m_wm(wm)
    , m_applications(applications)
    , m_tasks(tasks)
    , m_launcher(launcher)
{
    m_subscriptions.push_back(server.notificationAdded.connect([this](const Notification &n) { emitAdded(n); }));
    m_subscriptions.push_back(server.notificationReplaced.connect([this](uint32_t id, const Notification &n) { emitReplaced(id, n); }));
    m_subscriptions.push_back(server.notificationRemoved.connect([this](uint32_t id, NotificationServer::CloseReason reason) { emitRemoved(id, reason); }));
    if (m_wm) {
        m_subscriptions.push_back(m_wm->windowAdded.connect([this](wm::Window *window) {
            if (window && window->applicationId() == "viginity-dynamic-island") {
                if (m_inputRegion) {
                    if (auto *surface = window->rootSurface())
                        surface->setInputRegionOverride(base::Region(*m_inputRegion));
                }
                refreshClientState();
            }
        }));
        m_subscriptions.push_back(m_wm->windowRemoved.connect([this](wm::Window *window) {
            if (window && window->applicationId() == "viginity-dynamic-island")
                refreshClientState();
        }));
        m_subscriptions.push_back(m_wm->pointerPressed.connect([this](wm::Window *target) {
            if (!m_clientActive || !m_expanded)
                return;
            if (target && target->applicationId() == "viginity-dynamic-island")
                return;
            if (m_object)
                m_object->emitSignal("CollapseRequested");
        }));
        refreshClientState();
    }
}

void DynamicIslandBridge::refreshClientState()
{
    if (!m_wm)
        return;
    bool active = false;
    for (wm::Window *window : m_wm->windows()) {
        if (window && window->applicationId() == "viginity-dynamic-island") {
            active = true;
            break;
        }
    }
    if (active != m_clientActive) {
        m_clientActive = active;
        if (!active)
            m_expanded = false;
        clientActiveChanged(m_clientActive);
    }
}

DynamicIslandBridge::~DynamicIslandBridge()
{
    if (m_object && m_bus)
        m_bus->releaseName("org.viginity.DynamicIsland");
}

DynamicIslandBridge::Forwarded DynamicIslandBridge::fromNotification(const Notification &notification)
{
    Forwarded out;
    out.id = notification.id;
    out.appName = notification.appName;
    out.appIcon = notification.appIcon;
    out.summary = notification.summary;
    out.body = notification.body;
    out.actions = notification.actions;
    out.timeout = notification.timeout;
    out.service = notification.service;
    out.hints["urgency"] = dbus::Variant(uint8_t(notification.urgency));
    out.hints["desktop-entry"] = dbus::Variant(notification.desktopEntry);
    out.hints["image-path"] = dbus::Variant(notification.image);
    out.hints["value"] = dbus::Variant(int32_t(notification.value));
    return out;
}

DynamicIslandBridge::ForwardedTuple DynamicIslandBridge::tupleFor(const Forwarded &n) const
{
    return ForwardedTuple(
            n.id, n.appName, n.appIcon, n.summary, n.body, n.actions, n.hints, n.timeout, n.service);
}

bool DynamicIslandBridge::registerService()
{
    if (m_object)
        return true;
    if (!m_bus)
        return false;

    auto object = std::make_unique<dbus::Object>(m_bus, "/DynamicIsland", "org.viginity.DynamicIsland");
    object->addMethod("GetActive", [this] {
        std::vector<ForwardedTuple> list;
        for (const Notification &n : m_banners.notifications())
            list.push_back(tupleFor(fromNotification(n)));
        return list;
    });
    object->addMethod("GetHistory", [this] {
        std::vector<ForwardedTuple> list;
        if (m_history.isLoaded()) {
            for (const Notification &n : m_history.notifications())
                list.push_back(tupleFor(fromNotification(n)));
        }
        return list;
    });
    object->addMethod("InvokeAction", [this](uint32_t id, const std::string &key) {
        m_banners.invokeAction(id, key);
        if (key == "default") {
            const int row = m_banners.rowOf(id);
            if (row >= 0) {
                const Notification &n = m_banners.notifications()[size_t(row)];
                activateApp(n.desktopEntry, n.appName);
            }
        }
    }, dbus::ArgumentNames{{"id", "key"}, {}});
    object->addMethod("ActivateApp", [this](const std::string &desktopEntry, const std::string &appName) {
        activateApp(desktopEntry, appName);
    }, dbus::ArgumentNames{{"desktopEntry", "appName"}, {}});
    object->addMethod("Close", [this](uint32_t id, uint32_t reason) {
        if (reason == uint32_t(NotificationServer::CloseReason::Expired))
            m_banners.expired(id);
        else
            m_banners.close(id);
    }, dbus::ArgumentNames{{"id", "reason"}, {}});
    object->addMethod("Toggle", [] { /* opened/closed by the external island; centre wiring is compositor-side */ });
    object->addMethod("ClearHistory", [this] { m_history.clearAll(); });
    object->addMethod("SetInputRegion", [this](int32_t x, int32_t y, int32_t width, int32_t height) {
        if (width <= 0 || height <= 0) {
            clearInputRegion();
            return;
        }
        applyInputRegion(base::Rect(x, y, width, height));
    }, dbus::ArgumentNames{{"x", "y", "width", "height"}, {}});
    object->addMethod("ClearInputRegion", [this] { clearInputRegion(); });
    object->addMethod("SetExpanded", [this](bool expanded) { m_expanded = expanded; },
                      dbus::ArgumentNames{{"expanded"}, {}});
    object->addSignal("NotificationAdded", "(usssssasa{sv}is)");
    object->addSignal("NotificationReplaced", "(usssssasa{sv}is)");
    object->addSignal("NotificationRemoved", "uu");
    object->addSignal("ToggleRequested", "");
    object->addSignal("CollapseRequested", "");

    if (!object->publish()) {
        CF_WARNING(cfIslandBridge) << "Cannot export /DynamicIsland";
        return false;
    }
    if (!m_bus->requestName("org.viginity.DynamicIsland", dbus::Connection::DoNotQueue)) {
        CF_WARNING(cfIslandBridge) << "Cannot own org.viginity.DynamicIsland";
        return false;
    }
    m_object = std::move(object);
    return true;
}

void DynamicIslandBridge::emitAdded(const Notification &notification)
{
    if (m_object)
        m_object->emitSignal("NotificationAdded", tupleFor(fromNotification(notification)));
}

void DynamicIslandBridge::emitReplaced(uint32_t, const Notification &notification)
{
    if (m_object)
        m_object->emitSignal("NotificationReplaced", tupleFor(fromNotification(notification)));
}

void DynamicIslandBridge::emitRemoved(uint32_t id, NotificationServer::CloseReason reason)
{
    if (m_object)
        m_object->emitSignal("NotificationRemoved", id, uint32_t(reason));
}

void DynamicIslandBridge::requestToggle()
{
    if (!m_object)
        return;
    if (m_expanded)
        m_object->emitSignal("CollapseRequested");
    else
        m_object->emitSignal("ToggleRequested");
}

void DynamicIslandBridge::requestCollapse()
{
    if (m_object)
        m_object->emitSignal("CollapseRequested");
}

void DynamicIslandBridge::applyInputRegion(const base::Rect &rect)
{
    m_inputRegion = rect;
    refreshClientState();
    if (!m_wm)
        return;
    for (viginity::wm::Window *window : m_wm->windows()) {
        if (!window || window->applicationId() != "viginity-dynamic-island")
            continue;
        if (auto *surface = window->rootSurface())
            surface->setInputRegionOverride(base::Region(rect));
    }
}

void DynamicIslandBridge::clearInputRegion()
{
    m_inputRegion.reset();
    if (!m_wm)
        return;
    for (viginity::wm::Window *window : m_wm->windows()) {
        if (!window || window->applicationId() != "viginity-dynamic-island")
            continue;
        if (auto *surface = window->rootSurface())
            surface->setInputRegionOverride(std::nullopt);
    }
}

namespace {

std::string lowerAscii(std::string value)
{
    for (char &ch : value)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

std::string stripDesktopSuffix(std::string value)
{
    constexpr std::string_view kSuffix = ".desktop";
    if (value.size() > kSuffix.size()
        && lowerAscii(value.substr(value.size() - kSuffix.size())) == kSuffix) {
        value.resize(value.size() - kSuffix.size());
    }
    return value;
}

bool equalsIgnoreCase(const std::string &a, const std::string &b)
{
    return !a.empty() && !b.empty() && lowerAscii(a) == lowerAscii(b);
}

bool containsIgnoreCase(const std::string &haystack, const std::string &needle)
{
    if (haystack.empty() || needle.empty())
        return false;
    return lowerAscii(haystack).find(lowerAscii(needle)) != std::string::npos;
}

} // namespace

void DynamicIslandBridge::activateApp(const std::string &desktopEntry, const std::string &appName)
{
    const std::string cleanId = stripDesktopSuffix(desktopEntry);

    DesktopEntryPtr entry;
    if (m_applications) {
        if (!desktopEntry.empty())
            entry = m_applications->byId(desktopEntry);
        if (!entry && !cleanId.empty())
            entry = m_applications->byId(cleanId);
        if (!entry) {
            for (const DesktopEntryPtr &candidate : m_applications->applications()) {
                if (!candidate)
                    continue;
                if (equalsIgnoreCase(candidate->id, desktopEntry) || equalsIgnoreCase(candidate->id, cleanId)
                    || equalsIgnoreCase(candidate->name, appName)
                    || equalsIgnoreCase(candidate->startupWMClass, desktopEntry)
                    || equalsIgnoreCase(candidate->startupWMClass, cleanId)
                    || equalsIgnoreCase(candidate->startupWMClass, appName)) {
                    entry = candidate;
                    break;
                }
            }
        }
    }

    if (m_tasks) {
        auto tryActivateGroup = [&](const std::string &group) {
            if (group.empty())
                return false;
            const std::vector<uint64_t> ids = m_tasks->windows(group);
            if (ids.empty())
                return false;
            m_tasks->taskWindows().activate(ids.back());
            return true;
        };

        if ((entry && tryActivateGroup(entry->id)) || tryActivateGroup(desktopEntry) || tryActivateGroup(cleanId)
            || tryActivateGroup(appName)) {
            return;
        }

        for (const std::string &group : m_tasks->applications()) {
            const DesktopEntryPtr groupEntry = m_tasks->entry(group);
            const bool matched = equalsIgnoreCase(group, desktopEntry) || equalsIgnoreCase(group, cleanId)
                    || equalsIgnoreCase(group, appName)
                    || (groupEntry
                        && (equalsIgnoreCase(groupEntry->name, appName)
                            || equalsIgnoreCase(groupEntry->id, cleanId)));
            if (matched && tryActivateGroup(group))
                return;
        }
    }

    if (m_wm) {
        const auto &windows = m_wm->windows();
        for (auto it = windows.rbegin(); it != windows.rend(); ++it) {
            wm::Window *window = *it;
            if (!window || window->isShellWindow() || window->isPopup())
                continue;
            const std::string &winAppId = window->applicationId();
            const std::string &winTitle = window->title();
            const bool matched = equalsIgnoreCase(winAppId, desktopEntry) || equalsIgnoreCase(winAppId, cleanId)
                    || equalsIgnoreCase(winAppId, appName)
                    || (entry && (equalsIgnoreCase(winAppId, entry->id)
                                  || equalsIgnoreCase(winAppId, entry->startupWMClass)
                                  || equalsIgnoreCase(winAppId, entry->name)))
                    || containsIgnoreCase(winAppId, cleanId) || containsIgnoreCase(winTitle, appName);
            if (matched) {
                m_wm->unhideApplication(window);
                window->setHidden(false);
                if (window->state() && window->state()->isMinimized())
                    window->restore();
                m_wm->activation()->activate(window);
                return;
            }
        }
    }

    if (entry && m_launcher)
        m_launcher->launch(*entry);
}

} // namespace viginity::shell
