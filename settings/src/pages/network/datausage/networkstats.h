// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <istream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace settings::network::usage {

struct Counter
{
    uint64_t rx = 0;
    uint64_t tx = 0;
};

using Counters = std::map<std::string, Counter>;

// /proc/net/dev: every interface's byte counters, loopback included.
Counters parseNetDev(std::istream& input);

struct Route
{
    std::string interface;
    int metric = 0;
};

// The IPv4 default routes in /proc/net/route, lowest metric first.
std::vector<Route> parseRoutes(std::istream& input);

// Whether an interface is a loopback, tunnel, bridge or container interface:
// traffic on it is also counted on the physical interface beneath it.
bool virtualInterface(std::string_view name);

// The interface whose counters should be read: the lowest-metric physical
// default route, else the busiest physical interface. Empty when there is no
// physical interface at all.
std::string chooseInterface(const std::vector<Route>& routes, const Counters& counters);

// A counter that went backwards was reset; the bytes before the reset were
// already counted, so do not count them again.
uint64_t counterDelta(uint64_t previous, uint64_t current);

} // namespace settings::network::usage
