// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: MIT

#include <gtest/gtest.h>

#include <string>

#include "base/file.h"
#include "ui/geometry.h"
#include "ui/image.h"
#include "ui/slider.h"
#include "ui/window.h"

#include "terminalsettings.h"

#include "scenario.h"

using namespace viginity;

static uint8_t alphaFor(double opacity)
{
    return ui::Color::rgb(0).withAlpha(opacity).a;
}

// The alpha of an empty part of the window's body, as the window paints it.
static uint8_t backgroundAlpha(ui::Window& window)
{
    const ui::Image image = window.grab();
    if (image.isNull())
        return 0;
    return image.pixel(image.width() / 2, image.height() * 2 / 3).a;
}

TEST(AppearanceTest, SettingsClampOpacityToTheFloor)
{
    viginity::base::file::TemporaryDirectory directory{"/tmp", "terminal-appearance"};
    ASSERT_TRUE(directory.isValid());
    const std::string path = directory.path() + "/terminal.conf";

    {
        TerminalSettings settings(path);
        EXPECT_DOUBLE_EQ(settings.opacity(), TerminalSettings::kDefaultOpacity);
        EXPECT_DOUBLE_EQ(settings.opacity(), 0.85);
    }

    ASSERT_TRUE(viginity::base::file::writeAtomically(path, "[General]\nopacity=0.1\nblur=false\n"));
    {
        TerminalSettings settings(path);
        EXPECT_DOUBLE_EQ(settings.opacity(), TerminalSettings::kMinimumOpacity);
        settings.setOpacity(0.2);
        EXPECT_DOUBLE_EQ(settings.opacity(), TerminalSettings::kMinimumOpacity);
        settings.setOpacity(1.4);
        EXPECT_DOUBLE_EQ(settings.opacity(), 1.0);
        settings.setOpacity(0.75);
        EXPECT_DOUBLE_EQ(settings.opacity(), 0.75);
    }

    TerminalSettings reloaded(path);
    EXPECT_DOUBLE_EQ(reloaded.opacity(), 0.75);
}

TEST(AppearanceTest, WindowBackgroundIsTintedAtTheClampedOpacity)
{
    Scenario scenario;
    scenario.settings().setOpacity(0.1);
    EXPECT_DOUBLE_EQ(scenario.settings().opacity(), TerminalSettings::kMinimumOpacity);

    ui::TestDriver& driver = scenario.open(scenario.shell());
    EXPECT_EQ(backgroundAlpha(driver.window()), alphaFor(TerminalSettings::kMinimumOpacity));
    EXPECT_GT(backgroundAlpha(driver.window()), 0);

    // Maximized and fullscreen keep the same tinted background.
    driver.window().setFullScreen(true);
    EXPECT_EQ(backgroundAlpha(driver.window()), alphaFor(TerminalSettings::kMinimumOpacity));
    driver.window().setMaximized(true);
    EXPECT_EQ(backgroundAlpha(driver.window()), alphaFor(TerminalSettings::kMinimumOpacity));
}

TEST(AppearanceTest, SettingsHaveNoBlurSwitchAndStopOpacityAtTheFloor)
{
    Scenario scenario;
    ui::TestDriver& driver = scenario.open(scenario.shell());
    driver.chooseMenuItem("Terminal", "Settings…");
    ui::TestDriver& settings = scenario.dialog(driver);
    ASSERT_NE(&settings.window(), &driver.window());
    ASSERT_NE(settings.find("settings:content"), nullptr);
    EXPECT_FALSE(settings.showsText("Window Blur"));

    ui::Slider* opacity = settings.find<ui::Slider>("settings:opacity");
    ASSERT_NE(opacity, nullptr);
    EXPECT_DOUBLE_EQ(opacity->value(), TerminalSettings::kDefaultOpacity);
    EXPECT_EQ(settings.text("settings:opacity-value"), "85%");

    ASSERT_TRUE(settings.dragSlider("settings:opacity", 0.5, 0.0));
    EXPECT_DOUBLE_EQ(scenario.settings().opacity(), TerminalSettings::kMinimumOpacity);
    EXPECT_DOUBLE_EQ(opacity->value(), TerminalSettings::kMinimumOpacity);
    EXPECT_EQ(settings.text("settings:opacity-value"), "60%");
    EXPECT_EQ(backgroundAlpha(driver.window()), alphaFor(TerminalSettings::kMinimumOpacity));
}
