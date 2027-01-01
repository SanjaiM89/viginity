// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <vector>

#include "base/signal.h"
#include "viginity/networkmanager/network_model.h"

namespace settings::network {

// The networks the pages list: NetworkManager's, or the sample networks of
// --mock-network, which have no NetworkManager connection behind them.
class NetworkList
{
public:
    NetworkList();
    ~NetworkList();

    bool isMock() const { return !m_model; }
    const std::vector<viginity::networkmanager::NetworkItem>& items() const;
    // One type of row, sorted for a list.
    std::vector<viginity::networkmanager::NetworkItem> rows(viginity::networkmanager::ConnectionType type) const;

    viginity::base::Signal<> changed;

private:
    std::unique_ptr<viginity::networkmanager::NetworkModel> m_model;
    std::vector<viginity::networkmanager::NetworkItem> m_mock;
    viginity::base::Subscription m_subscription;
};

} // namespace settings::network
