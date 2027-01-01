// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/dbus.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

class AppChooserRequest;

// org.freedesktop.impl.portal.AppChooser: shows the desktop's own chooser
// for the applications that can open a URI, so OpenURI works without a GTK
// backend and the user can make the pick the default for the type.
class AppChooserPortal
{
public:
    // `helper` is the chooser program; empty uses the installed one.
    // `defaultList` is the mimeapps.list a remembered choice is written to;
    // empty is the user's own.
    explicit AppChooserPortal(viginity::base::dbus::Connection *bus, std::string helper = {},
                              std::string defaultList = {});
    ~AppChooserPortal();

    bool publish();

    uint32_t version() const { return 2; }

    const std::string &helper() const { return m_helper; }
    const std::string &defaultList() const { return m_defaultList; }

private:
    friend class AppChooserRequest;

    void choose(viginity::base::dbus::MethodCall &call);
    void updateChoices(viginity::base::dbus::MethodCall &call);
    // Destroys the request on the next loop turn.
    void deleteLater(AppChooserRequest *request);

    viginity::base::dbus::Connection *m_bus;
    viginity::base::dbus::Object m_object;
    std::string m_helper;
    std::string m_defaultList;
    std::map<AppChooserRequest *, std::unique_ptr<AppChooserRequest>> m_requests;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
