// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace settings::network::usage {

// A byte count in the largest unit it reaches, with 1024-based units.
std::string formatBytes(uint64_t bytes);
// Bytes per second, as "1.5 MB/s". Nothing is "0 KB/s".
std::string formatSpeed(double bytesPerSecond);

struct Totals
{
    uint64_t rx = 0;
    uint64_t tx = 0;

    uint64_t total() const { return rx + tx; }
    bool isEmpty() const { return rx == 0 && tx == 0; }
    void add(const Totals& other)
    {
        rx += other.rx;
        tx += other.tx;
    }
};

// A day's usage, or the month's, from the hour buckets that belong to it.
enum class Period {
    Today,
    Yesterday,
    Last7Days,
    Last30Days,
    ThisMonth,
    AllTime,
};

// The ranges the chart shows.
enum class Range {
    Today,
    Last7Days,
    Last30Days,
    AllTime,
};

// How a range's points are spaced.
enum class Scale {
    Hours,
    Days,
    Months,
};

// One point of a chart, at local midnight or the start of a local hour or
// month, in Unix seconds read as a local calendar date.
struct Point
{
    int64_t start = 0;
    Totals totals;
};

// The persisted usage: one record per local clock hour, merged across monitor
// runs. Records are keyed by local calendar hour, so a day and a month add up
// exactly even where the clock is not a whole number of hours from UTC; the
// graph is not tied to the machine's current time zone either. The file is a
// small text table, so a crash loses at most the last few seconds and the
// history is readable without the program.
class Store
{
public:
    explicit Store(std::string path = {});

    const std::string& path() const { return m_path; }
    void setPath(std::string path);

    // Reads the file, replacing whatever the store holds. A missing or
    // malformed file leaves the store empty rather than failing.
    void load();
    // Writes the file atomically. False when it could not be written; the
    // records stay in memory to try again.
    bool save();
    bool flush();

    // Adds traffic that happened at `seconds`, in the local hour it belongs to.
    void add(int64_t seconds, uint64_t rx, uint64_t tx);

    Totals totals(Period period, int64_t now) const;
    std::vector<Point> series(Range range, int64_t now) const;
    static Scale scale(Range range);

    bool isEmpty() const { return m_buckets.empty(); }
    const std::map<int64_t, Totals>& buckets() const { return m_buckets; }

    // Days since 1970-01-01 in the local calendar, and the local hour's key.
    static int64_t localDayNumber(int64_t seconds);
    static int64_t localHourKey(int64_t seconds);
    // The default XDG data file, or VIGINITY_DATA_USAGE_FILE when set.
    static std::string defaultPath();

private:
    Totals between(int64_t startHour, int64_t endHour) const;
    // The chart point for a local day or month, read as UTC midnight.
    static int64_t dayStart(int64_t dayNumber);
    static int64_t monthNumber(int64_t seconds);
    static int64_t dayOfMonthStart(int64_t monthNumber);
    static int64_t dayOfNextMonth(int64_t monthNumber);

    std::map<int64_t, Totals> m_buckets;
    std::string m_path;
    bool m_dirty = false;
};

} // namespace settings::network::usage
