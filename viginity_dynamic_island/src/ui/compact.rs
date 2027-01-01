//! The compact Dynamic Island pill (Idle & Live Activity media state).

use gpui::{Context, SharedString, Window, div, prelude::*, px, rgb};

use super::components;
use super::icons::{resolve_icon, resolve_local_image};
use crate::media::MediaState;
use crate::notifications::notification::Notification;

/// The compact island: either a sleek minimal black hardware pill or a live
/// Now Playing pill with album art and animated equalizer bars.
#[derive(Clone, Debug)]
pub struct CompactPill {
    pub app_name: SharedString,
    pub preview: SharedString,
    pub active: bool,
    pub has_unread: bool,
    pub dnd: bool,
}

impl CompactPill {
    pub fn idle() -> Self {
        Self {
            app_name: "".into(),
            preview: "".into(),
            active: false,
            has_unread: false,
            dnd: false,
        }
    }

    pub fn from(notification: &Notification) -> Self {
        Self {
            app_name: notification.app_name.clone().into(),
            preview: notification.preview().into(),
            active: true,
            has_unread: true,
            dnd: false,
        }
    }

    pub fn with_status(mut self, has_unread: bool, dnd: bool) -> Self {
        self.has_unread = has_unread;
        self.dnd = dnd;
        self
    }

    /// Render the sleek macOS-style compact pill inside a caller-sized outer
    /// Dynamic Island container.
    pub fn render_contents(&self, media: &MediaState, eq_phase: f32) -> gpui::Div {
        if media.has_track() {
            let label = if media.identity.is_empty() { "Music" } else { &media.identity };
            let art_path = resolve_local_image(&media.art_url)
                .or_else(|| resolve_icon("", "", label));
            let eq_color = if media.is_playing() {
                components::accent()
            } else {
                components::secondary_text()
            };
            return div()
                .w_full()
                .h_full()
                .px(px(8.0))
                .flex()
                .items_center()
                .justify_between()
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap(px(6.0))
                        .min_w_0()
                        .child(components::app_icon_view(art_path, label, 18.0, 5.0))
                        .child(
                            div()
                                .text_size(px(11.0))
                                .font_weight(gpui::FontWeight::MEDIUM)
                                .text_color(components::primary_text())
                                .truncate()
                                .max_w(px(120.0))
                                .child(SharedString::from(if media.title.is_empty() {
                                    label.to_string()
                                } else {
                                    media.title.clone()
                                })),
                        ),
                )
                .child(components::waveform(eq_phase, media.is_playing(), eq_color));
        }

        // Minimal macOS / iPhone Dynamic Island hardware pill look.
        let status_dot = if self.dnd {
            Some(rgb(0x8e5cf6))
        } else if self.has_unread {
            Some(rgb(0x0a84ff))
        } else {
            None
        };

        div()
            .w_full()
            .h_full()
            .px(px(12.0))
            .flex()
            .items_center()
            .justify_between()
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(5.0))
                    .when_some(status_dot, |el, color| {
                        el.child(div().size(px(5.0)).rounded_full().bg(color))
                    }),
            )
            // Subtle simulated camera optic on the right side of the pill.
            .child(
                div()
                    .size(px(11.0))
                    .rounded_full()
                    .bg(rgb(0x0b0d14))
                    .border_1()
                    .border_color(rgb(0x161c2c))
                    .flex()
                    .items_center()
                    .justify_center()
                    .child(div().size(px(4.0)).rounded_full().bg(rgb(0x182542))),
            )
    }

    pub fn render(&self) -> gpui::Div {
        components::surface(
            div()
                .w(px(132.0))
                .h(px(28.0))
                .child(self.render_contents(&MediaState::default(), 0.0)),
        )
    }
}

/// A tiny view wrapper used when the pill is the root of a window.
pub struct CompactView(pub CompactPill);

impl gpui::Render for CompactView {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div().size_full().flex().items_center().justify_center().child(self.0.render())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn idle_and_active_pills_differ() {
        let idle = CompactPill::idle();
        let mut n = Notification::new(1);
        n.app_name = "Chat".into();
        n.summary = "Alice".into();
        let active = CompactPill::from(&n);
        assert!(!idle.active);
        assert!(active.active);
        assert_eq!(active.app_name.as_ref(), "Chat");
    }
}
