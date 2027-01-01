// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/file.h"
#include "viginity/timedate/time_date.h"
#include "pages/datetime/time.h"
#include "service_thread.h"

using namespace viginity;
using namespace viginity::base;
using settings::testing::ServiceThread;
using settings::testing::waitFor;

namespace {

// timedated and viginity-services on a private session bus: timedated
// refuses to turn network time off, as a cancelled password does, until a
// test lets it; SetTime refuses while network time is on, as timedated does.
struct TimeSettingsFixture : ::testing::Test
{
    void SetUp() override
    {
        dbus::Connection* bus = dbus::Connection::session();
        const dbus::Proxy daemon(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus");
        if (!bus || daemon.call("NameHasOwner", std::string("org.viginity.Services")).value<bool>().value_or(true))
            GTEST_SKIP() << "Needs a private session bus: run the tests in dbus-run-session";

        timedated = std::make_unique<ServiceThread>("org.freedesktop.timedate1", [this](dbus::Connection& bus) {
            auto object = std::make_shared<dbus::Object>(&bus, "/org/freedesktop/timedate1", "org.freedesktop.timedate1");
            object->addProperty("NTP", [this] { return ntp.load(); });
            object->addProperty("CanNTP", [] { return true; });
            object->addProperty("Timezone", [] { return std::string("Asia/Singapore"); });
            object->addMethod("SetNTP", "bb", "", [this, object = object.get()](dbus::MethodCall& call) {
                bool enabled = false, interactive = false;
                call.read(enabled, interactive);
                ntpInteractive = call.message().allowsInteractiveAuthorization();
                if (!enabled) {
                    if (refuseNtpDisable.load()) {
                        call.replyError("org.freedesktop.DBus.Error.AccessDenied", "Cancelled");
                        return;
                    }
                    ++ntpDisables;
                } else {
                    ++ntpEnables;
                }
                ntp = enabled;
                object->emitPropertiesChanged({"NTP"});
                call.reply();
            });
            object->addMethod("SetTime", "xbb", "", [this](dbus::MethodCall& call) {
                int64_t usec = 0;
                bool relative = true, interactive = false;
                call.read(usec, relative, interactive);
                timeInteractive = call.message().allowsInteractiveAuthorization();
                ++timeCalls;
                if (refuseTime.load()) {
                    call.replyError("org.freedesktop.DBus.Error.AccessDenied", "Cancelled");
                    return;
                }
                // As timedated does, the clock is not set while network time is on.
                if (ntp.load()) {
                    call.replyError("org.freedesktop.timedate1.AutomaticTimeSyncEnabled",
                                    "Automatic time synchronization is enabled");
                    return;
                }
                timeUsec = usec;
                timeRelative = relative;
                call.reply();
            });
            object->publish();
            return std::shared_ptr<void>(object);
        });
        services = std::make_unique<ServiceThread>("org.viginity.Services", [this](dbus::Connection& bus) {
            auto object = std::make_shared<dbus::Object>(&bus, "/org/viginity/Services/Language",
                                                         "org.viginity.Services.Language");
            object->addMethod("setTwentyFourHour", [this](int32_t value) { twentyFour = value; });
            object->publish();
            return std::shared_ptr<void>(object);
        });
        ASSERT_TRUE(timedated->start());
        ASSERT_TRUE(services->start());
        ASSERT_TRUE(directory.isValid());
        configPath = directory.path() + "/services.conf";
        std::FILE* file = std::fopen(configPath.c_str(), "w");
        ASSERT_NE(file, nullptr);
        std::fputs("[Language]\nlanguage=en_US\n\n[Region]\nregion=US\n", file);
        std::fclose(file);
    }

    void TearDown() override
    {
        // The next test checks the bus is private by the services' name.
        if (services) {
            services->stop();
            timedated->stop();
            settings::testing::waitForNameGone("org.viginity.Services");
            settings::testing::waitForNameGone("org.freedesktop.timedate1");
        }
    }

    file::TemporaryDirectory directory {"/tmp", "datetime-settings"};
    std::string configPath;
    std::unique_ptr<ServiceThread> timedated;
    std::unique_ptr<ServiceThread> services;
    std::atomic<bool> ntp = true;
    std::atomic<int> twentyFour = -1;
    std::atomic<bool> refuseNtpDisable = true;
    std::atomic<bool> refuseTime = false;
    std::atomic<int64_t> timeUsec = 0;
    std::atomic<bool> timeRelative = true;
    std::atomic<bool> timeInteractive = false;
    std::atomic<bool> ntpInteractive = false;
    std::atomic<int> timeCalls = 0;
    std::atomic<int> ntpDisables = 0;
    std::atomic<int> ntpEnables = 0;
};

} // namespace

TEST(DateTimeConversion, ConvertsAWallClockInTheZone)
{
    // Singapore is UTC+8 all year: 10:30:45 there is 02:30:45 UTC.
    const settings::LocalDateTime singapore{2027, 3, 15, 10, 30, 45};
    const auto moment = singapore.resolve("Asia/Singapore");
    ASSERT_TRUE(moment);
    EXPECT_EQ(moment->usec, 1805077845000000LL);
    EXPECT_EQ(moment->utcOffset, 8 * 3600);
    EXPECT_EQ(moment->zoneId, "Asia/Singapore");
    EXPECT_EQ(settings::LocalDateTime::at(moment->usec, "Asia/Singapore"), singapore);

    // New York is on daylight time in July and standard time in January.
    const settings::LocalDateTime summer{2027, 7, 4, 12, 0, 0};
    const settings::LocalDateTime winter{2027, 1, 4, 12, 0, 0};
    const auto summerMoment = summer.resolve("America/New_York");
    const auto winterMoment = winter.resolve("America/New_York");
    ASSERT_TRUE(summerMoment && winterMoment);
    EXPECT_EQ(summerMoment->utcOffset, -4 * 3600);
    EXPECT_EQ(winterMoment->utcOffset, -5 * 3600);
    EXPECT_EQ(summerMoment->usec - winterMoment->usec, int64_t(181) * 86400 * 1000000LL - 3600 * 1000000LL);
    EXPECT_EQ(settings::LocalDateTime::at(summerMoment->usec, "America/New_York"), summer);
    EXPECT_EQ(settings::LocalDateTime::at(winterMoment->usec, "America/New_York"), winter);
}

TEST(DateTimeConversion, RefusesFieldsThatNameNoMoment)
{
    EXPECT_FALSE((settings::LocalDateTime{2027, 2, 30, 12, 0, 0}).isValid());
    EXPECT_FALSE((settings::LocalDateTime{2027, 2, 30, 12, 0, 0}).toUsec("UTC").has_value());
    EXPECT_FALSE((settings::LocalDateTime{2027, 13, 1, 12, 0, 0}).isValid());
    EXPECT_FALSE((settings::LocalDateTime{2027, 1, 1, 24, 0, 0}).isValid());
    EXPECT_FALSE((settings::LocalDateTime{2027, 1, 1, 12, 60, 0}).isValid());
    EXPECT_FALSE((settings::LocalDateTime{1969, 12, 31, 23, 59, 59}).isValid());
    EXPECT_FALSE((settings::LocalDateTime{2027, 1, 1, 12, 0, 0}).toUsec("Nowhere/Land").has_value());
    EXPECT_TRUE((settings::LocalDateTime{2028, 2, 29, 0, 0, 0}).isValid());
}

TEST_F(TimeSettingsFixture, ARefusedChangeOfNetworkTimeGoesBack)
{
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    ASSERT_TRUE(time.canNtp());
    ASSERT_TRUE(time.useNtp());
    std::vector<bool> shown;
    Subscription subscription = time.useNtpChanged.connect([&] { shown.push_back(time.useNtp()); });
    time.setUseNtp(false);
    // At once, then back once timedated refused.
    EXPECT_FALSE(time.useNtp());
    ASSERT_TRUE(waitFor([&] { return time.useNtp(); }));
    EXPECT_EQ(shown, (std::vector<bool>{false, true}));
}

TEST_F(TimeSettingsFixture, TheTwentyFourHourClockGoesToTheServices)
{
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    // The region's 12-hour clock until a choice is made.
    EXPECT_FALSE(time.twentyFour());
    time.setTwentyFour(true);
    EXPECT_TRUE(time.twentyFour());
    ASSERT_TRUE(waitFor([&] { return twentyFour != -1; }));
    EXPECT_EQ(twentyFour.load(), 2);
}

TEST_F(TimeSettingsFixture, SettingAManualTimeTurnsNetworkTimeOffFirst)
{
    refuseNtpDisable = false;
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    ASSERT_EQ(time.mode(), settings::TimeSettings::Mode::Automatic);
    ASSERT_TRUE(time.useNtp());

    const settings::LocalDateTime chosen{2027, 3, 15, 10, 30, 45};
    std::string error = "unset";
    time.setManualDateTime(chosen, "Asia/Singapore", [&](const std::string& message) { error = message; });
    ASSERT_TRUE(waitFor([&] { return error != "unset"; }));
    EXPECT_EQ(error, "");
    EXPECT_EQ(time.mode(), settings::TimeSettings::Mode::Manual);
    EXPECT_FALSE(time.useNtp());
    EXPECT_FALSE(ntp.load());
    EXPECT_EQ(ntpDisables.load(), 1);
    EXPECT_EQ(ntpEnables.load(), 0);
    EXPECT_EQ(timeCalls.load(), 1);
    EXPECT_EQ(timeUsec.load(), *chosen.toUsec("Asia/Singapore"));
    EXPECT_FALSE(timeRelative.load());
    EXPECT_TRUE(timeInteractive.load());
    EXPECT_TRUE(ntpInteractive.load());
}

TEST_F(TimeSettingsFixture, SettingAManualTimeWhileManualSkipsNetworkTime)
{
    refuseNtpDisable = false;
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    time.setMode(settings::TimeSettings::Mode::Manual);
    ASSERT_TRUE(waitFor([&] { return !time.useNtp() && !ntp.load(); }));
    ASSERT_EQ(ntpDisables.load(), 1);

    const settings::LocalDateTime chosen{2027, 6, 1, 8, 0, 0};
    std::string error = "unset";
    time.setManualDateTime(chosen, "Asia/Singapore", [&](const std::string& message) { error = message; });
    ASSERT_TRUE(waitFor([&] { return error != "unset"; }));
    EXPECT_EQ(error, "");
    EXPECT_EQ(ntpDisables.load(), 1);
    EXPECT_EQ(timeCalls.load(), 1);
    EXPECT_EQ(timeUsec.load(), *chosen.toUsec("Asia/Singapore"));
}

TEST_F(TimeSettingsFixture, SwitchingBackToAutomaticTurnsNetworkTimeOn)
{
    refuseNtpDisable = false;
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    time.setMode(settings::TimeSettings::Mode::Manual);
    ASSERT_TRUE(waitFor([&] { return !time.useNtp() && !ntp.load(); }));

    time.setMode(settings::TimeSettings::Mode::Automatic);
    EXPECT_EQ(time.mode(), settings::TimeSettings::Mode::Automatic);
    EXPECT_TRUE(time.useNtp());
    ASSERT_TRUE(waitFor([&] { return ntp.load(); }));
    EXPECT_EQ(ntpEnables.load(), 1);
    EXPECT_EQ(ntpDisables.load(), 1);
}

TEST_F(TimeSettingsFixture, ACancelledPasswordLeavesTheClockAlone)
{
    // The fixture refuses to turn network time off, as a cancelled password does.
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    const settings::LocalDateTime chosen{2027, 3, 15, 10, 30, 45};
    std::string error = "unset";
    time.setManualDateTime(chosen, "Asia/Singapore", [&](const std::string& message) { error = message; });
    ASSERT_TRUE(waitFor([&] { return error != "unset"; }));
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(time.useNtp());
    EXPECT_EQ(time.mode(), settings::TimeSettings::Mode::Automatic);
    EXPECT_TRUE(ntp.load());
    EXPECT_EQ(timeCalls.load(), 0);
}

TEST_F(TimeSettingsFixture, AFailedTimeSetLeavesNetworkTimeOff)
{
    refuseNtpDisable = false;
    refuseTime = true;
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    const settings::LocalDateTime chosen{2027, 3, 15, 10, 30, 45};
    std::string error = "unset";
    time.setManualDateTime(chosen, "Asia/Singapore", [&](const std::string& message) { error = message; });
    ASSERT_TRUE(waitFor([&] { return error != "unset"; }));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(time.useNtp());
    EXPECT_FALSE(ntp.load());
    EXPECT_EQ(timeCalls.load(), 1);
    EXPECT_EQ(timeUsec.load(), 0);
}

TEST_F(TimeSettingsFixture, AnInvalidDateTimeIsRefusedBeforeTimedated)
{
    refuseNtpDisable = false;
    timedate::TimeDate timeDate(dbus::Connection::session());
    settings::TimeSettings time(timeDate, configPath);
    std::string error = "unset";
    time.setManualDateTime(settings::LocalDateTime{2027, 2, 30, 12, 0, 0}, "Asia/Singapore",
                           [&](const std::string& message) { error = message; });
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(time.useNtp());
    EXPECT_EQ(ntpDisables.load(), 0);
    EXPECT_EQ(timeCalls.load(), 0);
}
