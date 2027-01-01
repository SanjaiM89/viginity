// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "session/activation_service.h"

#include <cerrno>
#include <cstdint>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#include "base/logging.h"
#include "core/main_loop.h"

#ifndef VIGINITY_PORTAL_EXECUTABLE
#define VIGINITY_PORTAL_EXECUTABLE "/usr/libexec/xdg-desktop-portal"
#endif

namespace viginity::session {

namespace dbus = base::dbus;

namespace {

constexpr auto kService = "org.viginity.Activation1";
constexpr auto kPath = "/org/viginity/Activation1";

const base::LogCategory &logs()
{
    return base::LogCategory::defaultCategory();
}

} // namespace

ActivationService::ActivationService(TokenSource createToken, std::string portalExecutable,
                                     dbus::Connection *bus)
    : m_createToken(std::move(createToken))
    , m_portalExecutable(portalExecutable.empty() ? installedPortal() : std::move(portalExecutable))
    , m_bus(bus ? bus : dbus::Connection::session(core::mainLoop()))
{
}

ActivationService::~ActivationService()
{
    if (m_registered)
        m_bus->releaseName(kService);
}

std::string ActivationService::installedPortal()
{
    return VIGINITY_PORTAL_EXECUTABLE;
}

bool ActivationService::registerService()
{
    if (m_registered)
        return true;
    if (!m_bus) {
        CF_WARNING(logs()) << "Cannot export the activation service: no session bus";
        return false;
    }

    auto object = std::make_unique<dbus::Object>(m_bus, kPath, kService);
    object->addMethod("CreateToken", "", "s",
                      [this](dbus::MethodCall &call) { createToken(call); },
                      dbus::ArgumentNames{{}, {"token"}});
    if (!object->publish()) {
        CF_WARNING(logs()) << "Cannot export the activation service";
        return false;
    }
    if (!m_bus->requestName(kService, dbus::Connection::DoNotQueue)) {
        CF_WARNING(logs()) << "Cannot own the activation service";
        return false;
    }

    m_object = std::move(object);
    m_registered = true;
    return true;
}

bool ActivationService::isTrusted(pid_t pid) const
{
    if (pid <= 0)
        return false;

    const std::string link = "/proc/" + std::to_string(pid) + "/exe";
    char buffer[PATH_MAX + 1];
    const ssize_t length = ::readlink(link.c_str(), buffer, sizeof(buffer) - 1);
    if (length <= 0)
        return false;
    buffer[length] = '\0';
    if (m_portalExecutable != buffer)
        return false;

    struct stat info {};
    if (::stat(m_portalExecutable.c_str(), &info) != 0)
        return false;
    // A user-writable copy of the portal must not pass for the real one.
    return S_ISREG(info.st_mode) && info.st_uid == 0 && !(info.st_mode & (S_IWGRP | S_IWOTH));
}

void ActivationService::createToken(dbus::MethodCall &call)
{
    const std::string sender = call.message().sender();
    pid_t pid = 0;
    const dbus::Reply reply = m_bus->call(
            m_bus->newMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                 "org.freedesktop.DBus", "GetConnectionUnixProcessID")
                    .append(sender));
    if (const auto value = reply.value<uint32_t>())
        pid = pid_t(*value);
    if (!isTrusted(pid)) {
        CF_WARNING(logs()) << "Refusing an activation token to" << sender << "pid" << pid;
        call.replyError("org.freedesktop.DBus.Error.AccessDenied",
                        "Only the desktop portal may create activation tokens");
        return;
    }

    std::string token = m_createToken ? m_createToken() : std::string();
    if (token.empty()) {
        call.replyError("org.freedesktop.DBus.Error.Failed",
                        "Cannot create an activation token");
        return;
    }
    call.reply(token);
}

} // namespace viginity::session
