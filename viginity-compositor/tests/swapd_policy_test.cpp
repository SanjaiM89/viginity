// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "swapd/swapd_config.h"
#include "swapd/swapd_policy.h"
#include "swapd/swapd_proc.h"

#include <gtest/gtest.h>

#include <set>
#include <sstream>
#include <string>

namespace {

using namespace viginity::swapd;

Config testConfig()
{
    Config config;
    config.directory = "/var/lib/viginity-swap";
    config.chunk_mb = 8192;
    config.min_free_swap_mb = 2048;
    config.shrink_free_swap_mb = 16384;
    config.reserve_mb = 20480;
    config.interval_seconds = 10;
    config.priority = 10;
    return config;
}

MemoryInfo memoryInfo(std::uint64_t total, std::uint64_t available,
                      std::uint64_t swapTotal, std::uint64_t swapFree)
{
    MemoryInfo info;
    info.mem_total_kb = total;
    info.mem_available_kb = available;
    info.swap_total_kb = swapTotal;
    info.swap_free_kb = swapFree;
    return info;
}

SwapInfo swapInfo(std::uint64_t diskKb, std::size_t files, std::uint64_t usedKb = 0)
{
    SwapInfo info;
    info.disk_swap_kb = diskKb;
    info.disk_files = files;
    for (std::size_t index = 0; index < files; ++index) {
        info.disk_used_kb["/var/lib/viginity-swap/swapfile." + std::to_string(index)] = usedKb;
    }
    return info;
}

} // namespace

TEST(SwapdPolicy, GrowsWhenFreeSwapIsLowAndDiskHasRoom)
{
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 12 * 1024 * 1024,
                                                         12 * 1024 * 1024, 1024 * 1024),
                                 swapInfo(8191 * 1024, 1), 60000);
    EXPECT_EQ(decision.action, Action::Grow);
    EXPECT_NE(decision.reason.find("below"), std::string::npos);
}

TEST(SwapdPolicy, DoesNotGrowWhenTheDiskReserveWouldBeCrossed)
{
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 2 * 1024 * 1024,
                                                         12 * 1024 * 1024, 512 * 1024),
                                 swapInfo(8191 * 1024, 1), 25000);
    EXPECT_EQ(decision.action, Action::None);
    EXPECT_NE(decision.reason.find("free on disk"), std::string::npos);
}

TEST(SwapdPolicy, ShrinksAnAlmostEmptyFileWhenSwapIsPlentiful)
{
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 8 * 1024 * 1024,
                                                         20 * 1024 * 1024, 20 * 1024 * 1024),
                                 swapInfo(16383 * 1024, 2), 60000);
    EXPECT_EQ(decision.action, Action::Shrink);
    EXPECT_EQ(decision.path, "/var/lib/viginity-swap/swapfile.0");
}

TEST(SwapdPolicy, DoesNotShrinkWhenEveryFileHoldsPages)
{
    // swapoff would have to page 4 GiB back in; that is exactly the stall this
    // service is meant to avoid.
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 8 * 1024 * 1024,
                                                         20 * 1024 * 1024, 20 * 1024 * 1024),
                                 swapInfo(16383 * 1024, 2, 4 * 1024 * 1024), 60000);
    EXPECT_EQ(decision.action, Action::None);
}

TEST(SwapdPolicy, DoesNotShrinkWithOnlyOneFile)
{
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 8 * 1024 * 1024,
                                                         20 * 1024 * 1024, 20 * 1024 * 1024),
                                 swapInfo(8191 * 1024, 1), 60000);
    EXPECT_EQ(decision.action, Action::None);
}

TEST(SwapdPolicy, DoesNotShrinkWhenMemoryIsTight)
{
    const auto decision = decide(testConfig(), memoryInfo(16 * 1024 * 1024, 2 * 1024 * 1024,
                                                         20 * 1024 * 1024, 20 * 1024 * 1024),
                                 swapInfo(16383 * 1024, 2), 60000);
    EXPECT_EQ(decision.action, Action::None);
}

TEST(SwapdConfig, ReadsOverrides)
{
    std::istringstream input(
            "# comment\n"
            "directory=/tmp/swap\n"
            "chunk_mb=4096\n"
            "min_free_swap_mb=512\n"
            "shrink_free_swap_mb=8192\n"
            "reserve_mb=4096\n"
            "interval_seconds=5\n"
            "priority=20\n");
    std::string error;
    const auto config = parseConfig(input, &error);
    ASSERT_TRUE(config) << error;
    EXPECT_EQ(config->directory, "/tmp/swap");
    EXPECT_EQ(config->chunk_mb, 4096u);
    EXPECT_EQ(config->min_free_swap_mb, 512u);
    EXPECT_EQ(config->shrink_free_swap_mb, 8192u);
    EXPECT_EQ(config->reserve_mb, 4096u);
    EXPECT_EQ(config->interval_seconds, 5u);
    EXPECT_EQ(config->priority, 20);
}

TEST(SwapdConfig, RejectsUnknownKey)
{
    std::istringstream input("chunk_mb=4096\nchunk_size=1\n");
    std::string error;
    const auto config = parseConfig(input, &error);
    EXPECT_FALSE(config);
    EXPECT_NE(error.find("unknown key"), std::string::npos);
}

TEST(SwapdConfig, RejectsMalformedValue)
{
    std::istringstream input("chunk_mb=not-a-number\n");
    std::string error;
    const auto config = parseConfig(input, &error);
    EXPECT_FALSE(config);
    EXPECT_NE(error.find("line 1"), std::string::npos);
}

TEST(SwapdProc, ParsesMeminfo)
{
    std::istringstream input(
            "MemTotal:       16100916 kB\n"
            "MemFree:         1234567 kB\n"
            "MemAvailable:   12833916 kB\n"
            "SwapTotal:       4194300 kB\n"
            "SwapFree:        2097150 kB\n");
    std::string error;
    const auto info = parseMemoryInfo(input, &error);
    ASSERT_TRUE(info) << error;
    EXPECT_EQ(info->mem_total_kb, 16100916u);
    EXPECT_EQ(info->mem_available_kb, 12833916u);
    EXPECT_EQ(info->swap_total_kb, 4194300u);
    EXPECT_EQ(info->swap_free_kb, 2097150u);
}

TEST(SwapdProc, RejectsMeminfoWithoutAvailable)
{
    std::istringstream input("MemTotal: 16100916 kB\nSwapTotal: 4194300 kB\nSwapFree: 0 kB\n");
    std::string error;
    EXPECT_FALSE(parseMemoryInfo(input, &error));
    EXPECT_NE(error.find("MemAvailable"), std::string::npos);
}

TEST(SwapdProc, SkipsZramAndCountsDiskSwap)
{
    std::istringstream input(
            "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
            "/dev/zram0                              partition\t4194300\t\t0\t\t100\n"
            "/var/lib/viginity-swap/swapfile.0       file\t\t8388604\t\t0\t\t10\n"
            "/var/lib/viginity-swap/swapfile.1       file\t\t8388604\t\t0\t\t10\n");
    std::string error;
    const auto info = parseSwapInfo(input, &error);
    ASSERT_TRUE(info) << error;
    EXPECT_EQ(info->disk_files, 2u);
    EXPECT_EQ(info->disk_swap_kb, 8388604u * 2);
    EXPECT_EQ(info->disk_used_kb.size(), 2u);
    EXPECT_EQ(info->active_paths.size(), 3u);
    EXPECT_TRUE(info->active_paths.count("/dev/zram0"));
}
