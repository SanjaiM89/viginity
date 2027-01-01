// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/datausage/datausageview.h"

#include <algorithm>
#include <array>
#include <ctime>
#include <string>

#include "base/i18n.h"
#include "pages/network/datausage/networkusage.h"
#include "pages/network/datausage/usage.h"
#include "pages/network/datausage/usagechart.h"
#include "ui/label.h"
#include "ui/segmented_control.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"

using namespace viginity::ui;
using viginity::i18n::tr;
using namespace settings::network::usage;

namespace settings::network {

// A caption over a large figure, the three parts of a summary card and the
// two live speeds.
class StatTile : public ColumnLayout
{
public:
    explicit StatTile(std::string caption)
    {
        setSpacing(metrics::xxs);
        // Top, so the three figures line up even where one caption is taller.
        setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Start});
        m_caption = addChild<Label>(std::move(caption));
        m_value = addChild<Label>();
        m_value->setWeight(600);
    }

    void setValue(std::string value) { m_value->setText(std::move(value)); }

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        m_caption->setFontSize(theme.smallFontSize());
        m_caption->setColor(theme.disabledText);
        m_value->setFontSize(20);
        m_value->setColor(theme.text);
        ColumnLayout::layout();
    }

private:
    Label* m_caption;
    Label* m_value;
};

// A range row: the period, then its download and upload totals in the
// chart's colours.
class SplitRow : public ListRow
{
public:
    explicit SplitRow(std::string text)
        : ListRow(std::move(text))
    {
        setInteractive(false);
        m_rx = addContent<Label>();
        m_tx = addContent<Label>();
        m_rx->setTextAlignment(Label::TextAlignment::Right);
        m_tx->setTextAlignment(Label::TextAlignment::Right);
    }

    void setTotals(const Totals& totals)
    {
        m_rx->setText("↓ " + formatBytes(totals.rx));
        m_tx->setText("↑ " + formatBytes(totals.tx));
    }

protected:
    void layout() override
    {
        m_rx->setColor(accent::blue);
        m_tx->setColor(accent::purple);
        ListRow::layout();
    }

private:
    Label* m_rx;
    Label* m_tx;
};

namespace {

std::string kindText(const std::string& kind)
{
    if (kind == "wifi")
        return tr("Wi-Fi");
    if (kind == "ethernet")
        return tr("Ethernet");
    if (kind == "mobile")
        return tr("Mobile broadband");
    return tr("Unknown");
}

} // namespace

DataUsageView::DataUsageView(NetworkUsage& usage)
    : m_usage(usage)
{
    setName("network:datausage");
    setSpacing(metrics::sectionSpacing);
    setLayoutHints({.fillWidth = true});

    Section* summary = addChild<Section>(tr("Data Usage"));
    summary->setName("network:usage:summary");
    Card* summaryCard = summary->addChild<Card>();
    RowLayout* figures = summaryCard->addChild<RowLayout>();
    figures->setSpacing(metrics::xl);
    m_total = figures->addChild<StatTile>(tr("Total usage"));
    m_total->setName("network:usage:total");
    m_downloaded = figures->addChild<StatTile>(tr("Downloaded"));
    m_downloaded->setName("network:usage:downloaded");
    m_uploaded = figures->addChild<StatTile>(tr("Uploaded"));
    m_uploaded->setName("network:usage:uploaded");

    Section* activity = addChild<Section>(tr("Current Network Activity"));
    activity->setName("network:usage:activity");
    Card* speeds = activity->addChild<Card>();
    RowLayout* live = speeds->addChild<RowLayout>();
    live->setSpacing(metrics::xl);
    m_downloadSpeed = live->addChild<StatTile>(tr("Download speed"));
    m_downloadSpeed->setName("network:usage:speed-down");
    m_uploadSpeed = live->addChild<StatTile>(tr("Upload speed"));
    m_uploadSpeed->setName("network:usage:speed-up");

    Section* connected = addChild<Section>(tr("Connected Network"));
    connected->setName("network:usage:connection");
    Card* connectionCard = connected->addChild<Card>(Card::Style::List);
    m_interface = connectionCard->addChild<InfoRow>(tr("Interface"));
    m_interface->setName("network:usage:interface");
    m_connection = connectionCard->addChild<InfoRow>(tr("Connection"));
    m_connection->setName("network:usage:connection-type");
    m_network = connectionCard->addChild<InfoRow>(tr("Network"));
    m_network->setName("network:usage:network");
    m_status = connectionCard->addChild<InfoRow>(tr("Status"));
    m_status->setName("network:usage:status");
    m_vpn = connectionCard->addChild<InfoRow>(tr("VPN"));
    m_vpn->setName("network:usage:vpn");
    connected->addChild<Footnote>(
            tr("Usage is counted on the interface carrying the default route. VPN traffic is counted once, on the "
               "physical connection beneath it."));

    Section* statistics = addChild<Section>(tr("Usage Statistics"));
    statistics->setName("network:usage:statistics");
    m_range = statistics->addChild<SegmentedControl>(
            std::vector<std::string>{tr("Today"), tr("7 Days"), tr("30 Days"), tr("All Time")});
    m_range->setName("network:usage:range");
    m_range->setLayoutHints({.fillWidth = true});
    m_range->setCurrentIndex(1);
    m_range->onCurrentChanged = [this](int) { updateStats(); };

    Card* chartCard = statistics->addChild<Card>();
    m_chart = chartCard->addChild<UsageChart>();
    m_chart->setName("network:usage:chart");
    m_chart->setLayoutHints({.fillWidth = true, .fallbackHeight = 220});

    Card* ranges = statistics->addChild<Card>(Card::Style::List);
    m_today = ranges->addChild<SplitRow>(tr("Today"));
    m_today->setName("network:usage:today");
    m_yesterday = ranges->addChild<SplitRow>(tr("Yesterday"));
    m_yesterday->setName("network:usage:yesterday");
    m_last7 = ranges->addChild<SplitRow>(tr("Last 7 days"));
    m_last7->setName("network:usage:last7");
    m_last30 = ranges->addChild<SplitRow>(tr("Last 30 days"));
    m_last30->setName("network:usage:last30");
    m_month = ranges->addChild<SplitRow>(tr("This month"));
    m_month->setName("network:usage:month");
    m_allTime = ranges->addChild<SplitRow>(tr("All time"));
    m_allTime->setName("network:usage:alltime");

    Footnote* saved = statistics->addChild<Footnote>(
            tr("Usage is recorded while Settings is running and saved locally, so it survives restarts and "
               "reboots."));
    saved->setName("network:usage:retention");

    m_updated = m_usage.updated.connect([this] {
        updateLive();
        if (++m_ticks % 5 == 0)
            updateStats();
    });

    updateLive();
    updateStats();
}

DataUsageView::~DataUsageView() = default;

void DataUsageView::updateLive()
{
    const NetworkUsage::Snapshot& snapshot = m_usage.snapshot();
    const Totals all = m_usage.store().totals(Period::AllTime, std::time(nullptr));
    m_total->setValue(formatBytes(all.total()));
    m_downloaded->setValue(formatBytes(all.rx));
    m_uploaded->setValue(formatBytes(all.tx));
    m_downloadSpeed->setValue(formatSpeed(snapshot.downSpeed));
    m_uploadSpeed->setValue(formatSpeed(snapshot.upSpeed));

    m_interface->setValue(snapshot.connected ? snapshot.interfaceName : std::string());
    m_connection->setValue(snapshot.connected ? kindText(snapshot.kind) : std::string());
    m_network->setValue(snapshot.connected ? snapshot.network : std::string());
    m_status->setValue(snapshot.connected ? tr("Connected") : tr("Disconnected"));
    m_vpn->setValue(snapshot.vpn);
}

void DataUsageView::updateStats()
{
    const int64_t now = int64_t(std::time(nullptr));
    const Store& store = m_usage.store();
    m_today->setTotals(store.totals(Period::Today, now));
    m_yesterday->setTotals(store.totals(Period::Yesterday, now));
    m_last7->setTotals(store.totals(Period::Last7Days, now));
    m_last30->setTotals(store.totals(Period::Last30Days, now));
    m_month->setTotals(store.totals(Period::ThisMonth, now));
    m_allTime->setTotals(store.totals(Period::AllTime, now));

    static constexpr std::array<Range, 4> ranges{Range::Today, Range::Last7Days, Range::Last30Days, Range::AllTime};
    const size_t index = size_t(std::clamp(m_range->currentIndex(), 0, int(ranges.size()) - 1));
    m_chart->setPoints(store.series(ranges[index], now), Store::scale(ranges[index]));
}

} // namespace settings::network
