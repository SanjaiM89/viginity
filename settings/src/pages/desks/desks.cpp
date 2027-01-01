// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/desks/desks.h"

#include <cstdint>
#include <utility>

using namespace viginity::base;

namespace settings {

namespace {

constexpr auto kService = "org.viginity.Desks";
constexpr auto kPath = "/org/viginity/Desks";
constexpr auto kInterface = "org.viginity.Desks";

int intProperty(const dbus::VariantMap& properties, const std::string& name, int fallback)
{
    const auto it = properties.find(name);
    if (it == properties.end())
        return fallback;
    if (const auto value = it->second.get<int32_t>())
        return *value;
    if (const auto value = it->second.get<uint32_t>())
        return int(*value);
    return fallback;
}

bool boolProperty(const dbus::VariantMap& properties, const std::string& name, bool fallback)
{
    const auto it = properties.find(name);
    return it == properties.end() ? fallback : it->second.value<bool>(fallback);
}

std::vector<std::string> namesProperty(const dbus::VariantMap& properties, const std::string& name)
{
    const auto it = properties.find(name);
    return it == properties.end() ? std::vector<std::string>()
                                  : it->second.value<std::vector<std::string>>({});
}

} // namespace

Desks::Desks()
    : m_proxy(dbus::Connection::session(), kService, kPath, kInterface)
{
    dbus::Connection* bus = m_proxy.connection();
    if (!bus)
        return;

    // Read once now, so the page shows the service's desks from its first frame.
    if (const dbus::Reply reply = m_proxy.getAll(); !reply.isError()) {
        apply(reply.value<dbus::VariantMap>().value_or(dbus::VariantMap()));
        m_available = true;
    }

    m_signals = m_proxy.onSignal("Changed", [this](const dbus::Message&) { reload(); });
    m_watch = bus->watchName(kService, [this](const std::string& owner) {
        if (!owner.empty()) {
            reload();
        } else if (m_available) {
            m_available = false;
            m_names.clear();
            m_active = 0;
            m_canAdd = false;
            m_canRemove = false;
            m_busy = false;
            m_reload.reset();
            changed.emit();
        }
    });
}

Desks::~Desks() = default;

void Desks::reload()
{
    m_reload = m_proxy.getAllAsync([this](const dbus::Reply& reply) {
        if (reply.isError())
            return;
        apply(reply.value<dbus::VariantMap>().value_or(dbus::VariantMap()));
        m_available = true;
        changed.emit();
    });
}

void Desks::apply(const dbus::VariantMap& properties)
{
    m_names = namesProperty(properties, "Names");
    m_active = intProperty(properties, "Active", 0);
    m_canAdd = boolProperty(properties, "CanAdd", false);
    m_canRemove = boolProperty(properties, "CanRemove", false);
    m_busy = boolProperty(properties, "Busy", false);
    m_maximum = intProperty(properties, "Max", m_maximum);
}

void Desks::addDesk()
{
    if (m_available)
        m_proxy.send("addDesk");
}

void Desks::removeDesk(int index)
{
    if (m_available)
        m_proxy.send("removeDesk", int32_t(index));
}

void Desks::activateDesk(int index)
{
    if (m_available)
        m_proxy.send("activateDesk", int32_t(index));
}

void Desks::renameDesk(int index, const std::string& name)
{
    if (m_available)
        m_proxy.send("setDeskName", int32_t(index), name);
}

void Desks::moveDesk(int from, int to)
{
    if (m_available)
        m_proxy.send("moveDesk", int32_t(from), int32_t(to));
}

} // namespace settings
