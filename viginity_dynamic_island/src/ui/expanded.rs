//! The expanded Dynamic Island card.

use std::sync::Arc;

use gpui::{App, Context, Entity, FontWeight, SharedString, Window, div, prelude::*, px, rgb, rgba};

use super::components;
use super::media::MediaView;
use super::notification::NotificationCard;
use super::reply::ReplyInput;
use crate::backend::BackendCommand;
use crate::media::{MediaCommand, MediaState};
use crate::notifications::notification::Notification;

pub type CommandCallback = Arc<dyn Fn(BackendCommand, &mut App) + Send + Sync>;
pub type DndCallback = Arc<dyn Fn(&mut App) + Send + Sync>;

/// The expanded Dynamic Island: subtle top control bar, active notification
/// (with real inline reply when advertised), live media card, and recent
/// notifications.
pub struct ExpandedCard {
    pub current: Option<Notification>,
    pub recent: Vec<Notification>,
    pub media: MediaState,
    pub dnd: bool,
    pub eq_phase: f32,
    pub reply: Option<Entity<ReplyInput>>,
    pub on_command: CommandCallback,
    pub on_collapse: Arc<dyn Fn(&mut App) + Send + Sync>,
    pub on_toggle_dnd: DndCallback,
    pub on_clear_history: Arc<dyn Fn(&mut App) + Send + Sync>,
}

impl ExpandedCard {
    pub fn new(current: Option<Notification>, recent: Vec<Notification>, media: MediaState) -> Self {
        Self {
            current,
            recent,
            media,
            dnd: false,
            eq_phase: 0.0,
            reply: None,
            on_command: Arc::new(|_, _| {}),
            on_collapse: Arc::new(|_: &mut App| {}),
            on_toggle_dnd: Arc::new(|_: &mut App| {}),
            on_clear_history: Arc::new(|_: &mut App| {}),
        }
    }

    pub fn dnd(mut self, dnd: bool) -> Self { self.dnd = dnd; self }
    pub fn eq_phase(mut self, phase: f32) -> Self { self.eq_phase = phase; self }
    pub fn reply(mut self, reply: Option<Entity<ReplyInput>>) -> Self { self.reply = reply; self }
    pub fn on_command(mut self, callback: CommandCallback) -> Self { self.on_command = callback; self }
    pub fn on_collapse(mut self, callback: Arc<dyn Fn(&mut App) + Send + Sync>) -> Self { self.on_collapse = callback; self }
    pub fn on_toggle_dnd(mut self, callback: DndCallback) -> Self { self.on_toggle_dnd = callback; self }
    pub fn on_clear_history(mut self, callback: Arc<dyn Fn(&mut App) + Send + Sync>) -> Self { self.on_clear_history = callback; self }

    /// Compute the target height for the spring solver based on visible sections.
    pub fn target_height(&self) -> f32 {
        let mut h = 58.0; // padding + top bar
        if let Some(n) = &self.current {
            h += 86.0;
            if n.body.chars().count() > 44 {
                h += 24.0;
            }
            if n.value >= 0 {
                h += 12.0;
            }
            if n.action_list().iter().any(|a| a.key != "default") {
                h += 34.0;
            }
            if self.reply.is_some() {
                h += 42.0;
            }
        } else if !self.media.has_track() && self.recent.is_empty() {
            h += 54.0;
        }
        if self.media.has_track() {
            h += if self.media.length_micros > 0 { 132.0 } else { 112.0 };
        }
        if !self.recent.is_empty() {
            let count = self.recent.len().min(3) as f32;
            h += 22.0 + count * 78.0;
        }
        h.clamp(120.0, 496.0)
    }

    pub fn view(&self) -> impl IntoElement {
        let mut body = div()
            .flex()
            .flex_col()
            .gap(px(10.0))
            .w_full()
            .p(px(14.0));

        // Top subtle Dynamic Island control bar.
        let status_label = if self.dnd {
            "Do Not Disturb"
        } else if self.current.is_some() {
            "Notification"
        } else if self.media.has_track() {
            "Now Playing"
        } else {
            "Dynamic Island"
        };

        let mut controls = div()
            .flex()
            .items_center()
            .gap(px(6.0))
            .child(
                div()
                    .id("island-dnd")
                    .h(px(22.0))
                    .px(px(9.0))
                    .rounded_full()
                    .bg(if self.dnd { rgb(0x5e5ce6).into() } else { rgba(0xffffff14) })
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(px(10.5))
                    .font_weight(FontWeight::MEDIUM)
                    .text_color(if self.dnd { gpui::Hsla::from(rgb(0xffffff)) } else { components::secondary_text() })
                    .cursor_pointer()
                    .child(SharedString::from(if self.dnd { "DND On" } else { "DND" }))
                    .on_click({
                        let cb = self.on_toggle_dnd.clone();
                        move |_ev: &gpui::ClickEvent, _w: &mut Window, cx: &mut App| { cb(cx); }
                    }),
            );

        if !self.recent.is_empty() {
            controls = controls.child(
                div()
                    .id("island-clear")
                    .h(px(22.0))
                    .px(px(9.0))
                    .rounded_full()
                    .bg(rgba(0xffffff14))
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(px(10.5))
                    .font_weight(FontWeight::MEDIUM)
                    .text_color(components::secondary_text())
                    .cursor_pointer()
                    .child(SharedString::from("Clear"))
                    .on_click({
                        let cb = self.on_clear_history.clone();
                        move |_ev: &gpui::ClickEvent, _w: &mut Window, cx: &mut App| { cb(cx); }
                    }),
            );
        }

        controls = controls.child(
            div()
                .id("island-collapse")
                .size(px(22.0))
                .rounded_full()
                .bg(rgba(0xffffff18))
                .flex()
                .items_center()
                .justify_center()
                .text_size(px(11.0))
                .text_color(components::primary_text())
                .cursor_pointer()
                .child(SharedString::from("⌃"))
                .on_click({
                    let callback = self.on_collapse.clone();
                    move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| { callback(cx); }
                }),
        );

        body = body.child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .px(px(2.0))
                .child(
                    div()
                        .flex()
                        .items_center()
                        .gap(px(6.0))
                        .child(
                            div()
                                .size(px(6.0))
                                .rounded_full()
                                .bg(if self.dnd {
                                    rgb(0x5e5ce6).into()
                                } else if self.current.is_some() || self.media.is_playing() {
                                    components::accent()
                                } else {
                                    rgb(0x48484e).into()
                                }),
                        )
                        .child(
                            div()
                                .text_size(px(12.0))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(components::secondary_text())
                                .child(SharedString::from(status_label)),
                        ),
                )
                .child(controls),
        );

        if let Some(notification) = &self.current {
            let command = self.on_command.clone();
            let collapse = self.on_collapse.clone();
            let n = notification.clone();
            let card = NotificationCard::new(n.clone())
                .detailed(true)
                .on_click({
                    let command = command.clone();
                    let collapse = collapse.clone();
                    let n = n.clone();
                    Arc::new(move |cx: &mut App| {
                        for cmd in crate::notifications::actions::open_notification(&n) {
                            command(cmd, cx);
                        }
                        command(crate::notifications::actions::dismiss(&n), cx);
                        collapse(cx);
                    })
                })
                .on_close({
                    let command = command.clone();
                    let n = n.clone();
                    Arc::new(move |cx: &mut App| { command(crate::notifications::actions::dismiss(&n), cx); })
                })
                .on_action({
                    let command = command.clone();
                    let n = n.clone();
                    Arc::new(move |key: &str, cx: &mut App| {
                        if let Some(action) = crate::notifications::actions::press_action(&n, key) {
                            command(action, cx);
                        }
                        command(crate::notifications::actions::dismiss(&n), cx);
                    })
                });
            body = body.child(div().child(card.view()));

            if let Some(reply) = &self.reply {
                body = body.child(reply.clone());
            }
        }

        if self.media.has_track() {
            let command = self.on_command.clone();
            body = body.child(
                MediaView::new(self.media.clone())
                    .eq_phase(self.eq_phase)
                    .on_command(Arc::new(move |c: MediaCommand, cx: &mut App| {
                        command(BackendCommand::Media(c), cx);
                    }))
                    .view(),
            );
        }

        if !self.recent.is_empty() {
            let mut list = div().flex().flex_col().gap(px(6.0)).w_full();
            list = list.child(
                div()
                    .px(px(2.0))
                    .text_size(px(10.5))
                    .font_weight(FontWeight::MEDIUM)
                    .text_color(components::tertiary_text())
                    .child(SharedString::from("Recent")),
            );
            for notification in self.recent.iter().take(3) {
                let command = self.on_command.clone();
                let collapse = self.on_collapse.clone();
                let n = notification.clone();
                let card = NotificationCard::new(n.clone())
                    .on_click({
                        let command = command.clone();
                        let collapse = collapse.clone();
                        let n = n.clone();
                        Arc::new(move |cx: &mut App| {
                            for cmd in crate::notifications::actions::open_notification(&n) {
                                command(cmd, cx);
                            }
                            collapse(cx);
                        })
                    })
                    .on_close({
                        let command = command.clone();
                        let n = n.clone();
                        Arc::new(move |cx: &mut App| { command(crate::notifications::actions::dismiss(&n), cx); })
                    });
                list = list.child(div().child(card.view()));
            }
            body = body.child(list);
        } else if self.current.is_none() && !self.media.has_track() {
            body = body.child(
                div()
                    .w_full()
                    .py(px(14.0))
                    .rounded(px(18.0))
                    .bg(components::card_bg())
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(px(12.0))
                    .text_color(components::secondary_text())
                    .child(SharedString::from("All caught up — no notifications")),
            );
        }

        body
    }
}

impl gpui::Render for ExpandedCard {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div().w_full().child(self.view())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn card_holds_the_sections_it_was_given() {
        let mut n = Notification::new(1);
        n.app_name = "Chat".into();
        let card = ExpandedCard::new(Some(n), vec![Notification::new(2)], MediaState::default());
        assert_eq!(card.current.as_ref().unwrap().id, 1);
        assert_eq!(card.recent.len(), 1);
    }
}
