// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "pages/network/datausage/networkstats.h"
#include "pages/network/datausage/usage.h"
#include "pagetest.h"

using namespace settings::network::usage;

namespace {

std::string dumpLine(const PageFixture& page, const std::string& name)
{
    const std::string dump = page.dump();
    const size_t at = dump.find("\"" + name + "\"");
    if (at == std::string::npos)
        return {};
    const size_t start = dump.rfind('\n', at) + 1;
    return dump.substr(start, dump.find('\n', at) - start);
}

bool shows(const PageFixture& page, const std::string& name)
{
    const std::string line = dumpLine(page, name);
    return !line.empty() && !line.ends_with(" hidden");
}

// The view's top in window coordinates, logical pixels.
double top(const PageFixture& page, const std::string& name)
{
    const std::string line = dumpLine(page, name);
    const size_t device = line.find(" device ");
    if (device == std::string::npos)
        return -1;
    long x, y, width, height;
    sscanf(line.c_str() + device, " device %ld %ld %ld %ld", &x, &y, &width, &height);
    return y / page.window->window().scale();
}

// A local wall-clock time, as the store reads the clock.
int64_t localTime(int year, int month, int day, int hour, int minute = 0)
{
    std::tm parts{};
    parts.tm_year = year - 1900;
    parts.tm_mon = month - 1;
    parts.tm_mday = day;
    parts.tm_hour = hour;
    parts.tm_min = minute;
    parts.tm_isdst = -1;
    return int64_t(std::mktime(&parts));
}

std::string temporaryFile(const std::string& name)
{
    const std::filesystem::path directory = std::filesystem::path(testing::TempDir()) / "data-usage-tests";
    std::filesystem::create_directories(directory);
    std::filesystem::remove(directory / name);
    return (directory / name).string();
}

} // namespace

TEST(DataUsageFormat, BytesUseTheLargestUnit)
{
    EXPECT_EQ(formatBytes(0), "0 B");
    EXPECT_EQ(formatBytes(999), "999 B");
    EXPECT_EQ(formatBytes(1024), "1 KB");
    EXPECT_EQ(formatBytes(1536), "1.5 KB");
    EXPECT_EQ(formatBytes(1024 * 1024), "1 MB");
    EXPECT_EQ(formatBytes(3ull * 1024 * 1024 * 1024), "3 GB");
}

TEST(DataUsageFormat, SpeedsAlwaysHaveAUnit)
{
    EXPECT_EQ(formatSpeed(0), "0 KB/s");
    EXPECT_EQ(formatSpeed(-5), "0 KB/s");
    EXPECT_EQ(formatSpeed(512), "512 B/s");
    EXPECT_EQ(formatSpeed(2048), "2 KB/s");
    EXPECT_EQ(formatSpeed(1.5 * 1024 * 1024), "1.5 MB/s");
}

TEST(DataUsageCounters, DeltasSurviveAReset)
{
    EXPECT_EQ(counterDelta(100, 250), 150);
    EXPECT_EQ(counterDelta(250, 250), 0);
    // A counter that went backwards was reset; its bytes were counted before.
    EXPECT_EQ(counterDelta(1000, 40), 0);
}

TEST(DataUsageCounters, ParseNetDevReadsReceiveAndTransmitBytes)
{
    std::istringstream input("Inter-|   Receive                                                |  Transmit\n"
                             " face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets\n"
                             "    lo: 1000 10 0 0 0 0 0 0 2000 20 0 0 0 0 0 0\n"
                             " wlp1s0: 5000 50 0 0 0 0 0 0 7000 70 0 0 0 0 0 0\n");
    const Counters counters = parseNetDev(input);
    ASSERT_EQ(counters.size(), 2u);
    EXPECT_EQ(counters.at("lo").rx, 1000u);
    EXPECT_EQ(counters.at("lo").tx, 2000u);
    EXPECT_EQ(counters.at("wlp1s0").rx, 5000u);
    EXPECT_EQ(counters.at("wlp1s0").tx, 7000u);
}

TEST(DataUsageCounters, ParseRoutesKeepsOnlyActiveDefaultRoutes)
{
    std::istringstream input("Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
                             "wlp1s0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
                             "docker0\t00000000\t00000000\t0000\t0\t0\t0\t00000000\t0\t0\t0\n"
                             "wlp1s0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n");
    const std::vector<Route> routes = parseRoutes(input);
    ASSERT_EQ(routes.size(), 1u);
    EXPECT_EQ(routes.front().interface, "wlp1s0");
    EXPECT_EQ(routes.front().metric, 600);
}

TEST(DataUsageCounters, VirtualInterfacesAreNotCounted)
{
    EXPECT_TRUE(virtualInterface("lo"));
    EXPECT_TRUE(virtualInterface("docker0"));
    EXPECT_TRUE(virtualInterface("veth1234"));
    EXPECT_TRUE(virtualInterface("tun0"));
    EXPECT_TRUE(virtualInterface("wg0"));
    EXPECT_TRUE(virtualInterface("br-abcdef"));
    EXPECT_FALSE(virtualInterface("wlp47s0"));
    EXPECT_FALSE(virtualInterface("enp46s0"));
    EXPECT_FALSE(virtualInterface("eth0"));
}

TEST(DataUsageCounters, TheDefaultRouteWinsOverOtherTraffic)
{
    Counters counters{
            {"lo", {100, 100}},
            {"docker0", {9000, 9000}},
            {"wlp1s0", {1000, 1000}},
    };
    const std::vector<Route> routes{{"wlp1s0", 600}};
    EXPECT_EQ(chooseInterface(routes, counters), "wlp1s0");

    // A VPN owns the default route; the physical interface underneath is used
    // instead, never the tunnel that would count the same bytes again.
    const std::vector<Route> vpnRoutes{{"tun0", 50}};
    EXPECT_EQ(chooseInterface(vpnRoutes, counters), "wlp1s0");
    EXPECT_EQ(chooseInterface({}, counters), "");
}

TEST(DataUsageStore, AddsBytesToTheHourTheyHappenedIn)
{
    const int64_t now = localTime(2026, 3, 15, 10, 30);
    Store store(temporaryFile("add.tsv"));
    store.add(localTime(2026, 3, 15, 9, 10), 100, 10);
    store.add(localTime(2026, 3, 15, 9, 40), 200, 20);
    store.add(localTime(2026, 3, 15, 10, 5), 300, 30);

    const Totals today = store.totals(Period::Today, now);
    EXPECT_EQ(today.rx, 600u);
    EXPECT_EQ(today.tx, 60u);
    EXPECT_EQ(today.total(), 660u);

    // The two records in the nine o'clock hour merge.
    const std::vector<Point> hours = store.series(Range::Today, now);
    ASSERT_EQ(hours.size(), 24u);
    EXPECT_EQ(hours[9].totals.rx, 300u);
    EXPECT_EQ(hours[10].totals.rx, 300u);
    EXPECT_EQ(hours[11].totals.rx, 0u);
}

TEST(DataUsageStore, PeriodsCoverTheirOwnDays)
{
    const int64_t now = localTime(2026, 3, 15, 12, 0);
    Store store(temporaryFile("periods.tsv"));
    store.add(localTime(2026, 2, 10, 8, 0), 10, 1);  // last month
    store.add(localTime(2026, 3, 1, 8, 0), 20, 2);   // this month
    store.add(localTime(2026, 3, 8, 8, 0), 30, 3);   // this week
    store.add(localTime(2026, 3, 13, 8, 0), 40, 4);  // two days ago
    store.add(localTime(2026, 3, 14, 8, 0), 50, 5);  // yesterday
    store.add(localTime(2026, 3, 15, 8, 0), 60, 6);  // today

    EXPECT_EQ(store.totals(Period::Today, now).rx, 60u);
    EXPECT_EQ(store.totals(Period::Yesterday, now).rx, 50u);
    EXPECT_EQ(store.totals(Period::Last7Days, now).rx, 40u + 50u + 60u);
    EXPECT_EQ(store.totals(Period::ThisMonth, now).rx, 20u + 30u + 40u + 50u + 60u);
    EXPECT_EQ(store.totals(Period::AllTime, now).rx, 210u);
}

TEST(DataUsageStore, SurvivesBeingSavedAndReadAgain)
{
    const std::string path = temporaryFile("persist.tsv");
    const int64_t now = localTime(2026, 3, 15, 12, 0);
    {
        Store store(path);
        store.add(localTime(2026, 3, 15, 8, 0), 1000, 100);
        store.add(localTime(2026, 3, 14, 8, 0), 2000, 200);
        EXPECT_TRUE(store.save());
        EXPECT_TRUE(std::filesystem::exists(path));
    }

    Store reloaded(path);
    const Totals today = reloaded.totals(Period::Today, now);
    EXPECT_EQ(today.rx, 1000u);
    EXPECT_EQ(today.tx, 100u);
    EXPECT_EQ(reloaded.totals(Period::Yesterday, now).rx, 2000u);
    EXPECT_EQ(reloaded.totals(Period::AllTime, now).total(), 3300u);
}

TEST(DataUsageStore, AMalformedLineIsSkipped)
{
    const std::string path = temporaryFile("malformed.tsv");
    {
        std::ofstream file(path);
        file << "# hour rx tx\n";
        file << "not a record\n";
        file << "100 5 6\n";
        file << "200 7\n";
        file << "300 8 9\n";
    }
    Store store(path);
    EXPECT_EQ(store.buckets().size(), 2u);
    EXPECT_EQ(store.totals(Period::AllTime, localTime(2026, 3, 15, 12, 0)).total(), 28u);
}

TEST(DataUsageStore, MonthSeriesSpansTheRecordedMonths)
{
    const int64_t now = localTime(2026, 3, 15, 12, 0);
    Store store(temporaryFile("months.tsv"));
    store.add(localTime(2026, 1, 10, 8, 0), 10, 1);
    store.add(localTime(2026, 3, 10, 8, 0), 20, 2);

    const std::vector<Point> months = store.series(Range::AllTime, now);
    ASSERT_EQ(months.size(), 3u);
    EXPECT_EQ(months[0].totals.rx, 10u);
    EXPECT_EQ(months[1].totals.rx, 0u);
    EXPECT_EQ(months[2].totals.rx, 20u);
    EXPECT_EQ(Store::scale(Range::AllTime), Scale::Months);
    EXPECT_EQ(Store::scale(Range::Last7Days), Scale::Days);
}

TEST(NetworkPage, ShowsDataUsage)
{
    PageFixture page("network");
    EXPECT_TRUE(shows(page, "network:usage:summary"));
    EXPECT_TRUE(shows(page, "network:usage:total"));
    EXPECT_TRUE(shows(page, "network:usage:downloaded"));
    EXPECT_TRUE(shows(page, "network:usage:uploaded"));
    EXPECT_TRUE(shows(page, "network:usage:activity"));
    EXPECT_TRUE(shows(page, "network:usage:speed-down"));
    EXPECT_TRUE(shows(page, "network:usage:speed-up"));
    EXPECT_TRUE(shows(page, "network:usage:connection"));
    EXPECT_TRUE(shows(page, "network:usage:statistics"));
    EXPECT_TRUE(shows(page, "network:usage:range"));
    EXPECT_TRUE(shows(page, "network:usage:chart"));
    EXPECT_TRUE(shows(page, "network:usage:today"));
    EXPECT_TRUE(shows(page, "network:usage:yesterday"));
    EXPECT_TRUE(shows(page, "network:usage:last7"));
    EXPECT_TRUE(shows(page, "network:usage:last30"));
    EXPECT_TRUE(shows(page, "network:usage:month"));
    EXPECT_TRUE(shows(page, "network:usage:alltime"));
    // The existing navigation is still there, above the usage.
    EXPECT_TRUE(shows(page, "network:vpn"));
    EXPECT_LT(top(page, "network:vpn"), top(page, "network:usage:summary"));
}
