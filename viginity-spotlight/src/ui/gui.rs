//! Spotlight window (eframe/egui), styled after the reference launcher:
//! centered glass panel, search row with magnifier and "Open" hint, a row of
//! app/category chips, then a scrollable result list with rounded icons.

use std::collections::{HashMap, HashSet};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicUsize, Ordering};
use std::sync::mpsc::Receiver;
use std::sync::Arc;
use std::time::{Duration, Instant};

use x11rb::connection::Connection;
use x11rb::protocol::xproto::ConnectionExt as _;
use x11rb::wrapper::ConnectionExt as _;

use eframe::egui;
use egui::{
    load::SizedTexture, Align2, Color32, Context, CornerRadius, FontId, Frame, Image, Key, Margin,
    Order, Pos2, Rect, Response, RichText, ScrollArea, Sense, Stroke, TextureHandle, Vec2,
    ViewportCommand, Widget,
};
use tokio::sync::mpsc::UnboundedSender;

use crate::core::async_search::{SearchRequest, SearchResults};
use crate::core::launcher;
use crate::core::search_result::{ResultType, SearchResult};
use crate::dbus::UiCommand;
use crate::Application;

use super::animation::{debug, duration, Motion};
use super::icons::IconCache;
use super::layout::LauncherLayout as L;
use super::monitor::{
    detect_active_monitor, validated_screen_with_conn, window_geometry_and_screen, ScreenRect,
};

// Reference width 505px, scaled up 50%.

#[derive(Clone)]
struct Chip {
    label: String,
    key: String,
}

#[derive(Clone)]
enum PendingAction {
    Activate(usize),
    OpenLocation(SearchResult),
    CopyPath(String),
}

/// Popup state for the macOS-style result context menu.
#[derive(Clone)]
struct ResultMenu {
    /// Index into the visible (filtered) result list.
    row: usize,
    result: SearchResult,
    /// Pointer position in window/content coordinates.
    pos: Pos2,
    /// Painted area from the previous frame, used for outside-click detection.
    rect: Rect,
}

#[derive(Clone, Copy)]
enum MenuChoice {
    Open,
    OpenLocation,
    CopyPath,
}

/// A long-lived X11 connection. Creating a connection (and interning atoms)
/// on every frame / resize used to add synchronous round-trips to the UI
/// thread; we keep one for the lifetime of the launcher instead.
struct X11Handle {
    conn: x11rb::rust_connection::RustConnection,
    root: u32,
    atom_wm_type: u32,
    atom_wm_type_utility: u32,
    atom_wm_state: u32,
    atom_wm_state_above: u32,
    atom_wm_state_stays_on_top: u32,
    atom_active_window: u32,
}

impl X11Handle {
    fn connect() -> Option<Self> {
        let (conn, screen_num) = x11rb::connect(None).ok()?;
        let root = conn
            .setup()
            .roots
            .get(screen_num)
            .map(|screen| screen.root)
            .unwrap_or(0);
        let atom = |name: &[u8]| -> u32 {
            conn.intern_atom(false, name)
                .ok()
                .and_then(|cookie| cookie.reply().ok())
                .map(|reply| reply.atom)
                .unwrap_or(0)
        };
        let atom_wm_type = atom(b"_NET_WM_WINDOW_TYPE");
        let atom_wm_type_utility = atom(b"_NET_WM_WINDOW_TYPE_UTILITY");
        let atom_wm_state = atom(b"_NET_WM_STATE");
        let atom_wm_state_above = atom(b"_NET_WM_STATE_ABOVE");
        let atom_wm_state_stays_on_top = atom(b"_NET_WM_STATE_STAYS_ON_TOP");
        let atom_active_window = atom(b"_NET_ACTIVE_WINDOW");
        Some(Self {
            conn,
            root,
            atom_wm_type,
            atom_wm_type_utility,
            atom_wm_state,
            atom_wm_state_above,
            atom_wm_state_stays_on_top,
            atom_active_window,
        })
    }
}

pub struct SpotlightApp {
    active_screen: ScreenRect,
    query: String,
    results: Vec<SearchResult>,
    chips: Vec<Chip>,
    active_chip: Option<String>,
    selected: usize,
    visible: bool,
    first_frame: bool,
    initially_visible: bool,
    focus_search: bool,
    had_focus: bool,
    generation: u64,
    pending_click: Option<usize>,
    pending_action: Option<PendingAction>,
    result_menu: Option<ResultMenu>,

    ui_rx: Receiver<UiCommand>,
    results_rx: Receiver<SearchResults>,
    last_size: Option<Vec2>,
    last_center: Option<Vec2>,
    last_scroll_row: Option<usize>,
    row_birth: HashMap<String, Instant>,
    seen_results: HashSet<String>,
    scroll_target: f32,
    hidden_sent: bool,
    monitor_size: Option<Vec2>,
    max_results_height: f32,
    dpi_scale: f32,
    search_tx: UnboundedSender<SearchRequest>,
    visible_state: Arc<AtomicBool>,
    result_count: Arc<AtomicUsize>,
    window_id: Arc<AtomicU32>,
    center_on_resize: bool,
    #[allow(dead_code)]
    center_y_compensation: f32,
    close_after_selection: bool,
    icons: IconCache,
    x11: Option<X11Handle>,
    last_outside_check: Instant,
    last_screen_check: Instant,
    last_window_rect: Option<(i32, i32, i32, i32)>,
}

impl SpotlightApp {
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        query: String,
        ui_rx: Receiver<UiCommand>,
        results_rx: Receiver<SearchResults>,
        search_tx: UnboundedSender<SearchRequest>,
        visible_state: Arc<AtomicBool>,
        result_count: Arc<AtomicUsize>,
        window_id: Arc<AtomicU32>,
        center_on_resize: bool,
        #[allow(dead_code)] center_y_compensation: f32,
        initially_visible: bool,
    ) -> Self {
        Self {
            active_screen: detect_active_monitor(1.0),
            query,
            results: Vec::new(),
            chips: Self::default_chips(),
            active_chip: None,
            selected: 0,
            visible: false,
            first_frame: true,
            initially_visible,
            focus_search: true,
            had_focus: false,
            generation: 0,
            pending_click: None,
            pending_action: None,
            result_menu: None,
            ui_rx,
            results_rx,
            last_size: None,
            last_center: None,
            last_scroll_row: None,
            row_birth: HashMap::new(),
            seen_results: HashSet::new(),
            scroll_target: 0.0,
            hidden_sent: false,
            monitor_size: None,
            max_results_height: 500.0,
            dpi_scale: 1.0,
            search_tx,
            visible_state,
            result_count,
            window_id,
            center_on_resize,
            center_y_compensation,
            close_after_selection: Application::close_after_selection(),
            icons: IconCache::new(),
            x11: None,
            last_outside_check: Instant::now() - Duration::from_secs(1),
            last_window_rect: None,
            last_screen_check: Instant::now() - Duration::from_secs(1),
        }
    }

    fn poll(&mut self, ctx: &Context) {
        let mut changed = false;
        while let Ok(command) = self.ui_rx.try_recv() {
            changed = true;
            match command {
                UiCommand::Show => self.show(ctx),
                UiCommand::Hide => self.hide(ctx),
                UiCommand::Toggle => {
                    if self.visible {
                        self.hide(ctx);
                    } else {
                        self.show(ctx);
                    }
                }
                UiCommand::Search(query) => {
                    self.query = query;
                    self.selected = 0;
                    self.request_search();
                }
            }
        }

        while let Ok(batch) = self.results_rx.try_recv() {
            // A late batch for an older query must never replace newer text.
            if batch.generation != self.generation {
                continue;
            }
            changed = true;
            let now = Instant::now();
            for result in &batch.results {
                if self.seen_results.insert(result.id.clone()) {
                    self.row_birth.insert(result.id.clone(), now);
                }
            }
            self.results = batch.results;
            self.selected = 0;
            self.last_scroll_row = None;
            self.scroll_target = 0.0;
            self.active_chip = None;
            self.result_menu = None;
            self.update_chips();
            self.sync_size(ctx);
        }

        if changed {
            ctx.request_repaint();
        }
    }

    fn default_chips() -> Vec<Chip> {
        // Only the four result-category filters; no accidental app-name chips.
        ["Applications", "Folders", "Files", "Settings"]
            .into_iter()
            .map(|category| Chip {
                label: category.to_string(),
                key: format!("cat:{category}"),
            })
            .collect()
    }

    fn update_chips(&mut self) {
        self.chips = Self::default_chips();
    }

    /// Result indices currently visible after applying the active chip filter.
    fn visible_indices(&self) -> Vec<usize> {
        let Some(chip) = &self.active_chip else {
            return (0..self.results.len()).collect();
        };
        let (kind, value) = chip.split_once(':').unwrap_or(("", chip.as_str()));
        self.results
            .iter()
            .enumerate()
            .filter(|(_, result)| match kind {
                "cat" => result.category.eq_ignore_ascii_case(value),
                "name" => result.name.to_lowercase().contains(value),
                _ => true,
            })
            .map(|(index, _)| index)
            .collect()
    }

    fn request_search(&mut self) {
        self.scroll_target = 0.0;
        self.result_menu = None;
        self.generation += 1;
        let _ = self.search_tx.send(SearchRequest {
            query: self.query.clone(),
            generation: self.generation,
        });
        if self.query.is_empty() {
            self.results.clear();
            self.selected = 0;
        }
    }

    fn calc_target_height(&self) -> f32 {
        let visible_count = self.visible_indices().len();
        let anchor_y =
            self.active_screen.y + (self.active_screen.height - L::COLLAPSED_HEIGHT) / 2.0;
        let max_downward_h = (self.active_screen.y + self.active_screen.height - 30.0 - anchor_y)
            .max(L::COLLAPSED_HEIGHT);

        if visible_count == 0 {
            L::COLLAPSED_HEIGHT
        } else {
            let needed = L::COLLAPSED_HEIGHT + (visible_count as f32 * L::ROW_PITCH);
            needed.min(max_downward_h).min(L::DEFAULT_MAX_HEIGHT)
        }
    }

    fn update_max_results_height(&mut self) {
        let anchor_y =
            self.active_screen.y + (self.active_screen.height - L::COLLAPSED_HEIGHT) / 2.0;
        let max_downward_h = (self.active_screen.y + self.active_screen.height - 30.0 - anchor_y)
            .max(L::COLLAPSED_HEIGHT);
        self.max_results_height = (max_downward_h - L::COLLAPSED_HEIGHT)
            .min(L::DEFAULT_MAX_HEIGHT - L::COLLAPSED_HEIGHT)
            .max(L::ROW_PITCH);
    }

    fn ensure_x11(&mut self) -> Option<&X11Handle> {
        if self.x11.is_none() {
            self.x11 = X11Handle::connect();
        }
        self.x11.as_ref()
    }

    fn sync_screen_from_window(&mut self, ctx: &Context) -> Option<(i32, i32, i32, i32)> {
        let win = self.window_id.load(Ordering::Relaxed);
        if win == 0 {
            return None;
        }
        let dpi_scale = self.dpi_scale;
        let (rect, screen) = {
            let x11 = self.ensure_x11()?;
            window_geometry_and_screen(&x11.conn, x11.root, win, dpi_scale)?
        };
        if let Some(screen) = screen {
            if screen != self.active_screen {
                self.active_screen = screen;
                self.sync_size(ctx);
            }
        }
        self.last_window_rect = Some(rect);
        Some(rect)
    }

    fn sync_size(&mut self, ctx: &Context) {
        self.sync_size_with_position(ctx, false);
    }

    fn sync_size_with_position(&mut self, ctx: &Context, reposition: bool) {
        self.update_max_results_height();
        let width = L::WIDTH.min((self.active_screen.width - 24.0).max(240.0));
        let height = self.calc_target_height();
        let visible = self.visible_indices().len();

        self.result_count
            .store(self.results.len(), Ordering::Relaxed);

        let size = Vec2::new(width, height);
        let size_changed = self
            .last_size
            .map(|previous| (previous - size).length() > 0.5)
            .unwrap_or(true);
        if debug() {
            tracing::info!(
                "sync_size results={} visible={} width={width} height={height} size_changed={size_changed} reposition={reposition} last_size={:?}",
                self.results.len(),
                visible,
                self.last_size,
            );
        }
        if size_changed {
            ctx.send_viewport_cmd(ViewportCommand::InnerSize(size));
            self.last_size = Some(size);
        }

        let win = self.window_id.load(Ordering::Relaxed);
        if win != 0 {
            let phys_w = (width * self.dpi_scale).round() as u32;
            let phys_h = (height * self.dpi_scale).round() as u32;
            let phys_x = self.active_screen.physical_x
                + (self.active_screen.physical_width - phys_w as i32) / 2;
            let phys_collapsed_h = (L::COLLAPSED_HEIGHT * self.dpi_scale).round() as i32;
            let phys_y = self.active_screen.physical_y
                + (self.active_screen.physical_height - phys_collapsed_h) / 2;
            self.last_window_rect = Some((phys_x, phys_y, phys_w as i32, phys_h as i32));
            if let Some(x11) = self.ensure_x11() {
                if reposition {
                    let _ = x11rb::protocol::xproto::configure_window(
                        &x11.conn,
                        win,
                        &x11rb::protocol::xproto::ConfigureWindowAux::new()
                            .x(phys_x)
                            .y(phys_y)
                            .width(phys_w)
                            .height(phys_h),
                    );
                    let _ = x11.conn.flush();
                } else if size_changed {
                    // Only resize width/height once visible so typing or result
                    // updates never move the window away from its active monitor.
                    let _ = x11rb::protocol::xproto::configure_window(
                        &x11.conn,
                        win,
                        &x11rb::protocol::xproto::ConfigureWindowAux::new()
                            .width(phys_w)
                            .height(phys_h),
                    );
                    let _ = x11.conn.flush();
                }
            }
        } else if self.center_on_resize && reposition {
            // Fallback when window_id is not yet known
            let origin = Vec2::new(
                self.active_screen.x + (self.active_screen.width - width) / 2.0,
                self.active_screen.y + (self.active_screen.height - L::COLLAPSED_HEIGHT) / 2.0,
            );
            let changed = self
                .last_center
                .map(|previous| (previous - origin).length() > 0.5)
                .unwrap_or(true);
            if changed || size_changed {
                if debug() {
                    tracing::info!(
                        "position requested inner_size=({width},{height}) outer=({:.1},{:.1}) screen={:?}",
                        origin.x,
                        origin.y,
                        self.active_screen,
                    );
                }
                ctx.send_viewport_cmd(ViewportCommand::OuterPosition(egui::pos2(
                    origin.x, origin.y,
                )));
                self.last_center = Some(origin);
            }
        }
    }

    /// Open/close fade value. `egui` handles reverse-from-current automatically.
    fn open_value(&self, ctx: &Context) -> f32 {
        let target = self.visible;
        let seconds = duration(if target { Motion::OPEN } else { Motion::CLOSE });
        let value = ctx.animate_bool_with_time_and_easing(
            anim_id("open"),
            target,
            seconds,
            egui::emath::easing::cubic_out,
        );
        if debug() {
            tracing::info!("open target={target} seconds={seconds} value={value:.3}");
        }
        value
    }

    fn show(&mut self, ctx: &Context) {
        self.active_screen = detect_active_monitor(self.dpi_scale);
        if self.chips.is_empty() {
            self.update_chips();
        }
        self.visible = true;
        self.had_focus = false;
        self.hidden_sent = false;
        self.visible_state.store(true, Ordering::Relaxed);
        self.focus_search = true;
        // A launcher started with --query (or restored with text) should search
        // immediately instead of waiting for the next keystroke.
        if !self.query.is_empty() {
            self.request_search();
        }
        ctx.send_viewport_cmd(ViewportCommand::Visible(true));
        ctx.send_viewport_cmd(ViewportCommand::Focus);
        self.sync_size_with_position(ctx, true);

        let win = self.window_id.load(Ordering::Relaxed);
        if win != 0 {
            if let Some(x11) = self.ensure_x11() {
                let _ = x11rb::protocol::xproto::map_window(&x11.conn, win);

                // Set window properties for popup/utility.
                if x11.atom_wm_type != 0 && x11.atom_wm_type_utility != 0 {
                    let _ = x11.conn.change_property32(
                        x11rb::protocol::xproto::PropMode::REPLACE,
                        win,
                        x11.atom_wm_type,
                        x11rb::protocol::xproto::AtomEnum::ATOM,
                        &[x11.atom_wm_type_utility],
                    );
                }

                if x11.atom_wm_state != 0
                    && x11.atom_wm_state_above != 0
                    && x11.atom_wm_state_stays_on_top != 0
                {
                    let _ = x11.conn.change_property32(
                        x11rb::protocol::xproto::PropMode::REPLACE,
                        win,
                        x11.atom_wm_state,
                        x11rb::protocol::xproto::AtomEnum::ATOM,
                        &[x11.atom_wm_state_above, x11.atom_wm_state_stays_on_top],
                    );
                }

                // Activate window via _NET_ACTIVE_WINDOW ClientMessage.
                if x11.root != 0 && x11.atom_active_window != 0 {
                    let event = x11rb::protocol::xproto::ClientMessageEvent {
                        response_type: x11rb::protocol::xproto::CLIENT_MESSAGE_EVENT,
                        format: 32,
                        sequence: 0,
                        window: win,
                        type_: x11.atom_active_window,
                        data: x11rb::protocol::xproto::ClientMessageData::from([
                            2, // 2 = direct client
                            x11rb::CURRENT_TIME,
                            0,
                            0,
                            0,
                        ]),
                    };
                    let _ = x11.conn.send_event(
                        false,
                        x11.root,
                        x11rb::protocol::xproto::EventMask::SUBSTRUCTURE_REDIRECT
                            | x11rb::protocol::xproto::EventMask::SUBSTRUCTURE_NOTIFY,
                        event,
                    );
                }

                let _ = x11rb::protocol::xproto::set_input_focus(
                    &x11.conn,
                    x11rb::protocol::xproto::InputFocus::POINTER_ROOT,
                    win,
                    x11rb::CURRENT_TIME,
                );
                let _ = x11.conn.flush();
            }
        }

        ctx.request_repaint();
    }

    fn hide(&mut self, ctx: &Context) {
        self.visible = false;
        self.had_focus = false;
        self.result_menu = None;
        self.visible_state.store(false, Ordering::Relaxed);
        // A fresh open always starts with an empty field and no results.
        self.query.clear();
        self.generation += 1;
        let _ = self.search_tx.send(SearchRequest {
            query: String::new(),
            generation: self.generation,
        });
        self.results.clear();
        // Keep category chips populated so reopening fills the full collapsed
        // height instead of leaving a hollow ghosted gap inside the window frame.
        self.update_chips();
        self.active_chip = None;
        self.selected = 0;
        self.last_scroll_row = None;
        self.result_count.store(0, Ordering::Relaxed);
        self.sync_size(ctx);
        ctx.send_viewport_cmd(ViewportCommand::Visible(false));
        self.hidden_sent = true;
        ctx.request_repaint();
    }

    fn activate(&mut self, ctx: &Context) {
        let indices = self.visible_indices();
        let Some(&result_index) = indices.get(self.selected) else {
            return;
        };
        let Some(result) = self.results.get(result_index).cloned() else {
            return;
        };
        tracing::info!(
            "activating result: id='{}' name='{}'",
            result.id,
            result.name
        );
        let launched = launcher::activate_result(&result);
        tracing::info!("activate_result returned: {launched}");
        if self.close_after_selection {
            self.hide(ctx);
        }
    }

    #[allow(deprecated)]
    /// macOS-style context menu for the result row that was right-clicked.
    /// Drawn in its own foreground area so it is fully opaque, unlike egui's
    /// built-in popup frame which inherits the transparent launcher visuals.
    fn draw_result_menu(&mut self, ctx: &Context) {
        let Some(menu) = self.result_menu.clone() else {
            return;
        };

        const MENU_WIDTH: f32 = 232.0;
        const ITEM_HEIGHT: f32 = 26.0;
        const SEPARATOR_HEIGHT: f32 = 9.0;
        const MENU_PADDING: f32 = 5.0;

        let show_location = matches!(
            menu.result.typ,
            ResultType::Application | ResultType::File | ResultType::Folder
        );
        let content_width = MENU_WIDTH - MENU_PADDING * 2.0;
        let item_count = if show_location { 3.0 } else { 2.0 };
        let menu_height = MENU_PADDING * 2.0 + ITEM_HEIGHT * item_count + SEPARATOR_HEIGHT + 2.0;

        // Keep the menu inside the window, flipping up/left at the edges.
        let view = ctx.content_rect();
        let mut pos = menu.pos;
        if pos.x + MENU_WIDTH > view.right() - 6.0 {
            pos.x = (view.right() - 6.0 - MENU_WIDTH).max(view.left() + 6.0);
        }
        if pos.y + menu_height > view.bottom() - 6.0 {
            pos.y = (view.bottom() - 6.0 - menu_height).max(view.top() + 6.0);
        }

        let open_source = if menu.result.icon_source.is_empty() {
            match menu.result.typ {
                ResultType::Folder => "image://spotlight/folder".to_string(),
                ResultType::File => "image://spotlight/text-x-generic".to_string(),
                ResultType::Setting => "image://spotlight/preferences-system".to_string(),
                _ => "image://spotlight/application-x-executable".to_string(),
            }
        } else {
            menu.result.icon_source.clone()
        };
        let open_icon = self.icons.load(ctx, &open_source);
        let location_icon = self
            .icons
            .load_monochrome(ctx, "image://spotlight/folder-open");
        let copy_icon = self
            .icons
            .load_monochrome(ctx, "image://spotlight/edit-copy");

        let mut chosen: Option<MenuChoice> = None;
        let area = egui::Area::new(egui::Id::new("spotlight-result-menu"))
            .order(Order::Foreground)
            .fixed_pos(pos)
            .constrain(false)
            .show(ctx, |ui| {
                Frame::NONE
                    .inner_margin(Margin::same(5))
                    .corner_radius(CornerRadius::same(10))
                    .fill(Color32::from_rgb(42, 42, 45))
                    .stroke(Stroke::new(
                        1.0,
                        Color32::from_rgba_unmultiplied(255, 255, 255, 22),
                    ))
                    .show(ui, |ui| {
                        ui.set_width(content_width);
                        ui.spacing_mut().item_spacing = Vec2::ZERO;

                        if Self::menu_item(ui, content_width, open_icon.as_ref(), "Open", true)
                            .clicked()
                        {
                            chosen = Some(MenuChoice::Open);
                        }

                        ui.add_space(2.0);
                        let (separator_rect, _) = ui.allocate_exact_size(
                            Vec2::new(content_width, SEPARATOR_HEIGHT),
                            Sense::hover(),
                        );
                        ui.painter().line_segment(
                            [
                                egui::pos2(separator_rect.left() + 10.0, separator_rect.center().y),
                                egui::pos2(
                                    separator_rect.right() - 10.0,
                                    separator_rect.center().y,
                                ),
                            ],
                            Stroke::new(1.0, Color32::from_rgba_unmultiplied(255, 255, 255, 26)),
                        );

                        if show_location
                            && Self::menu_item(
                                ui,
                                content_width,
                                location_icon.as_ref(),
                                "Open File Location",
                                false,
                            )
                            .clicked()
                        {
                            chosen = Some(MenuChoice::OpenLocation);
                        }

                        if Self::menu_item(
                            ui,
                            content_width,
                            copy_icon.as_ref(),
                            "Copy Path",
                            false,
                        )
                        .clicked()
                        {
                            chosen = Some(MenuChoice::CopyPath);
                        }
                    });
            });

        if let Some(state) = &mut self.result_menu {
            if state.row == menu.row && state.pos == menu.pos {
                state.rect = area.response.rect;
            }
        }

        let Some(choice) = chosen else {
            return;
        };
        self.result_menu = None;
        match choice {
            MenuChoice::Open => {
                self.pending_action = Some(PendingAction::Activate(menu.row));
            }
            MenuChoice::OpenLocation => {
                self.pending_action = Some(PendingAction::OpenLocation(menu.result));
            }
            MenuChoice::CopyPath => {
                let copy_text = if menu.result.location.is_empty() {
                    menu.result.id.clone()
                } else {
                    menu.result.location.clone()
                };
                self.pending_action = Some(PendingAction::CopyPath(copy_text));
            }
        }
        ctx.request_repaint();
    }

    fn menu_item(
        ui: &mut egui::Ui,
        width: f32,
        icon: Option<&TextureHandle>,
        label: &str,
        primary: bool,
    ) -> Response {
        let (rect, response) = ui.allocate_exact_size(Vec2::new(width, 26.0), Sense::click());
        if response.hovered() {
            ui.painter()
                .rect_filled(rect, CornerRadius::same(5), Color32::from_rgb(10, 132, 255));
        }

        let text_color = if response.hovered() {
            Color32::WHITE
        } else {
            Color32::from_gray(238)
        };

        if let Some(texture) = icon {
            let icon_rect = Rect::from_center_size(
                egui::pos2(rect.left() + 16.0, rect.center().y),
                Vec2::splat(15.0),
            );
            ui.painter().image(
                texture.id(),
                icon_rect,
                Rect::from_min_max(egui::pos2(0.0, 0.0), egui::pos2(1.0, 1.0)),
                Color32::WHITE,
            );
        }

        ui.painter().text(
            egui::pos2(rect.left() + 34.0, rect.center().y),
            Align2::LEFT_CENTER,
            label,
            FontId::proportional(if primary { 13.5 } else { 13.0 }),
            text_color,
        );
        response
    }
}

#[allow(deprecated)]
fn anim_id(name: &str) -> egui::Id {
    egui::Id::new(name)
}

#[allow(deprecated)]
fn anim_id_for<T: std::hash::Hash + std::fmt::Debug>(source: T) -> egui::Id {
    egui::Id::new(source)
}

/// Strip default widget frames/shadows; the panel draws its own surfaces.
fn apply_fonts(ctx: &Context) {
    let mut fonts = egui::FontDefinitions::default();
    let mut loaded = false;

    let candidates = [
        (
            "/usr/share/fonts/opentype/inter/Inter-SemiBold.otf",
            "/usr/share/fonts/opentype/inter/Inter-Medium.otf",
        ),
        (
            "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
            "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        ),
    ];

    for (bold_path, reg_path) in candidates {
        if let (Ok(bold_bytes), Ok(reg_bytes)) = (std::fs::read(bold_path), std::fs::read(reg_path))
        {
            fonts.font_data.insert(
                "custom_bold".to_owned(),
                std::sync::Arc::new(egui::FontData::from_owned(bold_bytes)),
            );
            fonts.font_data.insert(
                "custom_regular".to_owned(),
                std::sync::Arc::new(egui::FontData::from_owned(reg_bytes)),
            );

            fonts
                .families
                .entry(egui::FontFamily::Proportional)
                .or_default()
                .insert(0, "custom_regular".to_owned());
            loaded = true;
            break;
        }
    }

    let mut bold_family = fonts
        .families
        .get(&egui::FontFamily::Proportional)
        .cloned()
        .unwrap_or_default();
    if loaded {
        bold_family.retain(|f| f != "custom_bold");
        bold_family.insert(0, "custom_bold".to_owned());
    }
    fonts
        .families
        .insert(egui::FontFamily::Name("bold".into()), bold_family);
    ctx.set_fonts(fonts);
}

fn apply_visuals(ctx: &Context) {
    let mut visuals = egui::Visuals::dark();
    visuals.window_fill = Color32::TRANSPARENT;
    visuals.panel_fill = Color32::TRANSPARENT;
    visuals.extreme_bg_color = Color32::TRANSPARENT;
    visuals.window_shadow = egui::Shadow::NONE;
    visuals.popup_shadow = egui::Shadow::NONE;
    visuals.window_stroke = Stroke::NONE;
    visuals.text_edit_bg_color = Some(Color32::TRANSPARENT);
    visuals.window_corner_radius = CornerRadius::ZERO;

    for widget in [
        &mut visuals.widgets.inactive,
        &mut visuals.widgets.hovered,
        &mut visuals.widgets.active,
        &mut visuals.widgets.open,
        &mut visuals.widgets.noninteractive,
    ] {
        widget.bg_fill = Color32::TRANSPARENT;
        widget.bg_stroke = Stroke::NONE;
    }
    visuals.selection.bg_fill = Color32::from_rgb(0x2B, 0x79, 0xF4);
    visuals.selection.stroke = Stroke::new(1.0, Color32::WHITE);
    ctx.set_visuals(visuals);
}

impl eframe::App for SpotlightApp {
    fn logic(&mut self, ctx: &Context, _frame: &mut eframe::Frame) {
        if self.first_frame {
            self.first_frame = false;
            apply_fonts(ctx);
            apply_visuals(ctx);

            let (monitor, scale) = ctx.input(|input| {
                (
                    input.viewport().monitor_size,
                    input.viewport().native_pixels_per_point.unwrap_or(1.0),
                )
            });
            self.dpi_scale = scale;
            ctx.set_pixels_per_point(scale);
            self.monitor_size = monitor;
            self.active_screen = self.active_screen.rescaled(scale);
            self.sync_size_with_position(ctx, true);

            if self.initially_visible {
                self.show(ctx);
            } else {
                self.visible = false;
                self.visible_state.store(false, Ordering::Relaxed);
                self.result_count.store(0, Ordering::Relaxed);
                ctx.send_viewport_cmd(ViewportCommand::Visible(false));
            }
        }

        self.poll(ctx);
        let opening = self.open_value(ctx);
        let native_scale =
            ctx.input(|input| input.viewport().native_pixels_per_point.unwrap_or(1.0));
        let scale = native_scale.max(1.0);
        if (self.dpi_scale - scale).abs() > 0.05 {
            self.dpi_scale = scale;
            ctx.set_pixels_per_point(scale);
            self.active_screen = self.active_screen.rescaled(scale);
            self.sync_size(ctx);
        }
        if opening > 0.001 && opening < 0.999 {
            ctx.request_repaint();
        }
        // Revalidate the cached screen ~1x/s while open: a disconnected
        // secondary monitor must not leave the launcher centred off-screen.
        if self.visible && self.last_screen_check.elapsed() >= Duration::from_secs(1) {
            self.last_screen_check = Instant::now();
            let current_screen = self.active_screen;
            let dpi = self.dpi_scale;
            let validated = match self.ensure_x11() {
                Some(x11) => validated_screen_with_conn(&x11.conn, &current_screen, dpi),
                None => detect_active_monitor(dpi),
            };
            if validated != self.active_screen {
                self.active_screen = validated;
                self.sync_size(ctx);
            }
        }
        if !self.visible && opening <= 0.001 && !self.hidden_sent {
            ctx.send_viewport_cmd(ViewportCommand::Visible(false));
            self.hidden_sent = true;
            if debug() {
                tracing::info!("close complete: Visible(false)");
            }
        }
        if let Some(row) = self.pending_click.take() {
            self.selected = row;
            self.activate(ctx);
        }
        if !self.visible {
            return;
        }

        let visible_count = self.visible_indices().len();
        let (escape, down, up, enter) = ctx.input(|input| {
            (
                input.key_pressed(Key::Escape),
                input.key_pressed(Key::ArrowDown),
                input.key_pressed(Key::ArrowUp),
                input.key_pressed(Key::Enter),
            )
        });
        if escape {
            // Escape dismisses an open context menu first, like macOS. A second
            // Escape closes the launcher.
            if self.result_menu.take().is_some() {
                ctx.request_repaint();
                return;
            }
            self.hide(ctx);
            return;
        }

        // Close when the window loses focus AFTER having acquired focus
        let focused = ctx.input(|i| i.viewport().focused.unwrap_or(false));
        if focused {
            if !self.had_focus {
                self.had_focus = true;
                self.sync_screen_from_window(ctx);
            }
        }
        // NOTE: no forced-focus retries here. Repeatedly sending
        // _NET_ACTIVE_WINDOW / set_input_focus / ViewportCommand::Focus fought
        // the window manager's Alt+Tab switcher (focus stealing, jumps).
        // Focus is requested once in show(); if the compositor has not
        // reported focus yet, a click will deliver it.

        if self.visible && self.had_focus && !focused && opening > 0.95 {
            self.hide(ctx);
            return;
        }

        // Close when clicking outside the window. The pointer query is a
        // synchronous X11 round-trip, so poll it a few times per second instead
        // of on every frame.
        if self.visible
            && opening > 0.5
            && self.last_outside_check.elapsed() >= Duration::from_millis(250)
        {
            self.last_outside_check = Instant::now();
            // Pointer-only poll against the cached window rect; a full
            // geometry/Xinerama query here cost several X round-trips 8x/s.
            let actual_rect = self
                .last_window_rect
                .or_else(|| self.sync_screen_from_window(ctx));
            let (win_x, win_y, win_w, win_h) = actual_rect.unwrap_or_else(|| {
                let width = L::WIDTH.min((self.active_screen.width - 24.0).max(240.0));
                let height = self.calc_target_height();
                let phys_w = (width * self.dpi_scale).round() as i32;
                let phys_h = (height * self.dpi_scale).round() as i32;
                let phys_x = self.active_screen.physical_x
                    + (self.active_screen.physical_width - phys_w) / 2;
                let phys_collapsed_h = (L::COLLAPSED_HEIGHT * self.dpi_scale).round() as i32;
                let phys_y = self.active_screen.physical_y
                    + (self.active_screen.physical_height - phys_collapsed_h) / 2;
                (phys_x, phys_y, phys_w, phys_h)
            });

            let win = self.window_id.load(Ordering::Relaxed);
            let mut clicked_outside = false;
            if win != 0 {
                if let Some(x11) = self.ensure_x11() {
                    if x11.root != 0 {
                        if let Ok(ptr_cookie) = x11.conn.query_pointer(x11.root) {
                            if let Ok(ptr) = ptr_cookie.reply() {
                                let (px, py) = (ptr.root_x as i32, ptr.root_y as i32);
                                let button_down = (ptr.mask.bits()
                                    & (x11rb::protocol::xproto::KeyButMask::BUTTON1.bits()
                                        | x11rb::protocol::xproto::KeyButMask::BUTTON3.bits()))
                                    != 0;
                                if button_down {
                                    clicked_outside = px < win_x
                                        || px > win_x + win_w
                                        || py < win_y
                                        || py > win_y + win_h;
                                }
                            }
                        }
                    }
                }
            }
            if clicked_outside {
                self.hide(ctx);
                return;
            }
        }
        if down && visible_count > 0 {
            self.selected = (self.selected + 1).min(visible_count - 1);
        }
        if up && visible_count > 0 {
            self.selected = self.selected.saturating_sub(1);
        }
        if visible_count > 0 {
            let top = self.selected as f32 * L::ROW_PITCH;
            let bottom = top + L::ROW_PITCH;
            if top < self.scroll_target {
                self.scroll_target = top;
            } else if bottom > self.scroll_target + self.max_results_height {
                self.scroll_target = bottom - self.max_results_height;
            }
        }
        if enter && visible_count > 0 {
            self.pending_action = Some(PendingAction::Activate(self.selected));
        }

        if let Some(action) = self.pending_action.take() {
            match action {
                PendingAction::Activate(row) => {
                    self.selected = row;
                    self.activate(ctx);
                }
                PendingAction::OpenLocation(res) => {
                    launcher::open_file_location(&res);
                    if self.close_after_selection {
                        self.hide(ctx);
                    }
                }
                PendingAction::CopyPath(text) => {
                    ctx.copy_text(text);
                    if self.close_after_selection {
                        self.hide(ctx);
                    }
                }
            }
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let opening = self.open_value(ui.ctx());
        if opening <= 0.001 {
            return;
        }

        // A press outside an open context menu dismisses it. The same press must
        // not also activate the row under the pointer.
        let mut skip_row_clicks = false;
        if ui.input(|i| i.pointer.any_pressed()) {
            if let (Some(pos), Some(menu)) = (
                ui.input(|i| i.pointer.interact_pos()),
                self.result_menu.as_ref(),
            ) {
                if !menu.rect.contains(pos) {
                    skip_row_clicks = true;
                }
            }
        }
        if skip_row_clicks {
            self.result_menu = None;
        }

        egui::CentralPanel::default()
            .frame(Frame::NONE)
            .show(ui, |ui| {
                let slide = (1.0 - opening) * Motion::SLIDE;
                let available_size = ui.available_size();
                let glass_rect = egui::Rect::from_min_size(
                    egui::pos2(0.0, slide),
                    Vec2::new(available_size.x, (available_size.y - slide).max(0.0)),
                );

                ui.scope_builder(
                    egui::UiBuilder::new()
                        .max_rect(glass_rect)
                        .layout(egui::Layout::top_down(egui::Align::LEFT)),
                    |ui| {
                        ui.set_opacity(opening);
                        let shell_alpha = (235.0 * opening) as u8;
                        let shell = Frame::NONE
                            .inner_margin(Margin::same(12))
                            .corner_radius(CornerRadius::same(18))
                            .fill(Color32::from_rgba_unmultiplied(
                                30,
                                30,
                                30,
                                shell_alpha,
                            ))
                            .stroke(Stroke::new(1.0, Color32::from_rgba_unmultiplied(255, 255, 255, 30)));
                        shell.show(ui, |ui| {
                            ui.set_min_size(Vec2::new(
                                (glass_rect.width() - 24.0).max(0.0),
                                (glass_rect.height() - 24.0).max(0.0),
                            ));
                            // --- Search row -------------------------------------------------
                            ui.horizontal(|ui| {
                                ui.add_space(2.0);
                                ui.label(
                                    RichText::new("⌕")
                                        .color(Color32::from_gray(190))
                                        .size(20.0),
                                );
                                ui.add_space(6.0);

                                // Reserve room on the right so nothing crosses the
                                // boundary; shrink the field, not the pills/glyph.
                                let available = ui.available_width();
                                let right_glyph = 18.0;
                                let pill_reserve = if self.query.is_empty() { 0.0 } else { 54.0 };
                                let right_padding = 14.0;
                                let gap = 6.0;
                                let field_width = (available
                                    - right_glyph
                                    - pill_reserve
                                    - right_padding
                                    - gap
                                    - 2.0)
                                    .max(48.0);

                                let field = egui::TextEdit::singleline(&mut self.query)
                                    .frame(Frame::NONE)
                                    .background_color(Color32::TRANSPARENT)
                                    .hint_text("Search applications, files and settings")
                                    .font(egui::FontId::proportional(19.0))
                                    .text_color(Color32::WHITE)
                                    .desired_width(field_width);
                                let response = ui.add(field);
                                if self.focus_search || (self.visible && !response.has_focus() && self.selected == 0) {
                                    response.request_focus();
                                    self.focus_search = false;
                                }
                                if response.changed() {
                                    self.request_search();
                                    self.sync_size(ui.ctx());
                                }
                                if ui.input(|i| i.key_pressed(Key::Escape)) {
                                    self.hide(ui.ctx());
                                    return;
                                }
                                if (response.lost_focus() && ui.input(|i| i.key_pressed(Key::Enter)))
                                    || ui.input(|i| i.key_pressed(Key::Enter))
                                {
                                    if !self.visible_indices().is_empty() {
                                        self.activate(ui.ctx());
                                    }
                                }

                                ui.with_layout(
                                    egui::Layout::right_to_left(egui::Align::Center),
                                    |ui| {
                                        ui.add_space(right_padding);
                                        ui.label(
                                            RichText::new("▣")
                                                .color(Color32::from_gray(160))
                                                .size(16.0),
                                        );
                                        if !self.query.is_empty() {
                                            Frame::NONE
                                                .inner_margin(Margin::symmetric(7, 3))
                                                .corner_radius(CornerRadius::same(8))
                                                .fill(Color32::from_rgb(0x38, 0x38, 0x38))
                                                .show(ui, |ui| {
                                                    ui.label(
                                                        RichText::new("Open")
                                                            .color(Color32::from_gray(200))
                                                            .size(11.5),
                                                    );
                                                });
                                        }
                                    },
                                );
                            });

                            // --- Category / app chips ---------------------------------------
                            if !self.chips.is_empty() {
                                ui.add_space(4.0);
                                ScrollArea::horizontal()
                                    .id_salt("spotlight-chips")
                                    .show(ui, |ui| {
                                    ui.horizontal(|ui| {
                                        for chip in self.chips.clone() {
                                            let is_active =
                                                 self.active_chip.as_ref() == Some(&chip.key);
                                            let fill = if is_active {
                                                Color32::from_rgb(0x42, 0x42, 0x42)
                                            } else {
                                                Color32::from_rgb(0x34, 0x34, 0x34)
                                            };
                                            let response = egui::Button::new(
                                                RichText::new(&chip.label)
                                                    .color(if is_active {
                                                        Color32::WHITE
                                                    } else {
                                                        Color32::from_gray(210)
                                                    })
                                                    .size(12.0),
                                            )
                                            .fill(fill)
                                            .stroke(Stroke::NONE)
                                            .corner_radius(CornerRadius::same(6))
                                            .ui(ui);
                                            if response.clicked() {
                                                self.active_chip = if is_active {
                                                    None
                                                } else {
                                                    Some(chip.key.clone())
                                                };
                                                self.selected = 0;
                                                self.scroll_target = 0.0;
                                                self.sync_size(ui.ctx());
                                            }
                                        }
                                    });
                                });
                            }

                            if self.results.is_empty() {
                                return;
                            }

                            // --- Result list -------------------------------------------------
                            ui.add_space(6.0);
                            let indices = self.visible_indices();
                            // Borrow the result data for the list instead of
                            // cloning every SearchResult on every frame.
                            let results = std::mem::take(&mut self.results);
                            let selected = self.selected;
                            let available_h = ui.available_height().max(L::ROW_PITCH);
                            let max_scroll = (indices.len() as f32 * L::ROW_PITCH - available_h).max(0.0);
                            // Consume egui's already-smoothed delta so the
                            // ScrollArea doesn't also apply it (no double-smoothing).
                            let mut delta = 0.0;
                            ui.input_mut(|input| {
                                delta = input.smooth_scroll_delta.y;
                                input.smooth_scroll_delta = Vec2::ZERO;
                            });
                            self.scroll_target =
                                (self.scroll_target - delta).clamp(0.0, max_scroll);
                            let scroll_display = ui.ctx().animate_value_with_time(
                                anim_id("scroll"),
                                self.scroll_target,
                                duration(0.10),
                            );
                            if (scroll_display - self.scroll_target).abs() > 0.5 {
                                ui.ctx().request_repaint();
                            }
                            ScrollArea::vertical()
                                .id_salt("spotlight-results")
                                .max_height(available_h)
                                .vertical_scroll_offset(scroll_display)
                                .auto_shrink(false)
                                .show(ui, |ui| {
                                    for (row, &result_index) in indices.iter().enumerate() {
                                        let result = &results[result_index];
                                        let is_selected = row == selected;
                                        let select_alpha =
                                            ui.ctx().animate_bool_with_time_and_easing(
                                                anim_id_for(("select", result.id.as_str())),
                                                is_selected,
                                                duration(Motion::SELECTION),
                                                egui::emath::easing::cubic_out,
                                            );
                                        if select_alpha > 0.001 && select_alpha < 0.999 {
                                            ui.ctx().request_repaint();
                                        }
                                        let entry = self
                                            .row_birth
                                            .get(&result.id)
                                            .map(|born| {
                                                let stagger = Motion::ROW_STAGGER
                                                    * row.min(Motion::ROW_STAGGER_LIMIT) as f32;
                                                ((born.elapsed().as_secs_f32() - stagger)
                                                    / Motion::ROW_ENTRY)
                                                    .clamp(0.0, 1.0)
                                            })
                                            .unwrap_or(1.0);
                                        if entry < 0.999 {
                                            ui.ctx().request_repaint();
                                        }
                                        let background = if select_alpha > 0.005 {
                                            Color32::from_rgba_unmultiplied(
                                                0x3B,
                                                0x3B,
                                                0x3B,
                                                (select_alpha * 255.0) as u8,
                                            )
                                        } else {
                                            Color32::TRANSPARENT
                                        };
                                        if debug() {
                                            tracing::info!(
                                                "row={row} id={} selected={is_selected} anim_id={:?} select_alpha={select_alpha:.3} entry={entry:.3} fill_a={}",
                                                result.id,
                                                anim_id_for(("select", result.id.as_str())),
                                                (select_alpha * 255.0) as u8,
                                            );
                                        }

                                        let inner_resp = Frame::NONE
                                            .inner_margin(Margin::symmetric(12, 2))
                                            .corner_radius(CornerRadius::same(8))
                                            .fill(background)
                                            .show(ui, |ui| {
                                                ui.set_opacity(entry);
                                                // Three independent columns; the middle
                                                // shrinks, the right column never moves.
                                                let icon_width = L::ICON;
                                                let row_height = L::ROW_HEIGHT;
                                                let gap = 10.0;
                                                let category_width = 80.0;

                                                let width = ui.available_width();
                                                let (row_rect, row_resp) = ui.allocate_exact_size(
                                                    Vec2::new(width, row_height),
                                                    egui::Sense::hover(),
                                                );

                                                // Column 1: fixed icon (vertically centered).
                                                let icon_rect = egui::Rect::from_min_size(
                                                    egui::pos2(
                                                        row_rect.left(),
                                                        row_rect.center().y - icon_width / 2.0,
                                                    ),
                                                    Vec2::splat(icon_width),
                                                );
                                                if let Some(texture) =
                                                    self.icons.load(ui.ctx(), &result.icon_source)
                                                {
                                                    ui.put(
                                                        icon_rect,
                                                        Image::new(SizedTexture::from_handle(
                                                            &texture,
                                                         ))
                                                        .fit_to_exact_size(Vec2::splat(icon_width))
                                                        .corner_radius(CornerRadius::same(6)),
                                                    );
                                                }

                                                // Column 3: fixed-width, right-aligned category.
                                                let category_rect = egui::Rect::from_min_size(
                                                    egui::pos2(
                                                        row_rect.right() - category_width,
                                                        row_rect.center().y - 10.0,
                                                    ),
                                                    Vec2::new(category_width, 20.0),
                                                );

                                                // Column 2: text (single horizontal line: title + description)
                                                let text_left = row_rect.left() + icon_width + gap;
                                                let text_right = category_rect.left() - 8.0;
                                                let text_width = (text_right - text_left).max(0.0);
                                                let text_rect = egui::Rect::from_min_size(
                                                    egui::pos2(
                                                        text_left,
                                                        row_rect.center().y - 11.0,
                                                    ),
                                                    Vec2::new(text_width, 22.0),
                                                );

                                                let mut job = egui::text::LayoutJob::default();
                                                job.append(
                                                    &result.name,
                                                    0.0,
                                                    egui::TextFormat {
                                                        font_id: egui::FontId::new(14.5, egui::FontFamily::Name("bold".into())),
                                                        color: Color32::WHITE,
                                                        ..Default::default()
                                                    },
                                                );
                                                if !result.description.is_empty() {
                                                    job.append(
                                                        &result.description,
                                                        10.0,
                                                        egui::TextFormat {
                                                            font_id: egui::FontId::proportional(12.5),
                                                            color: Color32::from_gray(150),
                                                            ..Default::default()
                                                        },
                                                    );
                                                }
                                                job.halign = egui::Align::LEFT;
                                                job.wrap.max_rows = 1;

                                                ui.scope_builder(
                                                    egui::UiBuilder::new()
                                                        .max_rect(text_rect)
                                                        .layout(egui::Layout::left_to_right(
                                                            egui::Align::Center,
                                                        )),
                                                    |ui| {
                                                        ui.add(
                                                            egui::Label::new(job)
                                                                .truncate()
                                                                .halign(egui::Align::LEFT)
                                                                .show_tooltip_when_elided(false)
                                                                .selectable(false),
                                                        );
                                                    },
                                                );

                                                if !result.category.is_empty() {
                                                    ui.scope_builder(
                                                        egui::UiBuilder::new()
                                                            .max_rect(category_rect)
                                                            .layout(egui::Layout::right_to_left(
                                                                egui::Align::Center,
                                                            )),
                                                        |ui| {
                                                            ui.add(
                                                                egui::Label::new(
                                                                    RichText::new(&result.category)
                                                                        .color(Color32::from_gray(140))
                                                                        .size(11.5),
                                                                )
                                                                .halign(egui::Align::RIGHT)
                                                                .truncate()
                                                                .show_tooltip_when_elided(false)
                                                                .selectable(false),
                                                            );
                                                        },
                                                    );
                                                }

                                                row_resp
                                            });

                                        let row_id = ui.scope_id().with(("row", row, result.id.as_str()));
                                        let row_interact = ui
                                            .interact(inner_resp.response.rect, row_id, egui::Sense::click())
                                            .on_hover_cursor(egui::CursorIcon::PointingHand);

                                        if is_selected
                                            && !skip_row_clicks
                                            && ui.input(|i| {
                                                i.key_pressed(Key::Menu)
                                                    || (i.modifiers.shift && i.key_pressed(Key::F10))
                                            })
                                        {
                                            let rect = inner_resp.response.rect;
                                            self.result_menu = Some(ResultMenu {
                                                row,
                                                result: result.clone(),
                                                pos: rect.left_bottom() + Vec2::new(16.0, 2.0),
                                                rect: Rect::NOTHING,
                                            });
                                        }

                                        let pointer_moved = ui.input(|i| i.pointer.is_moving());
                                        if !skip_row_clicks
                                            && ((row_interact.hovered() && pointer_moved)
                                                || row_interact.clicked())
                                        {
                                            if self.selected != row {
                                                self.selected = row;
                                            }
                                        }

                                        if row_interact.clicked()
                                            && !row_interact.secondary_clicked()
                                            && !skip_row_clicks
                                        {
                                            tracing::info!(
                                                "Mouse clicked row {row}: name='{}' id='{}'",
                                                result.name,
                                                result.id
                                            );
                                            self.pending_action = Some(PendingAction::Activate(row));
                                        }

                                        if row_interact.secondary_clicked() && !skip_row_clicks {
                                            self.selected = row;
                                            if let Some(pos) =
                                                ui.input(|i| i.pointer.interact_pos())
                                            {
                                                self.result_menu = Some(ResultMenu {
                                                    row,
                                                    result: result.clone(),
                                                    pos,
                                                    rect: Rect::NOTHING,
                                                });
                                            }
                                        }
                                    }
                                });

                            self.results = results;

                            if let Some(action) = self.pending_action.take() {
                                match action {
                                    PendingAction::Activate(row) => {
                                        self.selected = row;
                                        self.activate(ui.ctx());
                                    }
                                    PendingAction::OpenLocation(res) => {
                                        launcher::open_file_location(&res);
                                        if self.close_after_selection {
                                            self.hide(ui.ctx());
                                        }
                                    }
                                    PendingAction::CopyPath(text) => {
                                        ui.ctx().copy_text(text);
                                        if self.close_after_selection {
                                            self.hide(ui.ctx());
                                        }
                                    }
                                }
                            }
                        });
                    },
                );
            });

        self.draw_result_menu(ui.ctx());
    }

    fn on_exit(&mut self, _gl: Option<&eframe::glow::Context>) {
        self.visible_state.store(false, Ordering::Relaxed);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use eframe::App as _;
    use std::sync::mpsc::sync_channel;
    use tokio::sync::mpsc::unbounded_channel;

    #[test]
    fn test_ui_renders_text_shapes() {
        let (_ui_tx, ui_rx) = sync_channel(8);
        let (results_tx, results_rx) = sync_channel(8);
        let (search_tx, _search_rx) = unbounded_channel();

        let visible = Arc::new(AtomicBool::new(true));
        let count = Arc::new(AtomicUsize::new(0));
        let win = Arc::new(AtomicU32::new(0));

        let mut app = SpotlightApp::new(
            "f".to_string(),
            ui_rx,
            results_rx,
            search_tx,
            visible,
            count,
            win,
            false,
            0.0,
            true,
        );

        let result = SearchResult {
            id: "viginity-filemanager".to_string(),
            name: "Files".to_string(),
            description: "Open files".to_string(),
            category: "Applications".to_string(),
            typ: ResultType::Application,
            location: "/usr/bin/viginity-filemanager".to_string(),
            icon_source: "image://spotlight/viginity-filemanager".to_string(),
            score: 100.0,
            data: Default::default(),
            frequency: 0,
            last_used: None,
        };

        let ctx = egui::Context::default();
        let mut raw_input = egui::RawInput::default();
        raw_input.screen_rect = Some(Rect::from_min_size(Pos2::ZERO, Vec2::new(680.0, 520.0)));

        let mut output = egui::FullOutput::default();
        let mut time = 0.0;
        for frame_idx in 0..10 {
            time += 0.05;
            raw_input.time = Some(time);
            if frame_idx == 1 {
                results_tx
                    .send(SearchResults {
                        results: vec![result.clone()],
                        generation: app.generation,
                    })
                    .unwrap();
            }
            let mut out = ctx.run_ui(raw_input.clone(), |ui| {
                let mut frame = eframe::Frame::_new_kittest();
                app.logic(ui.ctx(), &mut frame);
                app.ui(ui, &mut frame);
            });
            out.textures_delta.clear();
            output = out;
        }

        assert!(
            !output.shapes.is_empty(),
            "UI should produce rendered shapes"
        );
        let clipped_primitives = ctx.tessellate(output.shapes, 1.0);
        assert!(
            !clipped_primitives.is_empty(),
            "Tessellation should produce clipped primitives"
        );
        output.textures_delta.clear();
    }
}
