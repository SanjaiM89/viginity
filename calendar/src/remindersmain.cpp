// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "calendarstore.h"
#include "reminderservice.h"

#include <base/dbus.h>
#include <base/event_loop.h>
#include <base/i18n.h>
#include <base/locale.h>
#include <base/session_language.h>


int main()
{
    viginity::base::Locale::setProcessLocale();
    viginity::i18n::setDomain("viginity-calendar");
    viginity::base::EventLoop loop;
    viginity::base::dbus::Connection* bus = viginity::base::dbus::Connection::session(&loop);
    if (!bus || !bus->requestName("org.viginity.CalendarReminders"))
        return 0;

    viginity::base::SessionLanguage language(bus);
    CalendarStore store;
    ReminderService service(&store, bus);

    // A wake from suspend checks at once rather than when the timer, which
    // stood still meanwhile, runs out.
    viginity::base::dbus::Match sleep;
    if (viginity::base::dbus::Connection* system = viginity::base::dbus::Connection::system(&loop)) {
        viginity::base::dbus::Proxy login(system, "org.freedesktop.login1", "/org/freedesktop/login1",
                                          "org.freedesktop.login1.Manager");
        sleep = login.onSignal("PrepareForSleep", [&service](const viginity::base::dbus::Message& message) {
            bool sleeping = true;
            if (message.read(sleeping) && !sleeping)
                service.check();
        });
    }
    store.loadAsync();
    return loop.run();
}
