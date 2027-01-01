// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SHELL_MENUBAR_CALENDAR_MONTH_H_
#define VIGINITY_SHELL_MENUBAR_CALENDAR_MONTH_H_

#include <cstdint>

#include "base/locale.h"

namespace viginity::shell {

// One month laid out as the calendar popup's grid: six weeks of seven days,
// starting on the region's first day of the week. The cells before the 1st and
// after the month's last day belong to the months beside it.
class CalendarMonth
{
public:
    static constexpr int kRows = 6;
    static constexpr int kColumns = 7;
    static constexpr int kDays = kRows * kColumns;

    // `firstDayOfWeek`: 1 for Monday to 7 for Sunday, as
    // CalendarDate::dayOfWeek() counts. A month outside 1..12 carries into the
    // year beside it.
    CalendarMonth(int year, int month, int firstDayOfWeek);

    int year() const { return m_year; }
    int month() const { return m_month; }
    int firstDayOfWeek() const { return m_firstDayOfWeek; }
    // The weekday the month's 1st falls on, 1 for Monday to 7 for Sunday.
    int firstWeekday() const { return m_firstWeekday; }

    // The grid cell holding `day` of this month, 1 for the 1st.
    int indexOf(int day) const { return m_offset + day - 1; }
    // The date in grid cell `index`; outside 0..kDays-1 the date is unset.
    base::CalendarDate dateAt(int index) const;
    // Whether grid cell `index` is a day of this month.
    bool inMonth(int index) const;
    bool contains(const base::CalendarDate &date) const
    {
        return date.year == m_year && date.month == m_month;
    }
    // The same first day of the week, `delta` months away.
    CalendarMonth shifted(int delta) const;

    static bool isLeapYear(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }
    static int daysInMonth(int year, int month);
    // Days since 1970-01-01 in the proleptic Gregorian calendar.
    static int64_t daysFromCivil(int year, int month, int day);
    static base::CalendarDate civilFromDays(int64_t days);

private:
    int m_year = 0;
    int m_month = 0;
    int m_firstDayOfWeek = 1;
    int m_firstWeekday = 1;
    int m_offset = 0;
    int64_t m_start = 0;
};

} // namespace viginity::shell

#endif // VIGINITY_SHELL_MENUBAR_CALENDAR_MONTH_H_
