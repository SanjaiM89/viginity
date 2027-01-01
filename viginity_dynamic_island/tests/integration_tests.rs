use viginity_dynamic_island::config::settings::Settings;
use viginity_dynamic_island::notifications::manager::NotificationManager;
use viginity_dynamic_island::notifications::notification::Notification;

#[test]
fn manager_honors_critical_sticky_notifications() {
    let mut m = NotificationManager::new();
    let mut n = Notification::new(1);
    n.urgency = 2;
    m.track(&n, &Settings::default());
    assert!(m.is_empty());
}
