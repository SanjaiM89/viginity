// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "switcher/switcher_view.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "base/settings.h"
#include "core/logging.h"
#include "core/main_loop.h"
#include "core/preferences.h"
#include "decoration/decoration_theme.h"
#include "decoration/shadow.h"
#include "decoration/shadow_node.h"
#include "display/display_manager.h"
#include "render/glass.h"
#include "render/renderer.h"
#include "scene/node.h"
#include "scene/window_animation.h"
#include "scene/window_visual_node.h"
#include "toolkit/compositor_colors.h"
#include "toolkit/toolkit_host.h"
#include "ui/embedded_window.h"
#include "ui/icon_image.h"
#include "ui/label.h"
#include "ui/theme.h"
#include "wm/window.h"
#include "wm/window_manager.h"

namespace viginity::switcher {

namespace {

void setApplicationIconTheme(const std::string &name)
{
    ui::Theme theme = ui::Theme::current();
    theme.iconTheme = name;
    ui::Theme::setCurrent(theme);
}

void preloadApplicationIcon(const std::string &name, int pixels)
{
    if (!ui::IconImage::preload(name, pixels))
        ui::IconImage::preload(kFallbackIcon, pixels);
}

// Frosted enough that a busy wallpaper under the cards and their titles calms
// to soft patches, and tinted enough to stand off a flat colour of any shade;
// the rim still bends what is behind it.
render::GlassParams panelGlass(bool darkMode)
{
    render::GlassParams glass;
    glass.enabled = true;
    // The glass blur kernel is 30 device pixels wide; a larger sigma truncates.
    glass.blurSigma = 8.0f;
    glass.displacement = 18.0f;
    glass.chroma = 0.02f;
    glass.tintRed = darkMode ? 0.14f : 1.0f;
    glass.tintGreen = darkMode ? 0.14f : 1.0f;
    glass.tintBlue = darkMode ? 0.16f : 1.0f;
    glass.tintAlpha = darkMode ? 0.62f : 0.58f;
    return glass;
}

// The plate a preview stands on, so a window that paints nothing in a corner,
// or one that has not painted yet, still reads as a card.
render::Color cardPlate(bool darkMode)
{
    return darkMode ? render::Color {1, 1, 1, 0.06f} : render::Color {0, 0, 0, 0.05f};
}

// The ring around the selected cell: white reads over any window's preview, as
// the overview's ring does.
constexpr render::Color kSelectionColor {1, 1, 1, 0.85f};

// The logical step whose multiples land on whole device pixels at `scale`.
int pixelStep(double scale)
{
    const int numerator = base::roundToInt(scale * 120);
    return numerator > 0 ? 120 / std::gcd(numerator, 120) : 1;
}

int snapDown(double value, int step)
{
    return int(std::floor(value / step)) * step;
}

int snapUp(double value, int step)
{
    return int(std::ceil(value / step)) * step;
}

class PanelNode final : public scene::Node
{
public:
    explicit PanelNode(SwitcherView *view)
        : Node("switcher-panel")
        , m_view(view)
    {
    }

    Content content() const override { return Content::Translucent; }

    // The outline is at most one physical pixel wide, so one logical pixel covers it.
    base::Rect absolutePaintBounds() const override
    {
        return absoluteGeometry().adjusted(-1, -1, 1, 1);
    }

    void releaseRenderResources() override { m_view->releaseRenderResources(); }

protected:
    void paint(render::Renderer &renderer, const base::Rect &bounds) const override
    {
        render::Texture *texture = m_view->panelTexture(renderer);
        if (!texture)
            return;
        const decoration::Theme *theme = m_view->theme();
        const bool darkMode = theme && theme->darkMode();
        renderer.drawBackgroundBlur(bounds, SwitcherView::kRadius, bounds, panelGlass(darkMode));
        // The cards and the windows' own previews, from their live nodes.
        m_view->paintEntries(renderer);
        m_view->paintSelectionRing(renderer);
        renderer.drawTextureMapped(texture, bounds, 1.0f, base::AffineTransform());
        if (!theme)
            return;
        const decoration::WindowVisualStyle style = theme->visualStyle();
        scene::WindowVisualState state;
        state.shape = {base::RectF(bounds), double(SwitcherView::kRadius)};
        state.drawOutline = true;
        state.outlineWidthPx = style.outlineWidthPx;
        state.outlineColor = style.activeOutline;
        state.highlightColor = style.highlight;
        scene::paintWindowOutline(renderer, state.shape, state);
    }

private:
    SwitcherView *m_view;
};

} // namespace

class ApplicationIcon final : public ui::IconImage
{
public:
    ApplicationIcon() { setFallbackName(kFallbackIcon); }

    void setIcon(const std::string &name, int pixels)
    {
        setName(name);
        setPixels(pixels);
    }
};

// The grid of windows being switched through, most recently used first: each
// cell's title under its preview, with the application's icon before it. The
// compositor draws the glass, the cards, the previews and the selection's
// ring; this is only the text and the icons on them.
class SwitcherContent final : public ui::View
{
public:
    void setCards(const std::vector<SwitcherCard> &cards, int iconPixels)
    {
        // A count, not the list: switching between as many windows again keeps
        // every cell and only changes what it shows.
        while (m_cards.size() > cards.size()) {
            takeChild(m_cards.back().title);
            takeChild(m_cards.back().icon);
            m_cards.pop_back();
        }
        while (m_cards.size() < cards.size()) {
            Card card;
            card.icon = addChild<ApplicationIcon>();
            card.title = addChild<ui::Label>();
            card.title->setFontSize(11);
            card.title->setWeight(600);
            card.title->setElide(ui::Label::Elide::Right);
            m_cards.push_back(card);
        }
        for (size_t i = 0; i < cards.size(); ++i) {
            m_cards[i].icon->setIcon(cards[i].icon, iconPixels);
            m_cards[i].title->setText(cards[i].title);
        }
        updateColors();
        requestLayout();
    }

    void setMetrics(double rowX, double rowY, double cellWidth, double cellHeight, double inset,
                    double titleHeight, int columns, int scrollRow)
    {
        m_rowX = rowX;
        m_rowY = rowY;
        m_cellWidth = cellWidth;
        m_cellHeight = cellHeight;
        m_inset = inset;
        m_titleHeight = titleHeight;
        m_columns = std::max(1, columns);
        m_scrollRow = scrollRow;
        requestLayout();
    }

    void setDarkMode(bool dark)
    {
        if (m_dark == dark)
            return;
        m_dark = dark;
        updateColors();
    }

protected:
    void layout() override
    {
        // Shrinks with the cells; never more than the title row leaves room for.
        const double iconSize =
                std::min(SwitcherView::kTitleIconSize, std::max(0.0, m_titleHeight - 8));
        for (size_t i = 0; i < m_cards.size(); ++i) {
            Card &card = m_cards[i];
            // Rows past the panel's last are laid out too; the image clips
            // them, and scrolling brings them in without laying out again.
            const int column = int(i % size_t(m_columns));
            const int rowIndex = int(i / size_t(m_columns)) - m_scrollRow;
            const double x = m_rowX + double(column) * (m_cellWidth + SwitcherView::kCellGap);
            const double y = m_rowY + double(rowIndex) * (m_cellHeight + SwitcherView::kCellGap);
            const base::RectF row(x + m_inset, y + m_cellHeight - m_inset - m_titleHeight,
                                  std::max(0.0, m_cellWidth - 2 * m_inset), m_titleHeight);
            const ui::SizeF hint = card.title->sizeHint();
            const double available =
                    std::max(0.0, row.width() - iconSize - SwitcherView::kTitleIconGap);
            const double labelWidth = std::min(hint.width, available);
            const bool labelled = labelWidth > 8;
            // The icon and the title, together, in the middle of the cell.
            const double total = labelled ? iconSize + SwitcherView::kTitleIconGap + labelWidth
                                          : iconSize;
            const double startX = row.x() + std::max(0.0, (row.width() - total) / 2);
            card.icon->setGeometry(
                    {startX, row.y() + (row.height() - iconSize) / 2, iconSize, iconSize});
            card.icon->setVisible(iconSize > 0);
            card.title->setGeometry({startX + iconSize + SwitcherView::kTitleIconGap,
                                     row.y() + (row.height() - hint.height) / 2, labelWidth,
                                     hint.height});
            card.title->setVisible(labelled);
        }
    }

private:
    struct Card {
        ApplicationIcon *icon = nullptr;
        ui::Label *title = nullptr;
    };

    void updateColors()
    {
        const auto color =
                ui::ColorProvider::forMode(m_dark).get(toolkit::CompositorColor::SwitcherName);
        for (Card &card : m_cards)
            card.title->setColor(color);
        requestLayout();
    }

    std::vector<Card> m_cards;
    bool m_dark = false;
    double m_rowX = 0;
    double m_rowY = 0;
    double m_cellWidth = SwitcherView::kCellWidth;
    double m_cellHeight = SwitcherView::kCellHeight;
    double m_inset = SwitcherView::kPreviewInset;
    double m_titleHeight = SwitcherView::kTitleHeight;
    int m_columns = SwitcherView::kColumns;
    int m_scrollRow = 0;
};

SwitcherView::SwitcherView(scene::Node *container, wm::WindowManager *manager,
                           const decoration::Theme *theme, BundleLookup bundleLookup)
    : m_manager(manager)
    , m_theme(theme)
    , m_bundleLookup(std::move(bundleLookup))
    , m_warmTimer(core::mainLoop())
    , m_preloadTimer(core::mainLoop())
{
    if (m_theme) {
        m_shadow = static_cast<decoration::ShadowNode *>(
                container->addChild(std::make_unique<decoration::ShadowNode>(m_theme)));
        m_shadow->setVisible(false);
    }
    m_panel = container->addChild(std::make_unique<PanelNode>(this));
    m_panel->setVisible(false);

    m_warmTimer.setSingleShot(true);
    m_warmTimer.onTimeout = [this] { warmNext(); };
    m_preloadTimer.setSingleShot(true);
    m_preloadTimer.onTimeout = [this] { preload(); };
    m_outputsChanged = m_manager->outputsChanged.connect([this] {
        if (m_shown)
            relayout();
    });
}

void SwitcherView::preloadAfter(std::chrono::milliseconds delay)
{
    m_preloadTimer.start(delay);
}

SwitcherView::~SwitcherView()
{
    // The panel node calls back into this view; the scene outlives it.
    m_panel->parent()->removeChild(m_panel);
    if (m_shadow)
        m_shadow->parent()->removeChild(m_shadow);
    m_panelTexture.reset();
    toolkit::destroyWindow(m_window);
}

void SwitcherView::ensureWindow()
{
    if (m_window)
        return;
    toolkit::application();
    m_window = std::make_unique<ui::EmbeddedWindow>();
    auto content = std::make_unique<SwitcherContent>();
    m_content = content.get();
    m_window->setContentView(std::move(content));
    m_window->onRenderRequested = [this] { markDirty(); };
    m_panelTexture = std::make_unique<toolkit::PanelTexture>(m_window.get());
}

void SwitcherView::markDirty()
{
    m_dirty = true;
    if (m_shown)
        m_panel->notifyChanged();
}

void SwitcherView::preload()
{
    ensureWindow();
    // Drawing a title and an icon once loads the fonts and the icon theme, which
    // cost far more than the views on the first switch.
    if (!m_shown) {
        const auto [area, scale] = outputFor({});
        layout({{kFallbackIcon, "Aa"}}, 0, area, scale);
        m_panelTexture->renderImage();
    }

    for (wm::Window *window : m_manager->windows())
        m_warmQueue.push_back(window->id());
    m_windowAdded = m_manager->windowAdded.connect([this](wm::Window *window) {
        m_warmQueue.push_back(window->id());
        if (!m_warmTimer.isActive())
            m_warmTimer.start(std::chrono::milliseconds(kWarmDelayMs));
    });
    if (!m_warmQueue.empty())
        m_warmTimer.start(std::chrono::nanoseconds(0));
}

int SwitcherView::iconPixels(double scale)
{
    return base::roundToInt(kTitleIconSize * scale);
}

void SwitcherView::followIconTheme()
{
    const base::Settings settings(preferencesFile("services"));
    const std::string theme = settings.stringValue("Appearance/IconTheme", "Viginity");
    if (theme == m_iconTheme)
        return;
    m_iconTheme = theme;
    setApplicationIconTheme(theme);
}

void SwitcherView::warmNext()
{
    if (m_warmQueue.empty())
        return;
    const uint64_t id = m_warmQueue.front();
    m_warmQueue.pop_front();
    wm::Window *window = m_manager->windowById(id);
    if (window && !window->skipTaskbar()) {
        m_applications.refresh();
        const ApplicationInfo info = applicationInfo(window);
        preloadApplicationIcon(info.icon, iconPixels(outputFor({}).second));
    }
    // One window per turn of the event loop, so no frame waits for many.
    if (!m_warmQueue.empty())
        m_warmTimer.start(std::chrono::nanoseconds(0));
}

ApplicationInfo SwitcherView::applicationInfo(const wm::Window *window)
{
    const auto bundle = m_bundleLookup ? m_bundleLookup(window->id()) : std::nullopt;
    ApplicationInfo info = bundle ? *bundle : m_applications.lookup(window->applicationId(), window->title());
    if (info.icon.empty())
        info.icon = kFallbackIcon;
    if (info.icon == kFallbackIcon && !window->iconFile().empty())
        info.icon = window->iconFile();
    return info;
}

std::pair<base::Rect, double> SwitcherView::outputFor(const std::string &output) const
{
    const base::Rect area = m_manager->outputForNewWindow();
    if (const display::DisplayManager *displays = m_manager->displayManager();
        displays && displays->applied()) {
        for (const auto &logical : displays->applied()->logicalDisplays) {
            if (logical.waylandName == output || (output.empty() && logical.bounds == area))
                return {logical.bounds, logical.scale.value()};
        }
    }
    return {area, 1};
}

std::vector<SwitcherCard> SwitcherView::buildCards()
{
    m_applications.refresh();
    std::vector<SwitcherCard> cards;
    cards.reserve(m_windows.size());
    for (wm::Window *window : m_windows) {
        const ApplicationInfo info = applicationInfo(window);
        // The window's own title first: it says which window this is, where an
        // application's name would say the same for every window it has.
        std::string title = window->title();
        if (title.empty())
            title = info.name;
        cards.push_back({info.icon, std::move(title)});
    }
    return cards;
}

void SwitcherView::present()
{
    m_panel->setGeometry(m_bounds);
    m_panel->setVisible(true);
    if (m_shadow) {
        // Its corner has to be the glass's, or the shadow's tighter one shows past it.
        static_assert(kRadius <= decoration::ShadowGeometry::kMaxRadius);
        m_shadow->update(m_bounds, wm::ShadowElevation::Active, decoration::Corners(), kRadius);
        m_shadow->setVisible(true);
    }
    m_panel->notifyChanged();
}

void SwitcherView::relayout()
{
    const auto [area, scale] = outputFor({});
    if (area.isEmpty()) {
        // Between configurations there is nowhere to centre the panel yet;
        // the next outputsChanged with a real output brings it back.
        m_panel->setVisible(false);
        if (m_shadow)
            m_shadow->setVisible(false);
        return;
    }
    layout(buildCards(), m_selected, area, scale);
    present();
}

void SwitcherView::showWindowCycle(const std::vector<wm::Window *> &entries, int selected,
                                   const std::string &output)
{
    ensureWindow();
    m_windows = entries;
    const auto [area, scale] = outputFor(output);
    layout(buildCards(), selected, area, scale);

    m_shown = true;
    present();
}

void SwitcherView::layout(const std::vector<SwitcherCard> &cards, int selected,
                          const base::Rect &area, double scale)
{
    followIconTheme();

    m_count = static_cast<int>(cards.size());
    const int step = pixelStep(scale);
    // Four to a row as Windows has them, fewer only when there are fewer
    // windows than that; the rest wrap below.
    m_columns = std::max(1, std::min(kColumns, m_count));
    m_rows = std::max(1, (m_count + m_columns - 1) / m_columns);
    m_visibleRows = std::min(m_rows, kVisibleRows);
    // The gaps do not shrink with the cells: they are what keeps the cards
    // apart, and the cells have to share what they leave. The grid has to fit
    // the output both ways, so a panel of many rows shrinks its cards.
    const double gapsX = (m_columns - 1) * kCellGap;
    const double gapsY = (m_visibleRows - 1) * kCellGap;
    const double availableWidth = area.width() - 2 * kScreenMargin - 2 * kPadding - gapsX;
    const double availableHeight = area.height() - 2 * kScreenMargin - 2 * kVerticalPadding - gapsY;
    const double shrink =
            std::min({1.0, availableWidth / (m_columns * kCellWidth),
                      availableHeight / (m_visibleRows * kCellHeight)});
    m_cellWidth = std::max(1.0, kCellWidth * shrink);
    m_cellHeight = std::max(1.0, kCellHeight * shrink);
    m_titleHeight = kTitleHeight * shrink;
    m_previewInset = kPreviewInset * shrink;
    const double row = m_columns * m_cellWidth + gapsX;
    const double column = m_visibleRows * m_cellHeight + gapsY;
    const base::Size size(snapUp(row + 2 * kPadding, step),
                          snapUp(column + 2 * kVerticalPadding, step));
    m_rowX = (size.width() - row) / 2;
    m_rowY = (size.height() - column) / 2;
    const base::Point centered(snapDown(area.x() + (area.width() - size.width()) / 2.0, step),
                               snapDown(area.y() + (area.height() - size.height()) / 2.0, step));
    // Centred is inside by construction while the panel fits; clamp anyway so
    // a panel measured against a stale or shrunken area can never spill past
    // the output's edges.
    const base::Point position(
            size.width() <= area.width()
                    ? std::clamp(centered.x(), area.x(), area.right() - size.width())
                    : centered.x(),
            size.height() <= area.height()
                    ? std::clamp(centered.y(), area.y(), area.bottom() - size.height())
                    : centered.y());
    m_bounds = base::Rect(position, size);

    // A list that comes back shorter than the last one's scroll must not keep
    // showing empty rows.
    m_scrollRow = std::clamp(m_scrollRow, 0, maxScrollRow());
    m_selected = selected;
    ensureRowVisible(m_selected);

    m_window->setScale(scale);
    m_window->setSize({double(size.width()), double(size.height())});
    m_content->setDarkMode(m_theme && m_theme->darkMode());
    m_content->setMetrics(m_rowX, m_rowY, m_cellWidth, m_cellHeight, m_previewInset,
                          m_titleHeight, m_columns, m_scrollRow);
    m_content->setCards(cards, iconPixels(scale));
    m_dirty = true;
}

void SwitcherView::ensureRowVisible(int index)
{
    if (index < 0 || index >= m_count)
        return;
    const int row = index / m_columns;
    const int first = std::clamp(m_scrollRow, 0, maxScrollRow());
    if (row < first) {
        m_scrollRow = row;
    } else if (row >= first + m_visibleRows) {
        m_scrollRow = row - m_visibleRows + 1;
    } else {
        return;
    }
    if (m_content)
        m_content->setMetrics(m_rowX, m_rowY, m_cellWidth, m_cellHeight, m_previewInset,
                              m_titleHeight, m_columns, m_scrollRow);
    if (m_shown)
        markDirty();
}

bool SwitcherView::scrollWindowCycleRows(int rows)
{
    if (!m_shown || rows == 0)
        return false;
    const int next = std::clamp(m_scrollRow + rows, 0, maxScrollRow());
    if (next == m_scrollRow)
        return false;
    m_scrollRow = next;
    m_content->setMetrics(m_rowX, m_rowY, m_cellWidth, m_cellHeight, m_previewInset,
                          m_titleHeight, m_columns, m_scrollRow);
    // Both the panel's image, where the titles are, and the cards themselves
    // move, so the node is repainted from new pixels.
    markDirty();
    return true;
}

base::Rect SwitcherView::cellBounds(int index) const
{
    if (!m_shown || index < 0 || index >= m_count)
        return {};
    const int column = index % m_columns;
    const int row = index / m_columns - m_scrollRow;
    if (row < 0 || row >= m_visibleRows)
        return {};
    return base::RectF(m_bounds.x() + m_rowX + column * cellPitch(),
                       m_bounds.y() + m_rowY + row * rowPitch(), m_cellWidth, m_cellHeight)
            .toNearestRect();
}

base::Rect SwitcherView::previewBounds(int index) const
{
    const base::Rect cell = cellBounds(index);
    if (cell.isEmpty())
        return {};
    const int inset = base::roundToInt(m_previewInset);
    const int title = base::roundToInt(m_titleHeight);
    return base::Rect(cell.x() + inset, cell.y() + inset, cell.width() - 2 * inset,
                      cell.height() - 2 * inset - title);
}

void SwitcherView::paintEntries(render::Renderer &renderer) const
{
    if (!m_shown || m_windows.empty())
        return;
    const bool darkMode = m_theme && m_theme->darkMode();
    for (int i = 0; i < m_count && i < static_cast<int>(m_windows.size()); ++i) {
        const base::Rect preview = previewBounds(i);
        if (preview.isEmpty())
            continue;
        const render::RoundedShape plate {base::RectF(preview), kPreviewRadius};
        renderer.pushRoundedClip(plate);
        renderer.fillRect(preview, cardPlate(darkMode));
        renderer.popRoundedClip();
    }

    // The previews are drawn from the windows' live scene nodes, as the
    // overview draws them: no copy of the screen is read back, so a window
    // that is playing still plays in its cell. Their own background blurs
    // read the output behind the panel rather than the panel, so they are left
    // out here, as the overview leaves them out.
    const bool blurSuppressed = renderer.suppressBackgroundBlur;
    render::PresentationSubmission *submission = renderer.presentationSubmission;
    renderer.suppressBackgroundBlur = true;
    renderer.presentationSubmission = nullptr;
    for (int i = 0; i < m_count && i < static_cast<int>(m_windows.size()); ++i) {
        wm::Window *window = m_windows[i];
        auto *animation = window ? dynamic_cast<scene::WindowAnimation *>(window->node()) : nullptr;
        if (!animation)
            continue;
        const base::RectF source = animation->absoluteGeometry();
        const base::Rect preview = previewBounds(i);
        if (source.isEmpty() || preview.isEmpty())
            continue;
        // The whole window, decoration and all, fitted in the cell and kept in
        // the middle of it.
        const double scale =
                std::min(preview.width() / source.width(), preview.height() / source.height());
        if (!(scale > 0))
            continue;
        const base::SizeF size(source.width() * scale, source.height() * scale);
        const base::RectF target(preview.x() + (preview.width() - size.width()) / 2,
                                 preview.y() + (preview.height() - size.height()) / 2,
                                 size.width(), size.height());
        animation->renderPresented(renderer, {target, 1, 1, kPreviewRadius});
    }
    renderer.presentationSubmission = submission;
    renderer.suppressBackgroundBlur = blurSuppressed;
}

void SwitcherView::paintSelectionRing(render::Renderer &renderer) const
{
    const base::Rect cell = selectionBounds();
    if (cell.isEmpty())
        return;
    const render::RoundedShape ring {
            base::RectF(cell).adjusted(-kSelectionOffset, -kSelectionOffset, kSelectionOffset,
                                       kSelectionOffset),
            kCellRadius + kSelectionOffset};
    renderer.drawRoundedOutline(ring, kSelectionColor, kSelectionWidth * renderer.rasterScale());
}

void SwitcherView::selectWindowCycleEntry(int index)
{
    m_selected = index;
    // Stepping past the last row shown scrolls the grid after the selection.
    ensureRowVisible(index);
    // The selection's ring is the node's, not the image's.
    if (m_shown)
        m_panel->notifyChanged();
}

void SwitcherView::hideWindowCycle()
{
    m_shown = false;
    m_windows.clear();
    m_panel->setVisible(false);
    if (m_shadow)
        m_shadow->setVisible(false);
}

base::Rect SwitcherView::selectionBounds() const
{
    return cellBounds(m_selected);
}

bool SwitcherView::windowCycleViewContains(const base::PointF &location) const
{
    // Both edges count as inside.
    return m_shown && location.x() >= m_bounds.x() && location.x() <= m_bounds.right()
            && location.y() >= m_bounds.y() && location.y() <= m_bounds.bottom();
}

int SwitcherView::windowCycleEntryAt(const base::PointF &location) const
{
    if (!windowCycleViewContains(location))
        return -1;
    const base::PointF local =
            location - base::PointF(m_bounds.origin()) - base::PointF(m_rowX, m_rowY);
    if (local.x() < 0 || local.y() < 0)
        return -1;
    const int column = int(local.x() / cellPitch());
    const int row = int(local.y() / rowPitch());
    // The gaps between two cells belong to neither.
    if (column < 0 || column >= m_columns || row < 0 || row >= m_visibleRows)
        return -1;
    if (local.x() - column * cellPitch() >= m_cellWidth
        || local.y() - row * rowPitch() >= m_cellHeight) {
        return -1;
    }
    const int index = (row + m_scrollRow) * m_columns + column;
    return index < m_count ? index : -1;
}

ui::Bitmap SwitcherView::renderImage()
{
    if (!m_shown || !m_window)
        return {};
    if (m_dirty || m_panelTexture->image().isNull()) {
        m_dirty = false;
        m_panelTexture->renderImage();
    }
    return m_panelTexture->image();
}

render::Texture *SwitcherView::panelTexture(render::Renderer &renderer)
{
    if (!m_shown || !m_window)
        return nullptr;
    const bool dirty = m_dirty;
    m_dirty = false;
    return m_panelTexture->texture(renderer, dirty);
}

void SwitcherView::releaseRenderResources()
{
    if (m_panelTexture)
        m_panelTexture->releaseRenderResources();
}

} // namespace viginity::switcher
