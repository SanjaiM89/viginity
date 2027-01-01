// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ui/cell_layout.h"

namespace viginity::ui {
class Label;
}

namespace settings {

class SelectionPreview;

// A choice shown as a picture with its name below, ringed in the accent
// colour while checked.
class ImageSelectionItem : public viginity::ui::ColumnLayout
{
public:
    // A picture filling the preview inside the ring's inset.
    ImageSelectionItem(std::string path, std::string text, viginity::ui::SizeF previewSize);
    // A view of its own size centred in the preview, such as an icon.
    ImageSelectionItem(std::unique_ptr<viginity::ui::View> icon, std::string text, viginity::ui::SizeF previewSize,
                       double previewInset = 4);

    void setChecked(bool checked);

    bool acceptsPointer() const override { return true; }

    std::function<void()> onClicked;

protected:
    void pointerPress(const viginity::ui::PointerEvent& event) override;
    void pointerRelease(const viginity::ui::PointerEvent& event) override;

private:
    void build(std::string text);

    SelectionPreview* m_preview;
    viginity::ui::Label* m_label;
    bool m_checked = false;
    bool m_pressed = false;
};

} // namespace settings
