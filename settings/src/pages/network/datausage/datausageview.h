// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/signal.h"
#include "ui/cell_layout.h"

namespace viginity::ui {
class Label;
class SegmentedControl;
}

namespace settings {
class InfoRow;
}

namespace settings::network {

class NetworkUsage;
class SplitRow;
class StatTile;
class UsageChart;

// The Data Usage section of the Network page: lifetime totals, live speeds,
// the monitored interface and its connection, and a chart with the daily,
// weekly, monthly and all-time history. The monitor itself outlives the page
// and starts with the window, so leaving the page does not stop the recording.
class DataUsageView : public viginity::ui::ColumnLayout
{
public:
    explicit DataUsageView(NetworkUsage& usage);
    ~DataUsageView() override;

private:
    void updateLive();
    void updateStats();

    NetworkUsage& m_usage;
    viginity::base::Subscription m_updated;
    int m_ticks = 0;

    StatTile* m_total;
    StatTile* m_downloaded;
    StatTile* m_uploaded;
    StatTile* m_downloadSpeed;
    StatTile* m_uploadSpeed;
    settings::InfoRow* m_interface;
    settings::InfoRow* m_connection;
    settings::InfoRow* m_network;
    settings::InfoRow* m_status;
    settings::InfoRow* m_vpn;

    viginity::ui::SegmentedControl* m_range;
    UsageChart* m_chart;
    SplitRow* m_today;
    SplitRow* m_yesterday;
    SplitRow* m_last7;
    SplitRow* m_last30;
    SplitRow* m_month;
    SplitRow* m_allTime;
};

} // namespace settings::network
