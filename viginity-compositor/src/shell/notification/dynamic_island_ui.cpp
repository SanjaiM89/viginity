#include "shell/notification/dynamic_island_ui.h"

#include "shell/notification/dynamic_island_bridge.h"
#include "shell/notification/notifications.h"

namespace viginity::shell {

DynamicIslandUi::DynamicIslandUi(std::unique_ptr<Notifications> notifications)
    : m_notifications(std::move(notifications))
{
}

DynamicIslandUi::~DynamicIslandUi() = default;

bool DynamicIslandUi::registerServices()
{
    return m_notifications->registerServices();
}

bool DynamicIslandUi::hasPanel(Panel panel) const
{
    return panel == Panel::NotificationCenter;
}

void DynamicIslandUi::openPanel(Panel panel, ShellWindow *, const base::Rect &)
{
    if (panel != Panel::NotificationCenter)
        return;
    if (auto *bridge = m_notifications->bridge())
        bridge->requestToggle();
}

void DynamicIslandUi::closePanels()
{
    if (auto *bridge = m_notifications->bridge())
        bridge->requestCollapse();
}

bool DynamicIslandUi::isOpen(Panel) const
{
    return false;
}

} // namespace viginity::shell
