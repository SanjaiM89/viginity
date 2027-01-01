// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/datausage/networkusage.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include "base/dbus.h"
#include "viginity/networkmanager/client.h"
#include "viginity/networkmanager/types.h"
#include "viginity/networkmanager/variants.h"
#include "window/startup.h"

using namespace std::chrono_literals;
namespace nm = viginity::networkmanager;

namespace settings::network {

namespace {

constexpr auto kSampleInterval = 1s;
constexpr auto kSaveInterval = 30s;
// A long gap (a suspended machine, a stalled loop) is not an instantaneous
// speed; the bytes are still added to the history.
constexpr double kMaximumSpeedInterval = 5.0;

// Record from the moment the window opens, not from the first visit to the
// page, so browsing another page does not lose the traffic. Only the network
// page's sources register this, so a build without the page has no monitor.
[[maybe_unused]] const bool monitoringStarted = (settings::addStartupCallback([] { networkUsage(); }), true);

std::string trim(std::string text)
{
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

} // namespace

NetworkUsage::NetworkUsage(std::string dataPath)
    : m_store(std::move(dataPath))
{
    start();
}

NetworkUsage::~NetworkUsage()
{
    m_store.flush();
}

void NetworkUsage::start()
{
    if (m_started)
        return;
    m_started = true;
    m_lastSave = std::chrono::steady_clock::now();
    m_timer.onTimeout = [this] { sample(); };
    m_timer.start(kSampleInterval);
    sample();
}

void NetworkUsage::sample()
{
    usage::Counters counters;
    if (std::ifstream file("/proc/net/dev"); file)
        counters = usage::parseNetDev(file);

    std::vector<usage::Route> routes;
    if (std::ifstream file("/proc/net/route"); file)
        routes = usage::parseRoutes(file);

    Snapshot next;
    const std::string interface = usage::chooseInterface(routes, counters);
    if (!interface.empty()) {
        next.interfaceName = interface;
        next.kind = interfaceKind(interface);

        // A route can name an interface a moment before /proc lists it, or
        // after it is gone. Without a counter there is nothing to add, and
        // taking a zero as the baseline would count the interface's whole
        // lifetime on the next read.
        if (const auto found = counters.find(interface); found != counters.end()) {
            next.rx = found->second.rx;
            next.tx = found->second.tx;
            next.connected = interfaceUp(interface);
            updateNetworkManager(next);

            const auto now = std::chrono::steady_clock::now();
            if (m_haveLast && interface == m_lastInterface) {
                const double elapsed = std::chrono::duration<double>(now - m_lastSample).count();
                if (elapsed > 0.05) {
                    const uint64_t rx = usage::counterDelta(m_lastCounter.rx, next.rx);
                    const uint64_t tx = usage::counterDelta(m_lastCounter.tx, next.tx);
                    if (elapsed < kMaximumSpeedInterval) {
                        next.downSpeed = double(rx) / elapsed;
                        next.upSpeed = double(tx) / elapsed;
                    }
                    if (rx != 0 || tx != 0) {
                        m_store.add(std::time(nullptr), rx, tx);
                        historyChanged.emit();
                    }
                }
            }
            m_lastInterface = interface;
            m_lastCounter = {next.rx, next.tx};
            m_lastSample = now;
            m_haveLast = true;
        }
    } else {
        m_lastInterface.clear();
        m_haveLast = false;
    }

    m_snapshot = std::move(next);
    updated.emit();
    flushIfDue();
}

void NetworkUsage::updateNetworkManager(Snapshot& snapshot)
{
    // Only ask for NetworkManager's names where there is a system bus to
    // carry them; a test process has none and the counters still work.
    if (!viginity::base::dbus::Connection::system(nullptr))
        return;
    nm::Client* client = nm::Client::instance();
    if (!client || !client->ready())
        return;

    // A VPN takes the default route while the physical interface still
    // carries its packets; name it so the page can say what is underneath.
    for (const std::string& active : client->activeConnections()) {
        const std::string type = nm::variants::toString(client->property(active, nm::activeInterface, "Type"));
        if (type != "vpn" && type != "wireguard")
            continue;
        if (nm::variants::toUInt(client->property(active, nm::activeInterface, "State")) != nm::ActiveActivated)
            continue;
        const std::string name = nm::variants::toString(client->property(active, nm::activeInterface, "Id"));
        if (!name.empty())
            snapshot.vpn = name;
        break;
    }

    for (const std::string& device : client->devices()) {
        const std::string interface
                = nm::variants::toString(client->property(device, nm::deviceInterface, "Interface"));
        if (interface != snapshot.interfaceName)
            continue;

        const std::string active = client->activeConnection(device);
        if (!active.empty())
            snapshot.network = nm::variants::toString(client->property(active, nm::activeInterface, "Id"));

        const uint32_t type = client->deviceType(device);
        if (type == nm::DeviceWifi)
            snapshot.kind = "wifi";
        else if (type == nm::DeviceEthernet)
            snapshot.kind = "ethernet";
        break;
    }
}

void NetworkUsage::flushIfDue()
{
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastSave < kSaveInterval)
        return;
    m_store.flush();
    m_lastSave = now;
}

std::string NetworkUsage::readFile(const std::string& path)
{
    std::ifstream file(path);
    if (!file)
        return {};
    std::string text;
    std::getline(file, text);
    return trim(text);
}

std::string NetworkUsage::interfaceKind(const std::string& name)
{
    const std::filesystem::path sysfs = std::filesystem::path("/sys/class/net") / name;
    std::error_code error;
    if (std::filesystem::exists(sysfs / "wireless", error) || std::filesystem::exists(sysfs / "phy80211", error))
        return "wifi";
    if (name.starts_with("ww") || name.starts_with("ppp") || name.starts_with("rmnet"))
        return "mobile";
    if (readFile((sysfs / "type").string()) == "1")
        return "ethernet";
    if (std::filesystem::exists(sysfs / "device", error))
        return "ethernet";
    return "unknown";
}

bool NetworkUsage::interfaceUp(const std::string& name)
{
    const std::string state = readFile((std::filesystem::path("/sys/class/net") / name / "operstate").string());
    if (state.empty())
        return true;
    return state == "up" || state == "unknown";
}

NetworkUsage& networkUsage()
{
    // Deliberately never destroyed: the timer belongs to the application's
    // event loop, which is gone by the time a static object's destructor
    // would run. The store is flushed on the way out instead.
    static NetworkUsage* usage = new NetworkUsage;
    // Registered once, after the monitor exists, to save the last few seconds
    // that the periodic flush has not written yet.
    static const bool flushRegistered = std::atexit([] {
        if (usage)
            usage->store().flush();
    }) == 0;
    (void)flushRegistered;
    return *usage;
}

} // namespace settings::network
