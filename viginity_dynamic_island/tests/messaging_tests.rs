use viginity_dynamic_island::messaging::{reply_capability, ReplyCapability};
use viginity_dynamic_island::notifications::notification::Notification;

#[test]
fn capability_driven_reply_detection() {
    let mut n = Notification::new(1);
    n.desktop_entry = "org.signal.Signal".into();
    n.actions = vec!["default".into(), "Open".into(), "inline-reply".into(), "Reply".into()];
    assert!(matches!(reply_capability(&n), ReplyCapability::Inline { .. }));

    let mut d = Notification::new(2);
    d.desktop_entry = "com.discordapp.Discord".into();
    d.actions = vec!["default".into(), "Open".into()];
    assert_eq!(reply_capability(&d), ReplyCapability::OpenOnly);
}
