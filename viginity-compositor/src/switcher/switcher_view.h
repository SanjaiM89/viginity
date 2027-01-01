// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SWITCHER_SWITCHER_VIEW_H_
#define VIGINITY_SWITCHER_SWITCHER_VIEW_H_

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/geometry.h"
#include "base/timer.h"

#include "base/signal.h"
#include "switcher/application_info.h"
#include "ui/bitmap.h"
#include "wm/window_cycle_controller.h"

namespace viginity::render {
class Renderer;
class Texture;
} // namespace viginity::render

namespace viginity::toolkit {
class PanelTexture;
}

namespace viginity::ui {
class EmbeddedWindow;
}

namespace viginity::decoration {
class ShadowNode;
class Theme;
} // namespace viginity::decoration

namespace viginity::scene {
class Node;
}

namespace viginity::wm {
class Window;
class WindowManager;
} // namespace viginity::wm

namespace viginity::switcher {

class SwitcherContent;

// What a cell says about its window when its preview cannot tell: the
// application's icon, and the window's title.
struct SwitcherCard {
    // An icon theme name, or an absolute path.
    std::string icon;
    std::string title;
};

// The window switcher's list: a grid of window previews on a glass panel,
// centred on the output being switched on, each with its title under it. The
// selected cell carries a ring. Four cards to a row, as Windows' switcher has
// them, the rest wrapping to rows below; the panel holds five rows and the
// wheel scrolls through whatever does not fit. Drawn by the compositor
// itself, as the lock screen is: a toolkit view tree rendered into an image
// the panel node composites over the backdrop blur, with the previews drawn
// from the live window nodes as the overview draws them. Upstream:
// WindowCycleView.
class SwitcherView : public wm::WindowCycleView
{
public:
    // Logical pixels. A cell is one window: its preview, and its title under
    // it. Cells shrink together until the grid fits the output.
    static constexpr double kCellWidth = 240;
    static constexpr double kCellHeight = 176;
    // Four to a row, so a card keeps a window's shape; the rest go below.
    static constexpr int kColumns = 4;
    // How many rows the panel shows before the wheel scrolls the rest.
    static constexpr int kVisibleRows = 5;
    // Between the cells.
    static constexpr double kCellGap = 8;
    // Between a cell's edge and its preview, on every side.
    static constexpr double kPreviewInset = 8;
    // Where the title row sits, under the preview.
    static constexpr double kTitleHeight = 32;
    // The application's icon in it, and the gap after it.
    static constexpr double kTitleIconSize = 16;
    static constexpr double kTitleIconGap = 6;
    // Beside the grid.
    static constexpr double kPadding = 16;
    // Above and below the grid, alike, so the cards sit in the middle of the
    // panel as far from every edge.
    static constexpr double kVerticalPadding = 18;
    static constexpr double kScreenMargin = 40;
    static constexpr int kRadius = 36;
    // The cells' corners, and the selection ring just outside them.
    static constexpr double kCellRadius = 14;
    static constexpr double kPreviewRadius = 10;
    static constexpr double kSelectionOffset = 3;
    static constexpr double kSelectionWidth = 2;

    using BundleLookup = std::function<std::optional<ApplicationInfo>(uint64_t)>;

    SwitcherView(scene::Node *container, wm::WindowManager *manager,
                 const decoration::Theme *theme, BundleLookup bundleLookup = {});
    ~SwitcherView() override;

    // Builds the view tree ahead of the first switch, then renders the icon of every
    // window that maps, one at a time while idle.
    void preload();
    // preload() once `delay` has passed; the view going first cancels it.
    void preloadAfter(std::chrono::milliseconds delay);

    static constexpr int kWarmDelayMs = 200;

    void showWindowCycle(const std::vector<wm::Window *> &entries, int selected,
                         const std::string &output) override;
    void selectWindowCycleEntry(int index) override;
    void hideWindowCycle() override;
    bool windowCycleViewContains(const base::PointF &location) const override;
    int windowCycleEntryAt(const base::PointF &location) const override;

    ApplicationInfo applicationInfo(const wm::Window *window);
    ui::Bitmap renderImage();
    render::Texture *panelTexture(render::Renderer &renderer);
    void releaseRenderResources();
    base::Rect bounds() const { return m_bounds; }
    // The selected cell's bounds, in global logical coordinates; empty with
    // nothing selected.
    base::Rect selectionBounds() const;
    int selectionRadius() const { return base::roundToInt(kCellRadius); }
    const decoration::Theme *theme() const { return m_theme; }

    // The cell of entry `index`, and the preview inside it, in global logical
    // coordinates. Empty out of range or scrolled out of view.
    base::Rect cellBounds(int index) const;
    base::Rect previewBounds(int index) const;

    // Moves the grid by `rows` rows, as the wheel does, and answers whether it
    // moved. The selection stays where it is; only what the panel shows moves.
    bool scrollWindowCycleRows(int rows) override;

    // In the panel node's paint: the cards and the windows' previews under
    // the panel's image, and the selection's ring over them.
    void paintEntries(render::Renderer &renderer) const;
    void paintSelectionRing(render::Renderer &renderer) const;

private:
    void ensureWindow();
    void markDirty();
    // The cards for the windows currently listed, in list order.
    std::vector<SwitcherCard> buildCards();
    // Places the panel and its shadow from the layout just computed.
    void present();
    // Re-lays the panel out on the output that now makes sense while it is
    // shown: a display coming or going must not leave it centred on an
    // output that is no longer there.
    void relayout();
    // The logical bounds and scale of the output named `output`.
    std::pair<base::Rect, double> outputFor(const std::string &output) const;
    // Sizes the image and the views for `cards` centred on `area`.
    void layout(const std::vector<SwitcherCard> &cards, int selected, const base::Rect &area,
                double scale);
    // Scrolls so the row of `index` is on the panel.
    void ensureRowVisible(int index);
    // From one cell's left edge to the next.
    double cellPitch() const { return m_cellWidth + kCellGap; }
    // The same for the rows.
    double rowPitch() const { return m_cellHeight + kCellGap; }
    // The rows there are past the last one the panel shows.
    int maxScrollRow() const { return std::max(0, m_rows - m_visibleRows); }
    // The icon size cells have at full size, in device pixels: icons are made
    // once at it and scaled into shrunken cells.
    static int iconPixels(double scale);
    void followIconTheme();
    void warmNext();

    wm::WindowManager *m_manager;
    const decoration::Theme *m_theme;
    BundleLookup m_bundleLookup;
    ApplicationInfoCache m_applications;
    std::string m_iconTheme;
    std::deque<uint64_t> m_warmQueue;
    base::Timer m_warmTimer;
    base::Timer m_preloadTimer;
    std::unique_ptr<ui::EmbeddedWindow> m_window;
    std::unique_ptr<toolkit::PanelTexture> m_panelTexture;
    SwitcherContent *m_content = nullptr;
    decoration::ShadowNode *m_shadow = nullptr;
    scene::Node *m_panel = nullptr;
    // The windows the cells show, in list order.
    std::vector<wm::Window *> m_windows;
    base::Rect m_bounds;
    double m_rowX = 0;
    double m_rowY = 0;
    double m_cellWidth = kCellWidth;
    double m_cellHeight = kCellHeight;
    double m_previewInset = kPreviewInset;
    double m_titleHeight = kTitleHeight;
    int m_count = 0;
    // The grid's shape: the columns it gives the last, part-filled row too.
    int m_columns = kColumns;
    int m_rows = 1;
    int m_visibleRows = 1;
    // The first row on the panel; 0 until the wheel or a selection moves it.
    int m_scrollRow = 0;
    int m_selected = -1;
    bool m_shown = false;
    bool m_dirty = false;
    base::Subscription m_windowAdded;
    base::Subscription m_outputsChanged;
};

} // namespace viginity::switcher

#endif // VIGINITY_SWITCHER_SWITCHER_VIEW_H_
