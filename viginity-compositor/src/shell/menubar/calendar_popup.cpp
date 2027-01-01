// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "shell/menubar/calendar_popup.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "base/i18n.h"
#include "base/locale.h"
#include "core/main_loop.h"
#include "shell/menubar/menu_bar.h"
#include "shell/shell_data.h"
#include "shell/shell_host.h"
#include "shell/shell_style.h"
#include "shell/shell_window.h"
#include "ui/application.h"
#include "ui/embedded_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/round_image_button.h"
#include "ui/theme.h"
#include "ui/window.h"

using viginity::i18n::tr;

namespace viginity::shell {

namespace {

constexpr double kWidth = 340;
constexpr double kPadding = 16;
constexpr double kTopPadding = 14;
constexpr double kBottomPadding = 12;
constexpr double kTimeHeight = 32;
constexpr double kTimeDateGap = 2;
constexpr double kDateHeight = 18;
constexpr double kSectionGap = 10;
constexpr double kMonthRowHeight = 30;
constexpr double kMonthWeekdayGap = 4;
constexpr double kWeekdayHeight = 22;
constexpr double kCellHeight = 34;
constexpr double kTodayCircle = 30;
constexpr double kNavButton = 28;
constexpr double kFooterHeight = 30;
constexpr double kFooterGap = 7;
constexpr double kButtonPadding = 10;
constexpr int kRows = 6;
constexpr int kCols = 7;
constexpr int kDays = kRows * kCols;
constexpr double kHeight = kTopPadding + kTimeHeight + kTimeDateGap + kDateHeight + kSectionGap + 1
        + kSectionGap + kMonthRowHeight + kMonthWeekdayGap + kWeekdayHeight + 2 + kRows * kCellHeight
        + kSectionGap + 1 + kFooterGap + kFooterHeight + kBottomPadding;

// Days since 1970-01-01 for a proleptic Gregorian date.
int64_t daysFromCivil(int year, int month, int day)
{
    year -= month <= 2;
    const int64_t era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yearOfEra = unsigned(year - era * 400);
    const unsigned dayOfYear = (153 * unsigned(month + (month > 2 ? -3 : 9)) + 2) / 5 + unsigned(day) - 1;
    const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + int64_t(dayOfEra) - 719468;
}

base::CalendarDate civilFromDays(int64_t days)
{
    days += 719468;
    const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned dayOfEra = unsigned(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int year = int(yearOfEra) + int(era * 400);
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned monthPart = (5 * dayOfYear + 2) / 153;
    const int day = int(dayOfYear - (153 * monthPart + 2) / 5 + 1);
    const int month = int(monthPart) + (monthPart < 10 ? 3 : -9);
    return {year + (month <= 2 ? 1 : 0), month, day};
}

int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
}

ui::Color overlay(bool dark, double alpha)
{
    const auto channel = uint8_t(dark ? 255 : 0);
    return {channel, channel, channel, uint8_t(std::lround(std::clamp(alpha, 0.0, 1.0) * 255))};
}

class TextButton final : public ui::View
{
public:
    TextButton(std::string text, bool accent)
        : m_accent(accent)
    {
        m_label = addChild<ui::Label>(std::move(text));
        m_label->setTextAlignment(ui::Label::TextAlignment::Center);
        m_label->setVerticallyCentered(true);
        m_label->setWeight(500);
        m_label->setElide(ui::Label::Elide::None);
    }

    void setText(std::string text) { m_label->setText(std::move(text)); }
    const std::string &text() const { return m_label->text(); }
    bool acceptsPointer() const override { return isEnabled(); }
    std::function<void()> onClicked;

    ui::SizeF sizeHint() const override
    {
        const ui::SizeF hint = m_label->sizeHint();
        return {hint.width + 2 * kButtonPadding, kFooterHeight};
    }

    void applyLook()
    {
        const ui::Theme &theme = ui::Theme::current();
        m_label->setFontSize(theme.fontSize());
        if (!isEnabled())
            m_label->setColor(theme.disabledText);
        else if (m_accent)
            m_label->setColor(theme.highlight);
        else
            m_label->setColor(theme.text);
        requestPaint();
    }

protected:
    void layout() override { m_label->setGeometry(localRect()); }

    void enabledChanged() override
    {
        m_hovered = false;
        m_pressed = false;
        applyLook();
    }

    void paint(ui::Painter &painter) override
    {
        if (!isEnabled())
            return;
        const bool dark = ui::Theme::current().darkMode;
        const ui::Color plate = m_pressed ? overlay(dark, 0.14)
                : m_hovered                ? overlay(dark, 0.08)
                                           : ui::Color {0, 0, 0, 0};
        if (plate.a > 0)
            painter.fillRoundedRect(localRect(), ui::Theme::current().smallRadius, plate);
    }

    void pointerEnter() override
    {
        m_hovered = true;
        requestPaint();
    }

    void pointerLeave() override
    {
        m_hovered = false;
        m_pressed = false;
        requestPaint();
    }

    void pointerPress(const ui::PointerEvent &event) override
    {
        if (event.button != ui::MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
    }

    void pointerRelease(const ui::PointerEvent &event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

private:
    ui::Label *m_label = nullptr;
    bool m_accent = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

} // namespace

class CalendarPopup::Content final : public ui::View
{
public:
    explicit Content(CalendarPopup *popup)
        : m_popup(popup)
    {
        setName("calendar");
        m_time = addChild<ui::Label>();
        m_time->setName("calendar-time");
        m_time->setTextAlignment(ui::Label::TextAlignment::Center);
        m_time->setVerticallyCentered(true);
        m_time->setElide(ui::Label::Elide::None);

        m_date = addChild<ui::Label>();
        m_date->setName("calendar-date");
        m_date->setTextAlignment(ui::Label::TextAlignment::Center);
        m_date->setVerticallyCentered(true);
        m_date->setElide(ui::Label::Elide::None);

        m_prev = addChild<ui::RoundImageButton>("chevron-left", kNavButton);
        m_prev->setName("calendar-prev");
        m_prev->setIconSize(16);
        m_prev->onClicked = [this] { stepMonth(-1); };
        m_next = addChild<ui::RoundImageButton>("chevron-right", kNavButton);
        m_next->setName("calendar-next");
        m_next->setIconSize(16);
        m_next->onClicked = [this] { stepMonth(1); };

        m_monthTitle = addChild<ui::Label>();
        m_monthTitle->setName("calendar-month");
        m_monthTitle->setTextAlignment(ui::Label::TextAlignment::Center);
        m_monthTitle->setVerticallyCentered(true);
        m_monthTitle->setElide(ui::Label::Elide::None);

        for (int col = 0; col < kCols; ++col) {
            auto *label = addChild<ui::Label>();
            label->setName("calendar-weekday-" + std::to_string(col));
            label->setTextAlignment(ui::Label::TextAlignment::Center);
            label->setVerticallyCentered(true);
            label->setElide(ui::Label::Elide::None);
            m_weekdays[col] = label;
        }
        for (int i = 0; i < kDays; ++i) {
            auto *label = addChild<ui::Label>();
            label->setName("calendar-day-" + std::to_string(i));
            label->setTextAlignment(ui::Label::TextAlignment::Center);
            label->setVerticallyCentered(true);
            label->setElide(ui::Label::Elide::None);
            m_days[i] = label;
        }

        m_todayButton = addChild<TextButton>(tr("Today"), false);
        m_todayButton->setName("calendar-today");
        m_todayButton->onClicked = [this] {
            if (m_now)
                showMonth(m_now->date.year, m_now->date.month);
        };
        m_settingsButton = addChild<TextButton>(tr("Date & Time Settings…"), true);
        m_settingsButton->setName("calendar-settings");
        m_settingsButton->onClicked = [this] { m_popup->openDateTimeSettings(); };

        applyLook();
    }

    ui::SizeF sizeHint() const override { return {kWidth, kHeight}; }

    void setNow(const base::Locale &locale, const base::DateTime &now)
    {
        const bool localeChanged = !m_locale || locale.formatsId() != m_locale->formatsId();
        m_locale = locale;
        const bool dayChanged = !m_now || now.date != m_now->date;
        m_now = now;
        m_time->setText(locale.toString(now.time, base::Locale::FormatType::Short));
        m_date->setText(locale.toString(now.date, base::Locale::FormatType::Long));
        if ((dayChanged || localeChanged) && m_year > 0)
            updateGrid();
    }

    void showMonth(int year, int month)
    {
        if (year < 1 || month < 1 || month > 12)
            return;
        m_year = year;
        m_month = month;
        updateGrid();
    }

    void applyLook()
    {
        const ui::Theme &theme = ui::Theme::current();
        const double base = theme.fontSize();
        m_time->setFontSize(std::round(base * 2));
        m_time->setWeight(600);
        m_time->setColor(theme.text);
        m_date->setFontSize(base + 1);
        m_date->setWeight(500);
        m_date->setColor(theme.disabledText);
        m_monthTitle->setFontSize(base + 2);
        m_monthTitle->setWeight(600);
        m_monthTitle->setColor(theme.text);
        for (ui::Label *label : m_weekdays) {
            label->setFontSize(base - 1);
            label->setWeight(600);
            label->setColor(theme.disabledText);
        }
        for (ui::Label *label : m_days)
            label->setFontSize(base + 1);
        const ui::Color icon = theme.text;
        for (ui::RoundImageButton *button : {m_prev, m_next}) {
            button->setIconColor(icon);
            button->setHoveredColor(overlay(theme.darkMode, 0.10));
            button->setPressedColor(overlay(theme.darkMode, 0.16));
        }
        m_todayButton->applyLook();
        m_settingsButton->applyLook();
        updateGrid();
        requestLayout();
    }

    void retranslate()
    {
        m_todayButton->setText(tr("Today"));
        m_settingsButton->setText(tr("Date & Time Settings…"));
        requestLayout();
    }

protected:
    void layout() override
    {
        const double inner = kWidth - 2 * kPadding;
        double y = kTopPadding;
        m_time->setGeometry({kPadding, y, inner, kTimeHeight});
        y += kTimeHeight + kTimeDateGap;
        m_date->setGeometry({kPadding, y, inner, kDateHeight});
        y += kDateHeight + kSectionGap;
        m_divider1Y = y;
        y += 1 + kSectionGap;
        const double navY = y + (kMonthRowHeight - kNavButton) / 2;
        m_prev->setGeometry({kPadding, navY, kNavButton, kNavButton});
        m_next->setGeometry({kWidth - kPadding - kNavButton, navY, kNavButton, kNavButton});
        m_monthTitle->setGeometry({kPadding + kNavButton, y, inner - 2 * kNavButton, kMonthRowHeight});
        y += kMonthRowHeight + kMonthWeekdayGap;
        const double colWidth = inner / kCols;
        for (int col = 0; col < kCols; ++col)
            m_weekdays[col]->setGeometry({kPadding + col * colWidth, y, colWidth, kWeekdayHeight});
        y += kWeekdayHeight + 2;
        for (int i = 0; i < kDays; ++i) {
            const int row = i / kCols;
            const int col = i % kCols;
            m_days[i]->setGeometry({kPadding + col * colWidth, y + row * kCellHeight, colWidth, kCellHeight});
        }
        y += kRows * kCellHeight + kSectionGap;
        m_divider2Y = y;
        y += 1 + kFooterGap;
        m_todayButton->setGeometry({kPadding, y, m_todayButton->sizeHint().width, kFooterHeight});
        const double settingsWidth = m_settingsButton->sizeHint().width;
        m_settingsButton->setGeometry({kWidth - kPadding - settingsWidth, y, settingsWidth, kFooterHeight});
    }

    void paint(ui::Painter &painter) override
    {
        const ui::Theme &theme = ui::Theme::current();
        const ui::Color line = theme.text.withAlpha(0.10);
        painter.fillRect({kPadding, m_divider1Y, kWidth - 2 * kPadding, 1}, line);
        painter.fillRect({kPadding, m_divider2Y, kWidth - 2 * kPadding, 1}, line);
        if (!m_now || m_year <= 0 || m_now->date.year != m_year || m_now->date.month != m_month)
            return;
        for (int i = 0; i < kDays; ++i) {
            if (!(m_cells[i] == m_now->date))
                continue;
            const ui::RectF cell = m_days[i]->geometry();
            const ui::RectF circle {cell.x + (cell.width - kTodayCircle) / 2,
                                    cell.y + (cell.height - kTodayCircle) / 2, kTodayCircle, kTodayCircle};
            painter.fillEllipse(circle, theme.highlight);
            break;
        }
    }

private:
    void stepMonth(int delta)
    {
        if (m_year <= 0)
            return;
        int year = m_year;
        int month = m_month + delta;
        if (month < 1) {
            month = 12;
            --year;
        } else if (month > 12) {
            month = 1;
            ++year;
        }
        showMonth(year, month);
    }

    void updateGrid()
    {
        if (!m_locale || m_year <= 0 || m_month < 1 || m_month > 12)
            return;
        const base::Locale &locale = *m_locale;
        const int firstDay = std::clamp(locale.firstDayOfWeek(), 1, 7);
        const base::CalendarDate first {m_year, m_month, 1};
        const int offset = (first.dayOfWeek() - firstDay + 7) % 7;
        const int64_t start = daysFromCivil(m_year, m_month, 1) - offset;
        const bool viewingToday = m_now && m_now->date.year == m_year && m_now->date.month == m_month;
        const ui::Theme &theme = ui::Theme::current();
        for (int col = 0; col < kCols; ++col) {
            const int weekday = ((firstDay - 1 + col) % 7) + 1;
            m_weekdays[col]->setText(locale.standaloneDayName(weekday, base::Locale::FormatType::Narrow));
        }
        for (int i = 0; i < kDays; ++i) {
            const base::CalendarDate date = civilFromDays(start + i);
            m_cells[i] = date;
            const bool inMonth = date.year == m_year && date.month == m_month;
            const bool today = viewingToday && date == m_now->date;
            ui::Label *label = m_days[i];
            label->setText(locale.toString(date.day));
            label->setWeight(today ? 600 : inMonth ? 500 : 400);
            label->setColor(today ? theme.highlightedText : theme.text.withAlpha(inMonth ? 1.0 : 0.35));
        }
        m_monthTitle->setText(locale.toString(first, "MMMM yyyy"));
        m_todayButton->setEnabled(!viewingToday);
        requestPaint();
    }

    CalendarPopup *m_popup;
    std::optional<base::Locale> m_locale;
    std::optional<base::DateTime> m_now;
    int m_year = 0;
    int m_month = 0;
    ui::Label *m_time = nullptr;
    ui::Label *m_date = nullptr;
    ui::Label *m_monthTitle = nullptr;
    ui::RoundImageButton *m_prev = nullptr;
    ui::RoundImageButton *m_next = nullptr;
    std::array<ui::Label *, kCols> m_weekdays {};
    std::array<ui::Label *, kDays> m_days {};
    std::array<base::CalendarDate, kDays> m_cells {};
    TextButton *m_todayButton = nullptr;
    TextButton *m_settingsButton = nullptr;
    double m_divider1Y = 0;
    double m_divider2Y = 0;
};

CalendarPopup::CalendarPopup(Shell *shell, MenuBar *menuBar)
    : m_shell(shell)
    , m_menuBar(menuBar)
{
    m_tick.setInterval(std::chrono::seconds(1));
    m_tick.onTimeout = [this] { updateNow(); };
    m_themeChanged = ui::Theme::changed().connect([this] {
        if (!m_content)
            return;
        m_content->applyLook();
        m_content->requestPaint();
        updateGlass();
    });
    m_styleChanged = m_shell->styleChanged.connect([this] { updateGlass(); });
    if (ui::Application *application = ui::Application::instance())
        m_languageChanged = application->languageChanged.connect([this] { retranslate(); });
}

CalendarPopup::~CalendarPopup()
{
    *m_alive = false;
    m_tick.stop();
    m_themeChanged.reset();
    m_languageChanged.reset();
    m_styleChanged.reset();
    m_open = false;
    if (m_window) {
        m_window->hide();
        m_window.reset();
    }
    m_content = nullptr;
}

bool CalendarPopup::hasPanel(Panel panel) const
{
    return panel == Panel::Calendar;
}

bool CalendarPopup::isOpen(Panel panel) const
{
    return panel == Panel::Calendar && m_open;
}

void CalendarPopup::openPanel(Panel panel, ShellWindow *bar, const base::Rect &anchor)
{
    if (panel != Panel::Calendar || m_open)
        return;
    open(bar, anchor);
}

void CalendarPopup::closePanels()
{
    close();
}

void CalendarPopup::open(ShellWindow *bar, const base::Rect &anchor)
{
    if (!bar || !bar->window())
        return;
    const base::Point barOrigin = bar->geometry().topLeft();
    const Shell::Output *output = m_shell->output(bar->outputName());
    const base::Rect screen = output ? output->bounds : base::Rect(0, 0, 1440, 960);
    constexpr int kMargin = 6;
    const int width = int(kWidth);
    const int height = int(kHeight);
    const int right = barOrigin.x() + anchor.x() + anchor.width();
    const int minX = screen.x() + kMargin;
    const int maxX = std::max(minX, screen.x() + screen.width() - width - kMargin);
    const int minY = screen.y() + kMargin;
    const int maxY = std::max(minY, screen.y() + screen.height() - height - kMargin);
    const int x = std::clamp(right - width, minX, maxX);
    const int y = std::clamp(barOrigin.y() + bar->geometry().height() + kMargin, minY, maxY);

    ui::PopupPlacement placement;
    placement.anchorRect = {double(x - barOrigin.x()), double(y - barOrigin.y()), 1, 1};
    placement.anchor = ui::PopupAnchor::TopLeft;
    placement.gravity = ui::PopupAnchor::BottomRight;
    placement.flipX = placement.flipY = placement.slide = false;
    m_window = ui::Window::createPopup(bar->window(), placement, true);
    auto content = std::make_unique<Content>(this);
    m_content = content.get();
    m_window->setContentView(std::move(content));
    m_window->resize({double(width), double(height)});
    m_window->onCloseRequested = [this] {
        const std::shared_ptr<bool> alive = m_alive;
        core::mainLoop()->post([this, alive] {
            if (*alive)
                close();
        });
    };
    m_window->addShortcut(ui::NoModifier, ui::key::Escape, [this] {
        const std::shared_ptr<bool> alive = m_alive;
        core::mainLoop()->post([this, alive] {
            if (*alive)
                close();
        });
    });

    const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(nowSeconds());
    m_content->setNow(base::Locale(m_menuBar->timeLocale()), now);
    m_content->showMonth(now.date.year, now.date.month);
    m_window->show();
    m_open = true;
    updateGlass();
    m_tick.start();
    panelsChanged();
}

void CalendarPopup::close()
{
    if (!m_open)
        return;
    m_open = false;
    m_tick.stop();
    m_content = nullptr;
    if (m_window) {
        std::shared_ptr<ui::Window> doomed(std::move(m_window));
        doomed->hide();
        // Not from inside its own event handling.
        core::mainLoop()->post([doomed] {});
    }
    panelsChanged();
}

void CalendarPopup::openDateTimeSettings()
{
    close();
    m_shell->openSettings({"-m", "datetime"});
}

void CalendarPopup::updateNow()
{
    if (!m_content)
        return;
    m_content->setNow(base::Locale(m_menuBar->timeLocale()), base::DateTime::fromSecondsSinceEpoch(nowSeconds()));
}

void CalendarPopup::updateGlass()
{
    if (!m_window || !m_shell->host())
        return;
    ShellWindow *window = m_shell->host()->windowFor(static_cast<ui::EmbeddedWindow *>(m_window.get()));
    if (!window)
        return;
    const bool dark = ui::Theme::current().darkMode;
    render::GlassParams glass = dark ? popupGlass(0.17, 0.17, 0.19, 0.6) : popupGlass(1, 1, 1, 0.6);
    glass = componentGlass(ShellComponent::MenubarPanel, glass, dark);
    const double radius = componentRadius(ShellComponent::MenubarPanel, 16);
    window->setBackgroundBlur(base::Rect(0, 0, int(kWidth), int(kHeight)), int(std::lround(radius)), glass);
}

void CalendarPopup::retranslate()
{
    if (m_content)
        m_content->retranslate();
}

} // namespace viginity::shell
