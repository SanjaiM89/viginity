// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <vector>

#include "base/signal.h"
#include "viginity/bluez/bluetooth_object.h"

namespace viginity::ui {
class DialogButton;
class DialogWindow;
class Window;
}

namespace settings {

class InfoRow;
class SwitchRow;

// An adapter's address, power, visibility and pairing.
class AdapterDetailsDialog
{
public:
    AdapterDetailsDialog(viginity::ui::Window* parent, std::shared_ptr<viginity::bluez::BluetoothObject> adapter);
    ~AdapterDetailsDialog();

    void show();

private:
    void update();

    std::shared_ptr<viginity::bluez::BluetoothObject> m_adapter;
    std::unique_ptr<viginity::ui::DialogWindow> m_dialog;
    InfoRow* m_address;
    SwitchRow* m_powered;
    SwitchRow* m_discoverable;
    SwitchRow* m_pairable;
    viginity::base::Subscription m_changed;
};

// A device's type, model, version and address, its trust and block
// switches, and forgetting it.
class DeviceDetailsDialog
{
public:
    DeviceDetailsDialog(viginity::ui::Window* parent, std::shared_ptr<viginity::bluez::BluetoothObject> device);
    ~DeviceDetailsDialog();

    void show();

private:
    void update();

    std::shared_ptr<viginity::bluez::BluetoothObject> m_device;
    std::unique_ptr<viginity::ui::DialogWindow> m_dialog;
    InfoRow* m_type;
    InfoRow* m_model;
    InfoRow* m_version;
    InfoRow* m_address;
    SwitchRow* m_trusted;
    SwitchRow* m_blocked;
    viginity::ui::DialogButton* m_forget;
    // The Device Information service shows up once the device's services resolve.
    bool m_servicesResolved = false;
    viginity::base::Subscription m_changed;
};

} // namespace settings
