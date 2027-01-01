// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "base/dbus.h"
#include "base/signal.h"

namespace viginity::timedate {
class TimeDate;
}

namespace settings {

// The system bus timedated is on; tests point it at their own.
viginity::base::dbus::Connection* timeDateBus();
void setTimeDateBus(viginity::base::dbus::Connection* bus);

// A wall-clock date and time in a time zone, as the manual date and time
// dialog edits it.
struct LocalDateTime
{
    int year = 0;
    // 1 to 12.
    int month = 0;
    // 1 to 31.
    int day = 0;
    // 0 to 23.
    int hour = 0;
    int minute = 0;
    int second = 0;

    // The moment the fields name, and the zone they were read in.
    struct Moment
    {
        // Microseconds since the Unix epoch.
        int64_t usec = 0;
        // Seconds east of UTC.
        int utcOffset = 0;
        // The zone's abbreviation at the moment, such as "+08" or "CEST".
        std::string abbreviation;
        // The zone's IANA id.
        std::string zoneId;
    };

    // The wall clock in `zoneId`, or the system's time zone while empty, at
    // the given microseconds since the Unix epoch.
    static LocalDateTime at(int64_t utcUsec, const std::string& zoneId = {});
    // The wall clock now, in `zoneId` or the system's time zone while empty.
    static LocalDateTime now(const std::string& zoneId = {});

    // Whether the fields name a real date and time.
    bool isValid() const;
    // The moment the fields name in `zoneId`, or the system's time zone
    // while empty; empty when they name none or the zone is unknown.
    std::optional<Moment> resolve(const std::string& zoneId = {}) const;
    std::optional<int64_t> toUsec(const std::string& zoneId = {}) const;

    bool operator==(const LocalDateTime&) const = default;
};

// Network time, through timedated, and the session's 24-hour clock, which
// viginity-services keeps with the region.
class TimeSettings
{
public:
    // Automatic keeps the clock with network time; Manual sets it by hand.
    enum class Mode {
        Automatic,
        Manual,
    };

    // `configPath` is viginity-services' settings.
    explicit TimeSettings(viginity::timedate::TimeDate& timeDate, std::string configPath = defaultConfigPath());

    Mode mode() const { return m_useNtp ? Mode::Automatic : Mode::Manual; }
    bool useNtp() const { return m_useNtp; }
    // Shows at once; a refused or cancelled password puts it back. Calls back
    // with the error, empty on success.
    void setUseNtp(bool enabled, std::function<void(const std::string& error)> done = {});
    // Automatic turns network time on; Manual turns it off.
    void setMode(Mode mode) { setUseNtp(mode == Mode::Automatic); }
    // Whether a network time service is installed.
    bool canNtp() const { return m_canNtp; }
    // Whether timedated answered when the settings were read.
    bool available() const { return m_available; }

    // Sets the clock by hand, in `zoneId` or the system's time zone while
    // empty. Network time is turned off first when it is on, as timedated
    // refuses SetTime while it is. Calls back with the error, empty on
    // success.
    void setManualDateTime(const LocalDateTime& dateTime, const std::string& zoneId = {},
                           std::function<void(const std::string& error)> done = {});

    // The choice made, else the region's clock.
    bool twentyFour() const { return m_twentyFour; }
    void setTwentyFour(bool enabled);

    static std::string defaultConfigPath();

    viginity::base::Signal<> useNtpChanged;
    viginity::base::Signal<> twentyFourChanged;

private:
    viginity::timedate::TimeDate& m_timeDate;
    viginity::base::Subscription m_timeDateChanged;
    std::string m_configPath;
    viginity::base::dbus::Proxy m_service;
    viginity::base::dbus::Match m_changedMatch;
    bool m_available;
    bool m_canNtp;
    bool m_useNtp;
    bool m_twentyFour;
};

} // namespace settings
