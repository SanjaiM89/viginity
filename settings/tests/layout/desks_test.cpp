// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "pagetest.h"
#include "service_thread.h"
#include "ui/application.h"
#include "ui/dialog_window.h"
#include "ui/test_input.h"
#include "ui/text_field.h"
#include "ui/window.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/standardbutton.h"
#include "window/settingswindow.h"

using namespace viginity;
using namespace viginity::base;
using namespace viginity::ui;
using namespace settings;
using settings::testing::ServiceThread;
using settings::testing::findView;
using settings::testing::isHidden;
using settings::testing::waitFor;
using settings::testing::windowRect;

namespace {

PointF centre(View* view)
{
    const PointF origin = view->mapToWindow({0, 0});
    return {origin.x + view->geometry().width / 2, origin.y + view->geometry().height / 2};
}

// The compositor's org.viginity.Desks as a stand-in: the desks outlive a
// restart of the service, as the compositor keeps them in a file.
struct FakeDesks
{
    std::mutex mutex;
    std::vector<std::string> names = {"Desk 1", "Work"};
    int active = 0;
    int maximum = 8;
    bool busy = false;
    // On the service thread only.
    dbus::Object* object = nullptr;
};

std::string defaultName(size_t index)
{
    return "Desk " + std::to_string(index + 1);
}

std::shared_ptr<void> serve(dbus::Connection& bus, FakeDesks& fake)
{
    auto object = std::make_shared<dbus::Object>(&bus, "/org/viginity/Desks", "org.viginity.Desks");
    dbus::Object* raw = object.get();
    object->addProperty("Count", [&fake] {
        std::lock_guard guard(fake.mutex);
        return int32_t(fake.names.size());
    });
    object->addProperty("Active", [&fake] {
        std::lock_guard guard(fake.mutex);
        return int32_t(fake.active);
    });
    object->addProperty("Names", [&fake] {
        std::lock_guard guard(fake.mutex);
        return fake.names;
    });
    object->addProperty("CanAdd", [&fake] {
        std::lock_guard guard(fake.mutex);
        return int(fake.names.size()) < fake.maximum;
    });
    object->addProperty("CanRemove", [&fake] {
        std::lock_guard guard(fake.mutex);
        return fake.names.size() > 1;
    });
    object->addProperty("Busy", [&fake] {
        std::lock_guard guard(fake.mutex);
        return fake.busy;
    });
    object->addProperty("Max", [&fake] {
        std::lock_guard guard(fake.mutex);
        return int32_t(fake.maximum);
    });
    object->addMethod("addDesk", [&fake, raw] {
        std::lock_guard guard(fake.mutex);
        if (fake.busy || int(fake.names.size()) >= fake.maximum)
            return int32_t(-1);
        fake.names.push_back(defaultName(fake.names.size()));
        const int32_t index = int32_t(fake.names.size()) - 1;
        raw->emitSignal("Changed");
        return index;
    });
    object->addMethod("removeDesk", [&fake, raw](int32_t index) {
        std::lock_guard guard(fake.mutex);
        if (fake.busy || fake.names.size() <= 1 || index < 0 || index >= int32_t(fake.names.size()))
            return false;
        fake.names.erase(fake.names.begin() + index);
        if (fake.active == index)
            fake.active = index > 0 ? index - 1 : 0;
        else if (fake.active > index)
            --fake.active;
        raw->emitSignal("Changed");
        return true;
    });
    object->addMethod("activateDesk", [&fake, raw](int32_t index) {
        std::lock_guard guard(fake.mutex);
        if (fake.busy || index < 0 || index >= int32_t(fake.names.size()))
            return false;
        fake.active = index;
        raw->emitSignal("Changed");
        return true;
    });
    object->addMethod("setDeskName", [&fake, raw](int32_t index, const std::string& name) {
        std::lock_guard guard(fake.mutex);
        if (index < 0 || index >= int32_t(fake.names.size()))
            return false;
        fake.names[size_t(index)] = name;
        raw->emitSignal("Changed");
        return true;
    });
    object->addMethod("moveDesk", [&fake, raw](int32_t from, int32_t to) {
        std::lock_guard guard(fake.mutex);
        if (fake.busy || from < 0 || from >= int32_t(fake.names.size()) || to < 0
            || to >= int32_t(fake.names.size()))
            return false;
        if (from == to)
            return true;
        const std::string name = fake.names[size_t(from)];
        fake.names.erase(fake.names.begin() + from);
        fake.names.insert(fake.names.begin() + to, name);
        if (fake.active == from)
            fake.active = to;
        else if (from < fake.active && to >= fake.active)
            --fake.active;
        else if (from > fake.active && to <= fake.active)
            ++fake.active;
        raw->emitSignal("Changed");
        return true;
    });
    object->addSignal("Changed", "");
    object->publish();
    fake.object = raw;
    return object;
}

struct DesksTest : ::testing::Test
{
    void SetUp() override
    {
        if (!settings::testing::hasSessionBus())
            GTEST_SKIP() << "no session bus";
        service.emplace("org.viginity.Desks", [this](dbus::Connection& bus) { return serve(bus, fake); });
    }

    void TearDown() override
    {
        if (!service)
            return;
        const bool wasStarted = started;
        service.reset();
        if (wasStarted)
            settings::testing::waitForNameGone("org.viginity.Desks");
    }

    bool start()
    {
        started = service->start();
        return started;
    }

    FakeDesks fake;
    std::optional<ServiceThread> service;
    bool started = false;
};

} // namespace

TEST_F(DesksTest, ListsTheDesksAndMarksTheActiveOne)
{
    ASSERT_TRUE(start());
    PageFixture page("desks");
    Window& window = page.window->window();

    const RectF card = windowRect(window, "desks:card");
    const RectF add = windowRect(window, "desks:add");
    EXPECT_EQ(card.x, 254);
    EXPECT_EQ(card.width, 622);
    EXPECT_EQ(card.height, 2 * 44);
    // The button follows the card, below it.
    EXPECT_GT(add.y, card.y + card.height);
    EXPECT_FALSE(isHidden(window, "desks:add"));
    EXPECT_TRUE(isHidden(window, "desks:unavailable"));

    auto* first = findView<ListRow>(window.contentView(), "desks:row0");
    auto* second = findView<ListRow>(window.contentView(), "desks:row1");
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(first->text(), "Desk 1");
    EXPECT_EQ(second->text(), "Work");
    // The active desk has the check; the other has none.
    EXPECT_FALSE(isHidden(window, "desks:check0"));
    EXPECT_TRUE(isHidden(window, "desks:check1"));
}

TEST_F(DesksTest, ClickingADeskSwitchesToIt)
{
    ASSERT_TRUE(start());
    PageFixture page("desks");
    Window& window = page.window->window();

    auto* second = findView<ListRow>(window.contentView(), "desks:row1");
    ASSERT_NE(second, nullptr);
    TestInput::click(window, centre(second));

    ASSERT_TRUE(waitFor([&] {
        std::lock_guard guard(fake.mutex);
        return fake.active == 1;
    }));
    window.grab();
    EXPECT_TRUE(isHidden(window, "desks:check0"));
    EXPECT_FALSE(isHidden(window, "desks:check1"));
}

TEST_F(DesksTest, RenamingADeskSendsTheNewName)
{
    ASSERT_TRUE(start());
    PageFixture page("desks");
    Window& window = page.window->window();

    auto* rename = findView<IconButton>(window.contentView(), "desks:rename1");
    ASSERT_NE(rename, nullptr);
    TestInput::click(window, centre(rename));

    Window* dialog = nullptr;
    ASSERT_TRUE(waitFor([&] {
        for (Window* candidate : Application::instance()->windows()) {
            if (findView(candidate->contentView(), "desks:renameField")) {
                dialog = candidate;
                return true;
            }
        }
        return false;
    }));
    dialog->grab();
    auto* field = findView<TextField>(dialog->contentView(), "desks:renameField");
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(field->text(), "Work");
    field->setText("Projects");
    dialog->grab();

    auto* confirm = findView<DialogButton>(dialog->contentView(), "desks:renameConfirm");
    ASSERT_NE(confirm, nullptr);
    TestInput::click(*dialog, centre(confirm));

    ASSERT_TRUE(waitFor([&] {
        std::lock_guard guard(fake.mutex);
        return fake.names[1] == "Projects";
    }));
    window.grab();
    auto* second = findView<ListRow>(window.contentView(), "desks:row1");
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->text(), "Projects");
}

TEST_F(DesksTest, AddsAndReordersDesks)
{
    ASSERT_TRUE(start());
    PageFixture page("desks");
    Window& window = page.window->window();

    auto* add = findView<StandardButton>(window.contentView(), "desks:add");
    ASSERT_NE(add, nullptr);
    TestInput::click(window, centre(add));
    ASSERT_TRUE(waitFor([&] {
        std::lock_guard guard(fake.mutex);
        return fake.names.size() == 3;
    }));
    window.grab();
    auto* third = findView<ListRow>(window.contentView(), "desks:row2");
    ASSERT_NE(third, nullptr);
    EXPECT_EQ(third->text(), "Desk 3");

    auto* up = findView<IconButton>(window.contentView(), "desks:up2");
    ASSERT_NE(up, nullptr);
    TestInput::click(window, centre(up));
    ASSERT_TRUE(waitFor([&] {
        std::lock_guard guard(fake.mutex);
        return fake.names.size() == 3 && fake.names[1] == "Desk 3";
    }));
    window.grab();
    auto* second = findView<ListRow>(window.contentView(), "desks:row1");
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(second->text(), "Desk 3");
}

TEST_F(DesksTest, HidesRemoveWithOneDesk)
{
    {
        std::lock_guard guard(fake.mutex);
        fake.names = {"Desk 1"};
        fake.active = 0;
    }
    ASSERT_TRUE(start());
    PageFixture page("desks");
    Window& window = page.window->window();

    EXPECT_TRUE(isHidden(window, "desks:remove0"));
    EXPECT_TRUE(isHidden(window, "desks:up0"));
    EXPECT_TRUE(isHidden(window, "desks:down0"));
    EXPECT_FALSE(isHidden(window, "desks:add"));
}

TEST(Desks, SaysWhenTheServiceIsNotThere)
{
    if (!settings::testing::hasSessionBus())
        GTEST_SKIP() << "no session bus";
    PageFixture page("desks");
    Window& window = page.window->window();

    EXPECT_FALSE(isHidden(window, "desks:unavailable"));
    EXPECT_TRUE(isHidden(window, "desks:section"));
}
