// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/calendar_month.h"

#include <algorithm>

namespace viginity::shell {

CalendarMonth::CalendarMonth(int year, int month, int firstDayOfWeek)
    : m_firstDayOfWeek(std::clamp(firstDayOfWeek, 1, 7))
{
    year += (month - 1) / 12;
    month = (month - 1) % 12 + 1;
    if (month < 1) {
        month += 12;
        --year;
    }
    m_year = year;
    m_month = month;
    m_firstWeekday = base::CalendarDate {m_year, m_month, 1}.dayOfWeek();
    m_offset = (m_firstWeekday - m_firstDayOfWeek + 7) % 7;
    m_start = daysFromCivil(m_year, m_month, 1) - m_offset;
}

base::CalendarDate CalendarMonth::dateAt(int index) const
{
    if (index < 0 || index >= kDays)
        return {};
    return civilFromDays(m_start + index);
}

bool CalendarMonth::inMonth(int index) const
{
    return index >= m_offset && index < m_offset + daysInMonth(m_year, m_month);
}

CalendarMonth CalendarMonth::shifted(int delta) const
{
    return CalendarMonth(m_year, m_month + delta, m_firstDayOfWeek);
}

int CalendarMonth::daysInMonth(int year, int month)
{
    static constexpr int kLengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12)
        return 0;
    if (month == 2 && isLeapYear(year))
        return 29;
    return kLengths[month - 1];
}

int64_t CalendarMonth::daysFromCivil(int year, int month, int day)
{
    year -= month <= 2;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yearOfEra = unsigned(year - era * 400);
    const unsigned dayOfYear = (153 * unsigned(month + (month > 2 ? -3 : 9)) + 2) / 5 + unsigned(day) - 1;
    const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + int64_t(dayOfEra) - 719468;
}

base::CalendarDate CalendarMonth::civilFromDays(int64_t days)
{
    days += 719468;
    const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned dayOfEra = unsigned(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int year = int(yearOfEra) + int(era * 400);
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned monthPart = (5 * dayOfYear + 2) / 153;
    const int day = int(dayOfYear - (153 * monthPart + 2) / 5 + 1);
    const int month = int(monthPart) + (monthPart < 10 ? 3 : -9);
    return {year + (month <= 2 ? 1 : 0), month, day};
}

} // namespace viginity::shell
