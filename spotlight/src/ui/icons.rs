//! Icon loader for the egui UI.
//!
//! Search results carry the C++ image://spotlight/... scheme. This resolves
//! the icon name through freedesktop icon themes, rasterizes SVG icons with
//! resvg, and caches decoded textures. File/folder results fall back to MIME
//! icons because their icon source is really a file path.
//!
//! Icon lookup used to probe every theme/size/context combination for every
//! missing icon, which meant thousands of stat calls on the UI thread. We now
//! build a name -> best-path index once (in the background) and look icons up
//! in O(1).

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{mpsc, Arc, OnceLock, RwLock};

use egui::{ColorImage, Context, TextureHandle};

pub struct IconCache {
    source_to_path: HashMap<String, Option<PathBuf>>,
    textures: HashMap<PathBuf, Option<TextureHandle>>,
    mono_textures: HashMap<PathBuf, Option<TextureHandle>>,
    decoded: HashMap<PathBuf, ColorImage>,
    pending: HashSet<PathBuf>,
    decode_tx: mpsc::Sender<PathBuf>,
    decode_rx: mpsc::Receiver<(PathBuf, Option<ColorImage>)>,
    seen_generation: u64,
}

impl Default for IconCache {
    fn default() -> Self {
        Self::new()
    }
}

impl IconCache {
    pub fn new() -> Self {
        warm_icon_index();
        let (req_tx, req_rx) = mpsc::channel::<PathBuf>();
        let (res_tx, res_rx) = mpsc::channel::<(PathBuf, Option<ColorImage>)>();
        let _ = std::thread::Builder::new()
            .name("spotlight-icon-decode".into())
            .spawn(move || {
                for path in req_rx {
                    let image = Self::decode_image(&path);
                    if res_tx.send((path, image)).is_err() {
                        break;
                    }
                }
            });
        Self {
            source_to_path: HashMap::new(),
            textures: HashMap::new(),
            mono_textures: HashMap::new(),
            decoded: HashMap::new(),
            pending: HashSet::new(),
            decode_tx: req_tx,
            decode_rx: res_rx,
            seen_generation: icon_generation(),
        }
    }

    fn sync_generation(&mut self) {
        let generation = icon_generation();
        if generation != self.seen_generation {
            self.seen_generation = generation;
            self.source_to_path.clear();
            self.textures.clear();
            self.mono_textures.clear();
            self.decoded.clear();
        }
    }

    fn drain_decoded(&mut self) {
        while let Ok((path, image)) = self.decode_rx.try_recv() {
            self.pending.remove(&path);
            if self.decoded.len() > 128 {
                if let Some(oldest) = self.decoded.keys().next().cloned() {
                    self.decoded.remove(&oldest);
                }
            }
            match image {
                Some(image) => {
                    self.decoded.insert(path, image);
                }
                None => {
                    self.decoded.insert(path, ColorImage::default());
                }
            }
        }
    }

    /// Queue a decode on the background thread. Returns the image if it is
    /// already available; otherwise the texture appears on a later frame once
    /// the decoder replies (the GUI calls `load` every frame for visible rows).
    fn decoded_image(&mut self, path: &PathBuf) -> Option<ColorImage> {
        self.drain_decoded();
        if let Some(image) = self.decoded.get(path) {
            if image.width() == 0 {
                return None; // recorded decode failure
            }
            return Some(image.clone());
        }
        if self.pending.insert(path.clone()) {
            let _ = self.decode_tx.send(path.clone());
        }
        None
    }

    /// Resolve an image://spotlight/... source to an egui texture.
    pub fn load(&mut self, ctx: &Context, source: &str) -> Option<TextureHandle> {
        if source.is_empty() {
            return None;
        }
        self.sync_generation();
        let path = match self.source_to_path.get(source) {
            Some(p) => p.clone(),
            None => {
                let p = self.find_icon(source);
                if self.source_to_path.len() > 2000 {
                    if let Some(oldest) = self.source_to_path.keys().next().cloned() {
                        self.source_to_path.remove(&oldest);
                    }
                }
                self.source_to_path.insert(source.to_string(), p.clone());
                p
            }
        };
        let path = path?;
        if let Some(cached) = self.textures.get(&path) {
            return cached.clone();
        }

        if self.textures.len() > 128 {
            if let Some(oldest) = self.textures.keys().next().cloned() {
                self.textures.remove(&oldest);
            }
        }

        let image = self.decoded_image(&path)?;
        let handle = Some(ctx.load_texture(
            &path.to_string_lossy().into_owned(),
            image,
            Default::default(),
        ));
        self.textures.insert(path, handle.clone());
        handle
    }

    /// Menu glyph variant: keep the theme icon's shape, but paint it in the
    /// menu's text colour. Action icons in monochrome themes are usually a dark
    /// fixed colour, which would be invisible on a dark popup.
    pub fn load_monochrome(&mut self, ctx: &Context, source: &str) -> Option<TextureHandle> {
        if source.is_empty() {
            return None;
        }
        self.sync_generation();
        let path = match self.source_to_path.get(source) {
            Some(p) => p.clone(),
            None => {
                let p = self.find_icon(source);
                if self.source_to_path.len() > 2000 {
                    if let Some(oldest) = self.source_to_path.keys().next().cloned() {
                        self.source_to_path.remove(&oldest);
                    }
                }
                self.source_to_path.insert(source.to_string(), p.clone());
                p
            }
        };
        let path = path?;
        if let Some(cached) = self.mono_textures.get(&path) {
            return cached.clone();
        }

        if self.mono_textures.len() > 64 {
            if let Some(oldest) = self.mono_textures.keys().next().cloned() {
                self.mono_textures.remove(&oldest);
            }
        }

        let key = format!("mono:{}", path.to_string_lossy());
        let image = self.decoded_image(&path)?;
        let handle = Some(ctx.load_texture(&key, Self::to_silhouette(image), Default::default()));
        self.mono_textures.insert(path, handle.clone());
        handle
    }

    fn decode(ctx: &Context, name: &str, path: &Path) -> Option<TextureHandle> {
        let image = Self::decode_image(path)?;
        Some(ctx.load_texture(name, image, Default::default()))
    }

    fn decode_image(path: &Path) -> Option<ColorImage> {
        let bytes = std::fs::read(path).ok()?;
        let is_svg = path
            .extension()
            .and_then(|ext| ext.to_str())
            .map(|ext| ext.eq_ignore_ascii_case("svg"))
            .unwrap_or(false);

        if is_svg {
            return Self::decode_svg(&bytes, 96);
        }

        let decoded = image::load_from_memory(&bytes).ok()?;
        // Downscale huge theme icons (up to 1024px) to the 96px the launcher
        // actually draws: far less decode, upload and GPU memory per icon.
        let decoded = decoded.thumbnail_exact(96, 96).to_rgba8();
        let (width, height) = decoded.dimensions();
        if width == 0 || height == 0 {
            return None;
        }
        Some(ColorImage::from_rgba_unmultiplied(
            [width as usize, height as usize],
            decoded.as_raw(),
        ))
    }

    fn to_silhouette(mut image: ColorImage) -> ColorImage {
        for pixel in &mut image.pixels {
            let alpha = pixel.a();
            *pixel = egui::Color32::from_rgba_unmultiplied(255, 255, 255, alpha);
        }
        image
    }

    fn decode_svg(bytes: &[u8], target: u32) -> Option<ColorImage> {
        let options = resvg::usvg::Options::default();
        let tree = resvg::usvg::Tree::from_data(bytes, &options).ok()?;
        let size = tree.size();
        let longest = size.width().max(size.height());
        if longest <= 0.0 {
            return None;
        }
        let scale = target as f32 / longest;
        let width = (size.width() * scale).round().max(1.0) as u32;
        let height = (size.height() * scale).round().max(1.0) as u32;
        let mut pixmap = resvg::tiny_skia::Pixmap::new(width, height)?;
        resvg::render(
            &tree,
            resvg::tiny_skia::Transform::from_scale(scale, scale),
            &mut pixmap.as_mut(),
        );
        Some(ColorImage::from_rgba_premultiplied(
            [width as usize, height as usize],
            pixmap.data(),
        ))
    }

    fn find_icon(&self, source: &str) -> Option<PathBuf> {
        let rest = source.strip_prefix("image://spotlight/").unwrap_or(source);

        let name = if let Some(name) = rest.strip_prefix("app:") {
            // Desktop entries may contain an absolute icon path.
            if name.starts_with('/') {
                let path = PathBuf::from(name);
                if path.is_file() {
                    return Some(path);
                }
            }
            name
        } else if let Some(path) = rest.strip_prefix("file:") {
            mime_icon_name(path)
        } else if rest.starts_with("folder:") || rest == "folder" {
            "folder"
        } else {
            rest
        };
        if name.is_empty() {
            return None;
        }

        if let Some(path) = icon_index().get(name) {
            return Some(path.to_path_buf());
        }

        // App icons occasionally use a full path with a .png/.svg suffix.
        let path = PathBuf::from(name);
        if path.is_absolute() && path.is_file() {
            return Some(path);
        }
        None
    }
}

struct IconIndex {
    icons: HashMap<String, PathBuf>,
}

static ICON_INDEX: RwLock<Option<Arc<IconIndex>>> = RwLock::new(None);
static ICON_GENERATION: AtomicU64 = AtomicU64::new(0);

pub fn icon_generation() -> u64 {
    ICON_GENERATION.load(Ordering::Relaxed)
}

/// Drop the cached index and rebuild it in the background. Called when the
/// applications directories change (new installs add/remove icons too), so
/// newly installed apps get their icons without a restart. `IconCache`
/// notices the generation bump and clears its own caches.
pub fn invalidate_icon_index() {
    ICON_GENERATION.fetch_add(1, Ordering::Relaxed);
    if let Ok(mut slot) = ICON_INDEX.write() {
        *slot = None;
    }
    let _ = std::thread::Builder::new()
        .name("spotlight-icons-rebuild".into())
        .spawn(|| {
            let built = Arc::new(IconIndex::build());
            if let Ok(mut slot) = ICON_INDEX.write() {
                *slot = Some(built);
            }
        });
}

/// Start building the icon index in the background so the first results do not
/// stall while the theme directories are walked.
fn warm_icon_index() {
    static STARTED: OnceLock<()> = OnceLock::new();
    STARTED.get_or_init(|| {
        let _ = std::thread::Builder::new()
            .name("spotlight-icons".into())
            .spawn(|| {
                let _ = icon_index();
            });
    });
}

fn icon_index() -> Arc<IconIndex> {
    if let Ok(slot) = ICON_INDEX.read() {
        if let Some(index) = slot.as_ref() {
            return Arc::clone(index);
        }
    }
    let built = Arc::new(IconIndex::build());
    if let Ok(mut slot) = ICON_INDEX.write() {
        if slot.is_none() {
            *slot = Some(Arc::clone(&built));
        } else {
            return Arc::clone(slot.as_ref().expect("index populated"));
        }
    }
    built
}

impl IconIndex {
    fn build() -> Self {
        let mut best: HashMap<String, (u64, PathBuf)> = HashMap::new();
        let mut theme_dirs: Vec<(String, PathBuf)> = Vec::new();

        for base in icon_bases() {
            let Ok(entries) = std::fs::read_dir(&base) else {
                continue;
            };
            for entry in entries.flatten() {
                if !entry.file_type().map(|kind| kind.is_dir()).unwrap_or(false) {
                    continue;
                }
                if let Some(name) = entry.file_name().to_str() {
                    theme_dirs.push((name.to_string(), entry.path()));
                }
            }
        }

        let preferred = preferred_themes();
        theme_dirs.sort_by_key(|(name, _)| {
            let priority = preferred
                .iter()
                .position(|theme| theme.eq_ignore_ascii_case(name))
                .unwrap_or(preferred.len());
            (priority, name.to_ascii_lowercase())
        });

        // Earlier (more preferred) themes get a higher rank. User themes were
        // collected first, and the stable sort keeps that order for duplicates.
        let count = theme_dirs.len() as u64;
        for (index, (_, dir)) in theme_dirs.iter().enumerate() {
            scan_theme(dir, count - index as u64, &mut best);
        }

        // Legacy flat icon directories. Lower priority than theme icons.
        for base in icon_bases() {
            scan_flat(&base, &mut best);
        }
        scan_theme(Path::new("/usr/share/pixmaps"), 0, &mut best);

        Self {
            icons: best
                .into_iter()
                .map(|(name, (_, path))| (name, path))
                .collect(),
        }
    }

    fn get(&self, name: &str) -> Option<&Path> {
        self.icons
            .get(&name.to_ascii_lowercase())
            .map(PathBuf::as_path)
    }
}

fn icon_bases() -> Vec<PathBuf> {
    let mut bases = Vec::new();
    if let Some(data) = dirs::data_dir() {
        bases.push(data.join("icons"));
    }
    if let Some(home) = dirs::home_dir() {
        bases.push(home.join(".icons"));
        // Flatpak app icons (e.g. Telegram) live in the exports tree, which
        // is not part of the standard icon theme search path.
        bases.push(home.join(".local/share/flatpak/exports/share/icons"));
    }
    bases.push(PathBuf::from("/usr/local/share/icons"));
    bases.push(PathBuf::from("/usr/share/icons"));
    bases.push(PathBuf::from("/var/lib/flatpak/exports/share/icons"));
    bases
}

fn preferred_themes() -> Vec<String> {
    let mut themes: Vec<String> = Vec::new();
    if let Some(current) = current_icon_theme() {
        themes.push(current);
    }
    for name in [
        "Viginity", "Adwaita", "hicolor", "Yaru", "breeze", "default", "locolor",
    ] {
        if !themes.iter().any(|theme| theme.eq_ignore_ascii_case(name)) {
            themes.push(name.to_string());
        }
    }
    themes
}

fn current_icon_theme() -> Option<String> {
    let home = dirs::home_dir()?;
    for relative in [
        ".config/gtk-4.0/settings.ini",
        ".config/gtk-3.0/settings.ini",
    ] {
        let Ok(text) = std::fs::read_to_string(home.join(relative)) else {
            continue;
        };
        for line in text.lines() {
            if let Some(value) = line.trim().strip_prefix("gtk-icon-theme-name=") {
                let value = value.trim().trim_matches('"').trim();
                if !value.is_empty() {
                    return Some(value.to_string());
                }
            }
        }
    }
    std::env::var("GTK_ICON_THEME")
        .ok()
        .filter(|value| !value.is_empty())
}

fn scan_theme(dir: &Path, theme_rank: u64, best: &mut HashMap<String, (u64, PathBuf)>) {
    scan_dir(dir, 0, 4, theme_rank, best);
}

fn scan_dir(
    dir: &Path,
    depth: usize,
    max_depth: usize,
    theme_rank: u64,
    best: &mut HashMap<String, (u64, PathBuf)>,
) {
    let Ok(entries) = std::fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        // Follow symlinks: most themed icons (e.g. viginity-calculator.svg ->
        // calc.svg) are symlinks, and DirEntry::file_type does not follow them.
        if path.is_dir() {
            if depth < max_depth {
                scan_dir(&path, depth + 1, max_depth, theme_rank, best);
            }
            continue;
        }
        if !path.is_file() {
            continue;
        }
        if let Some((score, name)) = icon_score(&path, theme_rank) {
            insert_best(best, name, score, path);
        }
    }
}

fn scan_flat(dir: &Path, best: &mut HashMap<String, (u64, PathBuf)>) {
    let Ok(entries) = std::fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        if let Some((score, name)) = icon_score(&path, 0) {
            insert_best(best, name, score, path);
        }
    }
}

fn insert_best(
    best: &mut HashMap<String, (u64, PathBuf)>,
    name: String,
    score: u64,
    path: PathBuf,
) {
    let replace = best
        .get(&name)
        .map(|(current, _)| score > *current)
        .unwrap_or(true);
    if replace {
        best.insert(name, (score, path));
    }
}

fn icon_score(path: &Path, theme_rank: u64) -> Option<(u64, String)> {
    let extension = path.extension()?.to_str()?.to_ascii_lowercase();
    let format_score = match extension.as_str() {
        "svg" => 4,
        "png" => 3,
        "jpg" | "jpeg" => 2,
        _ => return None,
    };
    let stem = path.file_stem()?.to_str()?;
    if stem.is_empty() {
        return None;
    }
    let score = theme_rank * 1_000_000
        + format_score * 10_000
        + size_score(path) * 10
        + context_score(path);
    Some((score, stem.to_ascii_lowercase()))
}

fn size_score(path: &Path) -> u64 {
    for ancestor in path.ancestors().take(4) {
        let Some(name) = ancestor.file_name().and_then(|name| name.to_str()) else {
            continue;
        };
        let name = name.to_ascii_lowercase();
        if name == "scalable" {
            return 100;
        }
        if name == "symbolic" {
            return 4;
        }
        if let Some((width, height)) = name.split_once('x') {
            if let (Ok(width), Ok(height)) = (width.parse::<u32>(), height.parse::<u32>()) {
                return pixel_score(width.min(height));
            }
        }
        if let Ok(size) = name.parse::<u32>() {
            return pixel_score(size);
        }
    }
    30
}

fn pixel_score(px: u32) -> u64 {
    match px {
        0..=16 => 55,
        17..=24 => 65,
        25..=32 => 75,
        33..=48 => 84,
        49..=64 => 90,
        65..=96 => 92,
        97..=128 => 94,
        _ => 96,
    }
}

fn context_score(path: &Path) -> u64 {
    for ancestor in path.ancestors().take(3) {
        let Some(name) = ancestor.file_name().and_then(|name| name.to_str()) else {
            continue;
        };
        match name.to_ascii_lowercase().as_str() {
            "apps" => return 40,
            "mimetypes" => return 38,
            "places" => return 36,
            "actions" => return 34,
            "status" => return 20,
            "devices" => return 18,
            "categories" => return 16,
            "panel" => return 14,
            _ => {}
        }
    }
    10
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resolves_theme_and_mime_icons() {
        let ctx = egui::Context::default();
        let mut cache = IconCache::new();
        // Decoding runs on a background thread; poll like the GUI does per frame.
        let mut load_until = |cache: &mut IconCache, mono: bool, src: &str| {
            let deadline = std::time::Instant::now() + std::time::Duration::from_secs(10);
            loop {
                let got = if mono {
                    cache.load_monochrome(&ctx, src)
                } else {
                    cache.load(&ctx, src)
                };
                if got.is_some() || std::time::Instant::now() >= deadline {
                    return got;
                }
                std::thread::sleep(std::time::Duration::from_millis(10));
            }
        };
        for src in [
            "image://spotlight/app:brave-browser",
            "image://spotlight/app:viginity-calculator",
            "image://spotlight/app:office-calendar",
            "image://spotlight/preferences-system",
            "image://spotlight/folder:/tmp",
            "image://spotlight/file:/tmp/report.pdf",
            "image://spotlight/edit-copy",
            "image://spotlight/document-open",
            "image://spotlight/folder-open",
        ] {
            assert!(
                load_until(&mut cache, false, src).is_some(),
                "missing icon: {src}"
            );
        }
        assert!(load_until(&mut cache, true, "image://spotlight/folder-open").is_some());
        assert!(load_until(&mut cache, true, "image://spotlight/edit-copy").is_some());
    }

    #[test]
    fn picks_the_best_candidate_for_a_name() {
        let index = icon_index();
        let folder = index.get("folder").expect("folder icon");
        assert!(folder.exists());
        assert_eq!(
            folder.file_name().and_then(|name| name.to_str()),
            Some("folder.svg")
        );
    }
}

fn mime_icon_name(path: &str) -> &'static str {
    let extension = Path::new(path)
        .extension()
        .and_then(|ext| ext.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    match extension.as_str() {
        "png" | "jpg" | "jpeg" | "gif" | "svg" | "webp" => "image-x-generic",
        "pdf" => "application-pdf",
        "zip" | "tar" | "gz" | "xz" | "7z" | "rar" => "application-zip",
        "doc" | "docx" | "odt" | "rtf" => "application-msword",
        "xls" | "xlsx" | "ods" | "csv" => "application-x-spreadsheet",
        "ppt" | "pptx" | "odp" => "application-x-presentation",
        "mp3" | "wav" | "ogg" | "flac" | "m4a" => "audio-x-generic",
        "mp4" | "mkv" | "avi" | "webm" => "video-x-generic",
        "py" | "rs" | "c" | "cpp" | "js" | "sh" | "json" | "toml" => "text-x-script",
        _ => "text-x-generic",
    }
}
