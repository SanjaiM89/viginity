// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "pages/datetime/time.h"

namespace viginity::ui {
class DialogButton;
class Label;
class RowComboBox;
class TextField;
class Window;
}

namespace settings {

class Footnote;
class FormDialog;
class SettingsWindow;

// The dialog to set the system clock by hand: the date and time fields, the
// moment they name in the user's formats as they change, and Set, which turns
// network time off when it is on and then sets the clock.
class DateTimeDialog
{
public:
    // `zoneId` is the time zone the fields are in, the system's while empty.
    DateTimeDialog(SettingsWindow& parent, TimeSettings& time, std::string zoneId = {});
    ~DateTimeDialog();

    DateTimeDialog(const DateTimeDialog&) = delete;
    DateTimeDialog& operator=(const DateTimeDialog&) = delete;

    viginity::ui::Window* window() const;
    bool isOpen() const;
    void show();
    void close();

    // What the views show.
    LocalDateTime dateTime() const;
    bool isValid() const;
    const std::string& preview() const { return m_preview; }
    const std::string& message() const { return m_message; }
    bool isBusy() const { return m_busy; }

    // The user's own edits: the fields, the month, or Now.
    void setDateTime(const LocalDateTime& dateTime);
    void setNow();
    void apply();

    std::function<void()> onClosed;

private:
    void build();
    void update();
    void setBusy(bool busy);

    SettingsWindow& m_window;
    TimeSettings& m_time;
    std::string m_zoneId;
    std::unique_ptr<FormDialog> m_dialog;
    viginity::ui::TextField* m_day = nullptr;
    viginity::ui::RowComboBox* m_month = nullptr;
    viginity::ui::TextField* m_year = nullptr;
    viginity::ui::TextField* m_hour = nullptr;
    viginity::ui::TextField* m_minute = nullptr;
    viginity::ui::TextField* m_second = nullptr;
    viginity::ui::Label* m_previewLabel = nullptr;
    Footnote* m_note = nullptr;
    Footnote* m_messageLabel = nullptr;
    viginity::ui::DialogButton* m_now = nullptr;
    viginity::ui::DialogButton* m_cancel = nullptr;
    viginity::ui::DialogButton* m_set = nullptr;
    std::string m_preview;
    std::string m_message;
    bool m_busy = false;
    bool m_updating = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace settings
