// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "session/desks_service.h"

#include <utility>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/logging.h"
#include "core/main_loop.h"
#include "wm/desks/desk.h"

namespace viginity::session {

namespace dbus = base::dbus;
using viginity::i18n::format;
using viginity::i18n::tr;

namespace {

constexpr auto kService = "org.viginity.Desks";
constexpr auto kPath = "/org/viginity/Desks";

const base::LogCategory &logs()
{
    return base::LogCategory::defaultCategory();
}

} // namespace

DesksService::DesksService(wm::DesksController *desks, dbus::Connection *bus)
    : m_desks(desks)
    , m_bus(bus ? bus : dbus::Connection::session(core::mainLoop()))
{
}

DesksService::~DesksService()
{
    if (!m_registered)
        return;
    m_desks->removeObserver(this);
    m_bus->releaseName(kService);
}

bool DesksService::registerService()
{
    if (m_registered)
        return true;
    if (!m_bus) {
        CF_WARNING(logs()) << "Cannot export the desks service: no session bus";
        return false;
    }

    auto object = std::make_unique<dbus::Object>(m_bus, kPath, kService);
    object->addProperty("Count", [this] { return count(); });
    object->addProperty("Active", [this] { return active(); });
    object->addProperty("Names", [this] { return names(); });
    object->addProperty("CanAdd", [this] { return canAdd(); });
    object->addProperty("CanRemove", [this] { return canRemove(); });
    object->addProperty("Busy", [this] { return busy(); });
    object->addProperty("Max", [this] { return maximum(); });
    object->addMethod("addDesk", [this] { return addDesk(); },
                      dbus::ArgumentNames{{}, {"index"}});
    object->addMethod("removeDesk", [this](int32_t index) { return removeDesk(index); },
                      dbus::ArgumentNames{{"index"}, {"removed"}});
    object->addMethod("activateDesk", [this](int32_t index) { return activateDesk(index); },
                      dbus::ArgumentNames{{"index"}, {"activated"}});
    object->addMethod("setDeskName",
                      [this](int32_t index, const std::string &name) {
                          return setDeskName(index, name);
                      },
                      dbus::ArgumentNames{{"index", "name"}, {"renamed"}});
    object->addMethod("moveDesk", [this](int32_t from, int32_t to) { return moveDesk(from, to); },
                      dbus::ArgumentNames{{"from", "to"}, {"moved"}});
    object->addSignal("Changed", "");

    if (!object->publish()) {
        CF_WARNING(logs()) << "Cannot export the desks service";
        return false;
    }
    if (!m_bus->requestName(kService, dbus::Connection::DoNotQueue)) {
        CF_WARNING(logs()) << "Cannot own the desks service";
        return false;
    }

    m_desks->addObserver(this);
    m_object = std::move(object);
    m_registered = true;
    return true;
}

int32_t DesksService::count() const
{
    return int32_t(m_desks->desks().size());
}

int32_t DesksService::active() const
{
    return int32_t(m_desks->activeDeskIndex());
}

std::vector<std::string> DesksService::names() const
{
    std::vector<std::string> names;
    const auto &desks = m_desks->desks();
    names.reserve(desks.size());
    for (size_t i = 0; i < desks.size(); ++i) {
        const wm::Desk *desk = desks[i].get();
        if (!desk->name().empty())
            names.push_back(desk->name());
        else
            names.push_back(format(tr("Desk {number}"), {{"number", std::to_string(i + 1)}}));
    }
    return names;
}

bool DesksService::canAdd() const
{
    return m_desks->canCreateDesks();
}

bool DesksService::canRemove() const
{
    return m_desks->canRemoveDesks();
}

bool DesksService::busy() const
{
    return m_desks->areDesksBeingModified();
}

int32_t DesksService::maximum() const
{
    return int32_t(wm::DesksController::kMaxDesks);
}

int32_t DesksService::addDesk()
{
    if (busy())
        return -1;
    wm::Desk *desk = m_desks->newDesk(wm::DesksCreationRemovalSource::Api);
    if (!desk)
        return -1;
    const int32_t index = int32_t(m_desks->deskIndex(desk));
    // The controller is still marking itself modified while onDeskAdded runs,
    // so tell clients once more after it settles.
    notifyChanged();
    return index;
}

bool DesksService::removeDesk(int32_t index)
{
    if (busy())
        return false;
    wm::Desk *desk = m_desks->deskAt(index);
    if (!desk)
        return false;
    const size_t before = m_desks->desks().size();
    m_desks->removeDesk(desk, wm::DesksCreationRemovalSource::Api);
    notifyChanged();
    // Removing a desk other than the active one takes it out at once; the
    // active one first slides to its neighbour.
    return m_desks->desks().size() < before || m_desks->animation();
}

bool DesksService::activateDesk(int32_t index)
{
    if (busy())
        return false;
    wm::Desk *desk = m_desks->deskAt(index);
    if (!desk)
        return false;
    if (desk == m_desks->activeDesk())
        return true;
    m_desks->activateDesk(desk, wm::DesksSwitchSource::ApiSwitch);
    notifyChanged();
    return true;
}

bool DesksService::setDeskName(int32_t index, const std::string &name)
{
    wm::Desk *desk = m_desks->deskAt(index);
    if (!desk)
        return false;
    m_desks->setDeskName(desk, name);
    return true;
}

bool DesksService::moveDesk(int32_t from, int32_t to)
{
    if (busy())
        return false;
    const int32_t count = this->count();
    if (from < 0 || from >= count || to < 0 || to >= count)
        return false;
    if (from == to)
        return true;
    m_desks->reorderDesk(from, to);
    notifyChanged();
    return true;
}

void DesksService::notifyChanged()
{
    if (m_object)
        m_object->emitSignal("Changed");
}

void DesksService::onDeskSwitchAnimationFinished()
{
    notifyChanged();
    // The controller clears its animation once this returns, so the Busy
    // property still reads true above. Tell clients again after that.
    core::mainLoop()->post([this, alive = std::weak_ptr<int>(m_alive)] {
        if (alive.lock())
            notifyChanged();
    });
}

} // namespace viginity::session
