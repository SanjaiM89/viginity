// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>

#include "ui/view.h"

namespace viginity::ui {
class Label;
}

namespace settings {

// A full-width button standing alone between cards: a flat plate that only
// darkens while pressed.
class StandardButton : public viginity::ui::View
{
public:
    explicit StandardButton(std::string text = {});

    viginity::ui::SizeF sizeHint() const override;
    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    std::function<void()> onClicked;

protected:
    void layout() override;
    void paint(viginity::ui::Painter& painter) override;
    void pointerPress(const viginity::ui::PointerEvent& event) override;
    void pointerRelease(const viginity::ui::PointerEvent& event) override;
    bool keyPress(const viginity::ui::KeyEvent& event) override;

private:
    viginity::ui::Label* m_label;
    bool m_pressed = false;
};

} // namespace settings
