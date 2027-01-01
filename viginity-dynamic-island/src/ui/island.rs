//! The root GPUI view: state, spring morphing, event pump, timers and rendering.

use std::sync::Arc;
use std::time::{Duration, Instant};

use futures::StreamExt;
use gpui::{
    App, Context, Entity, Window, div, prelude::*, px,
};

use super::animations::IslandSprings;
use super::banner::NotificationBanner;
use super::compact::CompactPill;
use super::components;
use super::expanded::ExpandedCard;
use super::island_state::{pill_hidden as idle_pill_hidden, preview_should_collapse, IslandState};
use super::reply::ReplyInput;
use crate::backend::event_manager::EventManager;
use crate::backend::event_queue::{BackendEvent, Priority};
use crate::backend::state_manager::StateManager;
use crate::backend::{BackendCommand, CloseReason, CommandSender, EventSender};
use crate::config::settings::Settings;
use crate::media::MediaState;
use crate::messaging::ReplyCapability;
use crate::notifications::history::History;
use crate::notifications::manager::NotificationManager;

/// Extra horizontal/vertical transparent margin inside the overlay window so
/// soft drop shadows and spring overshoot never clip at surface edges.
pub const OVERLAY_MARGIN_X: f32 = 24.0;
pub const OVERLAY_MARGIN_BOTTOM: f32 = 24.0;

fn millis_until(deadline: Instant, now: Instant) -> i64 {
    deadline.saturating_duration_since(now).as_millis().min(i64::MAX as u128) as i64
}

/// The island itself. It owns presentation state and spring physics; the
/// compositor owns the Wayland surface, stacking, and click-through input region.
pub struct Island {
    state: StateManager,
    settings: Settings,
    notifications: NotificationManager,
    events: EventManager,
    media: MediaState,
    commands: CommandSender,
    reply: Option<Entity<ReplyInput>>,
    reply_notification_id: Option<u32>,
    springs: IslandSprings,
    last_frame: Instant,
    hovered: bool,
    reported_expanded: bool,
    preview_deadline: Option<Instant>,
    media_peek_until: Option<Instant>,
    last_input_rect: (i32, i32, i32, i32),
    settings_path: std::path::PathBuf,
    history_path: std::path::PathBuf,
}

impl Island {
    pub fn new(
        settings: Settings,
        history: History,
        commands: CommandSender,
        settings_path: std::path::PathBuf,
        history_path: std::path::PathBuf,
    ) -> Self {
        let next_id = history.records().iter().map(|n| n.id).max().unwrap_or(0).saturating_add(1);
        let init_w = settings.compact_width;
        let init_h = settings.compact_height;
        let mut state = StateManager::new(history, next_id);
        state.set_do_not_disturb(settings.do_not_disturb);
        Self {
            state,
            settings,
            notifications: NotificationManager::new(),
            events: EventManager::new(256),
            media: MediaState::default(),
            commands,
            reply: None,
            reply_notification_id: None,
            springs: IslandSprings::new(init_w, init_h, init_h / 2.0),
            last_frame: Instant::now(),
            hovered: false,
            reported_expanded: false,
            preview_deadline: None,
            media_peek_until: None,
            last_input_rect: (0, 0, 0, 0),
            settings_path,
            history_path,
        }
    }

    pub fn settings(&self) -> &Settings { &self.settings }
    pub fn state(&self) -> IslandState { self.state.state() }
    pub fn active_count(&self) -> usize { self.state.active().len() }

    pub fn overlay_width(settings: &Settings) -> f32 {
        settings.expanded_width + OVERLAY_MARGIN_X * 2.0
    }

    pub fn overlay_height(settings: &Settings) -> f32 {
        settings.expanded_height + OVERLAY_MARGIN_BOTTOM
    }

    fn preview_timeout(&self) -> Duration {
        Duration::from_millis(self.settings.banner_timeout_ms.clamp(1000, 15_000))
    }

    fn media_peek_active(&self) -> bool {
        self.media.has_track() && self.media_peek_until.is_some_and(|until| Instant::now() < until)
    }

    /// Nothing is drawn until the pointer reaches the top-bar centre, an
    /// event briefly opens the pill, or the user expands the card.
    fn pill_hidden(&self) -> bool {
        idle_pill_hidden(
            self.state.state(),
            self.hovered,
            self.settings.show_idle_pill,
            self.media_peek_active(),
        )
    }

    fn next_wake_ms(&self) -> i64 {
        let now = crate::notifications::notification::now_ms();
        let mut delay = 250i64;
        if let Some(deadline) = self.notifications.next_deadline(now) {
            delay = delay.min(deadline.max(0));
        }
        let instant = Instant::now();
        if self.state.state() == IslandState::Preview && !(self.settings.pause_on_hover && self.hovered) {
            if let Some(deadline) = self.preview_deadline {
                delay = delay.min(millis_until(deadline, instant));
            }
        }
        if let Some(until) = self.media_peek_until {
            delay = delay.min(millis_until(until, instant));
        }
        delay.max(40)
    }

    /// Spawn the two long-lived tasks: one drains backend events, one wakes
    /// banners when their timeout expires.
    pub fn start_tasks(&mut self, handle: Entity<Self>, rx: futures::channel::mpsc::Receiver<BackendEvent>, cx: &mut Context<Self>) {
        self.update_spring_targets(true);
        self.report_input_region(true);

        let mut rx = rx;
        let handle_for_timeouts = handle.clone();
        cx.spawn(async move |_, app| {
            while let Some(event) = rx.next().await {
                let _ = app.update(|cx| {
                    cx.update_entity(&handle, |island, cx| island.on_event(event, cx));
                });
                let _ = app.refresh();
            }
        })
        .detach();

        cx.spawn(async move |_, app| {
            loop {
                let delay = app.read_entity(&handle_for_timeouts, |island, _| island.next_wake_ms())
                    .unwrap_or(250);
                app.background_executor().timer(Duration::from_millis(delay.max(0) as u64)).await;
                let _ = app.update(|cx| {
                    cx.update_entity(&handle_for_timeouts, |island, cx| island.check_timeouts(cx));
                });
                let _ = app.refresh();
            }
        })
        .detach();
    }

    fn send(&self, command: BackendCommand) {
        let _ = self.commands.clone().try_send(command);
    }

    fn report_expanded(&mut self) {
        let expanded = self.state.state() == IslandState::Expanded;
        if expanded != self.reported_expanded {
            self.reported_expanded = expanded;
            self.send(BackendCommand::SetExpanded(expanded));
        }
    }

    fn handle_ui_command(&mut self, command: BackendCommand, cx: &mut Context<Self>) {
        match &command {
            BackendCommand::Close { id, reason } => {
                self.notifications.untrack(*id);
                if self.state.close(*id, *reason).is_none() {
                    self.state.history_mut().remove(*id);
                }
                if self.reply_notification_id == Some(*id) {
                    self.reply = None;
                    self.reply_notification_id = None;
                }
                self.sync_after_change(cx);
            }
            BackendCommand::Reply { id, .. } => {
                self.notifications.untrack(*id);
                self.state.close(*id, CloseReason::DismissedByUser);
                self.reply = None;
                self.reply_notification_id = None;
                self.sync_after_change(cx);
            }
            BackendCommand::ActivateApp { .. } => {
                if self.state.state() == IslandState::Expanded {
                    self.collapse(cx);
                }
            }
            _ => {}
        }
        self.send(command);
    }

    fn on_event(&mut self, event: BackendEvent, cx: &mut Context<Self>) {
        let priority = match &event {
            BackendEvent::Notification { notification, .. } if notification.urgency >= 2 => Priority::Critical,
            BackendEvent::Notification { .. } => Priority::Normal,
            BackendEvent::Removed { .. } | BackendEvent::Collapse => Priority::High,
            BackendEvent::Media(_) => Priority::Low,
            _ => Priority::Normal,
        };
        let arrived = matches!(event, BackendEvent::Notification { .. });
        if let BackendEvent::Notification { notification, replaced: true } = &event {
            self.notifications.retrack(notification, &self.settings);
        }
        let previous_media = self.media.clone();
        self.events.enqueue(event, priority);
        if !self.events.drain_with_media(&mut self.state, &mut self.media) {
            return;
        }
        if previous_media.differs_meaningfully(&self.media) {
            self.media_peek_until = if self.media.has_track() {
                Some(Instant::now() + self.preview_timeout())
            } else {
                None
            };
        }
        if arrived && self.state.state() == IslandState::Preview {
            self.preview_deadline = Some(Instant::now() + self.preview_timeout());
        }
        self.sync_after_change(cx);
    }

    fn sync_after_change(&mut self, cx: &mut Context<Self>) {
        for notification in self.state.active() {
            if !self.notifications.contains(notification.id) {
                self.notifications.track(notification, &self.settings);
            }
        }
        let active_ids: Vec<u32> = self.state.active().iter().map(|n| n.id).collect();
        self.notifications.deadlines_retain(&active_ids);

        match self.state.state() {
            IslandState::Preview => {
                if self.preview_deadline.is_none() {
                    self.preview_deadline = Some(Instant::now() + self.preview_timeout());
                }
            }
            _ => self.preview_deadline = None,
        }

        if self.state.state() == IslandState::Expanded {
            self.ensure_reply_input(cx);
        } else {
            self.reply = None;
            self.reply_notification_id = None;
        }

        if self.settings.keep_history {
            let _ = crate::config::persistence::save_history(&self.history_path, self.state.history());
        }
        self.report_expanded();
        self.update_spring_targets(true);
        self.report_input_region(false);
        cx.notify();
    }

    fn target_geometry(&self) -> (f32, f32, f32) {
        if self.pill_hidden() {
            return (0.0, 0.0, 0.0);
        }
        match self.state.state() {
            IslandState::Expanded => {
                let card = self.build_expanded_model();
                let h = card.target_height();
                (self.settings.expanded_width, h, 30.0)
            }
            IslandState::Preview => {
                if let Some(n) = self.state.current() {
                    let h = NotificationBanner::target_height(n);
                    (self.settings.preview_width, h, 26.0)
                } else {
                    (self.settings.compact_width, self.settings.compact_height, self.settings.compact_height / 2.0)
                }
            }
            IslandState::Idle => {
                if self.media.has_track() {
                    let w = if self.hovered { 228.0 } else { 216.0 };
                    let h = 30.0;
                    (w, h, h / 2.0)
                } else {
                    let w = if self.hovered {
                        self.settings.compact_width + 12.0
                    } else {
                        self.settings.compact_width
                    };
                    let h = if self.hovered {
                        self.settings.compact_height + 2.0
                    } else {
                        self.settings.compact_height
                    };
                    (w, h, h / 2.0)
                }
            }
        }
    }

    fn update_spring_targets(&mut self, reset_timer: bool) {
        let (w, h, r) = self.target_geometry();
        let expanding = w > self.springs.width.value + 4.0 || h > self.springs.height.value + 4.0;
        self.springs.set_geometry(w, h, r, expanding);
        if reset_timer {
            self.last_frame = Instant::now();
        }
    }

    fn report_input_region(&mut self, force: bool) {
        let win_w = Self::overlay_width(&self.settings);
        let win_h = Self::overlay_height(&self.settings);
        let hot_w = self.settings.hover_zone_width.max(1.0) as i32;
        let hot_h = self.settings.hover_zone_height.max(1.0) as i32;
        let cur_w = self.springs.width.value.max(self.springs.width.target).round() as i32;
        let cur_h = self.springs.height.value.max(self.springs.height.target).round() as i32;
        let w = (cur_w + 8).max(hot_w).min(win_w as i32);
        let h = (cur_h + 6).max(hot_h).min(win_h as i32);
        let x = ((win_w as i32 - w) / 2).max(0);
        let rect = (x, 0, w, h);
        if force || rect != self.last_input_rect {
            self.last_input_rect = rect;
            self.send(BackendCommand::SetInputRegion {
                x: rect.0,
                y: rect.1,
                width: rect.2,
                height: rect.3,
            });
        }
    }

    fn check_timeouts(&mut self, cx: &mut Context<Self>) {
        let now = crate::notifications::notification::now_ms();
        let due = self.notifications.due(now);
        let mut changed = false;
        for id in due {
            self.notifications.untrack(id);
            if let Some(notification) = self.state.active().iter().find(|n| n.id == id).cloned() {
                self.send(crate::notifications::actions::expire(&notification));
                let _ = self.state.close(id, CloseReason::Expired);
                changed = true;
            }
        }
        let instant = Instant::now();
        if preview_should_collapse(
            self.state.state(),
            self.hovered,
            self.settings.pause_on_hover,
            self.preview_deadline.is_some_and(|deadline| instant >= deadline),
        ) {
            // Sticky notifications stay active and reachable by hover/click,
            // but the preview still collapses after a few seconds.
            if self.state.transition(IslandState::Idle) {
                self.preview_deadline = None;
                changed = true;
            }
        }
        if self.media_peek_until.is_some_and(|until| instant >= until) {
            self.media_peek_until = None;
            changed = true;
        }
        if changed {
            self.sync_after_change(cx);
        }
    }

    fn ensure_reply_input(&mut self, cx: &mut Context<Self>) {
        let Some(current) = self.state.current().cloned() else {
            self.reply = None;
            self.reply_notification_id = None;
            return;
        };
        if !matches!(crate::messaging::reply_capability(&current), ReplyCapability::Inline { .. }) {
            self.reply = None;
            self.reply_notification_id = None;
            return;
        }
        if self.reply_notification_id == Some(current.id) && self.reply.is_some() {
            return;
        }
        let sender = if current.app_name.is_empty() { "sender".to_string() } else { current.app_name.clone() };
        let handle = cx.entity();
        let notification = current.clone();
        let reply = cx.new(|cx| {
            let n = notification.clone();
            let h_send = handle.clone();
            let h_cancel = handle.clone();
            ReplyInput::new(cx, sender)
                .on_send(Arc::new(move |text: &str, app: &mut App| {
                    if let Some(command) = crate::notifications::actions::send_reply(&n, text) {
                        let _ = app.update_entity(&h_send, |island, cx| {
                            island.handle_ui_command(command, cx);
                        });
                    }
                }))
                .on_cancel(Arc::new(move |app: &mut App| {
                    let _ = app.update_entity(&h_cancel, |island, cx| island.collapse(cx));
                }))
        });
        self.reply = Some(reply);
        self.reply_notification_id = Some(current.id);
    }

    fn expand(&mut self, cx: &mut Context<Self>) {
        if self.state.transition(IslandState::Expanded) {
            self.preview_deadline = None;
            self.ensure_reply_input(cx);
            self.report_expanded();
            self.update_spring_targets(true);
            self.report_input_region(false);
            cx.notify();
        }
    }

    fn collapse(&mut self, cx: &mut Context<Self>) {
        if self.state.transition(IslandState::Idle) {
            self.preview_deadline = None;
            self.reply = None;
            self.reply_notification_id = None;
            self.report_expanded();
            self.update_spring_targets(true);
            self.report_input_region(false);
            cx.notify();
        }
    }

    fn toggle_dnd(&mut self, cx: &mut Context<Self>) {
        let next = !self.state.do_not_disturb();
        self.state.set_do_not_disturb(next);
        self.settings.do_not_disturb = next;
        let _ = crate::config::settings::save(&self.settings_path, &self.settings);
        self.send(BackendCommand::SetDoNotDisturb(next));
        cx.notify();
    }

    fn clear_history(&mut self, cx: &mut Context<Self>) {
        self.state.history_mut().clear();
        self.state.clear_active();
        self.notifications.clear();
        let _ = crate::config::persistence::save_history(&self.history_path, self.state.history());
        self.send(BackendCommand::ClearHistory);
        self.update_spring_targets(true);
        self.report_input_region(false);
        cx.notify();
    }

    fn handle_key(&mut self, event: &gpui::KeyDownEvent, _window: &mut Window, cx: &mut Context<Self>) {
        if event.keystroke.key == "escape" {
            self.collapse(cx);
        }
    }

    fn build_expanded_model(&self) -> ExpandedCard {
        let current = self.state.current().cloned();
        let active_id = current.as_ref().map(|n| n.id);
        let recent: Vec<_> = self
            .state
            .history()
            .records()
            .iter()
            .filter(|n| Some(n.id) != active_id)
            .take(3)
            .cloned()
            .collect();
        ExpandedCard::new(current, recent, self.media.clone())
            .dnd(self.state.do_not_disturb())
            .eq_phase(self.springs.eq_phase)
            .reply(self.reply.clone())
    }
}

impl gpui::Render for Island {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let now = Instant::now();
        let dt = now.saturating_duration_since(self.last_frame).as_secs_f32();
        self.last_frame = now;

        // The compositor restricts the surface's input region to the pill, or
        // to the top-bar centre hover zone while the island is collapsed, so
        // the window's own hover flag tracks the pointer over the island.
        let hovered_now = window.is_window_hovered();
        if hovered_now != self.hovered {
            self.hovered = hovered_now;
            if self.settings.pause_on_hover {
                self.notifications.set_paused(hovered_now);
            }
            self.update_spring_targets(true);
            self.report_input_region(false);
        }

        let state = self.state.state();
        let hidden = self.pill_hidden();
        let eq_running = self.media.is_playing()
            && !hidden
            && (state == IslandState::Expanded || state == IslandState::Idle);

        if self.springs.step(dt, eq_running) {
            if self.springs.is_animating() {
                self.report_input_region(false);
            }
            window.request_animation_frame();
        } else if self.springs.is_animating() {
            window.request_animation_frame();
        }

        let cur_w = self.springs.width.value.max(0.0);
        let cur_h = self.springs.height.value.max(0.0);
        let cur_r = self.springs.radius.value.max(0.0).min(cur_w.min(cur_h) / 2.0);
        let visible = cur_w > 0.5 && cur_h > 0.5;
        let border = if self.hovered {
            components::island_border_hover()
        } else {
            components::island_border()
        };

        let handle = cx.entity();
        let mut pill = div()
            .id("island-shell")
            .w(px(cur_w))
            .min_h(px(cur_h))
            .rounded(px(cur_r))
            .bg(components::island_bg())
            .border_1()
            .border_color(border)
            .shadow_lg()
            .overflow_hidden()
            .flex()
            .flex_col()
            .items_center()
            .justify_center();

        match state {
            IslandState::Expanded => {
                let handle_cmd = handle.clone();
                let handle_col = handle.clone();
                let handle_dnd = handle.clone();
                let handle_clr = handle.clone();
                let card = self
                    .build_expanded_model()
                    .on_command(Arc::new(move |command, app: &mut App| {
                        let _ = app.update_entity(&handle_cmd, |island, cx| {
                            island.handle_ui_command(command, cx);
                        });
                    }))
                    .on_collapse(Arc::new(move |app: &mut App| {
                        let _ = app.update_entity(&handle_col, |island, cx| island.collapse(cx));
                    }))
                    .on_toggle_dnd(Arc::new(move |app: &mut App| {
                        let _ = app.update_entity(&handle_dnd, |island, cx| island.toggle_dnd(cx));
                    }))
                    .on_clear_history(Arc::new(move |app: &mut App| {
                        let _ = app.update_entity(&handle_clr, |island, cx| island.clear_history(cx));
                    }));
                pill = pill.justify_start().child(card.view());
            }
            IslandState::Preview => {
                if let Some(notification) = self.state.current().cloned() {
                    let handle_cmd = handle.clone();
                    let handle_expand = handle.clone();
                    let banner = NotificationBanner::new(notification)
                        .hovered(self.hovered)
                        .on_command(Arc::new(move |command, app: &mut App| {
                            let _ = app.update_entity(&handle_cmd, |island, cx| {
                                island.handle_ui_command(command, cx);
                            });
                        }))
                        .on_expand(Arc::new(move |app: &mut App| {
                            let _ = app.update_entity(&handle_expand, |island, cx| island.expand(cx));
                        }));
                    pill = pill.justify_start().child(banner.view());
                }
            }
            IslandState::Idle => {
                let compact = CompactPill::idle().with_status(
                    !self.state.history().records().is_empty(),
                    self.state.do_not_disturb(),
                );
                pill = pill.child(compact.render_contents(&self.media, self.springs.eq_phase));
            }
        }

        let mut root = div()
            .id("dynamic-island")
            .w_full()
            .h_full()
            .flex()
            .flex_col()
            .items_center()
            .on_key_down(cx.listener(Self::handle_key))
            .on_hover({
                let handle = handle.clone();
                move |hovered: &bool, _window: &mut Window, cx: &mut App| {
                    if !*hovered {
                        return;
                    }
                    let _ = cx.update_entity(&handle, |island, cx| {
                        if island.settings.hover_to_expand && island.state.state() != IslandState::Expanded {
                            island.expand(cx);
                        }
                    });
                }
            });

        if state == IslandState::Idle {
            let handle_click = handle.clone();
            root = root.cursor_pointer().on_click(
                move |_event: &gpui::ClickEvent, _window: &mut Window, cx: &mut App| {
                    let _ = cx.update_entity(&handle_click, |island, cx| island.expand(cx));
                },
            );
        }

        let hot_w = self.settings.hover_zone_width.max(1.0);
        let hot_h = self.settings.hover_zone_height.max(1.0);
        root.child(
            div()
                .id("island-hover-zone")
                .w(px(hot_w.max(cur_w)))
                .h(px(hot_h.max(cur_h)))
                .flex()
                .items_start()
                .justify_center()
                .when(visible, |zone| zone.child(pill)),
        )
    }
}

/// Type alias used by the launch code to keep signatures readable.
pub type IslandEntity = Entity<Island>;

/// Send an event from a background source into the island's pump.
pub type IslandEventSender = EventSender;
