// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/display/arrangement.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

using namespace viginity::ui;
using viginity::display::OutputModel;
using viginity::i18n::tr;

namespace settings {

namespace {

using Point = OutputModel::Point;

struct LogicalRect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool overlaps(const LogicalRect& other) const
    {
        return x < other.x + other.width && x + width > other.x && y < other.y + other.height
                && y + height > other.y;
    }
};

LogicalRect logicalRect(const Point& point, int width, int height)
{
    return {point.x, point.y, std::max(1, width), std::max(1, height)};
}

} // namespace

// One output on the picture. The labels are children so they take the theme's
// font and elide like every other text in the window.
class DisplayTile : public View
{
public:
    explicit DisplayTile(DisplayArrangement* owner)
        : m_owner(owner)
    {
        m_name = addChild<Label>();
        m_name->setElide(Label::Elide::Right);
        m_status = addChild<Label>();
        m_status->setElide(Label::Elide::Right);
        m_status->setFontSize(Theme::current().smallFontSize());
    }

    const DisplayArrangement::Display& display() const { return m_display; }

    void setDisplay(const DisplayArrangement::Display& display)
    {
        if (m_display == display)
            return;
        m_display = display;
        m_name->setText(display.name);
        m_status->setText(!display.enabled ? tr("Disabled") : display.primary ? tr("Primary") : std::string());
        updateLabels();
        requestLayout();
    }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        requestPaint();
    }

    bool isSelected() const { return m_selected; }

    void setDragging(bool dragging)
    {
        if (m_dragging == dragging)
            return;
        m_dragging = dragging;
        requestPaint();
    }

    SizeF sizeHint() const override { return {}; }
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    CursorShape cursorShape() const override
    {
        if (!m_display.enabled)
            return CursorShape::Pointer;
        return m_pressed ? CursorShape::Grab : CursorShape::Move;
    }

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        m_name->setColor(m_display.enabled ? theme.text : theme.disabledText);
        m_status->setColor(m_display.primary ? theme.highlight : theme.disabledText);
        updateLabels();
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        Color fill;
        Color border;
        double borderWidth = 1;
        if (m_selected) {
            fill = theme.highlight.withAlpha(m_display.enabled ? 0.16 : 0.08);
            border = theme.highlight;
            borderWidth = 2;
        } else if (hasVisibleFocus()) {
            fill = theme.highlight.withAlpha(0.08);
            border = theme.highlight.withAlpha(0.7);
            borderWidth = 2;
        } else if (!m_display.enabled) {
            fill = theme.text.withAlpha(0.03);
            border = theme.text.withAlpha(0.12);
        } else {
            fill = theme.text.withAlpha(0.06);
            border = theme.text.withAlpha(0.16);
        }
        if (m_dragging)
            fill = theme.highlight.withAlpha(0.22);
        painter.drawRoundedRect(localRect(), {theme.smallRadius, 0, themeCorners()}, fill, borderWidth, border);
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
        m_owner->pressed(*this, event.position);
    }

    void pointerMove(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_owner->moved(*this, event.position);
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        // Reset before the owner reports, which may refresh and replace this
        // tile's data.
        m_pressed = false;
        m_dragging = false;
        requestPaint();
        m_owner->released(*this);
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key != key::Return && event.key != key::Space && event.key != key::KeypadEnter)
            return false;
        m_owner->selectTile(m_display.row);
        return true;
    }

private:
    void updateLabels()
    {
        const double width = std::max(0.0, geometry().width);
        const double height = std::max(0.0, geometry().height);
        const double padding = std::clamp(std::min(width, height) * 0.1, 6.0, 10.0);
        const double available = std::max(0.0, width - 2 * padding);
        const double nameHeight = m_name->sizeHint().height;
        const double statusHeight = m_status->sizeHint().height;
        const bool showName = available >= 24 && !m_display.name.empty() && height >= padding + nameHeight;
        m_name->setVisible(showName);
        if (!showName) {
            m_status->setVisible(false);
            return;
        }
        m_name->setGeometry({padding, padding, available, nameHeight});
        const bool showStatus = !m_status->text().empty() && height >= padding + nameHeight + statusHeight;
        m_status->setVisible(showStatus);
        if (showStatus)
            m_status->setGeometry({padding, padding + nameHeight + 1, available, statusHeight});
    }

    DisplayArrangement* m_owner;
    DisplayArrangement::Display m_display;
    Label* m_name;
    Label* m_status;
    bool m_selected = false;
    bool m_pressed = false;
    bool m_dragging = false;
};

DisplayArrangement::DisplayArrangement()
{
    setLayoutHints({.fillWidth = true});
    m_empty = addChild<Label>(tr("No display is enabled."));
    m_empty->setName("display:empty");
    m_empty->setColor(Theme::current().disabledText);
    m_empty->setTextAlignment(Label::TextAlignment::Center);
    m_empty->setVisible(false);
}

void DisplayArrangement::setDisplays(std::vector<Display> displays)
{
    if (m_displays == displays) {
        // Keeps the selection ring right when only the selection changed.
        for (DisplayTile* tile : m_tiles)
            tile->setSelected(tile->display().row == m_selected);
        return;
    }

    const bool selectionStillThere =
            std::any_of(displays.begin(), displays.end(), [this](const Display& display) {
                return display.row == m_selected;
            });
    if (!selectionStillThere)
        m_selected = displays.empty() ? -1 : displays.front().row;

    // A tile that stays is updated in place: a press on it may be what led to
    // this update, and destroying it then would leave the event on dead data.
    std::vector<DisplayTile*> kept;
    kept.reserve(displays.size());
    for (const Display& display : displays) {
        DisplayTile* tile = tileFor(display.row);
        if (!tile) {
            tile = addChild<DisplayTile>(this);
            tile->setName("display:tile:" + std::to_string(display.row));
            m_tiles.push_back(tile);
        }
        tile->setDisplay(display);
        tile->setSelected(display.row == m_selected);
        kept.push_back(tile);
    }
    for (auto it = m_tiles.begin(); it != m_tiles.end();) {
        if (std::find(kept.begin(), kept.end(), *it) == kept.end()) {
            takeChild(*it);
            it = m_tiles.erase(it);
        } else {
            ++it;
        }
    }

    m_displays = std::move(displays);
    if (m_pressRow >= 0 && !tileFor(m_pressRow)) {
        m_pressRow = -1;
        m_dragging = false;
    }
    requestLayout();
}

void DisplayArrangement::setSelectedRow(int row)
{
    if (m_selected == row)
        return;
    m_selected = row;
    for (DisplayTile* tile : m_tiles)
        tile->setSelected(tile->display().row == row);
    requestPaint();
}

SizeF DisplayArrangement::sizeHint() const
{
    if (m_displays.empty())
        return {};
    const bool shelf = std::any_of(m_displays.begin(), m_displays.end(),
                                   [](const Display& display) { return !display.enabled; });
    return {0, kStageHeight + (shelf ? kShelfHeight : 0)};
}

void DisplayArrangement::layout()
{
    const RectF bounds = localRect();
    const bool hasDisplays = !m_displays.empty();
    m_stage = {0, 0, bounds.width, hasDisplays ? std::min(kStageHeight, bounds.height) : 0};

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    bool hasEnabled = false;
    for (const Display& display : m_displays) {
        if (!display.enabled)
            continue;
        const LogicalRect rect = logicalRect(display.position, display.width, display.height);
        if (!hasEnabled) {
            left = rect.x;
            top = rect.y;
            right = rect.x + rect.width;
            bottom = rect.y + rect.height;
            hasEnabled = true;
        } else {
            left = std::min(left, rect.x);
            top = std::min(top, rect.y);
            right = std::max(right, rect.x + rect.width);
            bottom = std::max(bottom, rect.y + rect.height);
        }
    }

    if (hasEnabled) {
        const int spanWidth = std::max(1, right - left);
        const int spanHeight = std::max(1, bottom - top);
        const double availableWidth = std::max(1.0, m_stage.width - 2 * kStageMargin);
        const double availableHeight = std::max(1.0, m_stage.height - 2 * kStageMargin);
        m_scale = std::min(availableWidth / spanWidth, availableHeight / spanHeight);
        // The picture keeps its proportions; the margin already centres it.
        m_originX = m_stage.x + (m_stage.width - spanWidth * m_scale) / 2 - left * m_scale;
        m_originY = m_stage.y + (m_stage.height - spanHeight * m_scale) / 2 - top * m_scale;
    } else {
        m_scale = 0;
    }

    std::vector<DisplayTile*> disabled;
    for (DisplayTile* tile : m_tiles) {
        const Display& display = tile->display();
        if (!display.enabled) {
            disabled.push_back(tile);
            continue;
        }
        if (!hasEnabled)
            continue;
        Point position = display.position;
        if (m_dragging && display.row == m_pressRow)
            position = m_dragPosition;
        tile->setGeometry(rectFor(display, position));
    }

    if (!disabled.empty() && hasDisplays) {
        const double shelfTop = m_stage.bottom() + 8;
        const double gap = kShelfGap;
        const double count = double(disabled.size());
        const double height = std::min(46.0, std::max(0.0, bounds.height - shelfTop - 2));
        double cell = (bounds.width - gap * (count - 1)) / count;
        cell = std::clamp(cell, 44.0, 150.0);
        const double total = cell * count + gap * (count - 1);
        double x = (bounds.width - total) / 2;
        for (DisplayTile* tile : disabled) {
            const Display& display = tile->display();
            const double aspect = display.width > 0 && display.height > 0
                    ? double(display.width) / display.height
                    : 1.6;
            const double width = std::clamp(height * aspect, 36.0, cell);
            tile->setGeometry({x + (cell - width) / 2, shelfTop, width, height});
            x += cell + gap;
        }
    }

    m_empty->setVisible(hasDisplays && !hasEnabled);
    if (m_empty->isVisible()) {
        const SizeF hint = m_empty->sizeHint();
        m_empty->setGeometry({rounding::centeredStart(m_stage.width, hint.width),
                              rounding::centeredStart(m_stage.height, hint.height), hint.width,
                              hint.height});
    }
}

void DisplayArrangement::paint(Painter& painter)
{
    if (m_displays.empty())
        return;
    const Theme& theme = Theme::current();
    painter.drawRoundedRect(m_stage, {theme.bigRadius, 0, themeCorners()}, theme.background);
    const bool shelf = std::any_of(m_displays.begin(), m_displays.end(),
                                   [](const Display& display) { return !display.enabled; });
    if (shelf) {
        painter.drawHorizontalLine(0, m_stage.bottom() + 4, std::max(0.0, geometry().width),
                                   theme.text.withAlpha(0.08));
    }
}

DisplayTile* DisplayArrangement::tileFor(int row) const
{
    for (DisplayTile* tile : m_tiles) {
        if (tile->display().row == row)
            return tile;
    }
    return nullptr;
}

void DisplayArrangement::selectTile(int row)
{
    if (m_selected == row)
        return;
    m_selected = row;
    for (DisplayTile* tile : m_tiles)
        tile->setSelected(tile->display().row == row);
    requestPaint();
    if (onSelected)
        onSelected(row);
}

void DisplayArrangement::pressed(DisplayTile& tile, PointF position)
{
    const Display& display = tile.display();
    selectTile(display.row);
    if (!display.enabled || m_scale <= 0) {
        m_pressRow = -1;
        return;
    }
    m_pressRow = display.row;
    m_pressWindow = tile.mapToWindow(position);
    m_pressOrigin = display.position;
    m_dragPosition = display.position;
    m_dragging = false;
}

void DisplayArrangement::moved(DisplayTile& tile, PointF position)
{
    if (m_pressRow != tile.display().row || m_scale <= 0)
        return;
    const PointF window = tile.mapToWindow(position);
    if (!m_dragging) {
        const double dx = window.x - m_pressWindow.x;
        const double dy = window.y - m_pressWindow.y;
        if (std::hypot(dx, dy) < kDragDistance)
            return;
        m_dragging = true;
        tile.setDragging(true);
    }

    const Display& display = tile.display();
    const Point raw{int(std::lround(m_pressOrigin.x + (window.x - m_pressWindow.x) / m_scale)),
                    int(std::lround(m_pressOrigin.y + (window.y - m_pressWindow.y) / m_scale))};
    m_dragPosition = snap(display, raw);
    tile.setGeometry(rectFor(display, m_dragPosition));
}

void DisplayArrangement::released(DisplayTile& tile)
{
    if (m_pressRow != tile.display().row)
        return;
    const int row = m_pressRow;
    const bool moved = m_dragging;
    const Point origin = m_pressOrigin;
    Point target = m_dragPosition;
    m_pressRow = -1;
    m_dragging = false;
    tile.setDragging(false);

    if (moved) {
        target = freePosition(tile.display(), target);
        if (target != origin && onMoved)
            onMoved(row, target);
    }
    requestLayout();
}

RectF DisplayArrangement::rectFor(const Display& display, const Point& position) const
{
    return {m_originX + position.x * m_scale, m_originY + position.y * m_scale,
            std::max(1.0, display.width * m_scale), std::max(1.0, display.height * m_scale)};
}

Point DisplayArrangement::snap(const Display& display, Point position) const
{
    const double threshold = m_scale > 0 ? kSnapDistance / m_scale : 0;
    int x = position.x;
    int y = position.y;
    const int width = std::max(1, display.width);
    const int height = std::max(1, display.height);

    double bestX = std::numeric_limits<double>::max();
    int snappedX = x;
    double bestY = std::numeric_limits<double>::max();
    int snappedY = y;

    for (const Display& other : m_displays) {
        if (!other.enabled || other.row == display.row)
            continue;
        const LogicalRect rect = logicalRect(other.position, other.width, other.height);

        // An alignment is useful at any distance; touching an edge only when
        // the other axis overlaps, so a tile does not jump to a far edge.
        const bool verticalOverlap = y < rect.y + rect.height && y + height > rect.y;
        const bool horizontalOverlap = x < rect.x + rect.width && x + width > rect.x;
        auto considerX = [&](int target, int priority) {
            const double difference = std::abs(double(target - x));
            if (difference > threshold)
                return;
            const double score = difference * 1000 + priority;
            if (score < bestX) {
                bestX = score;
                snappedX = target;
            }
        };
        auto considerY = [&](int target, int priority) {
            const double difference = std::abs(double(target - y));
            if (difference > threshold)
                return;
            const double score = difference * 1000 + priority;
            if (score < bestY) {
                bestY = score;
                snappedY = target;
            }
        };

        considerX(rect.x, 1);
        considerX(rect.x + rect.width - width, 1);
        considerY(rect.y, 1);
        considerY(rect.y + rect.height - height, 1);
        if (verticalOverlap) {
            considerX(rect.x + rect.width, 0);
            considerX(rect.x - width, 0);
        }
        if (horizontalOverlap) {
            considerY(rect.y + rect.height, 0);
            considerY(rect.y - height, 0);
        }
    }

    return {snappedX, snappedY};
}

Point DisplayArrangement::freePosition(const Display& display, Point position) const
{
    const int width = std::max(1, display.width);
    const int height = std::max(1, display.height);
    const auto free = [&](const Point& point) {
        const LogicalRect candidate = logicalRect(point, width, height);
        for (const Display& other : m_displays) {
            if (!other.enabled || other.row == display.row)
                continue;
            if (candidate.overlaps(logicalRect(other.position, other.width, other.height)))
                return false;
        }
        return true;
    };
    if (free(position))
        return position;

    // Touching each neighbour in turn, choose the nearest place that overlaps
    // nothing: the compositor refuses a layout whose displays cover each other.
    struct Option
    {
        Point point;
        long long distance;
    };
    std::optional<Option> best;
    const auto consider = [&](const Point& point) {
        if (!free(point))
            return;
        const long long dx = point.x - position.x;
        const long long dy = point.y - position.y;
        const long long distance = dx * dx + dy * dy;
        if (!best || distance < best->distance)
            best = Option{point, distance};
    };

    int right = position.x;
    for (const Display& other : m_displays) {
        if (!other.enabled || other.row == display.row)
            continue;
        const LogicalRect rect = logicalRect(other.position, other.width, other.height);
        right = std::max(right, rect.x + rect.width);
        for (int y : {position.y, rect.y, rect.y + rect.height - height}) {
            consider({rect.x + rect.width, y});
            consider({rect.x - width, y});
        }
        for (int x : {position.x, rect.x, rect.x + rect.width - width}) {
            consider({x, rect.y + rect.height});
            consider({x, rect.y - height});
        }
    }
    if (best)
        return best->point;
    return {right, position.y};
}

} // namespace settings
