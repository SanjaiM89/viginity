// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <gtest/gtest.h>

#include "base/locale.h"
#include "shell/menubar/calendar_month.h"

using namespace viginity;
using namespace viginity::shell;

TEST(CalendarMonthTest, MonthLengthsAndLeapYears)
{
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 1));
    EXPECT_EQ(28, CalendarMonth::daysInMonth(2027, 2));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 3));
    EXPECT_EQ(30, CalendarMonth::daysInMonth(2027, 4));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 5));
    EXPECT_EQ(30, CalendarMonth::daysInMonth(2027, 6));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 7));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 8));
    EXPECT_EQ(30, CalendarMonth::daysInMonth(2027, 9));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 10));
    EXPECT_EQ(30, CalendarMonth::daysInMonth(2027, 11));
    EXPECT_EQ(31, CalendarMonth::daysInMonth(2027, 12));
    EXPECT_EQ(0, CalendarMonth::daysInMonth(2027, 0));
    EXPECT_EQ(0, CalendarMonth::daysInMonth(2027, 13));

    EXPECT_TRUE(CalendarMonth::isLeapYear(2024));
    EXPECT_FALSE(CalendarMonth::isLeapYear(2027));
    EXPECT_TRUE(CalendarMonth::isLeapYear(2000));
    EXPECT_FALSE(CalendarMonth::isLeapYear(1900));
    EXPECT_FALSE(CalendarMonth::isLeapYear(2100));
    EXPECT_EQ(29, CalendarMonth::daysInMonth(2024, 2));
    EXPECT_EQ(28, CalendarMonth::daysInMonth(2100, 2));
}

TEST(CalendarMonthTest, KnownDatesFallOnTheirWeekdays)
{
    // 1 for Monday to 7 for Sunday.
    EXPECT_EQ(5, (base::CalendarDate {2027, 1, 1}.dayOfWeek()));
    EXPECT_EQ(4, (base::CalendarDate {2024, 2, 29}.dayOfWeek()));
    EXPECT_EQ(6, (base::CalendarDate {2000, 1, 1}.dayOfWeek()));
    EXPECT_EQ(7, (base::CalendarDate {2026, 12, 27}.dayOfWeek()));
    EXPECT_EQ(1, (base::CalendarDate {2026, 12, 28}.dayOfWeek()));
}

TEST(CalendarMonthTest, GridStartsOnTheRegionsFirstWeekday)
{
    // January 2027 starts on a Friday, the 1st.
    const CalendarMonth mondayFirst(2027, 1, 1);
    EXPECT_EQ(5, mondayFirst.firstWeekday());
    EXPECT_EQ(4, mondayFirst.indexOf(1));
    EXPECT_EQ(34, mondayFirst.indexOf(31));
    EXPECT_EQ((base::CalendarDate {2026, 12, 28}), mondayFirst.dateAt(0));
    EXPECT_EQ((base::CalendarDate {2026, 12, 31}), mondayFirst.dateAt(3));
    EXPECT_EQ((base::CalendarDate {2027, 1, 1}), mondayFirst.dateAt(4));
    EXPECT_EQ((base::CalendarDate {2027, 1, 31}), mondayFirst.dateAt(34));
    EXPECT_EQ((base::CalendarDate {2027, 2, 1}), mondayFirst.dateAt(35));
    for (int i = 0; i < 4; ++i)
        EXPECT_FALSE(mondayFirst.inMonth(i));
    for (int i = 4; i <= 34; ++i)
        EXPECT_TRUE(mondayFirst.inMonth(i));
    for (int i = 35; i < CalendarMonth::kDays; ++i)
        EXPECT_FALSE(mondayFirst.inMonth(i));

    const CalendarMonth sundayFirst(2027, 1, 7);
    EXPECT_EQ(5, sundayFirst.indexOf(1));
    EXPECT_EQ((base::CalendarDate {2026, 12, 27}), sundayFirst.dateAt(0));
    EXPECT_EQ((base::CalendarDate {2027, 1, 1}), sundayFirst.dateAt(5));
    EXPECT_EQ((base::CalendarDate {2027, 2, 6}), sundayFirst.dateAt(41));

    // A month that starts on the first weekday begins in cell 0.
    const CalendarMonth aligned(2027, 2, 1);
    EXPECT_EQ(1, aligned.firstWeekday());
    EXPECT_EQ(0, aligned.indexOf(1));
    EXPECT_EQ(27, aligned.indexOf(28));
    EXPECT_EQ((base::CalendarDate {2027, 3, 14}), aligned.dateAt(41));
}

TEST(CalendarMonthTest, EveryMonthFitsSixWeeksOfConsecutiveDays)
{
    for (int year = 2020; year <= 2030; ++year) {
        for (int month = 1; month <= 12; ++month) {
            for (int firstDay = 1; firstDay <= 7; ++firstDay) {
                const CalendarMonth grid(year, month, firstDay);
                ASSERT_EQ(42, CalendarMonth::kDays);
                ASSERT_EQ(year, grid.year());
                ASSERT_EQ(month, grid.month());
                ASSERT_EQ(firstDay, grid.firstDayOfWeek());
                EXPECT_EQ(firstDay, grid.dateAt(0).dayOfWeek());
                const int last = CalendarMonth::daysInMonth(year, month);
                EXPECT_GE(grid.indexOf(1), 0);
                EXPECT_LE(grid.indexOf(1), 6);
                EXPECT_LT(grid.indexOf(last), CalendarMonth::kDays);
                EXPECT_TRUE(grid.inMonth(grid.indexOf(1)));
                EXPECT_TRUE(grid.inMonth(grid.indexOf(last)));
                EXPECT_FALSE(grid.inMonth(grid.indexOf(1) - 1));
                EXPECT_FALSE(grid.inMonth(grid.indexOf(last) + 1));
                for (int i = 1; i < CalendarMonth::kDays; ++i) {
                    const base::CalendarDate before = grid.dateAt(i - 1);
                    const base::CalendarDate after = grid.dateAt(i);
                    EXPECT_EQ(CalendarMonth::daysFromCivil(before.year, before.month, before.day) + 1,
                              CalendarMonth::daysFromCivil(after.year, after.month, after.day));
                }
                for (int day = 1; day <= last; ++day) {
                    const base::CalendarDate date = grid.dateAt(grid.indexOf(day));
                    EXPECT_EQ((base::CalendarDate {year, month, day}), date);
                    EXPECT_TRUE(grid.contains(date));
                }
            }
        }
    }
    EXPECT_FALSE(CalendarMonth(2027, 1, 1).contains(base::CalendarDate {2026, 12, 31}));
    EXPECT_FALSE(CalendarMonth(2027, 1, 1).contains(base::CalendarDate {2027, 2, 1}));
    EXPECT_TRUE(CalendarMonth(2027, 1, 1).contains(base::CalendarDate {2027, 1, 31}));
    EXPECT_FALSE(CalendarMonth(2027, 1, 1).dateAt(-1).isValid());
    EXPECT_FALSE(CalendarMonth(2027, 1, 1).dateAt(CalendarMonth::kDays).isValid());
}

TEST(CalendarMonthTest, StepsThroughMonthsAndYears)
{
    const CalendarMonth december(2027, 12, 1);
    const CalendarMonth january = december.shifted(1);
    EXPECT_EQ(2028, january.year());
    EXPECT_EQ(1, january.month());
    EXPECT_EQ(1, january.firstDayOfWeek());

    const CalendarMonth january2027(2027, 1, 7);
    const CalendarMonth previous = january2027.shifted(-1);
    EXPECT_EQ(2026, previous.year());
    EXPECT_EQ(12, previous.month());
    EXPECT_EQ(7, previous.firstDayOfWeek());

    EXPECT_EQ(2028, january2027.shifted(12).year());
    EXPECT_EQ(1, january2027.shifted(12).month());
    EXPECT_EQ(2025, january2027.shifted(-13).year());
    EXPECT_EQ(12, january2027.shifted(-13).month());
    EXPECT_EQ(2027, january2027.shifted(0).year());
    EXPECT_EQ(1, january2027.shifted(0).month());
    EXPECT_EQ(2029, january2027.shifted(24).year());
    EXPECT_EQ(1, january2027.shifted(24).month());

    // Out-of-range months carry into the year beside them.
    const CalendarMonth carried(2027, 13, 1);
    EXPECT_EQ(2028, carried.year());
    EXPECT_EQ(1, carried.month());
    const CalendarMonth carriedBack(2027, 0, 1);
    EXPECT_EQ(2026, carriedBack.year());
    EXPECT_EQ(12, carriedBack.month());
}

TEST(CalendarMonthTest, TodayMarksItsCell)
{
    // Friday 1 January 2027: cell 4 when weeks start on Monday, 5 on Sunday.
    const base::CalendarDate today {2027, 1, 1};
    const CalendarMonth mondayFirst(2027, 1, 1);
    EXPECT_TRUE(mondayFirst.contains(today));
    EXPECT_EQ(4, mondayFirst.indexOf(today.day));
    EXPECT_EQ(today, mondayFirst.dateAt(mondayFirst.indexOf(today.day)));
    const CalendarMonth sundayFirst(2027, 1, 7);
    EXPECT_TRUE(sundayFirst.contains(today));
    EXPECT_EQ(5, sundayFirst.indexOf(today.day));
    EXPECT_EQ(today, sundayFirst.dateAt(sundayFirst.indexOf(today.day)));

    // The same date is not in the month beside it, where it may still be on
    // the grid as a dimmed day.
    const CalendarMonth next(2027, 2, 1);
    EXPECT_FALSE(next.contains(today));
    const CalendarMonth previous(2026, 12, 1);
    EXPECT_FALSE(previous.contains(today));
}

TEST(CalendarMonthTest, DayConversionRoundTrips)
{
    for (int year = 1970; year <= 2100; ++year) {
        for (int month = 1; month <= 12; ++month) {
            const int last = CalendarMonth::daysInMonth(year, month);
            for (int day = 1; day <= last; ++day) {
                const int64_t serial = CalendarMonth::daysFromCivil(year, month, day);
                const base::CalendarDate date = CalendarMonth::civilFromDays(serial);
                ASSERT_EQ((base::CalendarDate {year, month, day}), date) << year << '-' << month << '-' << day;
            }
        }
    }
    EXPECT_EQ(0, CalendarMonth::daysFromCivil(1970, 1, 1));
    EXPECT_EQ(-1, CalendarMonth::daysFromCivil(1969, 12, 31));
    EXPECT_EQ((base::CalendarDate {1970, 1, 1}), CalendarMonth::civilFromDays(0));
}

TEST(CalendarMonthTest, FirstDayOfWeekIsClampedToTheWeek)
{
    const CalendarMonth low(2027, 1, 0);
    EXPECT_EQ(1, low.firstDayOfWeek());
    EXPECT_EQ(4, low.indexOf(1));
    const CalendarMonth high(2027, 1, 9);
    EXPECT_EQ(7, high.firstDayOfWeek());
    EXPECT_EQ(5, high.indexOf(1));
}
