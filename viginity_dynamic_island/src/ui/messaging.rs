//! Messaging section of the expanded island: capability-driven reply UI.

use gpui::{div, prelude::*};

use super::components;
use crate::messaging::{MessagePreview, ReplyCapability};
use crate::notifications::notification::Notification;

/// Decide what the messaging section shows for a notification.
pub fn messaging_presentation(notification: &Notification) -> Presentation {
    let preview = crate::messaging::message_preview(notification);
    let capability = preview.capability.clone();
    match capability {
        ReplyCapability::Inline { action_key } => Presentation::Reply { preview, action_key },
        ReplyCapability::OpenOnly => Presentation::Open { preview },
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Presentation {
    Reply { preview: MessagePreview, action_key: String },
    Open { preview: MessagePreview },
}

impl Presentation {
    pub fn render(&self) -> impl IntoElement {
        let (sender, preview, hint) = match self {
            Self::Reply { preview, .. } => (&preview.sender, &preview.preview, "Reply available"),
            Self::Open { preview } => (&preview.sender, &preview.preview, "Open application"),
        };
        div()
            .flex()
            .flex_col()
            .gap_1()
            .w_full()
            .rounded_xl()
            .bg(gpui::rgb(0x1c1c20))
            .p_3()
            .child(
                div()
                    .text_xs()
                    .font_weight(gpui::FontWeight::BOLD)
                    .text_color(components::primary_text())
                    .child(sender.clone())
            )
            .child(div().text_xs().text_color(components::secondary_text()).child(preview.clone()))
            .child(div().text_xs().text_size(gpui::px(10.0)).text_color(components::accent()).child(hint.to_string()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reply_capability_decides_presentation() {
        let mut n = Notification::new(1);
        n.desktop_entry = "org.signal.Signal".into();
        n.actions = vec!["default".into(), "Open".into(), "inline-reply".into(), "Reply".into()];
        assert!(matches!(messaging_presentation(&n), Presentation::Reply { .. }));

        n.desktop_entry = "com.discordapp.Discord".into();
        n.actions = vec!["default".into(), "Open".into()];
        assert!(matches!(messaging_presentation(&n), Presentation::Open { .. }));
    }
}
