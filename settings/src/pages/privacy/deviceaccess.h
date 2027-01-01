// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/dbus.h"
#include "widgets/sections.h"

namespace settings {

class Card;
class NoteCard;
class SwitchRow;

class DeviceAccess : public Section
{
public:
    explicit DeviceAccess(viginity::base::dbus::Connection* bus);

private:
    void reload();
    void setAvailable(bool available);

    viginity::base::dbus::Proxy m_service;
    viginity::base::dbus::NameWatch m_watch;
    viginity::base::dbus::PendingCall m_reload;
    Card* m_card;
    SwitchRow* m_camera;
    SwitchRow* m_microphone;
    NoteCard* m_unavailable;
    Footnote* m_note;
};

} // namespace settings
