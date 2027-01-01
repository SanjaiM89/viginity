// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/wireless_status.h"

#include "base/dbus.h"
#include "viginity/networkmanager/client.h"
#include "viginity/networkmanager/connections.h"
#include "viginity/networkmanager/handler.h"
#include "viginity/networkmanager/wifi_utils.h"

namespace viginity::shell {

namespace dbus = base::dbus;
namespace nm = networkmanager;

WirelessStatus::WirelessStatus()
    : m_client(nm::Client::instance())
    , m_connections(std::make_unique<nm::EnabledConnections>())
    , m_handler(std::make_unique<nm::Handler>())
{
    m_subscriptions.push_back(m_client->changed.connect([this] {
        updateActiveConnection();
        changed();
    }));
    m_subscriptions.push_back(m_client->readyChanged.connect([this] {
        updateActiveConnection();
        changed();
    }));
    m_subscriptions.push_back(m_connections->changed.connect([this] { changed(); }));
    m_subscriptions.push_back(m_handler->hotspotActiveChanged.connect([this] { changed(); }));
    updateActiveConnection();
}

WirelessStatus::~WirelessStatus()
{
    m_subscriptions.clear();
}

bool WirelessStatus::ready() const
{
    return m_client->ready();
}

MenuBarIndicators::Network WirelessStatus::network() const
{
    MenuBarIndicators::Network network;
    network.wirelessHwEnabled = ready() && m_client->manager("WirelessHardwareEnabled").value<bool>(false);
    network.wirelessEnabled = ready() && m_client->manager("WirelessEnabled").value<bool>(false);
    network.hotspotActive = m_handler->hotspotActive();
    network.wirelessName = m_wirelessName;
    network.wirelessIcon = m_wirelessIcon;
    network.wired = m_wired;
    network.wiredAvailable = m_connections->isWiredAvailable();
    network.wiredEnabled = m_connections->isWiredEnabled();
    network.wiredConnected = m_wiredConnected;
    network.wiredName = m_wiredName;
    network.wiredIcon = m_wiredIcon;
    network.wiredConnecting = m_wiredConnecting;
    return network;
}

// A hotspot is not a network this machine is on.

void WirelessStatus::updateActiveConnection()
{
    std::string name;
    std::string icon;
    std::string wiredName;
    std::string wiredIcon;
    bool wiredConnecting = false;
    bool wired = false;
    if (ready()) {
        const auto primary = m_client->manager("PrimaryConnection").get<dbus::ObjectPath>();
        std::string chosen;
        std::string device;
        std::string chosenWired;
        bool wiredActive = false;
        for (const std::string &active : m_client->activeConnections()) {
            if (m_client->property(active, nm::activeInterface, "Type").value<std::string>() == "802-3-ethernet"
                && m_client->property(active, nm::activeInterface, "State").value<uint32_t>()
                        == nm::ActiveActivated)
                wiredActive = true;
            const auto devices = m_client->property(active, nm::activeInterface, "Devices")
                                         .value<std::vector<dbus::ObjectPath>>();
            if (devices.empty())
                continue;
            const uint32_t state =
                    m_client->property(active, nm::activeInterface, "State").value<uint32_t>();
            const std::string type =
                    m_client->property(active, nm::activeInterface, "Type").value<std::string>();
            if (type == "802-3-ethernet" && state == nm::ActiveActivating)
                wiredConnecting = true;
            if (state != nm::ActiveActivated)
                continue;
            const bool isPrimary = primary && active == primary->path;
            if (type == "802-3-ethernet") {
                if (chosenWired.empty() || isPrimary) {
                    chosenWired = active;
                    wiredName = m_client->property(active, nm::activeInterface, "Id").value<std::string>();
                }
                continue;
            }
            if (type != "802-11-wireless"
                || m_client->property(devices.front().path, nm::wirelessInterface, "Mode").value<uint32_t>()
                        == nm::ModeAp)
                continue;
            if (chosen.empty() || isPrimary) {
                chosen = active;
                device = devices.front().path;
            }
        }
        // The device starts preparing before its active connection exists.
        if (!wiredConnecting) {
            for (const std::string &candidate : m_client->devices()) {
                if (m_client->deviceType(candidate) != nm::DeviceEthernet)
                    continue;
                const uint32_t state = m_client->deviceState(candidate);
                if (state >= nm::DevicePrepare && state < nm::DeviceActivated) {
                    wiredConnecting = true;
                    break;
                }
            }
        }
        // A VPN on top hides the route underneath; a cable usually outranks Wi-Fi then.
        wired = wiredActive && !(primary && !chosen.empty() && primary->path == chosen);
        if (!chosen.empty()) {
            const auto accessPoint =
                    m_client->property(device, nm::wirelessInterface, "ActiveAccessPoint").get<dbus::ObjectPath>();
            const std::string path = accessPoint ? accessPoint->path : std::string();
            const auto bytes = m_client->property(path, nm::accessPointInterface, "Ssid")
                                       .value<std::vector<uint8_t>>();
            const std::string ssid(bytes.begin(), bytes.end());
            // A hidden network's access point has no name of its own; its profile does.
            name = nm::wifi::ssidHidden(ssid)
                    ? m_client->property(chosen, nm::activeInterface, "Id").value<std::string>()
                    : nm::wifi::ssidLabel(ssid);
            icon = nm::wifi::strengthIcon(
                    int(m_client->property(path, nm::accessPointInterface, "Strength").value<uint8_t>()));
        }
        if (!chosenWired.empty())
            wiredIcon = "network-wired";
    }
    m_wirelessName = name;
    m_wirelessIcon = icon;
    m_wiredConnected = !wiredIcon.empty();
    m_wiredName = wiredName;
    m_wiredIcon = wiredIcon;
    m_wiredConnecting = wiredConnecting;
    m_wired = wired;
}

} // namespace viginity::shell
