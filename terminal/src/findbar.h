// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: MIT

#pragma once

#include <functional>
#include <string>

#include "base/signal.h"
#include "ui/view.h"

namespace term {
class TerminalView;
}

namespace viginity::ui {
class HeaderButton;
}

class FindField;

// Floats over a terminal while searching its output and history. Enter goes to
// the next older match, Shift+Enter to the next newer one. Drawn in the
// terminal's colours; the field itself has no frame, only the bar does.
class FindBar : public viginity::ui::View
{
public:
    explicit FindBar(term::TerminalView* terminal);
    ~FindBar() override;

    // The colour scheme's own colours.
    void setColors(viginity::ui::Color background, viginity::ui::Color text, bool darkMode,
                   viginity::ui::Color error, viginity::ui::Color accent);

    void open(const std::string& text);
    void close();
    void retranslate();

    std::function<void()> onClosed;

    viginity::ui::SizeF sizeHint() const override { return {320, 40}; }
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override;
    void paint(viginity::ui::Painter& painter) override;

private:
    void search(bool forwards, bool fromSelection);
    void updateColors();

    term::TerminalView* m_terminal;
    FindField* m_field;
    viginity::ui::HeaderButton* m_previous;
    viginity::ui::HeaderButton* m_next;
    viginity::ui::HeaderButton* m_close;
    viginity::base::Subscription m_findResult;
    bool m_notFound = false;
    viginity::ui::Color m_background = viginity::ui::Color::rgb(0x1A1B26);
    viginity::ui::Color m_text = viginity::ui::Color::rgb(0xC0CAF5);
    viginity::ui::Color m_error = viginity::ui::Color::rgb(0xF7768E);
    viginity::ui::Color m_accent = viginity::ui::Color::rgb(0x7AA2F7);
    bool m_darkMode = true;
};
