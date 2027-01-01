// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

#include "ui/cell_layout.h"
#include "ui/painter.h"

namespace viginity::ui {
class Label;
}

namespace settings {

// A rounded panel on a page in ViginityUI's second background colour: the
// RoundedItem's ColumnLayout, its rows its children. A list card holds
// ListRows edge to edge, without padding, so a row's press background
// reaches the card's edge and its corners follow the card's.
class Card : public viginity::ui::ColumnLayout
{
public:
    enum class Style {
        Padded,
        List,
    };

    explicit Card(Style style = Style::Padded);

protected:
    void paint(viginity::ui::Painter& painter) override;
};

// A padded card holding wrapped secondary text.
class NoteCard : public Card
{
public:
    explicit NoteCard(std::string text = {});

    viginity::ui::Label* label() const { return m_label; }
    void setText(std::string text);

private:
    viginity::ui::Label* m_label;
};

} // namespace settings
