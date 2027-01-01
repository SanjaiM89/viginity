//! Small reusable GPUI building blocks styled after macOS Dynamic Island.

use std::path::PathBuf;

use gpui::{Div, FontWeight, Hsla, SharedString, div, img, prelude::*, px, rgb, rgba};

use super::icons::tint_for_name;
use crate::notifications::notification::now_ms;

/// Pure obsidian black surface matching the hardware Dynamic Island pill.
pub fn island_bg() -> Hsla { rgb(0x000000).into() }

/// Subtle glass rim around the black pill so it reads crisply over both light
/// and dark wallpapers/menu bars.
pub fn island_border() -> Hsla { rgba(0xffffff1a).into() }
pub fn island_border_hover() -> Hsla { rgba(0xffffff2e).into() }

/// Elevated dark card surface inside the expanded Dynamic Island.
pub fn card_bg() -> Hsla { rgb(0x161619).into() }

/// Subtle pill button / input surface.
pub fn pill_bg() -> Hsla { rgb(0x26262a).into() }

pub fn accent() -> Hsla { rgb(0x0a84ff).into() }
pub fn critical() -> Hsla { rgb(0xff453a).into() }
pub fn success() -> Hsla { rgb(0x30d158).into() }
pub fn primary_text() -> Hsla { rgb(0xf5f5f7).into() }
pub fn secondary_text() -> Hsla { rgb(0x9898a0).into() }
pub fn tertiary_text() -> Hsla { rgb(0x6e6e77).into() }
pub fn muted_surface() -> Hsla { rgb(0x2c2c32).into() }

/// The island's signature pure-black surface container.
pub fn surface(style: Div) -> Div {
    style
        .bg(island_bg())
        .rounded_full()
        .border_1()
        .border_color(island_border())
        .shadow_lg()
}

/// Real app icon when resolved from disk, or an Apple-style colored squircle
/// with the app's initial.
pub fn app_icon_view(path: Option<PathBuf>, name: &str, size_px: f32, radius_px: f32) -> impl IntoElement {
    if let Some(path) = path {
        return div()
            .size(px(size_px))
            .rounded(px(radius_px))
            .overflow_hidden()
            .flex_shrink_0()
            .bg(rgb(0x1c1c20))
            .child(
                img(path)
                    .size(px(size_px))
                    .rounded(px(radius_px))
                    .object_fit(gpui::ObjectFit::Contain),
            );
    }

    let initial: String = name
        .chars()
        .find(|c| !c.is_whitespace())
        .unwrap_or('?')
        .to_uppercase()
        .collect();
    let tint = tint_for_name(if name.is_empty() { "App" } else { name });
    div()
        .size(px(size_px))
        .rounded(px(radius_px))
        .flex_shrink_0()
        .bg(tint)
        .flex()
        .items_center()
        .justify_center()
        .text_color(rgb(0xffffff))
        .font_weight(FontWeight::BOLD)
        .text_size(px((size_px * 0.45).round().max(11.0)))
        .child(SharedString::from(initial))
}

/// A fallback app icon badge (kept for convenience in smaller rows).
pub fn app_badge(style: Div, name: &str, color: Hsla) -> Div {
    let initial: String = name.chars().find(|c| !c.is_whitespace()).unwrap_or('?').to_uppercase().collect();
    style
        .size(px(28.0))
        .rounded(px(8.0))
        .bg(color)
        .flex()
        .items_center()
        .justify_center()
        .text_color(rgb(0xffffff))
        .font_weight(FontWeight::BOLD)
        .text_sm()
        .child(SharedString::from(initial))
}

/// Animated 4-bar audio equalizer like macOS/iOS Dynamic Island Now Playing.
pub fn waveform(phase: f32, playing: bool, color: Hsla) -> Div {
    const OFFSETS: [f32; 4] = [0.0, 1.4, 2.7, 0.8];
    const FREQS: [f32; 4] = [1.0, 1.35, 0.9, 1.2];
    let mut row = div().flex().items_center().gap(px(2.0)).h(px(14.0));
    for i in 0..4 {
        let h = if playing {
            let wave = ((phase * FREQS[i] + OFFSETS[i]).sin() + 1.0) * 0.5;
            4.0 + wave * 9.0
        } else {
            4.0
        };
        row = row.child(
            div()
                .w(px(2.2))
                .h(px(h))
                .rounded_full()
                .bg(color),
        );
    }
    row
}

/// Compact pill button for actions.
pub fn pill_button(style: Div, label: &str, primary: bool) -> Div {
    let style = style
        .h(px(26.0))
        .px_3()
        .rounded_full()
        .flex()
        .items_center()
        .justify_center()
        .text_xs()
        .font_weight(FontWeight::MEDIUM)
        .child(SharedString::from(label.to_string()));
    if primary {
        style.bg(rgb(0x0a84ff)).text_color(rgb(0xffffff))
    } else {
        style.bg(rgb(0x26262a)).text_color(rgb(0xf5f5f7))
    }
}

/// Format a millisecond Unix timestamp as a concise macOS relative label.
pub fn relative_time(created_ms: i64) -> String {
    if created_ms <= 0 {
        return "now".into();
    }
    let elapsed_secs = ((now_ms() - created_ms) / 1000).max(0);
    if elapsed_secs < 45 {
        "now".into()
    } else if elapsed_secs < 3600 {
        format!("{}m ago", elapsed_secs / 60)
    } else if elapsed_secs < 86400 {
        format!("{}h ago", elapsed_secs / 3600)
    } else {
        format!("{}d ago", elapsed_secs / 86400)
    }
}

/// A subtle separator line.
pub fn separator(style: Div) -> Div {
    style.h(px(1.0)).w_full().bg(rgba(0xffffff14))
}

/// Build a bare element; kept as a function so callers can chain consistently.
pub fn block() -> Div { div() }
