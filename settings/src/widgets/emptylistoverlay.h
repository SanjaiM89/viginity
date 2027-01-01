// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/view.h"

namespace settings {

// Gives every child its whole rect: a list, and an EmptyListOverlay over it.
class StackView : public viginity::ui::View
{
protected:
    void layout() override
    {
        for (const auto& child : children())
            child->setGeometry(localRect());
    }
};

// A label in the disabled text colour, centred over a list without
// scrolling with it: "Loading…", "Nothing found".
class EmptyListOverlay : public viginity::ui::View
{
public:
    EmptyListOverlay()
    {
        m_label = addChild<viginity::ui::Label>();
        m_label->setColor(viginity::ui::ColorId::DisabledText);
    }

    viginity::ui::Label* label() const { return m_label; }

protected:
    void layout() override
    {
        const viginity::ui::SizeF size = m_label->sizeHint();
        m_label->setGeometry({viginity::ui::rounding::centeredStart(geometry().width, size.width),
                              viginity::ui::rounding::centeredStart(geometry().height, size.height), size.width,
                              size.height});
    }

private:
    viginity::ui::Label* m_label;
};

} // namespace settings
