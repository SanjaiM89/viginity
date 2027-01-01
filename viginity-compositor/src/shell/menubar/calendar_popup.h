// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SHELL_MENUBAR_CALENDAR_POPUP_H_
#define VIGINITY_SHELL_MENUBAR_CALENDAR_POPUP_H_

#include <memory>

#include "base/signal.h"
#include "base/timer.h"
#include "core/main_loop.h"
#include "shell/menubar/menu_bar_panels.h"
#include "shell/shell.h"

namespace viginity::ui {
class Window;
}

namespace viginity::shell {

class MenuBar;

// The calendar that hangs from the bar's clock: the current date and time,
// a month grid and a way into Settings' Date & Time page.
class CalendarPopup : public Component, public MenuBarPanels
{
public:
    CalendarPopup(Shell *shell, MenuBar *menuBar);
    ~CalendarPopup() override;

    CalendarPopup(const CalendarPopup &) = delete;
    CalendarPopup &operator=(const CalendarPopup &) = delete;

    // MenuBarPanels:
    bool hasPanel(Panel panel) const override;
    void openPanel(Panel panel, ShellWindow *bar, const base::Rect &anchor) override;
    void closePanels() override;
    bool isOpen(Panel panel) const override;

    // The popup's window while it is open; null otherwise.
    ui::Window *window() const { return m_window.get(); }

private:
    class Content;

    void open(ShellWindow *bar, const base::Rect &anchor);
    void close();
    void openDateTimeSettings();
    void updateNow();
    void updateGlass();
    void retranslate();

    Shell *m_shell;
    MenuBar *m_menuBar;
    Content *m_content = nullptr;
    std::unique_ptr<ui::Window> m_window;
    base::Timer m_tick {core::mainLoop()};
    base::Subscription m_themeChanged;
    base::Subscription m_languageChanged;
    base::Subscription m_styleChanged;
    bool m_open = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace viginity::shell

#endif // VIGINITY_SHELL_MENUBAR_CALENDAR_POPUP_H_
