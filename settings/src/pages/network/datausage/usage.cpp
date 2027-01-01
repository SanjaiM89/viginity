// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/datausage/usage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>

namespace settings::network::usage {

namespace {

constexpr uint64_t kKib = 1024;

const char* unitName(int unit)
{
    static constexpr const char* names[] = {"B", "KB", "MB", "GB", "TB", "PB", "EB"};
    return names[std::min(unit, 6)];
}

std::string scaled(double value, int unit)
{
    char text[64];
    // One decimal reads well for a few units and is noise for hundreds, so
    // keep it below ten and otherwise round to a whole unit.
    const int decimals = unit == 0 ? 0 : value < 10 ? 1 : 0;
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    std::string number = text;
    if (number.find('.') != std::string::npos) {
        while (!number.empty() && number.back() == '0')
            number.pop_back();
        if (!number.empty() && number.back() == '.')
            number.pop_back();
    }
    return number + " " + unitName(unit);
}

std::string formatScaled(double bytes)
{
    int unit = 0;
    while (bytes >= double(kKib) && unit < 6) {
        bytes /= double(kKib);
        ++unit;
    }
    return scaled(bytes, unit);
}

// Days since 1970-01-01, by Howard Hinnant's civil calendar algorithm.
int64_t daysFromCivil(int year, unsigned month, unsigned day)
{
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yearOfEra = unsigned(year - era * 400);
    const unsigned dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return int64_t(era) * 146097 + int64_t(dayOfEra) - 719468;
}

void civilFromDays(int64_t days, int& year, unsigned& month, unsigned& day)
{
    days += 719468;
    const int era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned dayOfEra = unsigned(days - int64_t(era) * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    year = int(yearOfEra) + era * 400;
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned monthPart = (5 * dayOfYear + 2) / 153;
    day = dayOfYear - (153 * monthPart + 2) / 5 + 1;
    month = monthPart < 10 ? monthPart + 3 : monthPart - 9;
    year += month <= 2;
}

int64_t monthNumberFromDay(int64_t day)
{
    int year = 0;
    unsigned month = 1;
    unsigned date = 1;
    civilFromDays(day, year, month, date);
    return int64_t(year) * 12 + int64_t(month) - 1;
}

} // namespace

std::string formatBytes(uint64_t bytes)
{
    return formatScaled(double(bytes));
}

std::string formatSpeed(double bytesPerSecond)
{
    if (!(bytesPerSecond > 0))
        return "0 KB/s";
    if (bytesPerSecond < double(kKib))
        return formatBytes(uint64_t(std::llround(bytesPerSecond))) + "/s";
    return formatScaled(bytesPerSecond) + "/s";
}

Store::Store(std::string path)
    : m_path(std::move(path))
{
    if (m_path.empty())
        m_path = defaultPath();
    load();
}

void Store::setPath(std::string path)
{
    if (path.empty())
        path = defaultPath();
    if (path == m_path)
        return;
    m_path = std::move(path);
    load();
}

void Store::load()
{
    m_buckets.clear();
    m_dirty = false;

    std::ifstream file(m_path);
    if (!file)
        return;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line.front() == '#')
            continue;
        std::istringstream fields(line);
        int64_t hour = 0;
        uint64_t rx = 0;
        uint64_t tx = 0;
        if (!(fields >> hour >> rx >> tx) || hour < 0)
            continue;
        Totals& totals = m_buckets[hour];
        totals.rx += rx;
        totals.tx += tx;
    }
}

bool Store::save()
{
    if (m_path.empty())
        return false;

    const std::filesystem::path path(m_path);
    std::error_code error;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), error);

    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file)
            return false;
        file << "# viginity-settings network data usage v1\n";
        file << "# local_hour rx_bytes tx_bytes\n";
        for (const auto& [hour, totals] : m_buckets)
            file << hour << ' ' << totals.rx << ' ' << totals.tx << '\n';
        file.flush();
        if (!file)
            return false;
    }

    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary, error);
        return false;
    }
    std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, error);
    m_dirty = false;
    return true;
}

bool Store::flush()
{
    return !m_dirty || save();
}

void Store::add(int64_t seconds, uint64_t rx, uint64_t tx)
{
    if (seconds < 0 || (rx == 0 && tx == 0))
        return;
    Totals& totals = m_buckets[localHourKey(seconds)];
    totals.rx += rx;
    totals.tx += tx;
    m_dirty = true;
}

Totals Store::between(int64_t startHour, int64_t endHour) const
{
    Totals totals;
    if (endHour <= startHour)
        return totals;

    auto it = m_buckets.lower_bound(startHour);
    for (; it != m_buckets.end() && it->first < endHour; ++it)
        totals.add(it->second);
    return totals;
}

int64_t Store::localDayNumber(int64_t seconds)
{
    std::time_t time = std::time_t(seconds);
    std::tm parts{};
    localtime_r(&time, &parts);
    return daysFromCivil(parts.tm_year + 1900, unsigned(parts.tm_mon + 1), unsigned(parts.tm_mday));
}

int64_t Store::localHourKey(int64_t seconds)
{
    std::time_t time = std::time_t(seconds);
    std::tm parts{};
    localtime_r(&time, &parts);
    return localDayNumber(seconds) * 24 + parts.tm_hour;
}

int64_t Store::dayStart(int64_t dayNumber)
{
    return dayNumber * 86400;
}

int64_t Store::monthNumber(int64_t seconds)
{
    std::time_t time = std::time_t(seconds);
    std::tm parts{};
    localtime_r(&time, &parts);
    return int64_t(parts.tm_year + 1900) * 12 + parts.tm_mon;
}

int64_t Store::dayOfMonthStart(int64_t monthNumber)
{
    int64_t year = monthNumber / 12;
    const int64_t month = monthNumber % 12;
    if (month < 0) {
        year -= 1;
    }
    return daysFromCivil(int(year), unsigned((month + 12) % 12) + 1, 1);
}

int64_t Store::dayOfNextMonth(int64_t monthNumber)
{
    return dayOfMonthStart(monthNumber + 1);
}

Totals Store::totals(Period period, int64_t now) const
{
    const int64_t today = localDayNumber(now);
    const int64_t nowHour = localHourKey(now);
    switch (period) {
    case Period::Today:
        return between(today * 24, nowHour + 1);
    case Period::Yesterday:
        return between((today - 1) * 24, today * 24);
    case Period::Last7Days:
        return between((today - 6) * 24, nowHour + 1);
    case Period::Last30Days:
        return between((today - 29) * 24, nowHour + 1);
    case Period::ThisMonth: {
        const int64_t month = monthNumber(now);
        return between(dayOfMonthStart(month) * 24, nowHour + 1);
    }
    case Period::AllTime:
        return between(0, std::numeric_limits<int64_t>::max());
    }
    return {};
}

Scale Store::scale(Range range)
{
    switch (range) {
    case Range::Today:
        return Scale::Hours;
    case Range::Last7Days:
    case Range::Last30Days:
        return Scale::Days;
    case Range::AllTime:
        return Scale::Months;
    }
    return Scale::Days;
}

std::vector<Point> Store::series(Range range, int64_t now) const
{
    std::vector<Point> points;
    const int64_t today = localDayNumber(now);

    if (range == Range::Today) {
        points.reserve(24);
        for (int hour = 0; hour < 24; ++hour) {
            const int64_t key = today * 24 + hour;
            points.push_back({dayStart(today) + int64_t(hour) * 3600, between(key, key + 1)});
        }
        return points;
    }

    if (range == Range::Last7Days || range == Range::Last30Days) {
        const int days = range == Range::Last7Days ? 7 : 30;
        points.reserve(size_t(days));
        for (int day = days - 1; day >= 0; --day) {
            const int64_t number = today - day;
            points.push_back({dayStart(number), between(number * 24, (number + 1) * 24)});
        }
        return points;
    }

    // All time, by month. The first month with a record keeps the chart from
    // being every month since the epoch.
    const int64_t current = monthNumber(now);
    int64_t first = current;
    if (!m_buckets.empty())
        first = monthNumberFromDay(m_buckets.begin()->first / 24);
    if (first > current)
        first = current;
    for (int64_t month = first; month <= current; month = month + 1) {
        const int64_t startDay = dayOfMonthStart(month);
        const int64_t endDay = dayOfNextMonth(month);
        points.push_back({dayStart(startDay), between(startDay * 24, endDay * 24)});
        if (points.size() >= 240)
            break;
    }
    return points;
}

std::string Store::defaultPath()
{
    if (const char* override = std::getenv("VIGINITY_DATA_USAGE_FILE"); override && *override)
        return override;

    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data)
        return std::string(data) + "/viginity-settings/data-usage.tsv";
    if (const char* home = std::getenv("HOME"); home && *home)
        return std::string(home) + "/.local/share/viginity-settings/data-usage.tsv";
    return "/tmp/viginity-settings-data-usage.tsv";
}

} // namespace settings::network::usage
