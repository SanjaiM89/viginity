// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "viginity/display/output_model.h"
#include "ui/geometry.h"
#include "ui/view.h"

namespace viginity::ui {
class Label;
class Painter;
}

namespace settings {

class DisplayTile;

// The displays as a picture of the desktop: one tile per output, placed where
// the output sits, selected by a click and dragged to another edge of a
// neighbour. Disabled outputs wait below the picture, still selectable.
class DisplayArrangement : public viginity::ui::View
{
public:
    struct Display
    {
        int row = -1;
        std::string name;
        // The logical size: the mode, divided by its scale and turned.
        int width = 0;
        int height = 0;
        viginity::display::OutputModel::Point position;
        bool enabled = true;
        bool primary = false;
        bool internal = false;

        bool operator==(const Display&) const = default;
    };

    DisplayArrangement();

    // Keeps the tiles of rows that stay, so a drag can end into an update.
    void setDisplays(std::vector<Display> displays);
    const std::vector<Display>& displays() const { return m_displays; }

    // Does not call onSelected.
    void setSelectedRow(int row);
    int selectedRow() const { return m_selected; }

    viginity::ui::SizeF sizeHint() const override;

    // A tile was clicked.
    std::function<void(int row)> onSelected;
    // A dragged tile settled at a new logical position.
    std::function<void(int row, viginity::display::OutputModel::Point position)> onMoved;

protected:
    void layout() override;
    void paint(viginity::ui::Painter& painter) override;

private:
    friend class DisplayTile;

    static constexpr double kStageHeight = 200;
    static constexpr double kShelfHeight = 62;
    static constexpr double kStageMargin = 20;
    static constexpr double kShelfGap = 10;
    static constexpr double kDragDistance = 3;
    static constexpr double kSnapDistance = 12;

    DisplayTile* tileFor(int row) const;
    void selectTile(int row);
    void pressed(DisplayTile& tile, viginity::ui::PointF position);
    void moved(DisplayTile& tile, viginity::ui::PointF position);
    void released(DisplayTile& tile);
    viginity::ui::RectF rectFor(const Display& display,
                                const viginity::display::OutputModel::Point& position) const;
    viginity::display::OutputModel::Point snap(const Display& display,
                                               viginity::display::OutputModel::Point position) const;
    viginity::display::OutputModel::Point freePosition(const Display& display,
                                                       viginity::display::OutputModel::Point position) const;

    std::vector<Display> m_displays;
    std::vector<DisplayTile*> m_tiles;
    int m_selected = -1;

    // The picture's logical origin and scale, kept while a tile is dragged so
    // it does not grow or shrink under the pointer.
    viginity::ui::RectF m_stage;
    double m_scale = 0;
    double m_originX = 0;
    double m_originY = 0;

    int m_pressRow = -1;
    bool m_dragging = false;
    viginity::ui::PointF m_pressWindow;
    viginity::display::OutputModel::Point m_pressOrigin;
    viginity::display::OutputModel::Point m_dragPosition;

    viginity::ui::Label* m_empty;
};

} // namespace settings
