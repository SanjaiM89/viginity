#pragma once

#include "base/dbus.h"

#include <cstdint>
#include <string>

class SettingsPortal
{
public:
    // `servicesConfig` is viginity-services' settings file, read once for
    // the dark mode until the live value arrives.
    SettingsPortal(viginity::base::dbus::Connection *bus, const std::string &servicesConfig);

    bool publish();

    uint32_t version() const { return 1; }

private:
    void readAll(viginity::base::dbus::MethodCall &call) const;
    void read(viginity::base::dbus::MethodCall &call) const;
    void setDarkMode(bool darkMode);
    void refreshAppearance();

    viginity::base::dbus::Connection *m_bus;
    viginity::base::dbus::Object m_object;
    viginity::base::dbus::Proxy m_appearance;
    viginity::base::dbus::Match m_darkModeChanged;
    viginity::base::dbus::NameWatch m_appearanceOwner;
    viginity::base::dbus::PendingCall m_refresh;
    uint32_t m_colorScheme = 2;
};
