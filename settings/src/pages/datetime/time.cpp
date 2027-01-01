// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/datetime/time.h"

#include <chrono>
#include <ctime>
#include <stdexcept>

#include "base/i18n.h"
#include "base/paths.h"
#include "viginity/timedate/time_date.h"
#include "pages/language/region.h"

using namespace viginity;
using namespace viginity::base;
using viginity::i18n::tr;

namespace settings {

static dbus::Connection* s_bus = nullptr;

dbus::Connection* timeDateBus()
{
    return s_bus ? s_bus : dbus::Connection::system();
}

void setTimeDateBus(dbus::Connection* bus)
{
    s_bus = bus;
}

static const std::chrono::time_zone* locateZone(const std::string& id)
{
    try {
        return std::chrono::locate_zone(id);
    } catch (const std::runtime_error&) {
        return nullptr;
    }
}

static const std::chrono::time_zone* systemZone()
{
    try {
        return std::chrono::current_zone();
    } catch (const std::runtime_error&) {
        return nullptr;
    }
}

static const std::chrono::time_zone* resolveZone(const std::string& id)
{
    return id.empty() ? systemZone() : locateZone(id);
}

bool LocalDateTime::isValid() const
{
    if (year < 1970 || year > 9999 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23
        || minute < 0 || minute > 59 || second < 0 || second > 59)
        return false;
    return std::chrono::year_month_day{std::chrono::year{year}, std::chrono::month{unsigned(month)},
                                       std::chrono::day{unsigned(day)}}
            .ok();
}

std::optional<LocalDateTime::Moment> LocalDateTime::resolve(const std::string& zoneId) const
{
    if (!isValid())
        return std::nullopt;
    const std::chrono::time_zone* zone = resolveZone(zoneId);
    if (!zone)
        return std::nullopt;
    const std::chrono::local_days days{std::chrono::year{year} / std::chrono::month{unsigned(month)}
                                       / std::chrono::day{unsigned(day)}};
    const std::chrono::local_seconds local = days + std::chrono::hours{hour} + std::chrono::minutes{minute}
            + std::chrono::seconds{second};
    const std::chrono::local_info info = zone->get_info(local);
    // A time the clock repeats when it falls back is the first of the two; a
    // time it skips over when it springs forward uses the offset before the
    // change, as mktime() does.
    const std::chrono::sys_seconds sys{std::chrono::duration_cast<std::chrono::seconds>(local.time_since_epoch())
                                       - info.first.offset};
    return Moment{
            .usec = std::chrono::duration_cast<std::chrono::microseconds>(sys.time_since_epoch()).count(),
            .utcOffset = int(info.first.offset.count()),
            .abbreviation = info.first.abbrev,
            .zoneId = std::string(zone->name()),
    };
}

std::optional<int64_t> LocalDateTime::toUsec(const std::string& zoneId) const
{
    const std::optional<Moment> moment = resolve(zoneId);
    return moment ? std::optional<int64_t>(moment->usec) : std::nullopt;
}

LocalDateTime LocalDateTime::at(int64_t utcUsec, const std::string& zoneId)
{
    const std::chrono::sys_seconds sys{
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::microseconds(utcUsec))};
    const std::chrono::time_zone* zone = resolveZone(zoneId);
    if (!zone) {
        const std::time_t seconds = std::time_t(sys.time_since_epoch().count());
        std::tm tm{};
        localtime_r(&seconds, &tm);
        return {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec};
    }
    const auto local = zone->to_local(sys);
    const auto days = std::chrono::floor<std::chrono::days>(local);
    const std::chrono::year_month_day date{std::chrono::sys_days{days.time_since_epoch()}};
    const std::chrono::hh_mm_ss time{std::chrono::duration_cast<std::chrono::seconds>(local - days)};
    return {int(date.year()), int(unsigned(date.month())), int(unsigned(date.day())), int(time.hours().count()),
            int(time.minutes().count()), int(time.seconds().count())};
}

LocalDateTime LocalDateTime::now(const std::string& zoneId)
{
    const auto now = std::chrono::system_clock::now();
    return at(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count(), zoneId);
}

std::string TimeSettings::defaultConfigPath()
{
    return paths::viginityConfig("services");
}

TimeSettings::TimeSettings(timedate::TimeDate& timeDate, std::string configPath)
    : m_timeDate(timeDate)
    , m_configPath(std::move(configPath))
    , m_service(dbus::Connection::session(), "org.viginity.Services", "/org/viginity/Services/Language",
                "org.viginity.Services.Language")
    , m_available(timeDate.isAvailable())
    , m_canNtp(timeDate.canNtp())
    , m_useNtp(timeDate.ntp())
{
    m_twentyFour = Region::sessionLocale(m_configPath).usesTwentyFourHourTime();
    // A change made elsewhere, or the region's clock after a new region.
    m_changedMatch = m_service.onSignal("languageChanged", [this](const dbus::Message&) {
        const bool twentyFour = Region::sessionLocale(m_configPath).usesTwentyFourHourTime();
        if (twentyFour != m_twentyFour) {
            m_twentyFour = twentyFour;
            twentyFourChanged.emit();
        }
    });
    m_timeDateChanged = m_timeDate.changed.connect([this] {
        if (m_timeDate.ntp() != m_useNtp) {
            m_useNtp = m_timeDate.ntp();
            useNtpChanged.emit();
        }
    });
}

void TimeSettings::setUseNtp(bool enabled, std::function<void(const std::string& error)> done)
{
    if (m_useNtp == enabled) {
        if (done)
            done({});
        return;
    }
    m_useNtp = enabled;
    m_timeDate.setNtp(enabled, [this, enabled, done](const std::string& error) {
        // A cancelled or failed polkit prompt leaves timedated as it was.
        if (!error.empty() && m_useNtp == enabled) {
            m_useNtp = !enabled;
            useNtpChanged.emit();
        }
        if (done)
            done(error);
    });
    useNtpChanged.emit();
}

void TimeSettings::setManualDateTime(const LocalDateTime& dateTime, const std::string& zoneId,
                                     std::function<void(const std::string& error)> done)
{
    if (!m_available) {
        if (done)
            done(tr("Time settings are unavailable."));
        return;
    }
    const std::optional<int64_t> usec = dateTime.toUsec(zoneId);
    if (!usec) {
        if (done)
            done(tr("Invalid date and time"));
        return;
    }
    const auto setTime = [this, usec = *usec, done] {
        m_timeDate.setTime(usec, [done](const std::string& error) {
            if (done)
                done(error);
        });
    };
    if (!m_useNtp) {
        setTime();
        return;
    }
    // timedated refuses SetTime while network time is on: turn it off, then
    // set the clock once it is.
    setUseNtp(false, [this, setTime, done](const std::string& error) {
        if (!error.empty()) {
            if (done)
                done(error);
            return;
        }
        setTime();
    });
}

void TimeSettings::setTwentyFour(bool enabled)
{
    if (m_twentyFour == enabled)
        return;
    m_twentyFour = enabled;
    m_service.send("setTwentyFourHour", int32_t(enabled ? 2 : 1));
    twentyFourChanged.emit();
}

} // namespace settings
