// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/file.h"
#include "base/locale.h"
#include "viginity/timedate/time_date.h"
#include "pages/datetime/datetimedialog.h"
#include "pages/datetime/time.h"
#include "pages/datetime/timezonedialog.h"
#include "pages/datetime/timezonemap.h"
#include "scenario.h"
#include "service_thread.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/row_combo_box.h"
#include "ui/switch.h"
#include "ui/text_field.h"
#include "widgets/listrow.h"

using namespace viginity;
using namespace viginity::base;
using namespace viginity::ui;
using namespace settings;
using settings::testing::ServiceThread;
using settings::testing::waitFor;

namespace {

// The map without timedated, so nothing here reaches the system.
struct TimeZoneMapFixture : ::testing::Test
{
    timedate::TimeDate timeDate{nullptr};
    TimeZoneMap map{timeDate};
};

// timedated on the session bus, and the settings' own TimeDate pointed at
// it, as the page and the dialog talk to it.
struct DateTimePageFixture : ::testing::Test
{
    void SetUp() override
    {
        if (!settings::testing::hasSessionBus())
            GTEST_SKIP() << "Needs a private session bus: run the tests in dbus-run-session";

        timedated = std::make_unique<ServiceThread>("org.freedesktop.timedate1", [this](dbus::Connection& bus) {
            auto object = std::make_shared<dbus::Object>(&bus, "/org/freedesktop/timedate1", "org.freedesktop.timedate1");
            object->addProperty("NTP", [this] { return ntp.load(); });
            object->addProperty("CanNTP", [] { return true; });
            object->addProperty("Timezone", [] { return std::string("Asia/Singapore"); });
            object->addProperty("NTPSynchronized", [] { return false; });
            object->addProperty("LocalRTC", [] { return false; });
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
        ASSERT_TRUE(timedated->start());
        ASSERT_TRUE(directory.isValid());
        configPath = directory.path() + "/services.conf";
        std::FILE* file = std::fopen(configPath.c_str(), "w");
        ASSERT_NE(file, nullptr);
        std::fputs("[Language]\nlanguage=en_US\n\n[Region]\nregion=US\n", file);
        std::fclose(file);
        settings::setTimeDateBus(dbus::Connection::session());
    }

    void TearDown() override
    {
        settings::setTimeDateBus(nullptr);
        if (timedated) {
            timedated->stop();
            settings::testing::waitForNameGone("org.freedesktop.timedate1");
        }
    }

    std::string monthName(int month) const
    {
        return base::Locale::system().standaloneMonthName(month, base::Locale::FormatType::Long);
    }

    file::TemporaryDirectory directory {"/tmp", "datetime-page"};
    std::string configPath;
    std::unique_ptr<ServiceThread> timedated;
    std::atomic<bool> ntp = true;
    std::atomic<bool> refuseNtpDisable = false;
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

TEST_F(TimeZoneMapFixture, TheDialogPicksAZoneFromTheSearch)
{
    Scenario scenario;
    TimeZoneDialog dialog(scenario.settingsWindow(), map);
    dialog.window()->setScale(1.5);
    dialog.show();
    auto driver = scenario.dialog();
    ASSERT_TRUE(driver);

    // The zone in use is selected and its card shown.
    EXPECT_EQ(dialog.selectedZone(), map.currentTimeZoneId());
    EXPECT_FALSE(dialog.isChanged());

    // Typing lists matches; Down moves through them, Return picks.
    driver->click("timezone:search");
    driver->typeText("berl");
    driver->typeKey(ui::key::Return);
    EXPECT_EQ(dialog.selectedZone(), "Europe/Berlin");
    EXPECT_TRUE(dialog.isChanged());
    EXPECT_EQ(driver->text("timezone:search"), "");
}

TEST_F(DateTimePageFixture, TheDialogSetsTheChosenManualDateTime)
{
    Scenario scenario;
    timedate::TimeDate timeDate(dbus::Connection::session());
    TimeSettings time(timeDate, configPath);
    DateTimeDialog dialog(scenario.settingsWindow(), time, "Asia/Singapore");
    dialog.show();
    auto driver = scenario.dialog();
    ASSERT_TRUE(driver);

    // Starts at the clock's time in the zone, with a preview in the user's
    // formats and the note that setting it turns automatic sync off.
    EXPECT_TRUE(dialog.isValid());
    EXPECT_TRUE(driver->shows("datetime:preview"));
    EXPECT_FALSE(dialog.preview().empty());
    EXPECT_EQ(driver->text("datetime:preview"), dialog.preview());
    EXPECT_TRUE(driver->shows("datetime:note"));
    EXPECT_TRUE(driver->showsText("Setting the date and time turns off automatic sync."));

    // The fields take a fixed date and time; the preview follows them.
    replaceText(*driver, "datetime:day", "15");
    replaceText(*driver, "datetime:year", "2027");
    replaceText(*driver, "datetime:hour", "10");
    replaceText(*driver, "datetime:minute", "30");
    replaceText(*driver, "datetime:second", "45");
    driver->click("datetime:month");
    driver->choosePopupItem(monthName(3));

    const LocalDateTime chosen{2027, 3, 15, 10, 30, 45};
    EXPECT_EQ(dialog.dateTime(), chosen);
    EXPECT_TRUE(dialog.isValid());
    EXPECT_NE(dialog.preview().find("2027"), std::string::npos);
    EXPECT_NE(dialog.preview().find("10:30"), std::string::npos);
    EXPECT_EQ(driver->text("datetime:preview"), dialog.preview());

    // Set turns network time off, then sets the clock, asking for the password.
    driver->click("datetime:set");
    driver.reset();
    ASSERT_TRUE(TestDriver::waitFor([&] { return !dialog.isOpen(); }));
    EXPECT_EQ(ntpDisables.load(), 1);
    EXPECT_FALSE(ntp.load());
    EXPECT_EQ(timeCalls.load(), 1);
    EXPECT_EQ(timeUsec.load(), *chosen.toUsec("Asia/Singapore"));
    EXPECT_FALSE(timeRelative.load());
    EXPECT_TRUE(timeInteractive.load());
    EXPECT_TRUE(ntpInteractive.load());
    EXPECT_FALSE(time.useNtp());
}

TEST_F(DateTimePageFixture, TheDialogRefusesAnImpossibleDate)
{
    Scenario scenario;
    timedate::TimeDate timeDate(dbus::Connection::session());
    TimeSettings time(timeDate, configPath);
    DateTimeDialog dialog(scenario.settingsWindow(), time, "Asia/Singapore");
    dialog.show();
    auto driver = scenario.dialog();
    ASSERT_TRUE(driver);

    // 30 February names no day.
    replaceText(*driver, "datetime:day", "30");
    replaceText(*driver, "datetime:year", "2027");
    driver->click("datetime:month");
    driver->choosePopupItem(monthName(2));

    EXPECT_FALSE(dialog.isValid());
    EXPECT_TRUE(dialog.preview().empty());
    EXPECT_TRUE(driver->showsText("Enter a valid date and time."));
    const auto* set = driver->find<DialogButton>("datetime:set");
    ASSERT_NE(set, nullptr);
    EXPECT_FALSE(set->isEnabled());

    // Nothing reaches timedated while the fields name no moment.
    dialog.apply();
    EXPECT_EQ(ntpDisables.load(), 0);
    EXPECT_EQ(timeCalls.load(), 0);
    EXPECT_TRUE(ntp.load());
}

TEST_F(DateTimePageFixture, ThePageOpensTheDialogAndReturnsToAutomatic)
{
    Scenario scenario("datetime");
    TestDriver& driver = scenario.driver;
    ASSERT_TRUE(driver.shows("datetime:now"));
    ASSERT_TRUE(driver.shows("datetime:autosync"));
    ASSERT_TRUE(driver.shows("datetime:twentyfour"));
    ASSERT_TRUE(driver.shows("datetime:timezone"));

    auto* autoSync = driver.find<Switch>("datetime:autosync");
    ASSERT_TRUE(autoSync);
    EXPECT_TRUE(autoSync->isChecked());
    // The row shows the current date and time beside its name.
    const std::vector<std::string> row = driver.texts("datetime:now");
    ASSERT_GE(row.size(), 2u);
    EXPECT_EQ(row.front(), "Date & time");
    EXPECT_FALSE(row[1].empty());

    // The row opens the dialog, which sets the clock and turns network time off.
    driver.click("datetime:now");
    ASSERT_TRUE(TestDriver::waitFor([&] { return scenario.driver.dialog() != nullptr; }));
    auto dialog = scenario.dialog();
    ASSERT_TRUE(dialog);
    EXPECT_TRUE(dialog->shows("datetime:preview"));
    replaceText(*dialog, "datetime:hour", "04");
    replaceText(*dialog, "datetime:minute", "05");
    replaceText(*dialog, "datetime:second", "06");
    dialog->click("datetime:set");
    dialog.reset();
    ASSERT_TRUE(TestDriver::waitFor([&] { return scenario.driver.dialog() == nullptr; }));
    EXPECT_EQ(ntpDisables.load(), 1);
    EXPECT_FALSE(ntp.load());
    EXPECT_EQ(timeCalls.load(), 1);
    EXPECT_FALSE(timeRelative.load());
    EXPECT_TRUE(timeInteractive.load());
    EXPECT_GT(timeUsec.load(), 0);

    // The page reflects the real state: automatic sync is off, in manual mode.
    ASSERT_TRUE(TestDriver::waitFor([&] { return !autoSync->isChecked(); }));
    driver.layout();
    EXPECT_TRUE(driver.shows("datetime:now"));
    EXPECT_TRUE(driver.shows("datetime:manual"));
    EXPECT_TRUE(driver.showsText("Automatic sync is off. The clock is set manually."));

    // Switching back to automatic turns network time on.
    EXPECT_TRUE(driver.click("datetime:autosync"));
    ASSERT_TRUE(TestDriver::waitFor([&] { return ntp.load() && ntpEnables.load() == 1; }));
    EXPECT_TRUE(autoSync->isChecked());
    ASSERT_TRUE(TestDriver::waitFor([&] { return !driver.shows("datetime:manual"); }));
    driver.layout();
    EXPECT_FALSE(driver.shows("datetime:manual"));
}
