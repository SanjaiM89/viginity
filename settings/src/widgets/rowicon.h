// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

#include "ui/view.h"

namespace settings {

// The sidebar's tile: a coloured rounded square with a white glyph, for the
// sidebar and a list row's leading slot. The glyph is one of settings'
// sidebar pictures, or a toolkit glyph when the name has no ".svg".
class RowIcon : public viginity::ui::View
{
public:
    RowIcon(std::string glyph, viginity::ui::Color tint);

    viginity::ui::SizeF sizeHint() const override { return {24, 24}; }

protected:
    void layout() override;
    void paint(viginity::ui::Painter& painter) override;

private:
    viginity::ui::Color m_tint;
    viginity::ui::View* m_glyph;
};

} // namespace settings
