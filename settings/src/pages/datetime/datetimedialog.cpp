// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/datetime/datetimedialog.h"

#include <algorithm>
#include <optional>
#include <vector>

#include "base/i18n.h"
#include "base/locale.h"
#include "ui/cell_layout.h"
#include "ui/color_provider.h"
#include "ui/dialog_window.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/row_combo_box.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/view.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"

using namespace viginity;
using namespace viginity::ui;
using viginity::i18n::tr;

namespace settings {

static constexpr double kWidth = 440;
static constexpr double kFieldWidth = 140;

static int parseField(const std::string& text)
{
    if (text.empty() || text.size() > 4)
        return -1;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9')
            return -1;
        value = value * 10 + (c - '0');
    }
    return value;
}

static std::string padded(int value, int width)
{
    if (value < 0)
        return {};
    std::string text = std::to_string(value);
    if (int(text.size()) < width)
        text.insert(0, size_t(width - text.size()), '0');
    return text;
}

DateTimeDialog::DateTimeDialog(SettingsWindow& parent, TimeSettings& time, std::string zoneId)
    : m_window(parent)
    , m_time(time)
    , m_zoneId(std::move(zoneId))
{
    build();
    setDateTime(LocalDateTime::now(m_zoneId));
    if (!m_time.available()) {
        m_message = tr("Time settings are unavailable.");
        update();
    }
}

DateTimeDialog::~DateTimeDialog()
{
    *m_alive = false;
    if (m_dialog) {
        m_dialog->canClose = nullptr;
        m_dialog->onClosed = nullptr;
    }
}

Window* DateTimeDialog::window() const
{
    return m_dialog ? m_dialog->window() : nullptr;
}

bool DateTimeDialog::isOpen() const
{
    return m_dialog && m_dialog->isOpen();
}

void DateTimeDialog::show()
{
    if (!isOpen())
        return;
    m_dialog->show();
    m_day->setFocus();
}

void DateTimeDialog::close()
{
    if (m_dialog)
        m_dialog->close();
}

void DateTimeDialog::build()
{
    m_dialog = std::make_unique<FormDialog>(m_window, tr("Set Date & Time"), kWidth);
    m_dialog->canClose = [this] { return !m_busy; };
    m_dialog->onClosed = [this] {
        if (onClosed)
            onClosed();
    };
    ColumnLayout* content = m_dialog->content();

    Card* form = content->addChild<Card>(Card::Style::List);

    const auto addField = [this, form](const char* label, const char* name, int digits) {
        TextFieldRow* row = form->addChild<TextFieldRow>(label, kFieldWidth);
        TextField* field = row->field();
        field->setName(name);
        field->setMaximumLength(size_t(digits));
        field->setValidator([](const std::string& text) {
            return std::all_of(text.begin(), text.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
        });
        field->onTextChanged = [this] {
            if (!m_updating) {
                m_message.clear();
                update();
            }
        };
        field->onAccepted = [this] { apply(); };
        return field;
    };

    m_day = addField(tr("Day"), "datetime:day", 2);
    ComboRow* monthRow = form->addChild<ComboRow>(tr("Month"));
    m_month = monthRow->control();
    m_month->setName("datetime:month");
    std::vector<std::string> months;
    for (int month = 1; month <= 12; ++month)
        months.push_back(base::Locale::system().standaloneMonthName(month, base::Locale::FormatType::Long));
    m_month->setItems(months);
    m_month->onActivated = [this](int) {
        m_message.clear();
        update();
    };
    m_year = addField(tr("Year"), "datetime:year", 4);
    m_hour = addField(tr("Hour"), "datetime:hour", 2);
    m_minute = addField(tr("Minute"), "datetime:minute", 2);
    m_second = addField(tr("Second"), "datetime:second", 2);

    m_previewLabel = content->addChild<Label>();
    m_previewLabel->setName("datetime:preview");
    m_previewLabel->setFontSize(metrics::points(13));
    m_previewLabel->setWeight(500);
    m_previewLabel->setTextAlignment(Label::TextAlignment::Center);
    m_previewLabel->setWrap(true);
    m_previewLabel->setLayoutHints({.fillWidth = true});

    m_note = content->addChild<Footnote>();
    m_note->setName("datetime:note");

    m_messageLabel = content->addChild<Footnote>();
    m_messageLabel->setName("datetime:message");
    m_messageLabel->setColor(accent::red);
    m_messageLabel->setVisible(false);

    RowLayout* buttons = m_dialog->addButtonRow();
    buttons->setLayoutHints({.fillWidth = true});
    m_now = buttons->addChild<DialogButton>(tr("Now"));
    m_now->setName("datetime:nowButton");
    m_now->onClicked = [this] { setNow(); };
    buttons->addChild<View>()->setLayoutHints({.fillWidth = true});
    m_cancel = buttons->addChild<DialogButton>(tr("Cancel"));
    m_cancel->setName("datetime:cancel");
    m_cancel->onClicked = [this] { m_dialog->requestClose(); };
    m_set = buttons->addChild<DialogButton>(tr("Set"), true);
    m_set->setName("datetime:set");
    m_set->onClicked = [this] { apply(); };
}

LocalDateTime DateTimeDialog::dateTime() const
{
    LocalDateTime value;
    value.year = parseField(m_year->text());
    value.month = m_month->currentIndex() + 1;
    value.day = parseField(m_day->text());
    value.hour = parseField(m_hour->text());
    value.minute = parseField(m_minute->text());
    value.second = parseField(m_second->text());
    return value;
}

bool DateTimeDialog::isValid() const
{
    return dateTime().resolve(m_zoneId).has_value();
}

void DateTimeDialog::setDateTime(const LocalDateTime& dateTime)
{
    if (!m_dialog)
        return;
    m_updating = true;
    m_day->setText(padded(dateTime.day, 2));
    m_month->setCurrentIndex(dateTime.month >= 1 && dateTime.month <= 12 ? dateTime.month - 1 : -1);
    m_year->setText(padded(dateTime.year, 4));
    m_hour->setText(padded(dateTime.hour, 2));
    m_minute->setText(padded(dateTime.minute, 2));
    m_second->setText(padded(dateTime.second, 2));
    m_updating = false;
    m_message.clear();
    update();
}

void DateTimeDialog::setNow()
{
    if (!m_dialog || m_busy)
        return;
    setDateTime(LocalDateTime::now(m_zoneId));
}

void DateTimeDialog::update()
{
    if (!m_dialog)
        return;
    const LocalDateTime value = dateTime();
    const std::optional<LocalDateTime::Moment> moment = value.resolve(m_zoneId);
    if (moment) {
        const base::Locale& locale = base::Locale::system();
        const base::CalendarDate date{value.year, value.month, value.day};
        const base::ClockTime time{value.hour, value.minute, value.second};
        const std::string timeFormat = m_time.twentyFour() ? "HH:mm:ss" : "h:mm:ss Ap";
        m_preview = locale.toString(date, base::Locale::FormatType::Long) + " · " + locale.toString(time, timeFormat);
    } else {
        m_preview.clear();
    }
    m_previewLabel->setText(m_preview.empty() ? tr("Enter a valid date and time.") : m_preview);
    m_previewLabel->setColor(m_preview.empty() ? std::optional<ColorRecipe>(ColorId::DisabledText) : std::nullopt);
    m_note->setText(m_time.useNtp() ? tr("Setting the date and time turns off automatic sync.")
                                    : tr("Automatic sync is off. The clock is set manually."));
    m_messageLabel->setText(m_message);
    m_messageLabel->setVisible(!m_message.empty());
    m_day->setEnabled(!m_busy);
    m_month->setEnabled(!m_busy);
    m_year->setEnabled(!m_busy);
    m_hour->setEnabled(!m_busy);
    m_minute->setEnabled(!m_busy);
    m_second->setEnabled(!m_busy);
    m_now->setEnabled(!m_busy);
    m_cancel->setEnabled(!m_busy);
    m_set->setEnabled(!m_busy && !m_preview.empty() && m_time.available());
}

void DateTimeDialog::setBusy(bool busy)
{
    m_busy = busy;
    update();
}

void DateTimeDialog::apply()
{
    if (!m_dialog || m_busy)
        return;
    const LocalDateTime value = dateTime();
    if (!value.resolve(m_zoneId)) {
        m_message = tr("Enter a valid date and time.");
        update();
        return;
    }
    m_message.clear();
    setBusy(true);
    std::shared_ptr<bool> alive = m_alive;
    m_time.setManualDateTime(value, m_zoneId, [this, alive](const std::string& error) {
        if (!*alive)
            return;
        setBusy(false);
        if (!error.empty()) {
            m_message = error;
            update();
            return;
        }
        close();
    });
}

} // namespace settings
