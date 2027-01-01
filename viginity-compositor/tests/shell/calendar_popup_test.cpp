// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <linux/input-event-codes.h>
#include <sys/stat.h>

#include <gtest/gtest.h>

#include "base/dbus.h"
#include "base/locale.h"
#include "compositor/compositor.h"
#include "compositor/surface.h"
#include "core/main_loop.h"
#include "fake_renderer.h"
#include "input/input_manager.h"
#include "input/seat.h"
#include "loop_test_util.h"
#include "scene/node.h"
#include "scene/scene.h"
#include "shell/menubar/bar_item.h"
#include "shell/menubar/calendar_popup.h"
#include "shell/menubar/menu_bar.h"
#include "shell/menubar/menu_bar_window.h"
#include "shell/menubar/status_icon.h"
#include "shell/shell.h"
#include "shell/shell_data.h"
#include "shell/shell_host.h"
#include "shell/shell_window.h"
#include "shell_test_util.h"
#include "temporary_directory.h"
#include "ui/bitmap.h"
#include "ui/embedded_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/round_image_button.h"
#include "ui/test_input.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "wm/window.h"
#include "wm/window_manager.h"

using namespace viginity;
using Panel = shell::MenuBarPanels::Panel;

namespace {

input::Timestamp at(int ms)
{
    return input::Timestamp(std::chrono::milliseconds(ms));
}

const base::Rect kOutput(0, 0, 1440, 960);

ui::View *findView(ui::View *root, const std::string &name)
{
    if (!root)
        return nullptr;
    if (root->name() == name)
        return root;
    for (const auto &child : root->children()) {
        if (ui::View *found = findView(child.get(), name))
            return found;
    }
    return nullptr;
}

ui::Label *findLabel(ui::View *root, const std::string &name)
{
    return dynamic_cast<ui::Label *>(findView(root, name));
}

class CalendarPopupTest : public testing::Test
{
protected:
    scene::Scene scene;
    scene::Node *surfaceContainer = scene.root()->addChild(std::make_unique<scene::Node>("surfaces"));
    compositor::Compositor compositor {surfaceContainer};
    testsupport::FakeRenderer renderer;
    input::Seat seat {&compositor};
    input::InputManager input {&seat};
    wm::WindowManager manager {&compositor, &seat};
    test::TemporaryDirectory directory;
    std::unique_ptr<shell::Shell> shell;
    shell::MenuBarWindow *bar = nullptr;
    shell::CalendarPopup *calendar = nullptr;
    int time = 1000;

    void SetUp() override
    {
        ui::Theme::setCurrent(ui::Theme::light());
        shell::setShellDataDirectoryForTesting(VIGINITY_SOURCE_DIR "/data/shell");
        directory.write("services.conf", "[Language]\nlanguage=en_US\n\n[Region]\nregion=US\n");
        scene.setSize(kOutput.size());
        manager.setOutputBounds(kOutput);
        input.setBounds(kOutput.size());
        input.setEventSink(&manager);
        shell::ShellEnvironment environment {&compositor, &manager, &seat};
        environment.servicesSettings = directory.filePath("services.conf");
        shell = std::make_unique<shell::Shell>(environment);
        auto apps = std::make_unique<test::FakeApplications>();
        apps->scan();
        shell->setApplications(std::move(apps));
        shell->setTaskWindows(std::make_unique<test::FakeTaskWindows>());
        directory.write("shell.conf", "");
        auto backend = std::make_unique<shell::MenuBar>(base::dbus::Connection::session(core::mainLoop()),
                                                        base::dbus::Connection::system(core::mainLoop()),
                                                        &shell->tasks(), directory.filePath("shell.conf"));
        bar = shell->addComponent(std::make_unique<shell::MenuBarWindow>(shell.get(), std::move(backend)));
        calendar = shell->addComponent(std::make_unique<shell::CalendarPopup>(shell.get(), &bar->menuBar()));
        bar->addPanels(calendar);
        ASSERT_TRUE(test::runUntil([&] { return !bar->menuBar().timeLocale().empty(); }));
        frame();
    }

    void TearDown() override
    {
        calendar->closePanels();
        test::runFor(std::chrono::milliseconds(10));
        calendar = nullptr;
        bar = nullptr;
        shell.reset();
        seat.shutdown();
        ui::Theme::setCurrent(ui::Theme::light());
    }

    void frame() { compositor.updateTextures(renderer); }

    void openCalendar()
    {
        bar->togglePanel(Panel::Calendar);
        frame();
        ASSERT_TRUE(calendar->isOpen(Panel::Calendar));
        ASSERT_NE(nullptr, calendar->window());
    }

    shell::ShellWindow *popupWindow() const
    {
        if (!calendar->window())
            return nullptr;
        return shell->host()->windowFor(static_cast<ui::EmbeddedWindow *>(calendar->window()));
    }

    ui::View *root() const { return calendar->window() ? calendar->window()->contentView() : nullptr; }

    void click(double x, double y)
    {
        input.onPointerMotionAbsolute(at(time += 20), {x, y});
        input.onPointerButton(at(time += 20), BTN_LEFT, true);
        input.onPointerButton(at(time += 20), BTN_LEFT, false);
        frame();
    }

    void clickView(const ui::View *view)
    {
        shell::ShellWindow *popup = popupWindow();
        ASSERT_NE(nullptr, popup);
        const ui::PointF origin = view->mapToWindow({0, 0});
        const base::Rect bounds = popup->drawnBounds();
        click(bounds.x() + origin.x + view->geometry().width / 2,
              bounds.y() + origin.y + view->geometry().height / 2);
    }
};

TEST_F(CalendarPopupTest, OpensUnderTheClockAndToggles)
{
    openCalendar();
    frame();
    shell::ShellWindow *popup = popupWindow();
    ASSERT_NE(nullptr, popup);
    // The clock ends at the screen's right edge, so the popup hangs from it
    // with the same margin from the edge.
    EXPECT_EQ(kOutput.width() - 340 - 6, popup->geometry().x());
    EXPECT_EQ(kOutput.width() - 6, popup->geometry().right());
    EXPECT_EQ(shell::MenuBarWindow::kHeight + 6, popup->geometry().y());
    EXPECT_EQ(340, popup->geometry().width());
    EXPECT_GT(popup->geometry().height(), 350);
    EXPECT_TRUE(bar->clock()->isChecked());

    bar->togglePanel(Panel::Calendar);
    EXPECT_FALSE(calendar->isOpen(Panel::Calendar));
    EXPECT_EQ(nullptr, calendar->window());
    EXPECT_FALSE(bar->clock()->isChecked());
}

TEST_F(CalendarPopupTest, ShowsTheDateAndTimeAndThisMonth)
{
    openCalendar();
    frame();
    ui::View *content = root();
    ASSERT_NE(nullptr, content);
    ui::Label *timeLabel = findLabel(content, "calendar-time");
    ui::Label *dateLabel = findLabel(content, "calendar-date");
    ui::Label *monthLabel = findLabel(content, "calendar-month");
    ASSERT_NE(nullptr, timeLabel);
    ASSERT_NE(nullptr, dateLabel);
    ASSERT_NE(nullptr, monthLabel);

    const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(std::time(nullptr));
    const base::Locale locale(bar->menuBar().timeLocale());
    EXPECT_EQ(locale.toString(now.time, base::Locale::FormatType::Short), timeLabel->text());
    EXPECT_EQ(locale.toString(now.date, base::Locale::FormatType::Long), dateLabel->text());
    EXPECT_EQ(locale.toString(base::CalendarDate {now.date.year, now.date.month, 1}, "MMMM yyyy"),
              monthLabel->text());

    // The week starts on the region's first day, and the grid is six weeks of days.
    const int firstDay = std::clamp(locale.firstDayOfWeek(), 1, 7);
    EXPECT_EQ(locale.standaloneDayName(firstDay, base::Locale::FormatType::Narrow),
              findLabel(content, "calendar-weekday-0")->text());
    const base::CalendarDate first {now.date.year, now.date.month, 1};
    const int offset = (first.dayOfWeek() - firstDay + 7) % 7;
    for (int i = 0; i < 42; ++i) {
        ui::Label *day = findLabel(content, "calendar-day-" + std::to_string(i));
        ASSERT_NE(nullptr, day);
        EXPECT_FALSE(day->text().empty());
    }
    const int todayIndex = offset + now.date.day - 1;
    EXPECT_EQ(locale.toString(now.date.day),
              findLabel(content, "calendar-day-" + std::to_string(todayIndex))->text());

    // Today's day sits on the accent disc.
    auto *embedded = static_cast<ui::EmbeddedWindow *>(calendar->window());
    const ui::EmbeddedWindow::Frame &rendered = embedded->render();
    ASSERT_NE(nullptr, rendered.pixels);
    ASSERT_EQ(340, rendered.width);
    const ui::Label *todayLabel = findLabel(content, "calendar-day-" + std::to_string(todayIndex));
    const ui::PointF centre = todayLabel->mapToWindow(
            {todayLabel->geometry().width / 2, todayLabel->geometry().height / 2});
    int accent = 0;
    for (double angle = 0; angle < 360; angle += 30) {
        const double rad = angle * 3.14159265358979 / 180;
        const int x = int(std::lround(centre.x + std::cos(rad) * 12));
        const int y = int(std::lround(centre.y + std::sin(rad) * 12));
        if (x < 0 || y < 0 || x >= rendered.width || y >= rendered.height)
            continue;
        const uint8_t *pixel = rendered.pixels + size_t(y) * rendered.stride + size_t(x) * 4;
        if (pixel[3] == 255 && pixel[0] == 0x1A && pixel[1] == 0x76 && pixel[2] == 0xFF)
            ++accent;
    }
    EXPECT_GT(accent, 4);

    if (const char *out = std::getenv("CALENDAR_RENDER_DIR"); out && *out) {
        const auto save = [&](const ui::EmbeddedWindow::Frame &frame, const std::string &name) {
            ASSERT_NE(nullptr, frame.pixels);
            const ui::Bitmap bitmap = ui::Bitmap::copyOf(frame.pixels, frame.width, frame.height, frame.stride,
                                                         ui::Bitmap::Format::Rgba8888Premultiplied);
            EXPECT_TRUE(bitmap.savePng(std::string(out) + "/" + name));
        };
        save(rendered, "calendar-popup-light.png");
        ui::Theme::setCurrent(ui::Theme::dark());
        frame();
        save(embedded->render(), "calendar-popup-dark.png");
        ui::Theme::setCurrent(ui::Theme::light());
    }
}

TEST_F(CalendarPopupTest, StepsThroughMonthsAndReturnsToToday)
{
    openCalendar();
    frame();
    ui::View *content = root();
    ui::Label *monthLabel = findLabel(content, "calendar-month");
    ui::RoundImageButton *previous = dynamic_cast<ui::RoundImageButton *>(findView(content, "calendar-prev"));
    ui::RoundImageButton *next = dynamic_cast<ui::RoundImageButton *>(findView(content, "calendar-next"));
    ui::View *today = findView(content, "calendar-today");
    ASSERT_NE(nullptr, monthLabel);
    ASSERT_NE(nullptr, previous);
    ASSERT_NE(nullptr, next);
    ASSERT_NE(nullptr, today);
    EXPECT_FALSE(today->isEnabled());
    const std::string current = monthLabel->text();

    clickView(previous);
    EXPECT_NE(current, monthLabel->text());
    EXPECT_TRUE(today->isEnabled());

    clickView(next);
    EXPECT_EQ(current, monthLabel->text());
    EXPECT_FALSE(today->isEnabled());

    clickView(next);
    const std::string forward = monthLabel->text();
    EXPECT_NE(current, forward);
    EXPECT_TRUE(today->isEnabled());

    clickView(today);
    EXPECT_EQ(current, monthLabel->text());
    EXPECT_FALSE(today->isEnabled());
}

TEST_F(CalendarPopupTest, DateAndTimeSettingsButtonOpensSettingsAndCloses)
{
    const std::string script = directory.filePath("viginity-settings");
    const std::string output = directory.filePath("settings-args.txt");
    {
        std::ofstream file(script);
        file << "#!/bin/sh\nprintf '%s\\n' \"$@\" > '" << output << "'\n";
    }
    ASSERT_EQ(0, chmod(script.c_str(), 0755));
    const char *oldPath = std::getenv("PATH");
    const std::string path = directory.path() + ":" + (oldPath ? oldPath : "");
    setenv("PATH", path.c_str(), 1);

    openCalendar();
    frame();
    ui::View *settings = findView(root(), "calendar-settings");
    ASSERT_NE(nullptr, settings);
    clickView(settings);
    test::runFor(std::chrono::milliseconds(20));
    frame();

    setenv("PATH", oldPath ? oldPath : "", 1);
    EXPECT_FALSE(calendar->isOpen(Panel::Calendar));
    ASSERT_TRUE(test::runUntil([&] {
        std::ifstream file(output);
        std::string line;
        std::vector<std::string> lines;
        while (std::getline(file, line))
            lines.push_back(line);
        return lines == std::vector<std::string> {"-m", "datetime"};
    }));
}

TEST_F(CalendarPopupTest, EscapeClosesThePopup)
{
    openCalendar();
    frame();
    ASSERT_NE(nullptr, calendar->window());
    ui::TestInput::typeKey(*calendar->window(), ui::key::Escape);
    test::runFor(std::chrono::milliseconds(20));
    EXPECT_FALSE(calendar->isOpen(Panel::Calendar));
}

TEST_F(CalendarPopupTest, PressingOutsideClosesThePopup)
{
    openCalendar();
    frame();
    ASSERT_TRUE(calendar->isOpen(Panel::Calendar));
    click(100, 500);
    test::runFor(std::chrono::milliseconds(20));
    frame();
    EXPECT_FALSE(calendar->isOpen(Panel::Calendar));
    EXPECT_FALSE(bar->clock()->isChecked());
}

} // namespace
