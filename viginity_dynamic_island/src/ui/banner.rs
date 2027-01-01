//! Authentic macOS Dynamic Island notification banner (Preview state).

use std::sync::Arc;

use gpui::{App, FontWeight, SharedString, Window, div, img, prelude::*, px, rgb, rgba};

use super::components;
use super::icons::{resolve_icon, resolve_local_image};
use crate::backend::BackendCommand;
use crate::notifications::notification::Notification;

pub type BannerCommandCallback = Arc<dyn Fn(BackendCommand, &mut App) + Send + Sync>;
pub type BannerExpandCallback = Arc<dyn Fn(&mut App) + Send + Sync>;

/// Live Dynamic Island banner rendered when a notification arrives.
pub struct NotificationBanner {
    pub notification: Notification,
    pub hovered: bool,
    pub on_command: BannerCommandCallback,
    pub on_expand: BannerExpandCallback,
}

impl NotificationBanner {
    pub fn new(notification: Notification) -> Self {
        Self {
            notification,
            hovered: false,
            on_command: Arc::new(|_, _| {}),
            on_expand: Arc::new(|_: &mut App| {}),
        }
    }

    pub fn hovered(mut self, hovered: bool) -> Self {
        self.hovered = hovered;
        self
    }

    pub fn on_command(mut self, cb: BannerCommandCallback) -> Self {
        self.on_command = cb;
        self
    }

    pub fn on_expand(mut self, cb: BannerExpandCallback) -> Self {
        self.on_expand = cb;
        self
    }

    /// Estimate natural banner height so the Dynamic Island spring targets the
    /// exact height without clipping.
    pub fn target_height(notification: &Notification) -> f32 {
        let mut h = 76.0;
        let body_len = notification.body.chars().count();
        if body_len > 48 {
            h += 16.0;
        }
        if notification.value >= 0 {
            h += 12.0;
        }
        let non_default_actions = notification
            .action_list()
            .into_iter()
            .filter(|a| a.key != "default")
            .count();
        if non_default_actions > 0 {
            h += 34.0;
        }
        h
    }

    pub fn view(&self) -> impl IntoElement {
        let n = &self.notification;
        let app_name = if n.app_name.is_empty() {
            "Notification".to_string()
        } else {
            n.app_name.clone()
        };
        let icon_path = resolve_icon(&n.app_icon, &n.desktop_entry, &app_name);
        let attachment_path = resolve_local_image(&n.image).filter(|p| icon_path.as_ref() != Some(p));
        let time_label = components::relative_time(n.created);

        let title = if !n.summary.is_empty() {
            n.summary.clone()
        } else {
            app_name.clone()
        };
        let body: String = n.body.chars().take(160).collect();

        let actions: Vec<_> = n
            .action_list()
            .into_iter()
            .filter(|a| a.key != "default")
            .take(3)
            .collect();

        let on_click_cmd = self.on_command.clone();
        let clicked_n = n.clone();

        let mut root = div()
            .id(("island-banner", n.id))
            .w_full()
            .px(px(16.0))
            .py(px(13.0))
            .flex()
            .flex_col()
            .gap(px(9.0))
            .cursor_pointer()
            .on_click(move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| {
                for cmd in crate::notifications::actions::open_notification(&clicked_n) {
                    on_click_cmd(cmd, cx);
                }
                on_click_cmd(crate::notifications::actions::dismiss(&clicked_n), cx);
            });

        let mut header_row = div()
            .flex()
            .items_center()
            .gap(px(12.0))
            .w_full()
            .child(components::app_icon_view(icon_path, &app_name, 42.0, 11.0));

        let mut meta_row = div()
            .flex()
            .items_center()
            .justify_between()
            .w_full()
            .gap(px(8.0))
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(5.0))
                    .min_w_0()
                    .when(n.urgency >= 2, |el| {
                        el.child(div().size(px(6.0)).rounded_full().bg(components::critical()))
                    })
                    .child(
                        div()
                            .text_size(px(11.0))
                            .font_weight(FontWeight::MEDIUM)
                            .text_color(components::secondary_text())
                            .truncate()
                            .child(SharedString::from(app_name)),
                    ),
            );

        if self.hovered {
            let dismiss_cmd = self.on_command.clone();
            let dismiss_n = n.clone();
            let expand_cb = self.on_expand.clone();
            meta_row = meta_row.child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(6.0))
                    .child(
                        div()
                            .id(("banner-expand", n.id))
                            .h(px(18.0))
                            .px(px(7.0))
                            .rounded_full()
                            .bg(rgba(0xffffff1a))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_size(px(10.0))
                            .text_color(components::primary_text())
                            .child(SharedString::from("···"))
                            .on_click(move |_ev: &gpui::ClickEvent, _w: &mut Window, cx: &mut App| {
                                cx.stop_propagation();
                                expand_cb(cx);
                            }),
                    )
                    .child(
                        div()
                            .id(("banner-close", n.id))
                            .size(px(18.0))
                            .rounded_full()
                            .bg(rgba(0xffffff1f))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_size(px(11.0))
                            .text_color(components::primary_text())
                            .child(SharedString::from("×"))
                            .on_click(move |_ev: &gpui::ClickEvent, _w: &mut Window, cx: &mut App| {
                                cx.stop_propagation();
                                dismiss_cmd(crate::notifications::actions::dismiss(&dismiss_n), cx);
                            }),
                    ),
            );
        } else {
            meta_row = meta_row.child(
                div()
                    .text_size(px(11.0))
                    .text_color(components::tertiary_text())
                    .child(SharedString::from(time_label)),
            );
        }

        let mut text_col = div()
            .flex_1()
            .min_w_0()
            .flex()
            .flex_col()
            .gap(px(1.5))
            .child(meta_row)
            .child(
                div()
                    .text_size(px(13.5))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(components::primary_text())
                    .truncate()
                    .child(SharedString::from(title)),
            );

        if !body.is_empty() {
            text_col = text_col.child(
                div()
                    .text_size(px(12.0))
                    .line_height(px(16.0))
                    .text_color(rgb(0xd1d1d6))
                    .max_h(px(32.0))
                    .overflow_hidden()
                    .child(SharedString::from(body)),
            );
        }

        header_row = header_row.child(text_col);

        if let Some(attach) = attachment_path {
            header_row = header_row.child(
                div()
                    .size(px(40.0))
                    .rounded(px(9.0))
                    .overflow_hidden()
                    .flex_shrink_0()
                    .bg(rgb(0x1c1c20))
                    .child(
                        img(attach)
                            .size(px(40.0))
                            .rounded(px(9.0))
                            .object_fit(gpui::ObjectFit::Cover),
                    ),
            );
        }

        root = root.child(header_row);

        if n.value >= 0 {
            let pct = (n.value as f32 / 100.0).clamp(0.0, 1.0);
            root = root.child(
                div()
                    .h(px(3.5))
                    .w_full()
                    .rounded_full()
                    .bg(rgba(0xffffff1a))
                    .child(
                        div()
                            .h_full()
                            .w(px(336.0 * pct))
                            .rounded_full()
                            .bg(components::accent()),
                    ),
            );
        }

        if !actions.is_empty() {
            let mut action_row = div().flex().items_center().gap(px(6.0));
            for (idx, action) in actions.into_iter().enumerate() {
                let key = action.key.clone();
                let label = if action.label.is_empty() { action.key } else { action.label };
                let cmd_cb = self.on_command.clone();
                let act_n = n.clone();
                action_row = action_row.child(
                    div()
                        .id(("banner-action", n.id as usize * 16 + idx))
                        .h(px(26.0))
                        .px(px(12.0))
                        .rounded_full()
                        .bg(if idx == 0 {
                            components::accent()
                        } else {
                            components::pill_bg()
                        })
                        .flex()
                        .items_center()
                        .justify_center()
                        .text_size(px(11.5))
                        .font_weight(FontWeight::MEDIUM)
                        .text_color(rgb(0xffffff))
                        .child(SharedString::from(label))
                        .on_click(move |_ev: &gpui::ClickEvent, _w: &mut Window, cx: &mut App| {
                            cx.stop_propagation();
                            if let Some(cmd) = crate::notifications::actions::press_action(&act_n, &key) {
                                cmd_cb(cmd, cx);
                            }
                            cmd_cb(crate::notifications::actions::dismiss(&act_n), cx);
                        }),
                );
            }
            root = root.child(action_row);
        }

        root
    }
}
