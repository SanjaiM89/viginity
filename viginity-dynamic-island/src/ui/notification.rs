//! The notification card shared inside the expanded Dynamic Island.

use std::sync::Arc;

use gpui::{App, Context, FontWeight, SharedString, Window, div, prelude::*, px, rgb, rgba};

use super::components;
use super::icons::resolve_icon;
use crate::notifications::notification::Notification;

pub type ClickCallback = Arc<dyn Fn(&mut App) + Send + Sync>;
pub type ActionCallback = Arc<dyn Fn(&str, &mut App) + Send + Sync>;
pub type HoverCallback = Arc<dyn Fn(bool) + Send + Sync>;

fn noop() -> ClickCallback { Arc::new(|_| {}) }

/// One card inside the expanded Dynamic Island: icon, sender, timestamp,
/// title, body, optional progress and action pills.
pub struct NotificationCard {
    pub notification: Notification,
    pub detailed: bool,
    pub time_text: String,
    pub on_click: ClickCallback,
    pub on_close: ClickCallback,
    pub on_action: ActionCallback,
    pub on_hover: HoverCallback,
}

impl NotificationCard {
    pub fn new(notification: Notification) -> Self {
        let time_text = components::relative_time(notification.created);
        Self {
            notification,
            detailed: false,
            time_text,
            on_click: noop(),
            on_close: noop(),
            on_action: Arc::new(|_, _| {}),
            on_hover: Arc::new(|_| {}),
        }
    }

    pub fn detailed(mut self, detailed: bool) -> Self { self.detailed = detailed; self }
    pub fn time_text(mut self, text: impl Into<String>) -> Self { self.time_text = text.into(); self }
    pub fn on_click(mut self, callback: ClickCallback) -> Self { self.on_click = callback; self }
    pub fn on_close(mut self, callback: ClickCallback) -> Self { self.on_close = callback; self }
    pub fn on_action(mut self, callback: ActionCallback) -> Self { self.on_action = callback; self }
    pub fn on_hover(mut self, callback: HoverCallback) -> Self { self.on_hover = callback; self }

    pub fn view(&self) -> impl IntoElement {
        let n = &self.notification;
        let body = if self.detailed {
            n.body.clone()
        } else {
            n.body.chars().take(140).collect()
        };
        let app_name = if n.app_name.is_empty() { "Application".to_string() } else { n.app_name.clone() };
        let icon_path = resolve_icon(&n.app_icon, &n.desktop_entry, &app_name);

        let mut card = div()
            .id(("notification-card", n.id))
            .flex()
            .flex_col()
            .gap(px(7.0))
            .w_full()
            .rounded(px(18.0))
            .bg(components::card_bg())
            .border_1()
            .border_color(rgba(0xffffff0f))
            .p(px(11.0))
            .cursor_pointer()
            .on_click({
                let callback = self.on_click.clone();
                move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| { callback(cx); }
            })
            .on_hover({
                let callback = self.on_hover.clone();
                move |hovered: &bool, _window: &mut Window, _cx: &mut App| { callback(*hovered); }
            });

        card = card.child(
            div()
                .flex()
                .items_center()
                .gap(px(10.0))
                .child(components::app_icon_view(icon_path, &app_name, 30.0, 8.0))
                .child(
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .items_center()
                        .justify_between()
                        .gap(px(6.0))
                        .child(
                            div()
                                .text_size(px(11.5))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(components::secondary_text())
                                .truncate()
                                .child(SharedString::from(app_name)),
                        )
                        .child(
                            div()
                                .text_size(px(10.5))
                                .text_color(components::tertiary_text())
                                .child(SharedString::from(self.time_text.clone())),
                        ),
                )
                .child(
                    div()
                        .id(("notification-close", n.id))
                        .size(px(20.0))
                        .rounded_full()
                        .flex()
                        .items_center()
                        .justify_center()
                        .bg(rgba(0xffffff14))
                        .text_size(px(11.0))
                        .text_color(components::secondary_text())
                        .child(SharedString::from("×"))
                        .on_click({
                            let callback = self.on_close.clone();
                            move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| {
                                cx.stop_propagation();
                                callback(cx);
                            }
                        }),
                ),
        );

        if !n.summary.is_empty() {
            card = card.child(
                div()
                    .text_size(px(13.0))
                    .font_weight(FontWeight::BOLD)
                    .text_color(components::primary_text())
                    .child(SharedString::from(n.summary.clone())),
            );
        }
        if !body.is_empty() {
            card = card.child(
                div()
                    .text_size(px(12.0))
                    .line_height(px(16.0))
                    .text_color(rgb(0xc7c7cc))
                    .child(SharedString::from(body)),
            );
        }

        if n.value >= 0 {
            card = card.child(
                div()
                    .h(px(3.5))
                    .w_full()
                    .rounded_full()
                    .bg(rgba(0xffffff1a))
                    .child(
                        div()
                            .h_full()
                            .w(px(340.0 * (n.value as f32 / 100.0).clamp(0.0, 1.0)))
                            .rounded_full()
                            .bg(components::accent()),
                    ),
            );
        }

        let actions: Vec<_> = n
            .action_list()
            .into_iter()
            .filter(|a| a.key != "default")
            .take(3)
            .collect();
        if !actions.is_empty() {
            let mut row = div().flex().gap(px(6.0)).mt(px(2.0));
            for (index, action) in actions.into_iter().enumerate() {
                let key = action.key.clone();
                let label = if action.label.is_empty() { action.key.clone() } else { action.label.clone() };
                let callback = self.on_action.clone();
                row = row.child(
                    div()
                        .id(("notification-action", n.id as usize * 8 + index))
                        .h(px(26.0))
                        .px_3()
                        .rounded_full()
                        .bg(if index == 0 { components::accent() } else { components::pill_bg() })
                        .flex()
                        .items_center()
                        .justify_center()
                        .text_size(px(11.5))
                        .font_weight(FontWeight::MEDIUM)
                        .text_color(rgb(0xffffff))
                        .child(SharedString::from(label))
                        .on_click(move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| {
                            cx.stop_propagation();
                            callback(&key, cx);
                        }),
                );
            }
            card = card.child(row);
        }

        card
    }
}

impl gpui::Render for NotificationCard {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div().w_full().child(self.view())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn card_keeps_its_notification() {
        let mut n = Notification::new(3);
        n.summary = "Title".into();
        let card = NotificationCard::new(n.clone()).detailed(true);
        assert_eq!(card.notification.id, 3);
        assert!(card.detailed);
    }
}
