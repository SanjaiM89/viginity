// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "base/locale.h"
#include "base/signal.h"
#include "base/timer.h"
#include "viginity/timedate/time_date.h"
#include "pages/datetime/datetimedialog.h"
#include "pages/datetime/time.h"
#include "pages/datetime/timezonedialog.h"
#include "pages/datetime/timezonemap.h"
#include "ui/cell_layout.h"
#include "ui/switch.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace viginity;
using namespace viginity::ui;
using viginity::i18n::tr;

namespace settings {

namespace {

class DateTimePage : public Page
{
public:
    explicit DateTimePage(SettingsWindow& window)
        : Page(window, tr("Date & Time"))
        , m_timeDate(timeDateBus())
        , m_time(m_timeDate)
        , m_map(m_timeDate)
    {
        ColumnLayout* section = content()->addChild<ColumnLayout>();
        section->setSpacing(metrics::sectionLabelSpacing);
        section->setLayoutHints({.fillWidth = true});

        Card* card = section->addChild<Card>(Card::Style::List);
        m_now = card->addChild<NavigationItem>(tr("Date & time"));
        m_now->setName("datetime:now");
        m_now->onClicked = [this] {
            if (m_dateTimeDialog)
                return;
            m_dateTimeDialog = std::make_unique<DateTimeDialog>(settingsWindow(), m_time, m_map.currentTimeZoneId());
            m_dateTimeDialog->onClosed = [this] { disposeDialog(m_dateTimeDialog); };
            m_dateTimeDialog->show();
        };
        m_autoSync = card->addChild<SwitchRow>(tr("Auto sync"));
        // Greyed out, with the note below, when no NTP service is installed.
        m_autoSync->setEnabled(m_time.canNtp());
        m_autoSync->control()->setName("datetime:autosync");
        m_autoSync->onToggled = [this](bool checked) { m_time.setUseNtp(checked); };
        m_twentyFour = card->addChild<SwitchRow>(tr("24-hour time"));
        m_twentyFour->control()->setName("datetime:twentyfour");
        m_twentyFour->onToggled = [this](bool checked) { m_time.setTwentyFour(checked); };
        m_timeZone = card->addChild<NavigationItem>(tr("Time zone"));
        m_timeZone->setName("datetime:timezone");
        m_timeZone->onClicked = [this] {
            if (m_dialog)
                return;
            m_dialog = std::make_unique<TimeZoneDialog>(settingsWindow(), m_map);
            m_dialog->onClosed = [this] { disposeDialog(m_dialog); };
            m_dialog->show();
        };

        Footnote* note = section->addChild<Footnote>(
                tr("Unable to use auto sync. Please ensure your NTP service is installed."));
        note->setVisible(!m_time.canNtp());
        m_manualNote = section->addChild<Footnote>(tr("Automatic sync is off. The clock is set manually."));
        m_manualNote->setName("datetime:manual");

        m_subscriptions.push_back(m_time.useNtpChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_time.twentyFourChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_map.currentTimeZoneChanged.connect([this] { update(); }));

        m_tick.setInterval(std::chrono::seconds(1));
        m_tick.onTimeout = [this] { updateClock(); };
        m_tick.start();
        update();
    }

private:
    void update()
    {
        m_autoSync->setChecked(m_time.useNtp());
        m_twentyFour->setChecked(m_time.twentyFour());
        m_timeZone->setValue(m_map.currentTimeZone());
        m_manualNote->setVisible(m_time.canNtp() && !m_time.useNtp());
        updateClock();
    }

    void updateClock()
    {
        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::system_clock::now().time_since_epoch())
                                 .count();
        const LocalDateTime local = LocalDateTime::at(now, m_map.currentTimeZoneId());
        const base::Locale& locale = base::Locale::system();
        const std::string date
                = locale.toString(base::CalendarDate{local.year, local.month, local.day}, base::Locale::FormatType::Short);
        const std::string time = locale.toString(base::ClockTime{local.hour, local.minute, local.second},
                                                 base::Locale::FormatType::Short);
        const std::string value = date + ", " + time;
        if (value != m_clock) {
            m_clock = value;
            m_now->setValue(m_clock);
        }
    }

    timedate::TimeDate m_timeDate;
    TimeSettings m_time;
    TimeZoneMap m_map;
    std::vector<base::Subscription> m_subscriptions;
    base::Timer m_tick;
    NavigationItem* m_now;
    SwitchRow* m_autoSync;
    SwitchRow* m_twentyFour;
    NavigationItem* m_timeZone;
    Footnote* m_manualNote;
    std::string m_clock;
    std::unique_ptr<DateTimeDialog> m_dateTimeDialog;
    std::unique_ptr<TimeZoneDialog> m_dialog;
};

} // namespace

static const PageRegistration registration("datetime", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DateTimePage>(window);
});

} // namespace settings
