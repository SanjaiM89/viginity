// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// org.viginity.Desks, which Settings uses to manage the virtual desktops.

#include "base/dbus.h"
#include "compositor/compositor.h"
#include "core/main_loop.h"
#include "fake_renderer.h"
#include "input/seat.h"
#include "loop_test_util.h"
#include "scene/scene.h"
#include "session/desks_service.h"
#include "shm_test_util.h"
#include "wm/desks/desk.h"
#include "wm/desks/desks_controller.h"
#include "wm/window_manager.h"

#include <gtest/gtest.h>

#include <optional>

using namespace viginity;
namespace dbus = base::dbus;

namespace {

class DesksServiceTest : public testing::Test
{
protected:
    std::unique_ptr<dbus::Connection> client =
            dbus::Connection::open(dbus::Connection::Bus::Session, core::mainLoop());

    struct Desktop {
        scene::Scene scene;
        scene::Node *surfaces =
                scene.root()->addChild(std::make_unique<scene::Node>("surfaces"));
        compositor::Compositor compositor {surfaces};
        testsupport::FakeRenderer renderer;
        input::Seat seat {&compositor};
        wm::WindowManager manager {&compositor, &seat};

        ~Desktop() { seat.shutdown(); }
    };

    struct Pending {
        std::optional<dbus::Reply> reply;
        dbus::PendingCall call;
    };

    dbus::Proxy desksProxy()
    {
        return {client.get(), "org.viginity.Desks", "/org/viginity/Desks", "org.viginity.Desks"};
    }

    template<typename... Args>
    std::unique_ptr<Pending> invoke(dbus::Proxy &proxy, const std::string &method,
                                    const Args &...args)
    {
        auto pending = std::make_unique<Pending>();
        Pending *raw = pending.get();
        pending->call = proxy.callAsync(
                method, [raw](const dbus::Reply &reply) { raw->reply = reply; }, args...);
        return pending;
    }

    dbus::VariantMap properties()
    {
        dbus::Proxy proxy = desksProxy();
        std::optional<dbus::VariantMap> values;
        dbus::PendingCall call = proxy.getAllAsync([&values](const dbus::Reply &reply) {
            if (!reply.isError())
                values = reply.value<dbus::VariantMap>().value_or(dbus::VariantMap());
        });
        EXPECT_TRUE(waitFor([&] { return values.has_value(); }));
        return values.value_or(dbus::VariantMap());
    }

    int32_t intProperty(const std::string &name)
    {
        const dbus::VariantMap values = properties();
        const auto it = values.find(name);
        if (it == values.end())
            return -1000;
        if (const auto value = it->second.get<int32_t>())
            return *value;
        return -1000;
    }

    bool boolProperty(const std::string &name)
    {
        const dbus::VariantMap values = properties();
        const auto it = values.find(name);
        return it != values.end() && it->second.value<bool>(false);
    }

    std::vector<std::string> names()
    {
        const dbus::VariantMap values = properties();
        const auto it = values.find("Names");
        return it == values.end() ? std::vector<std::string>()
                                  : it->second.value<std::vector<std::string>>({});
    }

    int32_t intResult(const std::unique_ptr<Pending> &pending)
    {
        EXPECT_TRUE(waitFor([&] { return pending->reply.has_value(); }));
        int32_t value = -1000;
        if (pending->reply)
            EXPECT_TRUE(pending->reply->read(value));
        return value;
    }

    bool boolResult(const std::unique_ptr<Pending> &pending)
    {
        EXPECT_TRUE(waitFor([&] { return pending->reply.has_value(); }));
        bool value = false;
        if (pending->reply)
            EXPECT_TRUE(pending->reply->read(value));
        return value;
    }

    bool waitFor(const std::function<bool()> &done) { return test::runUntil(done); }
};

} // namespace

TEST_F(DesksServiceTest, DescribesTheOneDeskItStartsWith)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    const dbus::VariantMap values = properties();
    ASSERT_EQ(values.count("Count"), 1u);
    EXPECT_EQ(intProperty("Count"), 1);
    EXPECT_EQ(intProperty("Active"), 0);
    EXPECT_EQ(names(), std::vector<std::string> {"Desk 1"});
    EXPECT_TRUE(boolProperty("CanAdd"));
    EXPECT_FALSE(boolProperty("CanRemove"));
    EXPECT_FALSE(boolProperty("Busy"));
    EXPECT_EQ(intProperty("Max"), int32_t(wm::DesksController::kMaxDesks));
}

TEST_F(DesksServiceTest, AddsACustomNamedDeskAndTellsChanges)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    dbus::Proxy proxy = desksProxy();
    int changed = 0;
    dbus::Match signals =
            proxy.onSignal("Changed", [&changed](const dbus::Message &) { ++changed; });

    EXPECT_EQ(intResult(invoke(proxy, "addDesk")), 1);
    EXPECT_EQ(intProperty("Count"), 2);
    EXPECT_EQ(names(), (std::vector<std::string> {"Desk 1", "Desk 2"}));
    EXPECT_TRUE(boolProperty("CanAdd"));
    EXPECT_TRUE(boolProperty("CanRemove"));

    EXPECT_TRUE(boolResult(invoke(proxy, "setDeskName", int32_t(1), std::string("Work"))));
    EXPECT_EQ(names(), (std::vector<std::string> {"Desk 1", "Work"}));
    EXPECT_TRUE(waitFor([&] { return changed >= 2; }));
}

TEST_F(DesksServiceTest, MovesADeskAndTheNamesFollowTheOrder)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    dbus::Proxy proxy = desksProxy();
    ASSERT_EQ(intResult(invoke(proxy, "addDesk")), 1);
    ASSERT_TRUE(boolResult(invoke(proxy, "setDeskName", int32_t(1), std::string("Work"))));

    EXPECT_TRUE(boolResult(invoke(proxy, "moveDesk", int32_t(1), int32_t(0))));
    // The renamed desk keeps its name in its new place; the unnamed one takes
    // the default name of the place it now holds.
    EXPECT_EQ(names(), (std::vector<std::string> {"Work", "Desk 2"}));
    // The desk that was active moved with its desk.
    EXPECT_EQ(intProperty("Active"), 1);
}

TEST_F(DesksServiceTest, SwitchesToADeskAndReportsItActive)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    dbus::Proxy proxy = desksProxy();
    int changed = 0;
    dbus::Match signals =
            proxy.onSignal("Changed", [&changed](const dbus::Message &) { ++changed; });
    ASSERT_EQ(intResult(invoke(proxy, "addDesk")), 1);

    EXPECT_TRUE(boolResult(invoke(proxy, "activateDesk", int32_t(1))));
    EXPECT_EQ(intProperty("Active"), 1);
    EXPECT_FALSE(boolProperty("Busy"));
    // The change from the switch's launch and from its finish, at least.
    EXPECT_TRUE(waitFor([&] { return changed >= 2; }));
    // Switching to the desk already active is a no-op that succeeds.
    EXPECT_TRUE(boolResult(invoke(proxy, "activateDesk", int32_t(1))));
    EXPECT_FALSE(boolResult(invoke(proxy, "activateDesk", int32_t(5))));
}

TEST_F(DesksServiceTest, RemovesADeskButNeverTheLastOne)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    dbus::Proxy proxy = desksProxy();
    ASSERT_EQ(intResult(invoke(proxy, "addDesk")), 1);

    EXPECT_TRUE(boolResult(invoke(proxy, "removeDesk", int32_t(1))));
    EXPECT_EQ(intProperty("Count"), 1);
    EXPECT_EQ(names(), std::vector<std::string> {"Desk 1"});
    EXPECT_FALSE(boolProperty("CanRemove"));
    // The last desk stays.
    EXPECT_FALSE(boolResult(invoke(proxy, "removeDesk", int32_t(0))));
    EXPECT_FALSE(boolResult(invoke(proxy, "removeDesk", int32_t(-1))));
    EXPECT_EQ(intProperty("Count"), 1);
}

TEST_F(DesksServiceTest, StopsAtTheMaximum)
{
    ASSERT_TRUE(client);
    Desktop desktop;
    session::DesksService service(desktop.manager.desks());
    ASSERT_TRUE(service.registerService());

    dbus::Proxy proxy = desksProxy();
    for (int32_t i = 1; i < int32_t(wm::DesksController::kMaxDesks); ++i)
        ASSERT_EQ(intResult(invoke(proxy, "addDesk")), i);

    EXPECT_EQ(intProperty("Count"), int32_t(wm::DesksController::kMaxDesks));
    EXPECT_FALSE(boolProperty("CanAdd"));
    EXPECT_EQ(intResult(invoke(proxy, "addDesk")), -1);
    EXPECT_EQ(intProperty("Count"), int32_t(wm::DesksController::kMaxDesks));
}
