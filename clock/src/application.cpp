// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "application.h"

#include "base/dbus.h"

namespace clockapp {

App::App() = default;

App::~App() = default;

void App::publish(viginity::base::dbus::Connection* bus)
{
    if (!bus)
        return;
    m_object = std::make_unique<viginity::base::dbus::Object>(bus, kPath, kService);
    m_object->addMethod(
        "open",
        [this](const std::vector<std::string>&, const std::string& activationToken) {
            activateRequested.emit(activationToken);
        },
        viginity::base::dbus::ArgumentNames{{"paths", "activationToken"}, {}});
    // Only this process writes the alarms file, so the alarm service asks
    // here to start a finished timer again.
    m_object->addMethod(
        "RepeatTimer", [this](const std::string& id) { repeatTimerRequested.emit(id); },
        viginity::base::dbus::ArgumentNames{{"id"}, {}});
    m_object->publish();
}

void App::publishInstance(viginity::base::dbus::Connection* bus)
{
    if (!bus)
        return;
    // The dock's view of a running application: the dock's Quit (and
    // Command+Q) ends it here rather than closing its window.
    m_instance = std::make_unique<viginity::base::dbus::Object>(bus, "/org/viginity/Application",
                                                                "org.viginity.Application");
    m_instance->addProperty("AppId", [] { return std::string("viginity-clock"); });
    m_instance->addProperty("ShowsInDock", [] { return true; });
    m_instance->addMethod(
        "Launch",
        [this](const std::vector<std::string>&, const std::string& activationToken) {
            activateRequested.emit(activationToken);
        },
        viginity::base::dbus::ArgumentNames{{"paths", "activationToken"}, {}});
    m_instance->addMethod("Quit", [this] { quitRequested.emit(); });
    m_instance->publish();
    bus->requestName("org.viginity.Application.viginity_clock");
}

} // namespace clockapp
