// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include "compositor/compositor.h"
#include "compositor/surface.h"
#include "core/main_loop.h"
#include "fake_renderer.h"
#include "input/seat.h"
#include "loop_test_util.h"
#include "scene/node.h"
#include "scene/scene.h"
#include "shm_test_util.h"
#include "decoration/decoration_theme.h"
#include "decoration/shadow_node.h"
#include "display/display_manager.h"
#include "switcher/application_info.h"
#include "switcher/switcher_view.h"
#include "temporary_directory.h"
#include "wm/window.h"
#include "wm/window_manager.h"

using namespace viginity;

namespace {

struct Desktop {
    scene::Scene scene;
    scene::Node *surfaces =
            scene.root()->addChild(std::make_unique<scene::Node>("surfaces"));
    scene::Node *switcher =
            scene.root()->addChild(std::make_unique<scene::Node>("switcher"));
    compositor::Compositor compositor {surfaces};
    testsupport::FakeRenderer renderer;
    input::Seat seat {&compositor};
    wm::WindowManager manager {&compositor, &seat};
    std::vector<std::unique_ptr<compositor::Surface>> owned;
    std::shared_ptr<compositor::ShmPool> pool = testsupport::makePool(1 << 20);

    Desktop() { manager.setOutputBounds(base::Rect(0, 0, 1000, 800)); }
    ~Desktop() { seat.shutdown(); }

    wm::Window *open(const std::string &applicationId, const std::string &title)
    {
        owned.push_back(compositor.createSurface());
        auto *surface = owned.back().get();
        surface->attach(pool->createBuffer({200, 100}, 0, 800, render::PixelFormat::Bgrx8888,
                                           nullptr),
                        {});
        surface->commit();
        compositor.updateTextures(renderer);
        return manager.createWindow(surface, {.requestedSize = {200, 100},
                                              .title = title,
                                              .applicationId = applicationId});
    }
};

template <typename Image>
int alphaAt(const Image &image, const base::Point &point)
{
    return int(uint32_t(image.pixel(point.x(), point.y())) >> 24);
}

template <typename Image>
base::Size imageSize(const Image &image)
{
    return base::Size(image.width(), image.height());
}

} // namespace

TEST(SwitcherViewTest, FindsEntriesByIdAndWindowClassAndRemembersMisses)
{
    test::TemporaryDirectory applications;
    const auto writeEntry = [&](const char *name, const std::string &body) {
        ASSERT_TRUE(applications.write(name, "[Desktop Entry]\nType=Application\n" + body));
    };
    writeEntry("org.example.Editor.desktop", "Name=Editor\nIcon=editor-icon\n");
    writeEntry("viewer.desktop", "Name=Viewer\nIcon=viewer-icon\nStartupWMClass=ViewerWindow\n");

    switcher::ApplicationInfoCache cache({applications.path()});
    EXPECT_EQ(cache.lookup("org.example.Editor", "x").name, std::string("Editor"));
    EXPECT_EQ(cache.lookup("org.example.Editor", "x").icon, std::string("editor-icon"));
    EXPECT_EQ(cache.lookup("viewerwindow", "x").name, std::string("Viewer"));
    EXPECT_EQ(cache.lookup("paint", "x").name, std::string("paint"));
    EXPECT_EQ(cache.lookup("", "Untitled").name, std::string("Untitled"));

    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    writeEntry("paint.desktop", "Name=Paint\nIcon=paint-icon\n");
    cache.refresh();
    EXPECT_EQ(cache.lookup("paint", "x").name, std::string("Paint"));
}

TEST(SwitcherViewTest, BundleMetadataOverridesCachedMissForItsWindowOnly)
{
    Desktop desktop;
    auto *editor = desktop.open("org.example.Bundle", "Document");
    auto *other = desktop.open("org.example.Bundle", "Other");
    std::optional<switcher::ApplicationInfo> bundle;
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr, [&](uint64_t id) {
        return id == editor->id() ? bundle : std::nullopt;
    });
    EXPECT_EQ(view.applicationInfo(editor).name, "org.example.Bundle");
    bundle = switcher::ApplicationInfo {"Editor", "/Applications/Editor.app/Contents/Resources/Editor.icns"};
    EXPECT_EQ(view.applicationInfo(editor).name, bundle->name);
    EXPECT_EQ(view.applicationInfo(editor).icon, bundle->icon);
    EXPECT_EQ(view.applicationInfo(other).icon, switcher::kFallbackIcon);
}

TEST(SwitcherViewTest, DrawsARowCentredOnTheOutputAndFindsItsEntries)
{
    Desktop desktop;
    wm::Window *editor = desktop.open("no-such-editor", "Doc");
    wm::Window *viewer = desktop.open("", "Viewer");
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);

    view.showWindowCycle({editor, viewer}, 1, std::string());
    const base::Rect bounds = view.bounds();
    const double cellWidth = switcher::SwitcherView::kCellWidth;
    const double cellHeight = switcher::SwitcherView::kCellHeight;
    const double gap = switcher::SwitcherView::kCellGap;
    EXPECT_EQ(bounds.size(),
              base::Size(base::roundToInt(2 * cellWidth + gap
                                          + 2 * switcher::SwitcherView::kPadding),
                         base::roundToInt(cellHeight
                                          + 2 * switcher::SwitcherView::kVerticalPadding)));
    // Both extents are even, so whole-pixel centres compare as exact ones.
    EXPECT_EQ(bounds.center(), base::Rect(0, 0, 1000, 800).center());

    const auto image = view.renderImage();
    EXPECT_TRUE(!image.isNull());
    EXPECT_EQ(imageSize(image), bounds.size());

    // The list is a cell per window, each with its preview inside it.
    const base::Rect first = view.cellBounds(0);
    const base::Rect second = view.cellBounds(1);
    EXPECT_EQ(second, view.selectionBounds());
    EXPECT_TRUE(first.contains(view.previewBounds(0)));
    EXPECT_TRUE(second.contains(view.previewBounds(1)));
    // The title row is under the preview.
    EXPECT_TRUE(view.previewBounds(0).bottom() < first.bottom());
    EXPECT_FALSE(first.intersects(second));

    // Only the titles and the icons are drawn into the panel's image; the
    // previews are the windows' own nodes.
    bool titled = false;
    for (int y = 0; y < image.height() && !titled; ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (alphaAt(image, {x, y}) > 0) {
                titled = true;
                break;
            }
        }
    }
    EXPECT_TRUE(titled);

    const int pitch = base::roundToInt(cellWidth + gap);
    const base::PointF row = base::PointF(bounds.topLeft())
            + base::PointF(switcher::SwitcherView::kPadding,
                           switcher::SwitcherView::kVerticalPadding);
    EXPECT_EQ(view.windowCycleEntryAt(row + base::PointF(10, 10)), 0);
    EXPECT_EQ(view.windowCycleEntryAt(row + base::PointF(pitch + 10, 10)), 1);
    EXPECT_EQ(view.windowCycleEntryAt(row + base::PointF(10, cellHeight + 10)), -1);
    // The gap between two cells belongs to neither.
    EXPECT_EQ(view.windowCycleEntryAt(row + base::PointF(cellWidth + 4, 10)), -1);
    EXPECT_EQ(view.windowCycleEntryAt(base::PointF(bounds.topLeft()) - base::PointF(5, 5)), -1);
    EXPECT_TRUE(view.windowCycleViewContains(base::PointF(bounds.center())));

    view.selectWindowCycleEntry(0);
    EXPECT_EQ(view.selectionBounds(), view.cellBounds(0));

    view.hideWindowCycle();
    EXPECT_TRUE(!view.windowCycleViewContains(base::PointF(bounds.center())));
    EXPECT_TRUE(view.renderImage().isNull());
}

TEST(SwitcherViewTest, StartupPreloadPreservesTheLiveSwitcher)
{
    Desktop desktop;
    wm::Window *first = desktop.open("one", "");
    wm::Window *second = desktop.open("two", "");
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    view.showWindowCycle({first, second}, 1, std::string());
    const base::Rect selection = view.selectionBounds();
    ASSERT_FALSE(selection.isEmpty());

    view.preloadAfter(std::chrono::milliseconds(1));
    test::runFor(std::chrono::milliseconds(25));

    EXPECT_EQ(selection, view.selectionBounds());
    EXPECT_EQ(1, view.windowCycleEntryAt(base::PointF(selection.center())));
}

TEST(SwitcherViewTest, AListOfAnotherLengthGetsATextureOfItsSize)
{
    Desktop desktop;
    wm::Window *first = desktop.open("one", "");
    wm::Window *second = desktop.open("two", "");
    wm::Window *third = desktop.open("three", "");
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    const auto drawnSize = [&desktop] {
        desktop.renderer.calls.clear();
        desktop.switcher->render(desktop.renderer);
        for (const auto &call : desktop.renderer.calls) {
            if (call.kind == "texture")
                return call.texture->size();
        }
        return base::Size(-1, -1);
    };

    view.showWindowCycle({first}, 0, std::string());
    EXPECT_EQ(drawnSize(), imageSize(view.renderImage()));
    view.hideWindowCycle();
    view.showWindowCycle({first, second, third}, 1, std::string());
    EXPECT_EQ(drawnSize(), imageSize(view.renderImage()));
}

TEST(SwitcherViewTest, ThePanelCastsAShadow)
{
    Desktop desktop;
    wm::Window *window = desktop.open("one", "");
    decoration::Theme theme;
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, &theme);
    view.showWindowCycle({window}, 0, std::string());
    auto *shadow = dynamic_cast<decoration::ShadowNode *>(desktop.switcher->children().front());
    ASSERT_TRUE(shadow);
    EXPECT_TRUE(shadow->isVisible());
    EXPECT_TRUE(shadow->elevation() != wm::ShadowElevation::None);
    EXPECT_TRUE(shadow->absoluteGeometry().contains(view.bounds()));
    EXPECT_EQ(shadow->radius(), switcher::SwitcherView::kRadius);
}

TEST(SwitcherViewTest, LeavesNoNodesBehindInTheScene)
{
    Desktop desktop;
    wm::Window *window = desktop.open("one", "");
    decoration::Theme theme;
    {
        switcher::SwitcherView view(desktop.switcher, &desktop.manager, &theme);
        view.showWindowCycle({window}, 0, std::string());
        EXPECT_EQ(desktop.switcher->children().size(), 2u);
    }
    EXPECT_TRUE(desktop.switcher->children().empty());
    // The compositor releases the scene after the view is gone.
    desktop.scene.root()->releaseRenderResources();
}

TEST(SwitcherViewTest, ShrinksTheCellsToFitTheOutput)
{
    Desktop desktop;
    std::vector<wm::Window *> windows;
    for (int i = 0; i < 12; ++i)
        windows.push_back(desktop.open("app" + std::to_string(i), ""));
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    view.showWindowCycle(windows, 0, std::string());
    EXPECT_TRUE(view.bounds().width() <= 1000 - 2 * switcher::SwitcherView::kScreenMargin);
    EXPECT_TRUE(view.bounds().left() >= 0);
}

TEST(SwitcherViewTest, RelaysOutOnTheSurvivingOutputWhenItsOutputGoesAway)
{
    Desktop desktop;
    display::DisplayManager displays;
    const auto physical = [](const char *name, base::Size size) {
        display::DisplaySnapshot snapshot;
        snapshot.sessionId = display::DisplayId(name);
        snapshot.persistentKey = std::string("edid-") + name;
        snapshot.portKey = std::string("port-") + name;
        snapshot.connectorName = name;
        snapshot.devicePath = "/dev/dri/card0";
        snapshot.physicalSizeMm = {600, 340};
        snapshot.modes = {{size, 60000, 148500, size.width() + 100, size.height() + 50, 0, "mode",
                           true}};
        snapshot.currentMode = snapshot.modes.front();
        return snapshot;
    };
    const base::Rect primary(0, 0, 1000, 800);
    const base::Rect secondary(1000, 0, 800, 600);
    const auto logical = [](const char *name, const base::Rect &bounds, bool isPrimary) {
        return display::LogicalDisplay {display::DisplayId(name),
                                        {display::DisplayId(name)},
                                        std::string("Viginity-") + name,
                                        bounds,
                                        bounds,
                                        {},
                                        display::DisplayRotation::Normal,
                                        isPrimary};
    };
    ASSERT_TRUE(displays.installHardware(
            {"instance", "seat0", 1, {physical("a", primary.size()), physical("b", secondary.size())}}));
    ASSERT_TRUE(displays.installApplied(
            {"instance",
             1,
             1,
             {},
             {logical("a", primary, true), logical("b", secondary, false)},
             {{display::DisplayId("b"), display::DisplayId("a"), display::LayoutEdge::Right, 0}}}));
    desktop.manager.setDisplayManager(&displays);
    desktop.manager.setOutputBounds(primary.united(secondary));

    wm::Window *window = desktop.open("app", "Window");
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    view.showWindowCycle({window}, 0, "Viginity-b");
    ASSERT_TRUE(view.bounds().center().x() > primary.right());
    ASSERT_TRUE(view.bounds().intersects(secondary));

    // The secondary display goes away while the switcher is up.
    ASSERT_TRUE(displays.installApplied(
            {"instance", 1, 2, {}, {logical("a", primary, true)}, {}}));
    desktop.manager.setOutputBounds(primary);

    // The panel is centred on the surviving output again.
    EXPECT_EQ(view.bounds().center(), primary.center());
    EXPECT_TRUE(primary.contains(view.bounds()));
    EXPECT_EQ(0, view.windowCycleEntryAt(view.cellBounds(0).center()));
    EXPECT_EQ(view.cellBounds(0), view.selectionBounds());

    desktop.manager.setDisplayManager(nullptr);
}

TEST(SwitcherViewTest, FourCardsToARowAndTheRestBelow)
{
    Desktop desktop;
    std::vector<wm::Window *> windows;
    for (int i = 0; i < 6; ++i)
        windows.push_back(desktop.open("app" + std::to_string(i), "Window " + std::to_string(i)));
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    view.showWindowCycle(windows, 0, std::string());

    const base::Rect first = view.cellBounds(0);
    const base::Rect fourth = view.cellBounds(3);
    const base::Rect fifth = view.cellBounds(4);
    const base::Rect sixth = view.cellBounds(5);
    ASSERT_FALSE(first.isEmpty());
    ASSERT_FALSE(fifth.isEmpty());
    // Four to the row: the fifth goes under the first, the sixth under the
    // second.
    EXPECT_EQ(first.y(), fourth.y());
    EXPECT_LT(first.x(), fourth.x());
    EXPECT_EQ(first.x(), fifth.x());
    EXPECT_EQ(view.cellBounds(1).x(), sixth.x());
    EXPECT_GT(fifth.y(), first.y());
    EXPECT_FALSE(first.intersects(fifth));
    // The panel holds both rows.
    EXPECT_GT(view.bounds().height(), 2 * first.height());

    // The pointer finds a card by its place in the grid.
    EXPECT_EQ(0, view.windowCycleEntryAt(base::PointF(first.center())));
    EXPECT_EQ(3, view.windowCycleEntryAt(base::PointF(fourth.center())));
    EXPECT_EQ(4, view.windowCycleEntryAt(base::PointF(fifth.center())));
    EXPECT_EQ(5, view.windowCycleEntryAt(base::PointF(sixth.center())));
    // Nothing after the last card.
    const int pitch = base::roundToInt(switcher::SwitcherView::kCellWidth
                                       + switcher::SwitcherView::kCellGap);
    EXPECT_EQ(-1, view.windowCycleEntryAt(base::PointF(sixth.center()) + base::PointF(pitch, 0)));
}

TEST(SwitcherViewTest, TheWheelScrollsTheRowsThePanelCannotShow)
{
    Desktop desktop;
    std::vector<wm::Window *> windows;
    for (int i = 0; i < 24; ++i)
        windows.push_back(desktop.open("app" + std::to_string(i), "W" + std::to_string(i)));
    switcher::SwitcherView view(desktop.switcher, &desktop.manager, nullptr);
    view.showWindowCycle(windows, 0, std::string());

    // Four columns of six rows, of which the panel shows five.
    const base::Rect first = view.cellBounds(0);
    ASSERT_FALSE(first.isEmpty());
    EXPECT_TRUE(view.cellBounds(20).isEmpty());

    // A row down moves the grid up one: the second row takes the first's
    // place, and the last comes in.
    EXPECT_TRUE(view.scrollWindowCycleRows(1));
    EXPECT_TRUE(view.cellBounds(0).isEmpty());
    EXPECT_EQ(first.y(), view.cellBounds(4).y());
    EXPECT_EQ(first.x(), view.cellBounds(4).x());
    EXPECT_FALSE(view.cellBounds(23).isEmpty());
    EXPECT_EQ(4, view.windowCycleEntryAt(base::PointF(view.cellBounds(4).center())));
    // There is no further row to show.
    EXPECT_FALSE(view.scrollWindowCycleRows(1));
    EXPECT_FALSE(view.scrollWindowCycleRows(0));

    // Back up, and the first row returns.
    EXPECT_TRUE(view.scrollWindowCycleRows(-2));
    EXPECT_FALSE(view.cellBounds(0).isEmpty());
    EXPECT_TRUE(view.cellBounds(23).isEmpty());

    // A selection scrolled out of view brings its row in.
    view.selectWindowCycleEntry(23);
    EXPECT_FALSE(view.cellBounds(23).isEmpty());
    EXPECT_TRUE(view.cellBounds(0).isEmpty());
}
