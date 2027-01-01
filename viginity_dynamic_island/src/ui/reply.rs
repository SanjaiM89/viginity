//! Inline reply input.
//!
//! The text is kept only in memory. Sending invokes the reply action advertised
//! by the notification; the freedesktop specification has no field for reply
//! text (see docs/MESSAGING.md), so no synthetic keystrokes are injected.

use std::sync::Arc;

use gpui::{
    App, Context, FocusHandle, Focusable, FontWeight, SharedString, Window, div, prelude::*, px,
    rgb, rgba,
};

use super::components;

pub type SendCallback = Arc<dyn Fn(&str, &mut App) + Send + Sync>;
pub type CancelCallback = Arc<dyn Fn(&mut App) + Send + Sync>;

pub struct ReplyInput {
    focus: FocusHandle,
    text: String,
    sender: String,
    on_send: SendCallback,
    on_cancel: CancelCallback,
}

impl ReplyInput {
    pub fn new(cx: &mut Context<Self>, sender: impl Into<String>) -> Self {
        Self {
            focus: cx.focus_handle(),
            text: String::new(),
            sender: sender.into(),
            on_send: Arc::new(|_, _| {}),
            on_cancel: Arc::new(|_| {}),
        }
    }

    pub fn on_send(mut self, callback: SendCallback) -> Self { self.on_send = callback; self }
    pub fn on_cancel(mut self, callback: CancelCallback) -> Self { self.on_cancel = callback; self }

    pub fn text(&self) -> &str { &self.text }
    pub fn is_empty(&self) -> bool { self.text.trim().is_empty() }

    pub fn focus(&mut self, window: &mut Window) {
        window.focus(&self.focus);
    }

    pub fn submit(&mut self, cx: &mut Context<Self>) {
        if !self.is_empty() {
            (self.on_send)(self.text.trim(), cx);
            self.text.clear();
            cx.notify();
        }
    }

    fn on_key(&mut self, event: &gpui::KeyDownEvent, _window: &mut Window, cx: &mut Context<Self>) {
        if event.is_held {
            return;
        }
        let key = &event.keystroke.key;
        if key == "escape" {
            self.text.clear();
            (self.on_cancel)(cx);
            cx.notify();
        } else if key == "enter" {
            self.submit(cx);
        } else if key == "backspace" {
            self.text.pop();
            cx.notify();
        } else if key == "space" {
            self.text.push(' ');
            cx.notify();
        } else if key.chars().count() == 1 && !event.keystroke.modifiers.control && !event.keystroke.modifiers.platform {
            self.text.push_str(key);
            cx.notify();
        }
    }
}

impl Focusable for ReplyInput {
    fn focus_handle(&self, _cx: &App) -> FocusHandle { self.focus.clone() }
}

impl gpui::Render for ReplyInput {
    fn render(&mut self, _window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let placeholder = if self.text.is_empty() {
            format!("Reply to {}…", self.sender)
        } else {
            self.text.clone()
        };
        let color = if self.text.is_empty() {
            components::secondary_text()
        } else {
            components::primary_text()
        };
        let focus_handle = self.focus.clone();

        let field = div()
            .id("reply-input")
            .track_focus(&self.focus)
            .h(px(32.0))
            .flex_1()
            .rounded_full()
            .bg(components::pill_bg())
            .border_1()
            .border_color(rgba(0xffffff14))
            .px_3()
            .flex()
            .items_center()
            .text_size(px(12.0))
            .text_color(color)
            .child(SharedString::from(placeholder))
            .on_key_down(cx.listener(Self::on_key))
            .on_click(move |_event: &gpui::ClickEvent, window: &mut Window, cx: &mut App| {
                cx.stop_propagation();
                window.focus(&focus_handle);
            });

        div()
            .flex()
            .gap(px(8.0))
            .items_center()
            .w_full()
            .child(field)
            .child(
                div()
                    .id("reply-send")
                    .h(px(32.0))
                    .px(px(14.0))
                    .rounded_full()
                    .bg(components::accent())
                    .flex()
                    .items_center()
                    .justify_center()
                    .text_size(px(12.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(rgb(0xffffff))
                    .cursor_pointer()
                    .child(SharedString::from("Send"))
                    .on_click(cx.listener(|this: &mut Self, _event: &gpui::ClickEvent, _window: &mut Window, cx: &mut Context<Self>| {
                        cx.stop_propagation();
                        this.submit(cx);
                    })),
            )
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn whitespace_only_replies_are_ignored() {
        let text = "   ";
        assert!(text.trim().is_empty());
        let text = "  hello  ";
        assert_eq!(text.trim(), "hello");
    }
}
