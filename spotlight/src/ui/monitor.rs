//! Multi-monitor active screen detection.
//!
//! Queries X11 Xinerama/pointer geometry and active window focus to find
//! which monitor currently has the cursor or focus, so the launcher appears
//! on the monitor where the user is actively working (not always on screen 0 / laptop screen).

use x11rb::connection::Connection;
use x11rb::protocol::randr::ConnectionExt as _;
use x11rb::protocol::xinerama::ConnectionExt as _;
use x11rb::protocol::xproto::ConnectionExt as _;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ScreenRect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
    pub physical_x: i32,
    pub physical_y: i32,
    pub physical_width: i32,
    pub physical_height: i32,
}

impl Default for ScreenRect {
    fn default() -> Self {
        Self {
            x: 0.0,
            y: 0.0,
            width: 1536.0,
            height: 864.0,
            physical_x: 0,
            physical_y: 0,
            physical_width: 1920,
            physical_height: 1080,
        }
    }
}

impl ScreenRect {
    pub fn center_x(&self) -> f32 {
        self.x + self.width / 2.0
    }

    pub fn center_y(&self) -> f32 {
        self.y + self.height / 2.0
    }

    /// Recompute logical coordinates when `dpi_scale` changes while keeping physical bounds.
    pub fn rescaled(&self, dpi_scale: f32) -> Self {
        let scale = if dpi_scale > 0.0 { dpi_scale } else { 1.0 };
        Self {
            x: self.physical_x as f32 / scale,
            y: self.physical_y as f32 / scale,
            width: self.physical_width as f32 / scale,
            height: self.physical_height as f32 / scale,
            ..*self
        }
    }
}

fn screen_rect_from_xinerama(s: &x11rb::protocol::xinerama::ScreenInfo, scale: f32) -> ScreenRect {
    ScreenRect {
        x: s.x_org as f32 / scale,
        y: s.y_org as f32 / scale,
        width: s.width as f32 / scale,
        height: s.height as f32 / scale,
        physical_x: s.x_org as i32,
        physical_y: s.y_org as i32,
        physical_width: s.width as i32,
        physical_height: s.height as i32,
    }
}

fn find_screen_containing(
    screens: &[x11rb::protocol::xinerama::ScreenInfo],
    px: i32,
    py: i32,
    scale: f32,
) -> Option<ScreenRect> {
    for s in screens {
        let sx = s.x_org as i32;
        let sy = s.y_org as i32;
        let sw = s.width as i32;
        let sh = s.height as i32;
        if px >= sx && px < sx + sw && py >= sy && py < sy + sh {
            return Some(screen_rect_from_xinerama(s, scale));
        }
    }
    None
}

/// Query an X11 window's root-space geometry `(x, y, width, height)` and the
/// Xinerama screen containing its center.
pub fn window_geometry_and_screen(
    conn: &impl Connection,
    root: u32,
    win: u32,
    dpi_scale: f32,
) -> Option<((i32, i32, i32, i32), Option<ScreenRect>)> {
    if win == 0 || root == 0 {
        return None;
    }
    let scale = if dpi_scale > 0.0 { dpi_scale } else { 1.0 };
    let geom = conn.get_geometry(win).ok()?.reply().ok()?;
    let trans = conn
        .translate_coordinates(win, root, 0, 0)
        .ok()?
        .reply()
        .ok()?;
    let rect = (
        trans.dst_x as i32,
        trans.dst_y as i32,
        geom.width as i32,
        geom.height as i32,
    );
    let cx = rect.0 + rect.2 / 2;
    let cy = rect.1 + rect.3 / 2;

    let screen = conn
        .xinerama_is_active()
        .ok()
        .and_then(|c| c.reply().ok())
        .filter(|active| active.state != 0)
        .and_then(|_| conn.xinerama_query_screens().ok()?.reply().ok())
        .and_then(|reply| find_screen_containing(&reply.screen_info, cx, cy, scale));

    Some((rect, screen))
}

/// Return `current` if it still exists in the live Xinerama list; otherwise
/// re-detect. Used after a monitor is disconnected/reconnected so the launcher
/// never stays centred on (or gets resized against) a removed screen.
pub fn validated_screen(current: &ScreenRect, dpi_scale: f32) -> ScreenRect {
    if let Ok((conn, _)) = x11rb::connect(None) {
        return validated_screen_with_conn(&conn, current, dpi_scale);
    }
    detect_active_monitor(dpi_scale)
}

/// Same check reusing an existing X11 connection (avoids connect churn).
pub fn validated_screen_with_conn<C: Connection>(
    conn: &C,
    current: &ScreenRect,
    dpi_scale: f32,
) -> ScreenRect {
    let scale = if dpi_scale > 0.0 { dpi_scale } else { 1.0 };
    {
        if let Ok(cookie) = conn.xinerama_query_screens() {
            if let Ok(reply) = cookie.reply() {
                let exists = reply.screen_info.iter().any(|s| {
                    s.x_org as i32 == current.physical_x
                        && s.y_org as i32 == current.physical_y
                        && s.width as i32 == current.physical_width
                        && s.height as i32 == current.physical_height
                });
                if exists {
                    return *current;
                }
                tracing::info!(
                    "active screen {:?} no longer present; re-detecting",
                    (current.physical_x, current.physical_y)
                );
            }
        }
    }
    detect_active_monitor(scale)
}

fn output_matches_port(output_name: &str, port: &str) -> bool {
    let tail = port.rsplit('/').next().unwrap_or(port);
    if tail.is_empty() {
        return false;
    }
    output_name == tail
        || output_name
            .strip_suffix(tail)
            .is_some_and(|prefix| prefix.ends_with('-'))
}

fn primary_port_from_display_json(json: &str, active_outputs: &[&str]) -> Option<String> {
    let value: serde_json::Value = serde_json::from_str(json).ok()?;
    let monitors = value.get("monitors")?.as_object()?;
    let topologies = value.get("topologies")?.as_object()?;

    for topology in topologies.values() {
        let enabled = topology.get("enabled")?.as_array()?;
        if enabled.len() != active_outputs.len() {
            continue;
        }
        let mut remaining: Vec<&str> = active_outputs.to_vec();
        let all_match = enabled.iter().all(|id_val| {
            let Some(port) = id_val
                .as_str()
                .and_then(|id| monitors.get(id))
                .and_then(|m| m.get("preferredPort"))
                .and_then(|p| p.as_str())
            else {
                return false;
            };
            if let Some(idx) = remaining.iter().position(|out| output_matches_port(out, port)) {
                remaining.swap_remove(idx);
                true
            } else {
                false
            }
        });
        if !all_match {
            continue;
        }
        let primary_id = topology.get("primary")?.as_str()?;
        let port = monitors
            .get(primary_id)?
            .get("preferredPort")?
            .as_str()?;
        return Some(port.to_string());
    }
    None
}

fn primary_screen_from_randr(conn: &impl Connection, root: u32, scale: f32) -> Option<ScreenRect> {
    let res = conn
        .randr_get_screen_resources_current(root)
        .ok()?
        .reply()
        .ok()?;

    let mut active_outputs: Vec<(u32, String, ScreenRect)> = Vec::new();
    for &output in &res.outputs {
        let Ok(info_cookie) = conn.randr_get_output_info(output, res.config_timestamp) else {
            continue;
        };
        let Ok(info) = info_cookie.reply() else {
            continue;
        };
        if info.crtc == 0 {
            continue;
        }
        let Ok(crtc_cookie) = conn.randr_get_crtc_info(info.crtc, res.config_timestamp) else {
            continue;
        };
        let Ok(crtc) = crtc_cookie.reply() else {
            continue;
        };
        if crtc.width == 0 || crtc.height == 0 {
            continue;
        }
        let name = String::from_utf8_lossy(&info.name).into_owned();
        let rect = ScreenRect {
            x: crtc.x as f32 / scale,
            y: crtc.y as f32 / scale,
            width: crtc.width as f32 / scale,
            height: crtc.height as f32 / scale,
            physical_x: crtc.x as i32,
            physical_y: crtc.y as i32,
            physical_width: crtc.width as i32,
            physical_height: crtc.height as i32,
        };
        active_outputs.push((output, name, rect));
    }
    if active_outputs.is_empty() {
        return None;
    }

    // 1. Standard X11 primary output flag.
    if let Ok(primary_reply) = conn.randr_get_output_primary(root).ok().and_then(|c| c.reply().ok()).ok_or(()) {
        if primary_reply.output != 0 {
            if let Some((_, _, rect)) = active_outputs
                .iter()
                .find(|(oid, _, _)| *oid == primary_reply.output)
            {
                return Some(*rect);
            }
        }
    }

    // 2. XWayland on Viginity leaves XRandR primary unset (0); read Viginity's
    // display.json topology matching the currently connected outputs.
    if let Some(config_dir) = dirs::config_dir() {
        let display_json = config_dir.join("viginity").join("display.json");
        if let Ok(contents) = std::fs::read_to_string(display_json) {
            let names: Vec<&str> = active_outputs.iter().map(|(_, n, _)| n.as_str()).collect();
            if let Some(port) = primary_port_from_display_json(&contents, &names) {
                if let Some((_, _, rect)) = active_outputs
                    .iter()
                    .find(|(_, name, _)| output_matches_port(name, &port))
                {
                    return Some(*rect);
                }
            }
        }
    }

    None
}

fn find_primary_screen(
    conn: &impl Connection,
    root: u32,
    screens: &[x11rb::protocol::xinerama::ScreenInfo],
    scale: f32,
) -> Option<ScreenRect> {
    if let Some(randr_primary) = primary_screen_from_randr(conn, root, scale) {
        return Some(randr_primary);
    }
    screens
        .iter()
        .find(|s| s.x_org > 0)
        .map(|s| screen_rect_from_xinerama(s, scale))
}

/// Detect the monitor where the user's focused window resides, falling back to
/// the primary monitor when no specific screen/window is focused.
/// All coordinates returned are scaled to egui logical points.
pub fn detect_active_monitor(dpi_scale: f32) -> ScreenRect {
    let scale = if dpi_scale > 0.0 { dpi_scale } else { 1.0 };

    if let Ok((conn, screen_num)) = x11rb::connect(None) {
        let setup = conn.setup();
        if let Some(screen) = setup.roots.get(screen_num) {
            let root = screen.root;

            // 1. Query pointer location
            let pointer_pos = conn
                .query_pointer(root)
                .ok()
                .and_then(|c| c.reply().ok())
                .map(|p| (p.root_x as i32, p.root_y as i32));

            // 2. Query focused active window location
            let mut active_window_center = None;
            if let Ok(net_active_cookie) = conn.intern_atom(false, b"_NET_ACTIVE_WINDOW") {
                if let Ok(net_active) = net_active_cookie.reply() {
                    if let Ok(prop_cookie) = conn.get_property(
                        false,
                        root,
                        net_active.atom,
                        x11rb::protocol::xproto::AtomEnum::WINDOW,
                        0,
                        1,
                    ) {
                        if let Ok(prop) = prop_cookie.reply() {
                            if let Some(win) = prop.value32().and_then(|mut v| v.next()) {
                                if win != 0 && win != root {
                                    if let Ok(geom_cookie) = conn.get_geometry(win) {
                                        if let Ok(geom) = geom_cookie.reply() {
                                            if let Ok(trans_cookie) =
                                                conn.translate_coordinates(win, root, 0, 0)
                                            {
                                                if let Ok(trans) = trans_cookie.reply() {
                                                    let cx = trans.dst_x as i32
                                                        + (geom.width as i32) / 2;
                                                    let cy = trans.dst_y as i32
                                                        + (geom.height as i32) / 2;
                                                    active_window_center = Some((cx, cy));
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 3. Query Xinerama screens
            if let Ok(reply) = conn.xinerama_is_active() {
                if let Ok(active) = reply.reply() {
                    if active.state != 0 {
                        if let Some(screens_reply) = conn
                            .xinerama_query_screens()
                            .ok()
                            .and_then(|c| c.reply().ok())
                        {
                            let screens = screens_reply.screen_info;
                            if !screens.is_empty() {
                                // 1. Priority 1: Screen containing focused active window
                                if let Some((wx, wy)) = active_window_center {
                                    if let Some(found) =
                                        find_screen_containing(&screens, wx, wy, scale)
                                    {
                                        tracing::info!(
                                            "Active monitor detected (focused window at {}, {}): Screen at x={} y={} w={} h={}",
                                            wx, wy, found.physical_x, found.physical_y, found.physical_width, found.physical_height
                                        );
                                        return found;
                                    }
                                }

                                // 2. Priority 2: Configured primary screen (when no window is focused)
                                if let Some(primary) =
                                    find_primary_screen(&conn, root, &screens, scale)
                                {
                                    tracing::info!(
                                        "Active monitor detected (primary fallback): Screen at x={} y={} w={} h={}",
                                        primary.physical_x, primary.physical_y, primary.physical_width, primary.physical_height
                                    );
                                    return primary;
                                }

                                // 3. Priority 3: Screen containing pointer position
                                if let Some((px, py)) = pointer_pos {
                                    if let Some(found) =
                                        find_screen_containing(&screens, px, py, scale)
                                    {
                                        tracing::info!(
                                            "Active monitor detected (pointer at {}, {}): Screen at x={} y={} w={} h={}",
                                            px, py, found.physical_x, found.physical_y, found.physical_width, found.physical_height
                                        );
                                        return found;
                                    }
                                }

                                // Fallback to first screen
                                return screen_rect_from_xinerama(&screens[0], scale);
                            }
                        }
                    }
                }
            }

            // Fallback to full root window
            let pw = screen.width_in_pixels as i32;
            let ph = screen.height_in_pixels as i32;
            return ScreenRect {
                x: 0.0,
                y: 0.0,
                width: pw as f32 / scale,
                height: ph as f32 / scale,
                physical_x: 0,
                physical_y: 0,
                physical_width: pw,
                physical_height: ph,
            };
        }
    }

    ScreenRect::default()
}

#[cfg(test)]
mod tests {
    use super::*;
    use x11rb::protocol::xinerama::ScreenInfo;

    #[test]
    fn finds_screen_containing_point() {
        let screens = vec![
            ScreenInfo {
                x_org: 0,
                y_org: 231,
                width: 1920,
                height: 1080,
            },
            ScreenInfo {
                x_org: 1920,
                y_org: 0,
                width: 2400,
                height: 1350,
            },
        ];

        let laptop = find_screen_containing(&screens, 960, 771, 1.5).unwrap();
        assert_eq!(laptop.physical_x, 0);
        assert_eq!(laptop.physical_width, 1920);

        let monitor = find_screen_containing(&screens, 2950, 600, 1.5).unwrap();
        assert_eq!(monitor.physical_x, 1920);
        assert_eq!(monitor.physical_width, 2400);
        assert!((monitor.x - 1280.0).abs() < 0.1);
        assert!((monitor.width - 1600.0).abs() < 0.1);

        let rescaled = monitor.rescaled(1.25);
        assert!((rescaled.x - 1536.0).abs() < 0.1);
        assert!((rescaled.width - 1920.0).abs() < 0.1);
    }

    #[test]
    fn resolves_primary_port_from_viginity_display_json() {
        let json = r#"{
            "monitors": {
                "edid:laptop": { "preferredPort": "/sys/devices/pci0000:00/eDP-1" },
                "edid:hdmi": { "preferredPort": "/sys/devices/pci0000:00/HDMI-A-1" }
            },
            "topologies": {
                "single": { "enabled": ["edid:laptop"], "primary": "edid:laptop" },
                "dual": { "enabled": ["edid:hdmi", "edid:laptop"], "primary": "edid:hdmi" }
            }
        }"#;

        let dual = primary_port_from_display_json(json, &["eDP-1", "card1-HDMI-A-1"]);
        assert_eq!(dual.as_deref(), Some("/sys/devices/pci0000:00/HDMI-A-1"));

        let single = primary_port_from_display_json(json, &["eDP-1"]);
        assert_eq!(single.as_deref(), Some("/sys/devices/pci0000:00/eDP-1"));

        assert!(!output_matches_port("card1-HDMI-A-10", "/sys/devices/HDMI-A-1"));
        assert!(output_matches_port("card1-HDMI-A-1", "/sys/devices/HDMI-A-1"));
    }
}
