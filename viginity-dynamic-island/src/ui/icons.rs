//! Resolve application icons and notification images to local file paths,
//! with deterministic Apple-style tint colors as fallbacks.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};

use gpui::{Hsla, rgb};

const EXTENSIONS: [&str; 5] = ["png", "webp", "jpg", "jpeg", "svg"];
const SIZES: [&str; 15] = [
    "128x128",
    "128x128@2",
    "256x256",
    "256x256@2",
    "64x64",
    "64x64@2",
    "512x512",
    "48x48",
    "48x48@2",
    "32x32",
    "scalable",
    "24x24",
    "22x22",
    "24",
    "22",
];
const CATEGORIES: [&str; 6] = ["apps", "status", "devices", "actions", "places", "mimetypes"];
const PREFERRED_THEMES: [&str; 6] = ["Viginity", "hicolor", "Adwaita", "Papirus", "Papirus-Dark", "breeze"];

#[derive(Clone, Debug)]
struct DesktopEntryMeta {
    stem: String,
    icon: String,
    name: String,
    wm_class: String,
    exec_bin: String,
}

static CACHE: OnceLock<Mutex<HashMap<String, Option<PathBuf>>>> = OnceLock::new();
static SYSTEM_DESKTOP_INDEX: OnceLock<Vec<DesktopEntryMeta>> = OnceLock::new();

fn cache() -> &'static Mutex<HashMap<String, Option<PathBuf>>> {
    CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

fn system_desktop_index() -> &'static [DesktopEntryMeta] {
    SYSTEM_DESKTOP_INDEX
        .get_or_init(|| index_desktop_entries(&xdg_data_dirs()))
        .as_slice()
}

/// Resolve an icon name, `file://` URI, absolute path, or desktop entry into a
/// readable local image file (PNG/WebP/JPG/SVG) if one exists.
pub fn resolve_icon(app_icon: &str, desktop_entry: &str, app_name: &str) -> Option<PathBuf> {
    let key = format!("{app_icon}\0{desktop_entry}\0{app_name}");
    if let Ok(guard) = cache().lock() {
        if let Some(hit) = guard.get(&key) {
            return hit.clone();
        }
    }

    let data_dirs = xdg_data_dirs();
    let pixmaps = [PathBuf::from("/usr/share/pixmaps")];
    let themes = ordered_themes(&data_dirs, configured_icon_theme().as_deref());
    let resolved = resolve_icon_with_index(
        app_icon,
        desktop_entry,
        app_name,
        &data_dirs,
        &pixmaps,
        &themes,
        system_desktop_index(),
    );

    if let Ok(mut guard) = cache().lock() {
        if guard.len() > 256 {
            guard.clear();
        }
        guard.insert(key, resolved.clone());
    }
    resolved
}

/// Resolve an arbitrary local path or `file://` URL (used for attached images
/// and MPRIS album art).
pub fn resolve_local_image(raw: &str) -> Option<PathBuf> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return None;
    }
    let path_str = if let Some(rest) = trimmed.strip_prefix("file://") {
        percent_decode(rest)
    } else if let Some(rest) = trimmed.strip_prefix("file:") {
        percent_decode(rest.trim_start_matches('/'))
    } else if trimmed.starts_with('/') {
        trimmed.to_string()
    } else {
        return None;
    };
    let path = PathBuf::from(path_str);
    is_supported_image(&path).then_some(path)
}

fn resolve_icon_with_index(
    app_icon: &str,
    desktop_entry: &str,
    app_name: &str,
    data_dirs: &[PathBuf],
    pixmaps_dirs: &[PathBuf],
    themes: &[String],
    desktop_index: &[DesktopEntryMeta],
) -> Option<PathBuf> {
    if let Some(path) = resolve_local_image(app_icon) {
        return Some(path);
    }

    let mut candidates = Vec::new();
    let mut push_candidate = |raw: &str| {
        let val = raw.trim();
        if !val.is_empty() && !candidates.iter().any(|existing| existing == val) {
            candidates.push(val.to_string());
        }
    };

    push_candidate(app_icon);

    for query in [desktop_entry.trim(), app_name.trim(), app_icon.trim()] {
        if query.is_empty() {
            continue;
        }
        if let Some(from_desktop) = find_desktop_icon(query, desktop_index) {
            if let Some(path) = resolve_local_image(&from_desktop) {
                return Some(path);
            }
            push_candidate(&from_desktop);
        }
    }

    let desktop_clean = desktop_entry.trim().trim_end_matches(".desktop");
    if !desktop_clean.is_empty() {
        push_candidate(desktop_clean);
        push_candidate(&desktop_clean.to_lowercase());
    }
    if !app_name.trim().is_empty() {
        let dashed = app_name.trim().to_lowercase().replace(' ', "-");
        push_candidate(&dashed);
        push_candidate(&app_name.trim().to_lowercase());
    }

    for name in &candidates {
        if let Some(path) = find_themed_icon_in_dirs(name, data_dirs, pixmaps_dirs, themes) {
            return Some(path);
        }
    }
    None
}

fn xdg_data_dirs() -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    let mut seen = HashSet::new();
    let mut push_unique = |p: PathBuf| {
        if !p.as_os_str().is_empty() && seen.insert(p.clone()) {
            dirs.push(p);
        }
    };

    if let Some(data) = dirs::data_dir() {
        push_unique(data);
    }
    if let Some(raw) = std::env::var_os("XDG_DATA_DIRS") {
        for p in std::env::split_paths(&raw) {
            push_unique(p);
        }
    }
    if let Some(home) = dirs::home_dir() {
        push_unique(home.join(".local/share/flatpak/exports/share"));
    }
    push_unique(PathBuf::from("/var/lib/flatpak/exports/share"));
    push_unique(PathBuf::from("/var/lib/snapd/desktop"));
    push_unique(PathBuf::from("/usr/local/share"));
    push_unique(PathBuf::from("/usr/share"));
    dirs
}

fn configured_icon_theme() -> Option<String> {
    let config_dir = dirs::config_dir()?;
    let gtk_ini = config_dir.join("gtk-3.0/settings.ini");
    let contents = std::fs::read_to_string(gtk_ini).ok()?;
    for line in contents.lines() {
        if let Some((k, v)) = line.split_once('=') {
            if k.trim() == "gtk-icon-theme-name" {
                let theme = v.trim();
                if !theme.is_empty() {
                    return Some(theme.to_string());
                }
            }
        }
    }
    None
}

fn ordered_themes(data_dirs: &[PathBuf], active_theme: Option<&str>) -> Vec<String> {
    let mut themes = Vec::new();
    let mut seen = HashSet::new();
    let mut push = |name: &str| {
        if !name.is_empty() && seen.insert(name.to_string()) {
            themes.push(name.to_string());
        }
    };

    if let Some(active) = active_theme {
        push(active);
    }
    for name in PREFERRED_THEMES {
        push(name);
    }
    for data_dir in data_dirs {
        let icons_dir = data_dir.join("icons");
        let Ok(entries) = std::fs::read_dir(&icons_dir) else { continue };
        let mut discovered: Vec<String> = entries
            .flatten()
            .filter_map(|entry| {
                let path = entry.path();
                if !path.is_dir() {
                    return None;
                }
                let name = entry.file_name().to_string_lossy().into_owned();
                if matches!(name.as_str(), "default" | "locolor") {
                    return None;
                }
                Some(name)
            })
            .collect();
        discovered.sort();
        for name in discovered {
            push(&name);
        }
    }
    themes
}

fn index_desktop_entries(data_dirs: &[PathBuf]) -> Vec<DesktopEntryMeta> {
    let mut entries = Vec::new();
    for data_dir in data_dirs {
        let app_dir = data_dir.join("applications");
        collect_desktop_files(&app_dir, 0, &mut entries);
    }
    entries
}

fn collect_desktop_files(dir: &Path, depth: u8, out: &mut Vec<DesktopEntryMeta>) {
    let Ok(read) = std::fs::read_dir(dir) else { return };
    for entry in read.flatten() {
        let path = entry.path();
        if path.is_dir() {
            if depth < 2 {
                collect_desktop_files(&path, depth + 1, out);
            }
            continue;
        }
        if path.extension().and_then(|e| e.to_str()) != Some("desktop") {
            continue;
        }
        if let Some(meta) = parse_desktop_entry(&path) {
            out.push(meta);
        }
    }
}

fn parse_desktop_entry(path: &Path) -> Option<DesktopEntryMeta> {
    let contents = std::fs::read_to_string(path).ok()?;
    let stem = path.file_stem()?.to_string_lossy().to_lowercase();
    let mut in_main_section = false;
    let mut icon = String::new();
    let mut name = String::new();
    let mut wm_class = String::new();
    let mut exec_bin = String::new();

    for raw_line in contents.lines() {
        let line = raw_line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        if line.starts_with('[') && line.ends_with(']') {
            if in_main_section {
                // Stop before [Desktop Action ...] so secondary action icons never override Icon=.
                break;
            }
            in_main_section = line == "[Desktop Entry]";
            continue;
        }
        if !in_main_section {
            continue;
        }
        let Some((key, value)) = line.split_once('=') else { continue };
        let value = value.trim();
        match key.trim() {
            "Icon" if icon.is_empty() => icon = value.to_string(),
            "Name" if name.is_empty() => name = value.to_lowercase(),
            "StartupWMClass" if wm_class.is_empty() => wm_class = value.to_lowercase(),
            "Exec" if exec_bin.is_empty() => exec_bin = extract_exec_binary(value),
            _ => {}
        }
    }

    if icon.is_empty() {
        return None;
    }

    Some(DesktopEntryMeta { stem, icon, name, wm_class, exec_bin })
}

fn extract_exec_binary(exec_line: &str) -> String {
    for raw_token in exec_line.split_whitespace() {
        let token = raw_token.trim_matches(|c| c == '"' || c == '\'');
        if token == "env" || token.contains('=') || token.starts_with('-') || token.starts_with('%') {
            continue;
        }
        return Path::new(token)
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or(token)
            .to_lowercase();
    }
    String::new()
}

fn normalize_compact(input: &str) -> String {
    input
        .chars()
        .filter(|c| c.is_ascii_alphanumeric())
        .flat_map(|c| c.to_lowercase())
        .collect()
}

fn find_desktop_icon(query: &str, entries: &[DesktopEntryMeta]) -> Option<String> {
    let q = query.trim().trim_end_matches(".desktop").to_lowercase();
    if q.is_empty() {
        return None;
    }
    let q_dashed = q.replace(' ', "-");
    let q_compact = normalize_compact(&q);
    let q_first_word = q.split_whitespace().next().unwrap_or("");

    let mut best: Option<(u8, String)> = None;
    let mut consider = |score: u8, icon: &str| {
        if best.as_ref().map_or(true, |(cur, _)| score > *cur) {
            best = Some((score, icon.to_string()));
        }
    };

    for entry in entries {
        if entry.stem == q || entry.stem == q_dashed {
            consider(100, &entry.icon);
            continue;
        }
        if entry.wm_class == q || entry.wm_class == q_dashed {
            consider(95, &entry.icon);
        }
        if entry.name == q {
            consider(90, &entry.icon);
        }
        if !entry.exec_bin.is_empty() && (entry.exec_bin == q || entry.exec_bin == q_dashed) {
            consider(85, &entry.icon);
        }
        // Reverse-domain flatpak IDs such as org.telegram.desktop -> segment match for "telegram".
        if entry.stem.split('.').any(|seg| seg == q || seg == q_dashed)
            || (!q_first_word.is_empty() && q_first_word.len() >= 4 && entry.stem.split('.').any(|seg| seg == q_first_word))
        {
            consider(80, &entry.icon);
        }
        if !q_compact.is_empty() && !entry.wm_class.is_empty() && normalize_compact(&entry.wm_class) == q_compact {
            consider(75, &entry.icon);
        }
        if !q_first_word.is_empty()
            && q_first_word.len() >= 4
            && entry.name.split_whitespace().next() == Some(q_first_word)
        {
            consider(65, &entry.icon);
        }
    }

    best.map(|(_, icon)| icon)
}

fn find_themed_icon_in_dirs(
    name: &str,
    data_dirs: &[PathBuf],
    pixmaps_dirs: &[PathBuf],
    themes: &[String],
) -> Option<PathBuf> {
    if name.is_empty() {
        return None;
    }

    // 1. Direct icons placed straight under `<data_dir>/icons/<name>.<ext>` (e.g. AppImage/user icons).
    for data_dir in data_dirs {
        let icons_dir = data_dir.join("icons");
        if let Some(hit) = probe_name_with_extensions(&icons_dir, name) {
            return Some(hit);
        }
    }

    // 2. Icon themes supporting both standard `<theme>/<size>/<cat>` and Viginity `<theme>/<cat>/<size>`.
    for data_dir in data_dirs {
        let icons_root = data_dir.join("icons");
        if !icons_root.is_dir() {
            continue;
        }
        for theme in themes {
            let theme_root = icons_root.join(theme);
            if !theme_root.is_dir() {
                continue;
            }
            if let Some(hit) = search_theme_dir(&theme_root, name) {
                return Some(hit);
            }
        }
    }

    // 3. Legacy `/usr/share/pixmaps`.
    for pix_dir in pixmaps_dirs {
        let direct = pix_dir.join(name);
        if is_supported_image(&direct) {
            return Some(direct);
        }
        if let Some(hit) = probe_name_with_extensions(pix_dir, name) {
            return Some(hit);
        }
    }
    None
}

fn search_theme_dir(theme_root: &Path, name: &str) -> Option<PathBuf> {
    for size in SIZES {
        let size_dir = theme_root.join(size);
        if size_dir.is_dir() {
            for cat in CATEGORIES {
                let dir = size_dir.join(cat);
                if dir.is_dir() {
                    if let Some(hit) = probe_name_with_extensions(&dir, name) {
                        return Some(hit);
                    }
                }
            }
        }
    }

    for cat in CATEGORIES {
        let cat_dir = theme_root.join(cat);
        if cat_dir.is_dir() {
            for size in SIZES {
                let dir = cat_dir.join(size);
                if dir.is_dir() {
                    if let Some(hit) = probe_name_with_extensions(&dir, name) {
                        return Some(hit);
                    }
                }
            }
        }
    }

    None
}

fn probe_name_with_extensions(dir: &Path, name: &str) -> Option<PathBuf> {
    let direct = dir.join(name);
    if is_supported_image(&direct) {
        return Some(direct);
    }
    for ext in EXTENSIONS {
        let candidate = dir.join(format!("{name}.{ext}"));
        if candidate.is_file() {
            return Some(candidate);
        }
    }
    None
}

fn is_supported_image(path: &Path) -> bool {
    if !path.is_file() {
        return false;
    }
    matches!(
        path.extension().and_then(|e| e.to_str()).map(|e| e.to_ascii_lowercase()).as_deref(),
        Some("png" | "jpg" | "jpeg" | "webp" | "svg")
    )
}

fn percent_decode(input: &str) -> String {
    let bytes = input.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let (Some(h), Some(l)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                out.push((h << 4) | l);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

/// Deterministic vibrant Apple-style squircle tint for fallback app icons.
pub fn tint_for_name(name: &str) -> Hsla {
    const PALETTE: [u32; 8] = [
        0x0a84ff, // iOS Blue
        0x30d158, // iOS Green
        0xff9f0a, // iOS Orange
        0xff375f, // iOS Pink
        0xbf5af2, // iOS Purple
        0x5e5ce6, // iOS Indigo
        0x64d2ff, // iOS Teal
        0xff453a, // iOS Red
    ];
    let hash = name.bytes().fold(0usize, |acc, b| acc.wrapping_mul(31).wrapping_add(b as usize));
    rgb(PALETTE[hash % PALETTE.len()]).into()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use tempfile::tempdir;

    #[test]
    fn resolves_viginity_category_first_svg_layout() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("share");
        let svg = data.join("icons/Viginity/apps/scalable/accessories-screenshot.svg");
        fs::create_dir_all(svg.parent().unwrap()).unwrap();
        fs::write(&svg, "<svg/>").unwrap();

        let themes = ordered_themes(std::slice::from_ref(&data), Some("Viginity"));
        let found = resolve_icon_with_index(
            "accessories-screenshot",
            "viginity-screenshot",
            "Screenshot",
            &[data],
            &[],
            &themes,
            &[],
        );
        assert_eq!(found.as_deref(), Some(svg.as_path()));
    }

    #[test]
    fn resolves_flatpak_desktop_and_ignores_action_icon_sections() {
        let dir = tempdir().unwrap();
        let flatpak_share = dir.path().join("flatpak/exports/share");
        let desktop_file = flatpak_share.join("applications/org.telegram.desktop.desktop");
        let png = flatpak_share.join("icons/hicolor/128x128/apps/org.telegram.desktop.png");
        fs::create_dir_all(desktop_file.parent().unwrap()).unwrap();
        fs::create_dir_all(png.parent().unwrap()).unwrap();
        fs::write(&png, [137, 80, 78, 71]).unwrap();
        fs::write(
            &desktop_file,
            "[Desktop Entry]\nName=Telegram\nStartupWMClass=TelegramDesktop\nIcon=org.telegram.desktop\n[Desktop Action Quit]\nName=Quit Telegram\nIcon=application-exit\n",
        )
        .unwrap();

        let data_dirs = [flatpak_share];
        let index = index_desktop_entries(&data_dirs);
        let themes = ordered_themes(&data_dirs, None);

        // Matched via app_name ("Telegram Desktop") even when app_icon & desktop_entry are empty.
        let found = resolve_icon_with_index("", "", "Telegram Desktop", &data_dirs, &[], &themes, &index);
        assert_eq!(found.as_deref(), Some(png.as_path()));

        // Matched via reverse-domain segment when app_icon is "telegram".
        let found_short = resolve_icon_with_index("telegram", "", "Telegram", &data_dirs, &[], &themes, &index);
        assert_eq!(found_short.as_deref(), Some(png.as_path()));
    }

    #[test]
    fn resolves_browser_by_name_prefix_from_desktop_file() {
        let dir = tempdir().unwrap();
        let share = dir.path().join("share");
        let desktop_file = share.join("applications/brave-browser.desktop");
        let png = share.join("icons/hicolor/128x128/apps/brave-browser.png");
        fs::create_dir_all(desktop_file.parent().unwrap()).unwrap();
        fs::create_dir_all(png.parent().unwrap()).unwrap();
        fs::write(&png, [137, 80, 78, 71]).unwrap();
        fs::write(
            &desktop_file,
            "[Desktop Entry]\nName=Brave Web Browser\nExec=/usr/bin/brave-browser-stable %U\nStartupWMClass=brave-browser\nIcon=brave-browser\n",
        )
        .unwrap();

        let data_dirs = [share];
        let index = index_desktop_entries(&data_dirs);
        let themes = ordered_themes(&data_dirs, None);

        let found = resolve_icon_with_index("", "", "Brave", &data_dirs, &[], &themes, &index);
        assert_eq!(found.as_deref(), Some(png.as_path()));
    }
}
