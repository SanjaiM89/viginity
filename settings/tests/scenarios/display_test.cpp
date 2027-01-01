// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/timer.h"
#include "viginity/display/display_types.h"
#include "ui/application.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/test_input.h"
#include "ui/window.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"
#include "window/page.h"
#include "window/settingswindow.h"

using namespace viginity;
using namespace viginity::base;
using namespace viginity::display;
using namespace viginity::ui;
using namespace settings;
using namespace std::chrono_literals;

namespace {

bool waitFor(const std::function<bool()>& condition, std::chrono::milliseconds timeout = 5s)
{
    EventLoop& loop = Application::instance()->loop();
    if (condition())
        return true;
    Timer poll(&loop);
    poll.onTimeout = [&] {
        if (condition())
            loop.quit();
    };
    Timer limit(&loop);
    limit.setSingleShot(true);
    limit.onTimeout = [&loop] { loop.quit(); };
    poll.start(5ms);
    limit.start(timeout);
    loop.run();
    return condition();
}

View* findView(View* view, const std::string& name)
{
    if (!view)
        return nullptr;
    if (view->name() == name)
        return view;
    for (const auto& child : view->children()) {
        if (View* found = findView(child.get(), name))
            return found;
    }
    return nullptr;
}

bool isShown(View* view)
{
    if (!view)
        return false;
    for (; view; view = view->parent()) {
        if (!view->isVisible())
            return false;
    }
    return true;
}

std::string texts(View* view)
{
    std::string result;
    if (auto* label = dynamic_cast<Label*>(view); label && isShown(label))
        result += label->text() + "|";
    for (const auto& child : view->children())
        result += texts(child.get());
    return result;
}

// A DRM card node that exists, for the brightness row's connector name.
std::string cardDevice()
{
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/dri", error)) {
        if (entry.path().filename().string().starts_with("card"))
            return entry.path().string();
    }
    return {};
}

// One display the fake compositor reports. Sizes are native pixels; the
// logical size the service reports follows from the scale and rotation.
struct FakeDisplay
{
    std::string id;
    std::string model;
    bool internal = false;
    int width = 1920;
    int height = 1080;
    int scale120 = 120;
    int recommendedScale120 = 120;
    int x = 0;
    int y = 0;
    int rotation = 0;
    bool primary = false;
    bool enabled = true;
};

std::vector<FakeDisplay> singleDisplay()
{
    return {{.id = "eDP-1",
             .internal = true,
             .width = 2160,
             .height = 1440,
             .scale120 = 180,
             .recommendedScale120 = 180,
             .primary = true}};
}

std::vector<FakeDisplay> twoDisplays()
{
    return {{.id = "eDP-1",
             .internal = true,
             .width = 2160,
             .height = 1440,
             .scale120 = 180,
             .recommendedScale120 = 180,
             .primary = true},
            {.id = "HDMI-1",
             .model = "Dell U2419H",
             .width = 1920,
             .height = 1080,
             .scale120 = 120,
             .recommendedScale120 = 120,
             .x = 1440}};
}

using Request = std::tuple<std::string, bool, RequestedMode, uint32_t, uint32_t>;

// The compositor's display service, the night light and brightness of
// viginity-services, on a thread of their own: the page reads brightness
// with blocking calls.
class FakeServices
{
public:
    explicit FakeServices(std::vector<FakeDisplay> displays = singleDisplay())
        : m_displays(std::move(displays))
    {
        std::promise<void> ready;
        m_thread = std::thread([this, &ready] { run(ready); });
        ready.get_future().get();
    }

    ~FakeServices()
    {
        m_handle.post([this] { m_loop->quit(); });
        m_thread.join();
    }

    // False when another connection owns a name: the page would talk to that
    // service instead.
    bool owned() const { return m_owned; }
    std::vector<std::vector<Request>> requests() const { return locked(m_requests); }
    std::vector<bool> previews() const { return locked(m_previews); }
    std::vector<std::string> confirmed() const { return locked(m_confirmed); }
    std::vector<std::vector<Placement>> placements() const { return locked(m_placements); }
    int32_t schedule() const { return locked(m_schedule); }
    std::vector<std::string> brightnessDisplays() const { return locked(m_brightnessDisplays); }

    // The next configuration the compositor refuses and reverts, with the
    // message it reports.
    void failNextOperation(std::string message)
    {
        std::lock_guard lock(m_mutex);
        m_failures.push_back(std::move(message));
    }

    // A display came or went: a new topology generation, reported as a
    // state change.
    void changeTopology()
    {
        {
            std::lock_guard lock(m_mutex);
            ++m_generation;
        }
        m_handle.post([this] { m_emitState(); });
    }

private:
    template<typename T>
    T locked(const T& value) const
    {
        std::lock_guard lock(m_mutex);
        return value;
    }

    uint64_t generation() const { return locked(m_generation); }

    void run(std::promise<void>& ready)
    {
        EventLoop loop;
        m_loop = &loop;
        m_handle = loop.handle();
        std::unique_ptr<dbus::Connection> bus = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);
        std::unique_ptr<dbus::Connection> services = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);

        const auto makeLogical = [](const FakeDisplay& spec, int width, int height, uint32_t scale120,
                                    uint32_t rotation, bool primary) {
            LogicalDisplay logical;
            logical.id = spec.id;
            logical.destinations = {spec.id};
            logical.x = spec.x;
            logical.y = spec.y;
            logical.scale120 = scale120;
            logical.rotation = rotation;
            logical.primary = primary;
            const int scaledWidth = (width * 120 + int(scale120) - 1) / int(scale120);
            const int scaledHeight = (height * 120 + int(scale120) - 1) / int(scale120);
            if (rotation % 2 != 0) {
                logical.width = scaledHeight;
                logical.height = scaledWidth;
            } else {
                logical.width = scaledWidth;
                logical.height = scaledHeight;
            }
            return logical;
        };

        std::vector<PhysicalDisplay> physical;
        std::vector<LogicalDisplay> logicals;
        for (const FakeDisplay& spec : m_displays) {
            PhysicalDisplay panel;
            panel.sessionId = spec.id;
            panel.connectorName = spec.id;
            panel.model = spec.model;
            panel.devicePath = spec.internal ? cardDevice() : std::string();
            panel.connectionType = spec.internal ? 1 : 2;
            panel.capabilities = ColorTransformCapability;
            panel.recommendedScale120 = spec.recommendedScale120;
            std::vector<std::pair<int, int>> sizes;
            if (spec.internal && spec.width == 2160 && spec.height == 1440)
                sizes = {{2160, 1440}, {1920, 1280}, {1080, 720}};
            else
                sizes = {{spec.width, spec.height},
                         {std::max(640, spec.width / 2), std::max(360, spec.height / 2)}};
            for (const auto& [width, height] : sizes) {
                Mode mode;
                mode.width = width;
                mode.height = height;
                mode.refreshMilliHz = 60000;
                mode.preferred = width == spec.width && height == spec.height;
                mode.current = mode.preferred;
                panel.modes.push_back(mode);
            }
            physical.push_back(panel);
            if (spec.enabled)
                logicals.push_back(makeLogical(spec, spec.width, spec.height, spec.scale120, 0, spec.primary));
        }
        uint64_t revision = 1;
        std::string previewToken;
        std::vector<Placement> currentPlacements;

        // Applies a configuration the way the compositor would: every request
        // becomes a logical display, and placements put it beside its parent.
        const auto apply = [&, this](const std::vector<Request>& requests, const std::string& primaryId,
                                     const std::vector<Placement>& placements) {
            for (const auto& [id, enabled, mode, scale120, rotation] : requests) {
                for (PhysicalDisplay& panel : physical) {
                    if (panel.sessionId != id)
                        continue;
                    bool found = false;
                    for (Mode& candidate : panel.modes) {
                        candidate.current = candidate.width == mode.width && candidate.height == mode.height
                                && candidate.refreshMilliHz == mode.refreshMilliHz;
                        found |= candidate.current;
                    }
                    if (!found) {
                        Mode candidate;
                        candidate.width = mode.width;
                        candidate.height = mode.height;
                        candidate.refreshMilliHz = mode.refreshMilliHz;
                        candidate.current = true;
                        panel.modes.push_back(candidate);
                    }
                }
                (void)enabled;
            }

            std::map<std::string, LogicalDisplay> previous;
            for (const LogicalDisplay& logical : logicals)
                previous[logical.id] = logical;

            std::vector<LogicalDisplay> next;
            for (const auto& [id, enabled, mode, scale120, rotation] : requests) {
                if (!enabled)
                    continue;
                const auto spec = std::find_if(m_displays.begin(), m_displays.end(),
                                               [&](const FakeDisplay& display) { return display.id == id; });
                if (spec == m_displays.end())
                    continue;
                const auto old = previous.find(id);
                if (old != previous.end()) {
                    LogicalDisplay logical = old->second;
                    logical.scale120 = scale120;
                    logical.rotation = rotation;
                    const int width = (mode.width * 120 + int(scale120) - 1) / int(scale120);
                    const int height = (mode.height * 120 + int(scale120) - 1) / int(scale120);
                    if (rotation % 2 != 0) {
                        logical.width = height;
                        logical.height = width;
                    } else {
                        logical.width = width;
                        logical.height = height;
                    }
                    logical.primary = !primaryId.empty() ? id == primaryId : spec->primary;
                    next.push_back(logical);
                } else {
                    next.push_back(makeLogical(*spec, mode.width, mode.height, scale120, rotation,
                                               !primaryId.empty() ? id == primaryId : spec->primary));
                }
            }

            if (!placements.empty()) {
                std::map<std::string, LogicalDisplay*> byId;
                for (LogicalDisplay& logical : next)
                    byId[logical.id] = &logical;
                std::set<std::string> placed;
                for (LogicalDisplay& logical : next) {
                    if (logical.primary) {
                        logical.x = 0;
                        logical.y = 0;
                        placed.insert(logical.id);
                    }
                }
                bool progress = true;
                while (progress) {
                    progress = false;
                    for (const Placement& placement : placements) {
                        if (placed.contains(placement.displayId))
                            continue;
                        const auto child = byId.find(placement.displayId);
                        const auto parent = byId.find(placement.parentId);
                        if (child == byId.end() || parent == byId.end() || !placed.contains(placement.parentId))
                            continue;
                        LogicalDisplay& display = *child->second;
                        const LogicalDisplay& beside = *parent->second;
                        switch (placement.edge) {
                        case 0:
                            display.x = beside.x + placement.offset;
                            display.y = beside.y - display.height;
                            break;
                        case 1:
                            display.x = beside.x + beside.width;
                            display.y = beside.y + placement.offset;
                            break;
                        case 2:
                            display.x = beside.x + placement.offset;
                            display.y = beside.y + beside.height;
                            break;
                        case 3:
                            display.x = beside.x - display.width;
                            display.y = beside.y + placement.offset;
                            break;
                        default:
                            break;
                        }
                        placed.insert(placement.displayId);
                        progress = true;
                    }
                }
            }
            logicals = std::move(next);
            currentPlacements = placements;
        };

        dbus::Object display(bus.get(), "/org/viginity/DisplayConfig1", "org.viginity.DisplayConfig1");
        display.addMethod("GetState", [&] {
            return std::make_tuple(std::string("test"), std::string("seat0"), generation(), revision,
                                   physical, logicals, currentPlacements, previewToken,
                                   uint64_t(previewToken.empty() ? 0 : 1));
        });
        m_emitState = [&] { display.emitSignal("StateChanged", generation(), revision); };
        const auto configure = [&](bool preview) {
            return [&, preview](const std::string&, uint64_t, uint64_t,
                                const std::vector<Request>& displays, const std::string& primary,
                                const std::vector<Placement>& placements, const MirrorGroups&) {
                std::string token;
                std::string failure;
                {
                    std::lock_guard lock(m_mutex);
                    m_requests.push_back(displays);
                    m_previews.push_back(preview);
                    m_placements.push_back(placements);
                    token = "token-" + std::to_string(m_requests.size());
                    if (!m_failures.empty()) {
                        failure = std::move(m_failures.front());
                        m_failures.erase(m_failures.begin());
                    }
                }
                if (!failure.empty()) {
                    // The compositor keeps the configuration that worked and
                    // reports why the request was reverted.
                    display.emitSignal("OperationFinished", token, false, false, uint32_t(1), failure,
                                       std::vector<std::string>(), generation(), revision);
                    display.emitSignal("StateChanged", generation(), revision);
                    return token;
                }
                if (preview)
                    previewToken = token;
                ++revision;
                apply(displays, primary, placements);
                display.emitSignal("OperationFinished", token, true, false, uint32_t(0), std::string(),
                                   std::vector<std::string>(), generation(), revision);
                display.emitSignal("StateChanged", generation(), revision);
                return token;
            };
        };
        display.addMethod("SetConfiguration", configure(false));
        display.addMethod("ApplyConfiguration", configure(true));
        display.addMethod("ConfirmConfiguration", [&](const std::string& token) {
            {
                std::lock_guard lock(m_mutex);
                m_confirmed.push_back(token);
            }
            previewToken.clear();
            display.emitSignal("StateChanged", generation(), revision);
        });
        display.addMethod("RevertConfiguration", [&](const std::string&) {
            previewToken.clear();
            display.emitSignal("StateChanged", generation(), revision);
        });
        display.addSignal("StateChanged", "tt");
        display.addSignal("OperationFinished", "sbbusastt");
        display.addSignal("PreviewChanged", "sttt");
        display.publish();
        m_owned = bus->requestName("org.viginity.DisplayConfig");

        bool enabled = false;
        dbus::Object nightLight(services.get(), "/org/viginity/Services/NightLight", "org.viginity.Services.NightLight");
        nightLight.addProperty("enabled", [&] { return enabled; });
        nightLight.addProperty("temperature", [] { return 0.5; });
        nightLight.addProperty("schedule", [this] { return locked(m_schedule); });
        nightLight.addProperty("customStart", [] { return int32_t(18 * 60); });
        nightLight.addProperty("customEnd", [] { return int32_t(6 * 60); });
        nightLight.addProperty("available", [] { return true; });
        nightLight.addProperty("sunset", [] { return int32_t(18 * 60 + 30); });
        nightLight.addProperty("sunrise", [] { return int32_t(6 * 60 + 15); });
        nightLight.addMethod("setEnabled", [&](bool value) {
            enabled = value;
            nightLight.emitSignal("enabledChanged", value);
        });
        nightLight.addMethod("setSchedule", [&](int32_t value) {
            {
                std::lock_guard lock(m_mutex);
                m_schedule = value;
            }
            nightLight.emitSignal("scheduleChanged", value);
        });
        for (const char* name : {"enabledChanged", "availableChanged"})
            nightLight.addSignal(name, "b");
        for (const char* name :
             {"scheduleChanged", "customStartChanged", "customEndChanged", "sunsetChanged", "sunriseChanged"})
            nightLight.addSignal(name, "i");
        nightLight.addSignal("temperatureChanged", "d");
        nightLight.publish();

        for (const PhysicalDisplay& panel : physical) {
            if (panel.connectionType == 1 && !panel.devicePath.empty()) {
                m_brightnessDisplays = {std::filesystem::path(panel.devicePath).filename().string() + "-"
                                        + panel.connectorName};
                break;
            }
        }
        dbus::Object brightness(services.get(), "/org/viginity/Services/Brightness", "org.viginity.Services.Brightness");
        brightness.addMethod("displays", [this] { return locked(m_brightnessDisplays); });
        brightness.addMethod("displayBrightness", [](const std::string&) { return int32_t(70); });
        brightness.addMethod("setDisplayBrightness", [](const std::string&, int32_t) {});
        brightness.addSignal("displaysChanged", "");
        brightness.addSignal("displayBrightnessChanged", "si");
        brightness.publish();
        m_owned = services->requestName("org.viginity.Services") && m_owned;

        ready.set_value();
        loop.run();
    }

    std::vector<FakeDisplay> m_displays;
    std::thread m_thread;
    EventLoop* m_loop = nullptr;
    LoopHandle m_handle;
    bool m_owned = false;
    mutable std::mutex m_mutex;
    std::vector<std::vector<Request>> m_requests;
    std::vector<bool> m_previews;
    std::vector<std::string> m_confirmed;
    std::vector<std::vector<Placement>> m_placements;
    std::vector<std::string> m_failures;
    uint64_t m_generation = 1;
    std::function<void()> m_emitState;
    int32_t m_schedule = 0;
    std::vector<std::string> m_brightnessDisplays;
};

// The dialog that reports a mode the connection could not carry, if open.
Window* noticeWindow()
{
    for (Window* window : Application::instance()->windows()) {
        if (findView(window->contentView(), "display:noticeText"))
            return window;
    }
    return nullptr;
}

struct DisplayPageTest : testing::Test
{
    virtual std::vector<FakeDisplay> displaySetup() { return singleDisplay(); }

    void SetUp() override
    {
        services = std::make_unique<FakeServices>(displaySetup());
        ASSERT_TRUE(services->owned());
        settingsWindow = std::make_unique<SettingsWindow>();
        settingsWindow->window().setScale(1.5);
        settingsWindow->window().resize({900, 820});
        settingsWindow->reveal();
        settingsWindow->switchToPage("display");
        settingsWindow->window().grab();
        ASSERT_TRUE(waitFor([this] { return isShown(view("display:name")); }));
        // The page's column is measured once the window has laid out.
        settingsWindow->window().grab();
        ASSERT_TRUE(waitFor([this] {
            View* canvas = view("display:canvas");
            return canvas && canvas->geometry().width > 0;
        }));
    }

    void TearDown() override
    {
        settingsWindow.reset();
        services.reset();
    }

    View* view(const std::string& name) { return findView(settingsWindow->currentPage(), name); }
    RowComboBox* combo(const std::string& name) { return dynamic_cast<RowComboBox*>(view(name)); }

    std::unique_ptr<FakeServices> services;
    std::unique_ptr<SettingsWindow> settingsWindow;
};

struct MultiDisplayTest : DisplayPageTest
{
    std::vector<FakeDisplay> displaySetup() override { return twoDisplays(); }
};

struct DisabledDisplayTest : DisplayPageTest
{
    std::vector<FakeDisplay> displaySetup() override
    {
        std::vector<FakeDisplay> displays = twoDisplays();
        displays[1].enabled = false;
        return displays;
    }
};

} // namespace

TEST_F(DisplayPageTest, NamesTheOnlyScreen)
{
    EXPECT_EQ(texts(view("display:name")), "Built-in Display|");
    EXPECT_TRUE(isShown(view("display:arrangement")));
    EXPECT_TRUE(isShown(view("display:canvas")));
    EXPECT_FALSE(isShown(view("display:options")));
    EXPECT_FALSE(isShown(view("display:arrangementHint")));
    EXPECT_FALSE(isShown(view("display:error")));
    EXPECT_EQ(combo("display:resolution")->currentText(), "2160 × 1440 (Recommended)");
    EXPECT_EQ(combo("display:resolution")->count(), 3);
    EXPECT_EQ(combo("display:refresh")->currentText(), "60.00 Hz");
    EXPECT_EQ(combo("display:scale")->currentText(), "150% (Recommended)");
    EXPECT_EQ(combo("display:rotation")->currentText(), "Normal");
    EXPECT_EQ(isShown(view("display:brightness")), !services->brightnessDisplays().empty());
}

TEST_F(DisplayPageTest, ScaleAppliesAtOnce)
{
    RowComboBox* scale = combo("display:scale");
    ASSERT_TRUE(scale && scale->onActivated);
    // 125%.
    scale->onActivated(1);
    ASSERT_TRUE(waitFor([this] { return services->requests().size() == 1; }));
    EXPECT_FALSE(services->previews().front());
    EXPECT_EQ(std::get<3>(services->requests().front().front()), 150u);
    ASSERT_TRUE(waitFor([this] { return combo("display:scale")->currentText() == "125%"; }));
}

TEST_F(DisplayPageTest, ResolutionWaitsForConfirmation)
{
    const size_t windows = Application::instance()->windows().size();
    RowComboBox* resolution = combo("display:resolution");
    ASSERT_TRUE(resolution && resolution->onActivated);
    resolution->onActivated(1);
    ASSERT_TRUE(waitFor([this] { return services->requests().size() == 1; }));
    EXPECT_TRUE(services->previews().front());
    EXPECT_EQ(std::get<2>(services->requests().front().front()).width, 1920);
    // The confirmation opens over the window; Return keeps the mode.
    ASSERT_TRUE(waitFor([windows] { return Application::instance()->windows().size() == windows + 1; }));
    Window* dialog = Application::instance()->windows().back();
    TestInput::setKeyboardFocus(*dialog, true);
    TestInput::typeKey(*dialog, key::Return);
    ASSERT_TRUE(waitFor([this] { return services->confirmed().size() == 1; }));
    EXPECT_EQ(services->confirmed().front(), "token-1");
    ASSERT_TRUE(waitFor([windows] { return Application::instance()->windows().size() == windows; }));
    EXPECT_EQ(combo("display:resolution")->currentText(), "1920 × 1280");
}

TEST_F(DisplayPageTest, InitialLoadShowsNoModeNotice)
{
    EXPECT_EQ(noticeWindow(), nullptr);
    EXPECT_FALSE(isShown(view("display:error")));
}

TEST_F(DisplayPageTest, SuccessfulApplyShowsNoModeNotice)
{
    RowComboBox* scale = combo("display:scale");
    ASSERT_TRUE(scale && scale->onActivated);
    // 125%.
    scale->onActivated(1);
    ASSERT_TRUE(waitFor([this] {
        return services->requests().size() == 1 && view("display:scale")->isEnabled();
    }));
    EXPECT_EQ(noticeWindow(), nullptr);
    EXPECT_FALSE(isShown(view("display:error")));
}

TEST_F(DisplayPageTest, TopologyChangeKeepsTheInlineErrorOnly)
{
    services->changeTopology();
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:error")); }));
    EXPECT_NE(texts(view("display:error")).find("Displays changed"), std::string::npos);
    EXPECT_EQ(noticeWindow(), nullptr);
}

TEST_F(DisplayPageTest, FailedModeChangeShowsTheCompositorsMessage)
{
    const std::string message = "1920x1080@100 Hz is not supported by this display connection "
                                "(the hub/adapter cannot carry the link bandwidth). "
                                "Reverted to 1920x1080@60 Hz.";
    services->failNextOperation(message);

    const size_t windows = Application::instance()->windows().size();
    RowComboBox* resolution = combo("display:resolution");
    ASSERT_TRUE(resolution && resolution->onActivated);
    // 1920 × 1280 is previewed; the compositor refuses it and reverts.
    resolution->onActivated(1);

    ASSERT_TRUE(waitFor([this] { return noticeWindow() != nullptr; }));
    // The failed preview asks for no confirmation; only the notice is open.
    EXPECT_EQ(Application::instance()->windows().size(), windows + 1);
    Window* dialog = noticeWindow();
    ASSERT_TRUE(dialog);
    dialog->grab();
    const std::string shown = texts(dialog->contentView());
    EXPECT_NE(shown.find("Display mode not supported"), std::string::npos) << shown;
    EXPECT_NE(shown.find(message), std::string::npos) << shown;
    EXPECT_NE(shown.find("OK"), std::string::npos) << shown;
    auto* text = dynamic_cast<Label*>(findView(dialog->contentView(), "display:noticeText"));
    ASSERT_TRUE(text);
    EXPECT_EQ(text->text(), message);
    EXPECT_TRUE(text->lineCount() > 1);
    // The page shows the configuration the compositor reverted to.
    ASSERT_TRUE(waitFor([this] {
        return combo("display:resolution")->currentText() == "2160 × 1440 (Recommended)";
    }));

    // OK dismisses the notice.
    auto* ok = dynamic_cast<DialogButton*>(findView(dialog->contentView(), "display:noticeOk"));
    ASSERT_TRUE(ok);
    const PointF okCentre = ok->mapToWindow({ok->geometry().width / 2, ok->geometry().height / 2});
    TestInput::click(*dialog, okCentre);
    ASSERT_TRUE(waitFor([windows] { return Application::instance()->windows().size() == windows; }));
    EXPECT_EQ(noticeWindow(), nullptr);

    // A later failure shows it again, with that operation's message.
    const std::string second = "1920x1080@120 Hz is not supported by this display connection. "
                               "Reverted to 1920x1080@60 Hz.";
    services->failNextOperation(second);
    RowComboBox* scale = combo("display:scale");
    ASSERT_TRUE(scale && scale->onActivated);
    scale->onActivated(1);
    ASSERT_TRUE(waitFor([this] { return noticeWindow() != nullptr; }));
    dialog = noticeWindow();
    dialog->grab();
    EXPECT_NE(texts(dialog->contentView()).find(second), std::string::npos);
}

TEST_F(DisplayPageTest, NightLightScheduleRows)
{
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:nightlight")); }));
    EXPECT_FALSE(isShown(view("display:sunset")));
    EXPECT_FALSE(isShown(view("display:from")));
    RowComboBox* schedule = combo("display:schedule");
    ASSERT_TRUE(schedule && schedule->onActivated);
    schedule->onActivated(1);
    ASSERT_TRUE(waitFor([this] { return services->schedule() == 1 && isShown(view("display:sunset")); }));
    // Sunset 18:30 in the session's short time format.
    EXPECT_NE(texts(view("display:sunset")).find("30"), std::string::npos);
    schedule->onActivated(2);
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:from")) && !isShown(view("display:sunset")); }));
}

TEST_F(MultiDisplayTest, SelectsADisplayFromItsTile)
{
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:tile:1")); }));
    EXPECT_EQ(texts(view("display:name")), "Built-in Display|");
    EXPECT_TRUE(isShown(view("display:options")));
    EXPECT_TRUE(isShown(view("display:arrangementHint")));

    View* tile = view("display:tile:1");
    const PointF centre = tile->mapToWindow({tile->geometry().width / 2, tile->geometry().height / 2});
    TestInput::click(settingsWindow->window(), centre);

    ASSERT_TRUE(waitFor([this] { return texts(view("display:name")) == "Dell U2419H|"; }));
    EXPECT_EQ(combo("display:scale")->currentText(), "100% (Recommended)");
}

TEST_F(MultiDisplayTest, DragsADisplayBelowAnother)
{
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:tile:1")); }));
    View* first = view("display:tile:0");
    View* second = view("display:tile:1");
    ASSERT_TRUE(first && second);

    const PointF firstTopLeft = first->mapToWindow({0, 0});
    const PointF secondTopLeft = second->mapToWindow({0, 0});
    const PointF start = second->mapToWindow({second->geometry().width / 2, second->geometry().height / 2});
    const PointF target = start + PointF{firstTopLeft.x - secondTopLeft.x,
                                         firstTopLeft.y + first->geometry().height - secondTopLeft.y};

    TestInput::press(settingsWindow->window(), start);
    TestInput::movePointer(settingsWindow->window(), start + PointF{0, 4});
    TestInput::movePointer(settingsWindow->window(), target);
    TestInput::release(settingsWindow->window(), target);

    ASSERT_TRUE(waitFor([this] { return !services->placements().empty(); }));
    const std::vector<std::vector<Placement>> placements = services->placements();
    bool found = false;
    for (const Placement& placement : placements.back()) {
        if (placement.displayId != "HDMI-1")
            continue;
        found = true;
        EXPECT_EQ(placement.edge, 2u);
        EXPECT_EQ(placement.offset, 0);
    }
    EXPECT_TRUE(found);

    ASSERT_TRUE(waitFor([this] {
        View* above = view("display:tile:0");
        View* below = view("display:tile:1");
        return above && below && below->mapToWindow({0, 0}).y > above->mapToWindow({0, 0}).y + 4;
    }));
}

TEST_F(DisabledDisplayTest, EnablesASecondaryFromItsTile)
{
    ASSERT_TRUE(waitFor([this] { return isShown(view("display:tile:1")); }));
    View* tile = view("display:tile:1");
    const PointF centre = tile->mapToWindow({tile->geometry().width / 2, tile->geometry().height / 2});
    TestInput::click(settingsWindow->window(), centre);
    ASSERT_TRUE(waitFor([this] { return texts(view("display:name")) == "Dell U2419H|"; }));

    auto* enabled = dynamic_cast<SwitchRow*>(view("display:enabled"));
    ASSERT_TRUE(enabled && enabled->onToggled);
    enabled->onToggled(true);

    ASSERT_TRUE(waitFor([this] { return !services->requests().empty(); }));
    const std::vector<std::vector<Request>> requests = services->requests();
    bool requested = false;
    for (const Request& request : requests.back()) {
        if (std::get<0>(request) == "HDMI-1")
            requested = std::get<1>(request);
    }
    EXPECT_TRUE(requested);

    // The compositor places the display somewhere in the picture; the page
    // shows the tile where it landed.
    ASSERT_TRUE(waitFor([this] {
        for (const std::vector<Placement>& group : services->placements()) {
            for (const Placement& placement : group) {
                if (placement.displayId == "HDMI-1")
                    return true;
            }
        }
        return false;
    }));
    // The tile leaves the disabled shelf for the picture.
    settingsWindow->window().grab();
    ASSERT_TRUE(waitFor([this] {
        View* display = view("display:tile:1");
        return display && display->geometry().y < 200;
    }));
}
