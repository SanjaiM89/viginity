//! MPRIS media section of the expanded Dynamic Island.

use std::sync::Arc;

use gpui::{App, Context, FontWeight, SharedString, Window, div, prelude::*, px, rgb, rgba};

use super::components;
use super::icons::{resolve_icon, resolve_local_image};
use crate::media::{MediaCommand, MediaState, format_time};

pub type MediaCallback = Arc<dyn Fn(MediaCommand, &mut App) + Send + Sync>;

/// Now Playing card styled after Apple's Dynamic Island media live activity.
pub struct MediaView {
    pub state: MediaState,
    pub eq_phase: f32,
    pub on_command: MediaCallback,
}

impl MediaView {
    pub fn new(state: MediaState) -> Self {
        Self { state, eq_phase: 0.0, on_command: Arc::new(|_, _| {}) }
    }

    pub fn eq_phase(mut self, phase: f32) -> Self {
        self.eq_phase = phase;
        self
    }

    pub fn on_command(mut self, callback: MediaCallback) -> Self { self.on_command = callback; self }

    fn control_button(&self, label: &str, command: MediaCommand, primary: bool) -> impl IntoElement {
        let callback = self.on_command.clone();
        let size = if primary { 34.0 } else { 28.0 };
        div()
            .id(match label { "⏮" => "media-previous", "⏭" => "media-next", _ => "media-play" })
            .size(px(size))
            .rounded_full()
            .bg(if primary { rgb(0xffffff) } else { rgba(0xffffff18) })
            .flex()
            .items_center()
            .justify_center()
            .text_color(if primary { gpui::Hsla::from(rgb(0x000000)) } else { components::primary_text() })
            .text_size(px(if primary { 13.0 } else { 11.0 }))
            .cursor_pointer()
            .child(SharedString::from(label.to_string()))
            .on_click(move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| {
                cx.stop_propagation();
                callback(command, cx);
            })
    }

    pub fn view(&self) -> impl IntoElement {
        let state = &self.state;
        let player_name = if state.identity.is_empty() { "Music" } else { &state.identity };
        let art_path = resolve_local_image(&state.art_url)
            .or_else(|| resolve_icon("", "", player_name));
        let eq_color = if state.is_playing() {
            components::accent()
        } else {
            components::secondary_text()
        };

        let mut view = div()
            .flex()
            .flex_col()
            .gap(px(10.0))
            .w_full()
            .rounded(px(20.0))
            .bg(components::card_bg())
            .border_1()
            .border_color(rgba(0xffffff0f))
            .p(px(12.0));

        view = view.child(
            div()
                .flex()
                .items_center()
                .gap(px(10.0))
                .child(components::app_icon_view(art_path, player_name, 44.0, 10.0))
                .child(
                    div()
                        .flex_1()
                        .min_w_0()
                        .flex()
                        .flex_col()
                        .gap(px(2.0))
                        .child(
                            div()
                                .text_size(px(13.0))
                                .font_weight(FontWeight::SEMIBOLD)
                                .text_color(components::primary_text())
                                .truncate()
                                .child(SharedString::from(if state.title.is_empty() {
                                    player_name.to_string()
                                } else {
                                    state.title.clone()
                                })),
                        )
                        .child(
                            div()
                                .text_size(px(11.5))
                                .text_color(components::secondary_text())
                                .truncate()
                                .child(SharedString::from(if state.artist.is_empty() {
                                    state.album.clone()
                                } else {
                                    state.artist.clone()
                                })),
                        ),
                )
                .child(components::waveform(self.eq_phase, state.is_playing(), eq_color)),
        );

        if state.length_micros > 0 {
            let progress = state.progress();
            view = view.child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .child(
                        div()
                            .text_size(px(10.0))
                            .text_color(components::tertiary_text())
                            .child(SharedString::from(format_time(state.position_micros / 1_000_000))),
                    )
                    .child(
                        div()
                            .h(px(3.5))
                            .flex_1()
                            .rounded_full()
                            .bg(rgba(0xffffff1a))
                            .child(
                                div()
                                    .h_full()
                                    .w(px(250.0 * progress))
                                    .rounded_full()
                                    .bg(rgb(0xffffff)),
                            ),
                    )
                    .child(
                        div()
                            .text_size(px(10.0))
                            .text_color(components::tertiary_text())
                            .child(SharedString::from(format_time(state.length_micros / 1_000_000))),
                    ),
            );
        }

        view.child(
            div()
                .flex()
                .items_center()
                .justify_center()
                .gap(px(16.0))
                .child(self.control_button("⏮", MediaCommand::Previous, false))
                .child(self.control_button(
                    if state.is_playing() { "❚❚" } else { "▶" },
                    MediaCommand::PlayPause,
                    true,
                ))
                .child(self.control_button("⏭", MediaCommand::Next, false)),
        )
    }
}

impl gpui::Render for MediaView {
    fn render(&mut self, _window: &mut Window, _cx: &mut Context<Self>) -> impl IntoElement {
        div().w_full().child(self.view())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn media_state_drives_the_play_icon() {
        let mut state = MediaState::default();
        assert!(!state.is_playing());
        state.playback_status = "Playing".into();
        assert!(state.is_playing());
    }
}
