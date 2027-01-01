// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "base/signal.h"
#include "base/timer.h"
#include "pages/network/datausage/networkstats.h"
#include "pages/network/datausage/usage.h"

namespace settings::network {

// Follows the interface carrying the default route, reads its byte counters
// once a second, and adds the difference to the persistent store. When a VPN
// takes the default route it follows the physical interface beneath it, so
// the same bytes are not counted twice. It lives for the whole process, not
// for the page, so changing pages does not interrupt the history.
class NetworkUsage
{
public:
    struct Snapshot
    {
        std::string interfaceName;
        // "wifi", "ethernet", "mobile", "unknown".
        std::string kind;
        // NetworkManager's name for the connection, such as an SSID.
        std::string network;
        // The active VPN's profile name, empty without one.
        std::string vpn;
        bool connected = false;
        // The counters the interface reports now, since it was last reset.
        uint64_t rx = 0;
        uint64_t tx = 0;
        double downSpeed = 0;
        double upSpeed = 0;
    };

    explicit NetworkUsage(std::string dataPath = {});
    ~NetworkUsage();

    NetworkUsage(const NetworkUsage&) = delete;
    NetworkUsage& operator=(const NetworkUsage&) = delete;

    // Starts the one-second sampling; calling it again does nothing.
    void start();

    const Snapshot& snapshot() const { return m_snapshot; }
    usage::Store& store() { return m_store; }
    const usage::Store& store() const { return m_store; }

    // After every sample: speeds, interface, status and the stored totals.
    viginity::base::Signal<> updated;
    // When bytes were added to the store.
    viginity::base::Signal<> historyChanged;

private:
    void sample();
    void updateNetworkManager(Snapshot& snapshot);
    void flushIfDue();

    static std::string readFile(const std::string& path);
    static std::string interfaceKind(const std::string& name);
    static bool interfaceUp(const std::string& name);

    viginity::base::Timer m_timer;
    usage::Store m_store;
    Snapshot m_snapshot;
    std::string m_lastInterface;
    usage::Counter m_lastCounter;
    std::chrono::steady_clock::time_point m_lastSample;
    std::chrono::steady_clock::time_point m_lastSave;
    bool m_haveLast = false;
    bool m_started = false;
};

// The process's monitor, made on first use. Pages come and go with navigation;
// this keeps the history recording while they are gone.
NetworkUsage& networkUsage();

} // namespace settings::network
