// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "common/installer.h"
#include "common/partitioning.h"

#include "base/dbus.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct DiskInfo
{
    std::string path;
    std::string model;
    uint64_t size = 0;
    bool removable = false;
};

// The installer service on the system bus, which does the work as root. While
// it installs, the display stays on through the session's screen saver.
class Backend
{
public:
    explicit Backend(viginity::base::dbus::Connection* systemBus,
                     viginity::base::dbus::Connection* sessionBus = nullptr);
    ~Backend();

    // The disks, or the error that kept them back.
    void loadDisks(std::function<void(std::vector<DiskInfo> disks, std::string error)> done);
    // The disk's partitions and the file systems that can be made, or the
    // error that kept them back.
    void loadLayout(const std::string& disk,
                    std::function<void(installer::DiskLayout layout, std::vector<std::string> fileSystems,
                                       std::string error)> done);
    // The session's keyboard layout, empty when it is not known.
    void loadKeyboardLayout(std::function<void(const std::string& layout)> done);
    // Starts the installation, with the session's keyboard layout when the
    // options have none; an error when it could not start.
    void install(const installer::Options& options, std::function<void(std::string error)> done);
    bool isRunning() const { return m_running; }

    // While installing.
    std::function<void(const std::string& stage, double fraction)> onProgress;
    std::function<void(bool success, const std::string& error)> onFinished;

private:
    void sendInstall(const installer::Options& options, std::function<void(std::string error)> done);
    void finish(bool success, const std::string& error);
    void keepDisplayOn(bool on);

    viginity::base::dbus::Connection* m_bus;
    std::unique_ptr<viginity::base::dbus::Proxy> m_proxy;
    viginity::base::dbus::PendingCall m_disksCall;
    viginity::base::dbus::PendingCall m_layoutCall;
    viginity::base::dbus::PendingCall m_fileSystemsCall;
    std::unique_ptr<viginity::base::dbus::Proxy> m_keyboard;
    viginity::base::dbus::PendingCall m_keyboardCall;
    viginity::base::dbus::PendingCall m_installCall;
    viginity::base::dbus::Match m_progress;
    viginity::base::dbus::Match m_finished;
    viginity::base::dbus::NameWatch m_owner;
    std::string m_ownerName;
    std::unique_ptr<viginity::base::dbus::Proxy> m_screenSaver;
    viginity::base::dbus::PendingCall m_screenSaverCall;
    uint32_t m_screenSaverCookie = 0;
    bool m_running = false;
};
