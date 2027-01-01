// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <optional>
#include <string>

#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/layout.h"

namespace settings {

// A label in the theme's secondary text colour.
class SecondaryLabel : public viginity::ui::Label
{
public:
    explicit SecondaryLabel(std::string text = {})
        : viginity::ui::Label(std::move(text))
    {
        setColor(viginity::ui::ColorId::DisabledText);
    }
};

// Text in the accent colour that acts when clicked, dimmed while pressed.
class LinkLabel : public viginity::ui::View
{
public:
    explicit LinkLabel(std::string text);

    void setText(std::string text) { m_label->setText(std::move(text)); }

    viginity::ui::SizeF sizeHint() const override { return m_label->sizeHint(); }
    bool acceptsPointer() const override { return true; }
    viginity::ui::CursorShape cursorShape() const override { return viginity::ui::CursorShape::Pointer; }

    std::function<void()> onClicked;

protected:
    void layout() override;
    void pointerPress(const viginity::ui::PointerEvent& event) override;
    void pointerRelease(const viginity::ui::PointerEvent& event) override;

private:
    viginity::ui::Label* m_label;
    bool m_pressed = false;
};

// Text lined up with a card's text: a section's title above its card, or a
// footnote below it.
class SectionLabel : public viginity::ui::Column
{
public:
    explicit SectionLabel(std::string text = {});

    viginity::ui::Label* label() const { return m_label; }
    void setText(std::string text) { m_label->setText(std::move(text)); }

private:
    viginity::ui::Label* m_label;
};

// A titled group on a page: a section label over its content, set tightly so
// the text reads as belonging to that content.
class Section : public viginity::ui::ColumnLayout
{
public:
    explicit Section(std::string title = {});

    SectionLabel* title() const { return m_title; }

private:
    SectionLabel* m_title;
};

// Secondary text that wraps, inset as a card's text is.
class Footnote : public SectionLabel
{
public:
    explicit Footnote(std::string text = {});

    // Unset: the theme's disabled text colour.
    void setColor(std::optional<viginity::ui::ColorRecipe> color);
};

} // namespace settings
