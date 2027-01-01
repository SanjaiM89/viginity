// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "appchooserportal.h"
#include "options.h"
#include "requestobject.h"

#include "base/logging.h"
#include "base/mime_apps.h"
#include "base/process.h"
#include "base/strings.h"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

using namespace viginity;
using base::dbus::MethodCall;
using base::dbus::Variant;
using base::dbus::VariantMap;

#ifndef APPCHOOSER_PATH
#define APPCHOOSER_PATH "/usr/libexec/viginity-appchooser"
#endif

static std::string installedHelper()
{
    const char *override = std::getenv("VIGINITY_APPCHOOSER");
    if (override && *override)
        return override;
    return APPCHOOSER_PATH;
}

// The desktop file id the portal speaks in, without the suffix the frontend
// adds when it launches the application.
static std::string choiceId(std::string id)
{
    static const std::string suffix = ".desktop";
    if (id.size() > suffix.size() && id.compare(id.size() - suffix.size(), suffix.size(), suffix) == 0)
        id.resize(id.size() - suffix.size());
    return id;
}

class AppChooserRequest
{
public:
    AppChooserRequest(AppChooserPortal *portal, const MethodCall &call, const std::string &path)
        : portal(portal)
        , bus(portal->m_bus)
        , call(call)
        , requester(call.message().sender())
        , path(path)
    {
    }

    bool exportObject()
    {
        object = exportRequest(bus, path, [this](MethodCall &close) { Close(close); });
        if (!object)
            return false;
        requesterWatch = watchRequester(bus, requester, [this] { finish(1); });
        return true;
    }

    void start(const std::string &parent, const std::string &contentType, const std::string &lastChoice,
               const std::string &description)
    {
        if (finished)
            return;

        std::vector<std::string> arguments;
        if (!contentType.empty())
            arguments.insert(arguments.end(), {"--content-type", contentType});
        if (!lastChoice.empty())
            arguments.insert(arguments.end(), {"--last-choice", lastChoice});
        if (!parent.empty())
            arguments.insert(arguments.end(), {"--parent-window", parent});
        if (!description.empty())
            arguments.insert(arguments.end(), {"--description", description});
        for (const std::string &choice : choices)
            arguments.insert(arguments.end(), {"--choice", choiceId(choice)});

        process = std::make_unique<base::Process>();
        process->onFinished = [this](int exitCode, bool crashed) {
            const std::string output = process ? process->standardOutput() : std::string();
            process.reset();
            readResult(output, exitCode, crashed);
        };
        if (!process->start(portal->helper(), arguments)) {
            CF_WARNING(base::LogCategory::defaultCategory())
                    << "Cannot start the application chooser:" << portal->helper();
            finish(2);
        }
    }

    void finish(uint32_t response, const VariantMap &results = {})
    {
        if (finished)
            return;
        finished = true;
        if (process) {
            process->terminate();
            process.reset();
        }
        object.reset();
        call.reply(response, results);
        portal->deleteLater(this);
    }

    void Close(MethodCall &close)
    {
        if (close.message().sender() != requester) {
            close.replyError("org.freedesktop.DBus.Error.AccessDenied",
                             "Only the requesting service may close this dialog");
            return;
        }
        finish(1);
    }

private:
    // The helper prints "choice=<desktop id>" and "set-default=<0|1>", one
    // per line. Nothing is a cancel; a crash or a missing choice is an error.
    void readResult(const std::string &output, int exitCode, bool crashed)
    {
        if (finished)
            return;

        std::string choice;
        bool makeDefault = false;
        size_t position = 0;
        while (position < output.size()) {
            const size_t end = output.find('\n', position);
            const std::string line = output.substr(position, end == std::string::npos ? std::string::npos : end - position);
            position = end == std::string::npos ? output.size() : end + 1;
            if (base::strings::startsWith(line, "choice="))
                choice = choiceId(line.substr(7));
            else if (base::strings::startsWith(line, "set-default="))
                makeDefault = line.substr(12) == "1";
        }

        if (choice.empty()) {
            // Closing the dialog is the user cancelling; a program that died
            // is a failure the frontend should report.
            finish(exitCode == 0 && !crashed ? 1 : 2);
            return;
        }

        if (makeDefault && !contentType.empty()) {
            const std::string desktopId = choice + ".desktop";
            if (!base::mimeapps::setDefault(portal->defaultList(), contentType, desktopId))
                CF_WARNING(base::LogCategory::defaultCategory())
                        << "Cannot make" << desktopId << "the default for" << contentType;
        }

        finish(0, VariantMap{{"choice", Variant(choice)}});
    }

public:
    AppChooserPortal *portal;
    base::dbus::Connection *bus;
    MethodCall call;
    std::string requester;
    std::string path;
    std::unique_ptr<base::dbus::Object> object;
    base::dbus::NameWatch requesterWatch;
    std::unique_ptr<base::Process> process;
    std::vector<std::string> choices;
    std::string contentType;
    bool finished = false;
};

AppChooserPortal::AppChooserPortal(base::dbus::Connection *bus, std::string helper, std::string defaultList)
    : m_bus(bus)
    , m_helper(helper.empty() ? installedHelper() : std::move(helper))
    , m_defaultList(defaultList.empty() ? base::mimeapps::userListPath() : std::move(defaultList))
    , m_object(bus, "/org/freedesktop/portal/desktop", "org.freedesktop.impl.portal.AppChooser")
{
    m_object.addProperty("version", [this] { return version(); });
    m_object.addMethod("ChooseApplication", "ossasa{sv}", "ua{sv}",
                       [this](MethodCall &call) { choose(call); },
                       {{"handle", "app_id", "parent_window", "choices", "options"}, {"response", "results"}});
    m_object.addMethod("UpdateChoices", "oas", "", [this](MethodCall &call) { updateChoices(call); },
                       {{"handle", "choices"}, {}});
}

AppChooserPortal::~AppChooserPortal() = default;

bool AppChooserPortal::publish()
{
    return m_object.publish();
}

void AppChooserPortal::choose(MethodCall &call)
{
    base::dbus::ObjectPath handle;
    std::string appId;
    std::string parentWindow;
    std::vector<std::string> choices;
    VariantMap options;
    call.read(handle, appId, parentWindow, choices, options);

    auto owned = std::make_unique<AppChooserRequest>(this, call, handle.path);
    if (!owned->exportObject()) {
        call.reply(uint32_t(2), VariantMap());
        return;
    }
    AppChooserRequest *request = owned.get();
    m_requests.emplace(request, std::move(owned));
    request->choices = std::move(choices);
    request->contentType = optionString(options, "content_type");

    std::string description = optionString(options, "filename");
    if (description.empty())
        description = optionString(options, "uri");
    if (description.empty())
        description = request->contentType;

    request->start(parentWindow, request->contentType, optionString(options, "last_choice"), description);
}

void AppChooserPortal::updateChoices(MethodCall &call)
{
    base::dbus::ObjectPath handle;
    std::vector<std::string> choices;
    call.read(handle, choices);

    const auto found = std::find_if(m_requests.begin(), m_requests.end(),
                                    [&handle](const auto &entry) { return entry.first->path == handle.path; });
    if (found != m_requests.end())
        found->first->choices = std::move(choices);
    call.reply();
}

void AppChooserPortal::deleteLater(AppChooserRequest *request)
{
    later(m_alive, [this, request] { m_requests.erase(request); });
}
