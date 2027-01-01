#ifndef VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_UI_H_
#define VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_UI_H_

#include <memory>

#include "shell/shell.h"
#include "shell/menubar/menu_bar_panels.h"

namespace viginity::shell {

class Notifications;

// Replaces the old built-in NotificationPopups and NotificationCentre views in
// the compositor: owns the D-Bus notification backend + DynamicIslandBridge
// and routes menu-bar clock clicks to the external Rust Dynamic Island.
class DynamicIslandUi : public Component, public MenuBarPanels
{
public:
    explicit DynamicIslandUi(std::unique_ptr<Notifications> notifications);
    ~DynamicIslandUi() override;

    bool registerServices();
    Notifications &notifications() const { return *m_notifications; }

    // --- MenuBarPanels: forward clock toggle to the Dynamic Island ---
    bool hasPanel(Panel panel) const override;
    void openPanel(Panel panel, ShellWindow *bar, const base::Rect &anchor) override;
    void closePanels() override;
    bool isOpen(Panel panel) const override;

private:
    std::unique_ptr<Notifications> m_notifications;
};

} // namespace viginity::shell

#endif // VIGINITY_SHELL_NOTIFICATION_DYNAMIC_ISLAND_UI_H_
