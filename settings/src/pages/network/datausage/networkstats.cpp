// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/datausage/networkstats.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace settings::network::usage {

Counters parseNetDev(std::istream& input)
{
    Counters counters;
    std::string line;
    while (std::getline(input, line)) {
        const size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        std::string name = line.substr(0, colon);
        name.erase(0, name.find_first_not_of(" \t"));
        name.erase(name.find_last_not_of(" \t") + 1);
        if (name.empty())
            continue;

        std::istringstream fields(line.substr(colon + 1));
        Counter counter;
        if (!(fields >> counter.rx))
            continue;
        // The receive side has seven more fields before the transmit bytes.
        uint64_t ignored = 0;
        bool complete = true;
        for (int i = 0; i < 7 && complete; ++i)
            complete = bool(fields >> ignored);
        if (complete && fields >> counter.tx)
            counters[name] = counter;
    }
    return counters;
}

std::vector<Route> parseRoutes(std::istream& input)
{
    std::vector<Route> routes;
    std::string line;
    // The column headings.
    std::getline(input, line);
    while (std::getline(input, line)) {
        std::istringstream fields(line);
        std::string interface;
        std::string destination;
        std::string gateway;
        std::string flags;
        int refCount = 0;
        int use = 0;
        int metric = 0;
        std::string mask;
        int mtu = 0;
        int window = 0;
        int irtt = 0;
        if (!(fields >> interface >> destination >> gateway >> flags >> refCount >> use >> metric >> mask >> mtu
                     >> window >> irtt))
            continue;
        if (destination != "00000000")
            continue;
        char* end = nullptr;
        const unsigned long value = std::strtoul(flags.c_str(), &end, 16);
        if (!end || *end != '\0' || !(value & 0x1))
            continue;
        routes.push_back({interface, metric});
    }
    std::stable_sort(routes.begin(), routes.end(), [](const Route& a, const Route& b) {
        return a.metric != b.metric ? a.metric < b.metric : a.interface < b.interface;
    });
    return routes;
}

bool virtualInterface(std::string_view name)
{
    if (name == "lo")
        return true;
    static constexpr std::string_view prefixes[] = {
            "docker", "veth",     "virbr",  "vmnet",    "vmbr",  "tun",     "tap",    "wg",     "tailscale",
            "br-",    "br",       "lxc",    "lxd",      "vxlan", "dummy",   "ifb",    "sit",    "gre",
            "gretap", "ip6tnl",   "erspan", "p2p-dev-", "cni",   "flannel", "cali",   "podman", "macvlan",
            "ipvlan", "nordlynx", "proton", "zt",
    };
    for (const std::string_view prefix : prefixes) {
        if (name.starts_with(prefix))
            return true;
    }
    return false;
}

std::string chooseInterface(const std::vector<Route>& routes, const Counters& counters)
{
    if (routes.empty())
        return {};
    for (const Route& route : routes) {
        if (!virtualInterface(route.interface))
            return route.interface;
    }

    // A VPN can replace the physical default route. The physical interface
    // underneath still carries its traffic, so use the busiest one rather
    // than the tunnel, which would count the same bytes twice.
    std::string busiest;
    uint64_t best = 0;
    for (const auto& [name, counter] : counters) {
        if (virtualInterface(name))
            continue;
        const uint64_t total = counter.rx + counter.tx;
        if (busiest.empty() || total > best) {
            busiest = name;
            best = total;
        }
    }
    return busiest;
}

uint64_t counterDelta(uint64_t previous, uint64_t current)
{
    return current >= previous ? current - previous : 0;
}

} // namespace settings::network::usage
