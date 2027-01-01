//! GIF & custom asset studio for FiiO SNOWSKY DISC (`CustomCover` screensaver).
//!
//! Converts local GIF, PNG, or JPEG files into bounded 360x360 (or smaller)
//! `GIF89a` assets tailored for Sorane's streaming `saver_gif` decoder (`v1.5`),
//! enforces decompression-bomb and Disc RAM budget guards, saves atomically
//! locally, and uploads directly to `/media/sd/CustomCover/<safe_name>.gif`
//! over SSH with `sha256sum` verification.

use std::collections::{BTreeMap, BTreeSet};
use std::fs::{self, Metadata, OpenOptions};
use std::io::{Cursor, Read, Write};
use std::path::Path;
use std::time::Duration;

use color_quant::NeuQuant;
use gif::{DisposalMethod, Encoder as GifEncoder, Frame as GifFrame, Repeat};
use image::codecs::gif::GifDecoder;
use image::imageops::{self, FilterType};
use image::{AnimationDecoder, ImageDecoder, ImageFormat, ImageReader, Limits, RgbaImage};

use super::ssh::client::{PasswordSource, SshSession};
use super::ssh::{RemoteShell, host_label, parse_host, posix_shell_quote};
use crate::platform::power;
use crate::{Error, Reporter, Result, sha256_hex};

/// Native circular screen resolution on the FiiO SNOWSKY DISC.
pub const DISC_SCREEN_SIDE: u32 = 360;
/// Recommended default square output edge for crisp circle + lean RAM/file size.
pub const DEFAULT_TARGET_SIDE: u32 = 240;
/// Supported square output presets exposed in the studio UI.
pub const TARGET_SIDE_PRESETS: [u32; 4] = [180, 240, 320, 360];

/// Firmware `MAX_FILE_BYTES` from `src/discui/saver_gif.c` (2 MB).
pub const DISC_MAX_FILE_BYTES: usize = 2_000_000;
/// Practical recommended GIF file size ceiling (~800 KiB) for fast SD streaming.
pub const DISC_SAFE_FILE_BYTES: usize = 800 * 1024;
/// Firmware `MAX_FRAME_BYTES` from `src/discui/saver_gif.c` (256 KiB per frame).
pub const DISC_MAX_FRAME_BYTES: usize = 256 * 1024;
/// Sorane `v1.5` worst-case idle GIF RAM budget target (~820 KiB).
pub const DISC_SAFE_RAM_BUDGET_BYTES: usize = 820 * 1024;
/// Amber warning threshold for Disc GIF runtime RAM (~600 KiB).
pub const DISC_WARN_RAM_BYTES: usize = 600 * 1024;
/// Firmware minimum frame delay (`saver_gif.c` clamps delays < 67 ms to 67 ms, ~15 fps).
pub const DISC_MIN_DELAY_MS: u32 = 67;
/// Fixed runtime overhead for `struct saver_gif` LZW tables (`prefix`/`suffix`/`stack` + palettes + `playback`).
pub const DISC_DECODER_OVERHEAD_BYTES: usize = 20 * 1024;
/// Extra RAM allocated by `gif_saver.c` when `saver.gif_rotate` scans `CustomCover` (128 * 256 B).
pub const DISC_ROTATE_LIST_BYTES: usize = 32 * 1024;

/// Maximum accepted local source file size (32 MiB).
pub const MAX_INPUT_BYTES: u64 = 32 * 1024 * 1024;
/// Maximum accepted source width or height before decoding (decompression-bomb guard).
pub const MAX_INPUT_DIM: u32 = 8_192;
/// Maximum accepted source pixel count per frame (decompression-bomb guard).
pub const MAX_INPUT_PIXELS: u64 = 32_000_000;
/// Maximum input frames retained in memory during inspection/optimization.
pub const MAX_INPUT_FRAMES: usize = 120;
/// Maximum total decoded RGBA bytes kept in memory across all frames (128 MiB).
pub const MAX_TOTAL_DECODED_BYTES: usize = 128 * 1024 * 1024;
/// Working edge cap when downscaling oversized multi-frame inputs during decode.
const WORKING_MAX_EDGE: u32 = 720;

/// Target directory on the Disc microSD card (matches `src/discui/gif_saver.c`).
pub const REMOTE_CUSTOM_COVER_DIR: &str = "/media/sd/CustomCover";
const SSH_TIMEOUT: Duration = Duration::from_secs(20);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SourceFormat {
    Gif,
    Png,
    Jpeg,
}

impl SourceFormat {
    pub fn label(self) -> &'static str {
        match self {
            Self::Gif => "GIF",
            Self::Png => "PNG",
            Self::Jpeg => "JPEG",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FitMode {
    /// Center-crop the shorter edge to fill the 1:1 circular Disc screen.
    Cover,
    /// Letterbox the full frame inside a 1:1 square on `bg_color`.
    Contain,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BudgetGrade {
    Green,
    Amber,
    Red,
}

#[derive(Debug, Clone)]
pub struct SourceFrame {
    pub width: u32,
    pub height: u32,
    pub rgba: Vec<u8>,
    pub delay_ms: u32,
}

#[derive(Debug, Clone)]
pub struct SourceAsset {
    pub file_name: String,
    pub format: SourceFormat,
    pub file_bytes: u64,
    pub orig_width: u32,
    pub orig_height: u32,
    pub original_frame_count: usize,
    pub truncated_frames: bool,
    pub downscaled_for_memory: bool,
    pub total_duration_ms: u64,
    pub frames: Vec<SourceFrame>,
}

impl SourceAsset {
    pub fn describe(&self) -> String {
        if self.frames.len() <= 1 && !self.truncated_frames {
            format!(
                "{} · {}×{} · static {}",
                self.file_name,
                self.orig_width,
                self.orig_height,
                self.format.label()
            )
        } else {
            let suffix = if self.truncated_frames { "+" } else { "" };
            format!(
                "{} · {}×{} · {}{} frames · {:.1}s {}",
                self.file_name,
                self.orig_width,
                self.orig_height,
                self.original_frame_count,
                suffix,
                self.total_duration_ms as f64 / 1000.0,
                self.format.label()
            )
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct OptimizeOptions {
    pub fit_mode: FitMode,
    pub bg_color: [u8; 3],
    pub target_side: u32,
    pub max_frames: usize,
    pub min_delay_ms: u32,
    pub max_colors: usize,
    /// When true, steps down palette/frames/side automatically if output exceeds `DISC_SAFE_FILE_BYTES`.
    pub auto_scale_to_budget: bool,
}

impl Default for OptimizeOptions {
    fn default() -> Self {
        Self {
            fit_mode: FitMode::Cover,
            bg_color: [0, 0, 0],
            target_side: DEFAULT_TARGET_SIDE,
            max_frames: 36,
            min_delay_ms: 80,
            max_colors: 96,
            auto_scale_to_budget: true,
        }
    }
}

#[derive(Debug, Clone)]
pub struct PreviewFrame {
    pub width: u32,
    pub height: u32,
    pub rgba: Vec<u8>,
    pub delay_ms: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct RamBreakdown {
    /// LVGL RGB565 frame buffer (`360 * 360 * 2` = 259,200 B).
    pub lvgl_display_bytes: usize,
    /// Streaming decoder RGB565 canvas (`w * h * 2`).
    pub decoder_canvas_bytes: usize,
    /// Optional restore buffer (`w * h * 2` only when disposal method 3 is present).
    pub restore_buffer_bytes: usize,
    /// Fixed LZW + palette + struct overhead (~20 KiB).
    pub decoder_overhead_bytes: usize,
    /// Estimated runtime RAM on the Disc for this asset.
    pub total_ram_bytes: usize,
    /// Worst-case runtime RAM including restore buffer and `gif_list` rotate cache.
    pub worst_case_ram_bytes: usize,
}

#[derive(Debug, Clone)]
pub struct OptimizedAsset {
    pub width: u32,
    pub height: u32,
    pub frame_count: usize,
    pub total_duration_ms: u64,
    pub effective_fps: f32,
    pub gif_bytes: Vec<u8>,
    pub max_frame_bytes: usize,
    pub ram: RamBreakdown,
    pub grade: BudgetGrade,
    pub status_summary: String,
    pub auto_adjusted_note: Option<String>,
    pub frames: Vec<PreviewFrame>,
    pub sha256: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UploadResult {
    pub remote_path: String,
    pub bytes_uploaded: usize,
    pub sha256: String,
    pub remounted_ro: bool,
}

impl UploadResult {
    pub fn describe(&self) -> String {
        format!(
            "Uploaded {} ({}) to {} on the Disc SD card (SHA-256 verified: {}).\n\nOn the Disc, open Settings → Display → Screensaver style → My GIF, then Choose GIF to select it.",
            Path::new(&self.remote_path)
                .file_name()
                .and_then(|s| s.to_str())
                .unwrap_or("asset.gif"),
            format_kib(self.bytes_uploaded),
            self.remote_path,
            &self.sha256[..12.min(self.sha256.len())]
        )
    }
}

pub fn format_kib(bytes: usize) -> String {
    if bytes >= 1024 * 1024 {
        format!("{:.2} MiB", bytes as f64 / (1024.0 * 1024.0))
    } else if bytes >= 1024 {
        format!("{:.1} KiB", bytes as f64 / 1024.0)
    } else {
        format!("{bytes} B")
    }
}

/// Estimates Disc RAM footprint matching `src/discui/saver_gif.c` and `gif_saver.c`.
pub fn estimate_disc_ram(width: u32, height: u32, uses_restore_disposal: bool) -> RamBreakdown {
    let lvgl_display_bytes = (DISC_SCREEN_SIDE as usize) * (DISC_SCREEN_SIDE as usize) * 2;
    let canvas = (width as usize)
        .saturating_mul(height as usize)
        .saturating_mul(2);
    let restore = if uses_restore_disposal { canvas } else { 0 };
    let total_ram_bytes = lvgl_display_bytes
        .saturating_add(canvas)
        .saturating_add(restore)
        .saturating_add(DISC_DECODER_OVERHEAD_BYTES);
    let worst_case_ram_bytes = lvgl_display_bytes
        .saturating_add(canvas.saturating_mul(2))
        .saturating_add(DISC_DECODER_OVERHEAD_BYTES)
        .saturating_add(DISC_ROTATE_LIST_BYTES);
    RamBreakdown {
        lvgl_display_bytes,
        decoder_canvas_bytes: canvas,
        restore_buffer_bytes: restore,
        decoder_overhead_bytes: DISC_DECODER_OVERHEAD_BYTES,
        total_ram_bytes,
        worst_case_ram_bytes,
    }
}

fn reject_link(meta: &Metadata) -> Result<()> {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        const REPARSE_POINT: u32 = 0x400;
        if meta.file_attributes() & REPARSE_POINT != 0 {
            return Err(Error::Image("Image path contains a reparse point.".into()));
        }
    }
    if meta.file_type().is_symlink() {
        return Err(Error::Image("Image path contains a symbolic link.".into()));
    }
    Ok(())
}

fn reject_links(path: &Path) -> Result<()> {
    for part in path.ancestors().filter(|p| !p.as_os_str().is_empty()) {
        let meta = match fs::symlink_metadata(part) {
            Ok(meta) => meta,
            Err(e) if e.kind() == std::io::ErrorKind::NotFound && part == path => continue,
            Err(e) => return Err(e.into()),
        };
        reject_link(&meta)?;
    }
    Ok(())
}

/// Validates and opens a local GIF/PNG/JPEG file within strict size and decompression limits.
pub fn inspect_source_file(path: &Path) -> Result<SourceAsset> {
    reject_links(path)?;
    let meta = fs::symlink_metadata(path)?;
    reject_link(&meta)?;
    if !meta.is_file() {
        return Err(Error::Image("Select a regular image file (GIF, PNG, or JPEG).".into()));
    }
    if meta.len() == 0 {
        return Err(Error::Image("Selected file is empty.".into()));
    }
    if meta.len() > MAX_INPUT_BYTES {
        return Err(Error::Image(format!(
            "Source image exceeds the {} MiB limit.",
            MAX_INPUT_BYTES / (1024 * 1024)
        )));
    }
    let mut options = OpenOptions::new();
    options.read(true);
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x00200000;
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
    }
    let file = options.open(path)?;
    let opened = file.metadata()?;
    reject_link(&opened)?;
    if !opened.is_file() {
        return Err(Error::Image("Select a regular image file.".into()));
    }
    let mut bytes = Vec::new();
    file.take(MAX_INPUT_BYTES + 1).read_to_end(&mut bytes)?;
    if bytes.len() as u64 > MAX_INPUT_BYTES {
        return Err(Error::Image(format!(
            "Source image exceeds the {} MiB limit.",
            MAX_INPUT_BYTES / (1024 * 1024)
        )));
    }
    let file_name = path
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("asset")
        .to_string();
    inspect_source_bytes(&bytes, &file_name)
}

fn image_limits() -> Limits {
    let mut limits = Limits::default();
    limits.max_image_width = Some(MAX_INPUT_DIM);
    limits.max_image_height = Some(MAX_INPUT_DIM);
    limits.max_alloc = Some(192 * 1024 * 1024);
    limits
}

fn validate_dimensions(width: u32, height: u32) -> Result<()> {
    if width == 0 || height == 0 {
        return Err(Error::Image("Image has zero width or height.".into()));
    }
    if width > MAX_INPUT_DIM || height > MAX_INPUT_DIM {
        return Err(Error::Image(format!(
            "Image dimensions {width}×{height} exceed the {MAX_INPUT_DIM}×{MAX_INPUT_DIM} safety cap."
        )));
    }
    let pixels = u64::from(width) * u64::from(height);
    if pixels > MAX_INPUT_PIXELS {
        return Err(Error::Image(format!(
            "Image pixel count ({pixels}) exceeds the {} MP safety cap.",
            MAX_INPUT_PIXELS / 1_000_000
        )));
    }
    Ok(())
}

/// Inspects and decodes GIF, PNG, or JPEG bytes with strict memory and frame caps.
pub fn inspect_source_bytes(bytes: &[u8], file_name: &str) -> Result<SourceAsset> {
    if bytes.is_empty() {
        return Err(Error::Image("Source image is empty.".into()));
    }
    if bytes.len() as u64 > MAX_INPUT_BYTES {
        return Err(Error::Image("Source image exceeds the 32 MiB limit.".into()));
    }
    let mut reader = ImageReader::new(Cursor::new(bytes))
        .with_guessed_format()
        .map_err(|e| Error::Image(format!("Could not read image header: {e}")))?;
    let format = match reader.format() {
        Some(ImageFormat::Gif) => SourceFormat::Gif,
        Some(ImageFormat::Png) => SourceFormat::Png,
        Some(ImageFormat::Jpeg) => SourceFormat::Jpeg,
        _ => {
            return Err(Error::Image(
                "Unsupported format. Choose a GIF, PNG, or JPEG file.".into(),
            ));
        }
    };
    reader.limits(image_limits());
    let (orig_width, orig_height) = reader
        .into_dimensions()
        .map_err(|e| Error::Image(format!("Invalid or oversized image: {e}")))?;
    validate_dimensions(orig_width, orig_height)?;

    let mut frames = Vec::new();
    let mut truncated_frames = false;
    let mut downscaled_for_memory = false;
    let mut total_duration_ms = 0u64;

    if format == SourceFormat::Gif {
        let mut decoder = GifDecoder::new(Cursor::new(bytes))
            .map_err(|e| Error::Image(format!("Could not decode GIF: {e}")))?;
        decoder
            .set_limits(image_limits())
            .map_err(|e| Error::Image(format!("GIF exceeds memory limits: {e}")))?;
        let mut decoded_bytes = 0usize;
        let mut iter = decoder.into_frames();
        for item in &mut iter {
            if frames.len() >= MAX_INPUT_FRAMES {
                truncated_frames = true;
                break;
            }
            let frame = item.map_err(|e| Error::Image(format!("Corrupt GIF frame: {e}")))?;
            let (num, den) = frame.delay().numer_denom_ms();
            let delay_ms = (u64::from(num) / u64::from(den.max(1)))
                .max(u64::from(DISC_MIN_DELAY_MS))
                .min(60_000) as u32;
            let buf = frame.into_buffer();
            let (fw, fh, rgba) = if buf.width() > WORKING_MAX_EDGE || buf.height() > WORKING_MAX_EDGE {
                downscaled_for_memory = true;
                let resized = resize_fit_bound(&buf, WORKING_MAX_EDGE);
                let (rw, rh) = resized.dimensions();
                (rw, rh, resized.into_raw())
            } else {
                let (rw, rh) = buf.dimensions();
                (rw, rh, buf.into_raw())
            };
            decoded_bytes = decoded_bytes.saturating_add(rgba.len());
            if decoded_bytes > MAX_TOTAL_DECODED_BYTES && !frames.is_empty() {
                truncated_frames = true;
                break;
            }
            total_duration_ms = total_duration_ms.saturating_add(u64::from(delay_ms));
            frames.push(SourceFrame {
                width: fw,
                height: fh,
                rgba,
                delay_ms,
            });
        }
        if frames.is_empty() {
            return Err(Error::Image("GIF contains no image frames.".into()));
        }
    } else {
        let mut img_reader = ImageReader::new(Cursor::new(bytes))
            .with_guessed_format()
            .map_err(|e| Error::Image(format!("Could not read image: {e}")))?;
        img_reader.limits(image_limits());
        let decoded = img_reader
            .decode()
            .map_err(|e| Error::Image(format!("Could not decode image: {e}")))?;
        let rgba = decoded.to_rgba8();
        let (rw, rh, raw) = if rgba.width() > WORKING_MAX_EDGE || rgba.height() > WORKING_MAX_EDGE {
            downscaled_for_memory = true;
            let resized = resize_fit_bound(&rgba, WORKING_MAX_EDGE);
            let (w, h) = resized.dimensions();
            (w, h, resized.into_raw())
        } else {
            let (w, h) = rgba.dimensions();
            (w, h, rgba.into_raw())
        };
        frames.push(SourceFrame {
            width: rw,
            height: rh,
            rgba: raw,
            delay_ms: 100,
        });
        total_duration_ms = 100;
    }

    let original_frame_count = frames.len();
    Ok(SourceAsset {
        file_name: file_name.to_string(),
        format,
        file_bytes: bytes.len() as u64,
        orig_width,
        orig_height,
        original_frame_count,
        truncated_frames,
        downscaled_for_memory,
        total_duration_ms,
        frames,
    })
}

fn resize_fit_bound(img: &RgbaImage, max_edge: u32) -> RgbaImage {
    let (w, h) = img.dimensions();
    if w <= max_edge && h <= max_edge {
        return img.clone();
    }
    let (nw, nh) = if w >= h {
        (max_edge, ((u64::from(h) * u64::from(max_edge)) / u64::from(w)).max(1) as u32)
    } else {
        (((u64::from(w) * u64::from(max_edge)) / u64::from(h)).max(1) as u32, max_edge)
    };
    imageops::resize(img, nw, nh, FilterType::Lanczos3)
}

/// Resizes and crops/letterboxes a single RGBA frame into a square `side x side` RGBA buffer
/// composited onto `bg_color`.
pub fn transform_frame_square(
    src_w: u32,
    src_h: u32,
    src_rgba: &[u8],
    target_side: u32,
    fit_mode: FitMode,
    bg_color: [u8; 3],
) -> Result<Vec<u8>> {
    let side = target_side.clamp(1, DISC_SCREEN_SIDE);
    let src = RgbaImage::from_raw(src_w, src_h, src_rgba.to_vec())
        .ok_or_else(|| Error::Image("Frame pixel buffer size mismatch.".into()))?;

    let mut canvas = RgbaImage::from_pixel(side, side, image::Rgba([bg_color[0], bg_color[1], bg_color[2], 255]));

    match fit_mode {
        FitMode::Cover => {
            let crop_side = src_w.min(src_h).max(1);
            let cx = (src_w - crop_side) / 2;
            let cy = (src_h - crop_side) / 2;
            let cropped = imageops::crop_imm(&src, cx, cy, crop_side, crop_side).to_image();
            let scaled = if crop_side == side {
                cropped
            } else {
                imageops::resize(&cropped, side, side, FilterType::Lanczos3)
            };
            composite_onto(&mut canvas, &scaled, 0, 0, bg_color);
        }
        FitMode::Contain => {
            let (dw, dh) = if src_w >= src_h {
                (side, ((u64::from(src_h) * u64::from(side)) / u64::from(src_w.max(1))).max(1) as u32)
            } else {
                (((u64::from(src_w) * u64::from(side)) / u64::from(src_h.max(1))).max(1) as u32, side)
            };
            let scaled = if src_w == dw && src_h == dh {
                src
            } else {
                imageops::resize(&src, dw, dh, FilterType::Lanczos3)
            };
            let ox = (side - dw) / 2;
            let oy = (side - dh) / 2;
            composite_onto(&mut canvas, &scaled, ox, oy, bg_color);
        }
    }

    Ok(canvas.into_raw())
}

fn composite_onto(
    dst: &mut RgbaImage,
    src: &RgbaImage,
    ox: u32,
    oy: u32,
    bg: [u8; 3],
) {
    for (x, y, px) in src.enumerate_pixels() {
        let [r, g, b, a] = px.0;
        let out = if a == 255 {
            [r, g, b, 255]
        } else if a == 0 {
            [bg[0], bg[1], bg[2], 255]
        } else {
            let alpha = u16::from(a);
            let inv = 255 - alpha;
            let blend = |fg: u8, bg_c: u8| -> u8 {
                ((u16::from(fg) * alpha + u16::from(bg_c) * inv + 127) / 255) as u8
            };
            [blend(r, bg[0]), blend(g, bg[1]), blend(b, bg[2]), 255]
        };
        dst.put_pixel(ox + x, oy + y, image::Rgba(out));
    }
}

/// Uniformly samples `max_frames` from `source.frames` while preserving total playback duration.
fn subsample_frames<'a>(frames: &'a [SourceFrame], max_frames: usize, min_delay_ms: u32) -> Vec<(&'a SourceFrame, u32)> {
    let n = frames.len();
    if n == 0 {
        return Vec::new();
    }
    let keep = max_frames.clamp(1, n);
    let min_delay = min_delay_ms.max(DISC_MIN_DELAY_MS);
    let mut out = Vec::with_capacity(keep);
    for k in 0..keep {
        let start = (k * n) / keep;
        let end = (((k + 1) * n) / keep).max(start + 1).min(n);
        let summed_ms: u64 = frames[start..end].iter().map(|f| u64::from(f.delay_ms)).sum();
        let delay_ms = summed_ms.clamp(u64::from(min_delay), 60_000) as u32;
        out.push((&frames[start], delay_ms));
    }
    out
}

fn quantize_rgba_frame(
    width: u16,
    height: u16,
    rgba: &[u8],
    max_colors: usize,
    delay_ms: u32,
) -> (GifFrame<'static>, Vec<u8>) {
    let max_colors = max_colors.clamp(2, 256);
    let mut exact: BTreeSet<[u8; 3]> = BTreeSet::new();
    let mut exact_ok = true;
    for pix in rgba.chunks_exact(4) {
        if exact.insert([pix[0], pix[1], pix[2]]) && exact.len() > max_colors {
            exact_ok = false;
            break;
        }
    }

    let (palette, indices, preview_rgba) = if exact_ok {
        let colors: Vec<[u8; 3]> = exact.into_iter().collect();
        let mut palette = Vec::with_capacity(colors.len() * 3);
        let mut lookup = BTreeMap::new();
        for (idx, &rgb) in colors.iter().enumerate() {
            palette.extend_from_slice(&rgb);
            lookup.insert(rgb, idx as u8);
        }
        let mut indices = Vec::with_capacity(rgba.len() / 4);
        let mut preview = Vec::with_capacity(rgba.len());
        for pix in rgba.chunks_exact(4) {
            let rgb = [pix[0], pix[1], pix[2]];
            let idx = *lookup.get(&rgb).unwrap_or(&0);
            indices.push(idx);
            preview.extend_from_slice(&[rgb[0], rgb[1], rgb[2], 255]);
        }
        (palette, indices, preview)
    } else {
        let nq = NeuQuant::new(10, max_colors, rgba);
        let palette = nq.color_map_rgb();
        let mut indices = Vec::with_capacity(rgba.len() / 4);
        let mut preview = Vec::with_capacity(rgba.len());
        for pix in rgba.chunks_exact(4) {
            let idx = nq.index_of(pix) as u8;
            indices.push(idx);
            let base = usize::from(idx) * 3;
            preview.extend_from_slice(&[
                palette.get(base).copied().unwrap_or(0),
                palette.get(base + 1).copied().unwrap_or(0),
                palette.get(base + 2).copied().unwrap_or(0),
                255,
            ]);
        }
        (palette, indices, preview)
    };

    let delay_cs = ((delay_ms + 5) / 10).clamp(1, u32::from(u16::MAX)) as u16;
    let mut frame = GifFrame::from_indexed_pixels(width, height, indices, None);
    frame.palette = Some(palette);
    frame.delay = delay_cs;
    frame.dispose = DisposalMethod::Background;
    (frame, preview_rgba)
}

fn encode_pass(
    source: &SourceAsset,
    side: u32,
    max_frames: usize,
    max_colors: usize,
    opts: &OptimizeOptions,
) -> Result<(Vec<u8>, usize, Vec<PreviewFrame>)> {
    let sampled = subsample_frames(&source.frames, max_frames, opts.min_delay_ms);
    if sampled.is_empty() {
        return Err(Error::Image("No frames available to encode.".into()));
    }
    let side_u16 = u16::try_from(side.clamp(1, DISC_SCREEN_SIDE))
        .map_err(|_| Error::Image("Invalid target dimensions.".into()))?;
    let mut out = Vec::new();
    let mut max_frame_bytes = 0usize;
    let mut preview_frames = Vec::with_capacity(sampled.len());

    {
        let mut encoder = GifEncoder::new(&mut out, side_u16, side_u16, &[])
            .map_err(|e| Error::Image(format!("GIF encoder init failed: {e}")))?;
        if sampled.len() > 1 {
            encoder
                .set_repeat(Repeat::Infinite)
                .map_err(|e| Error::Image(format!("GIF loop setup failed: {e}")))?;
        }
        for (src_frame, delay_ms) in sampled {
            let square_rgba = transform_frame_square(
                src_frame.width,
                src_frame.height,
                &src_frame.rgba,
                side,
                opts.fit_mode,
                opts.bg_color,
            )?;
            let (gif_frame, quantized_rgba) =
                quantize_rgba_frame(side_u16, side_u16, &square_rgba, max_colors, delay_ms);
            let before_len = encoder.get_ref().len();
            encoder
                .write_frame(&gif_frame)
                .map_err(|e| Error::Image(format!("GIF frame encode failed: {e}")))?;
            let frame_bytes = encoder.get_ref().len().saturating_sub(before_len);
            max_frame_bytes = max_frame_bytes.max(frame_bytes);
            preview_frames.push(PreviewFrame {
                width: side,
                height: side,
                rgba: quantized_rgba,
                delay_ms,
            });
        }
        encoder
            .into_inner()
            .map_err(|e| Error::Image(format!("GIF finalize failed: {e}")))?;
    }

    Ok((out, max_frame_bytes, preview_frames))
}

fn evaluate_budget(
    width: u32,
    height: u32,
    gif_bytes: usize,
    max_frame_bytes: usize,
    truncated_frames: bool,
) -> (RamBreakdown, BudgetGrade, String) {
    let ram = estimate_disc_ram(width, height, false);
    if width > DISC_SCREEN_SIDE || height > DISC_SCREEN_SIDE {
        return (
            ram,
            BudgetGrade::Red,
            format!("Over 360×360 limit ({width}×{height})."),
        );
    }
    if gif_bytes > DISC_MAX_FILE_BYTES {
        return (
            ram,
            BudgetGrade::Red,
            format!(
                "File {} exceeds Disc 2 MB hard cap — lower resolution, frames, or palette.",
                format_kib(gif_bytes)
            ),
        );
    }
    if max_frame_bytes > DISC_MAX_FRAME_BYTES {
        return (
            ram,
            BudgetGrade::Red,
            format!(
                "Single frame {} exceeds Disc 256 KiB frame cap — reduce size or colors.",
                format_kib(max_frame_bytes)
            ),
        );
    }
    if ram.total_ram_bytes > DISC_SAFE_RAM_BUDGET_BYTES {
        return (
            ram,
            BudgetGrade::Red,
            format!(
                "Disc RAM {} exceeds ~820 KiB idle budget.",
                format_kib(ram.total_ram_bytes)
            ),
        );
    }
    if gif_bytes > DISC_SAFE_FILE_BYTES || ram.total_ram_bytes > DISC_WARN_RAM_BYTES || truncated_frames {
        let note = if truncated_frames {
            format!(
                "Fits Disc limits (source capped at {MAX_INPUT_FRAMES} frames; {} GIF, ~{} RAM).",
                format_kib(gif_bytes),
                format_kib(ram.total_ram_bytes)
            )
        } else {
            format!(
                "Fits 2 MB cap, above ~800 KiB target ({} GIF, ~{} RAM).",
                format_kib(gif_bytes),
                format_kib(ram.total_ram_bytes)
            )
        };
        return (ram, BudgetGrade::Amber, note);
    }
    (
        ram,
        BudgetGrade::Green,
        format!(
            "Within Disc budget ({} GIF · ~{} runtime RAM).",
            format_kib(gif_bytes),
            format_kib(ram.total_ram_bytes)
        ),
    )
}

/// Optimizes `source` into a Disc-ready `GIF89a` asset and quantized live preview frames.
pub fn optimize_asset(source: &SourceAsset, opts: &OptimizeOptions) -> Result<OptimizedAsset> {
    if source.frames.is_empty() {
        return Err(Error::Image("No source frames loaded.".into()));
    }
    let mut side = opts.target_side.clamp(1, DISC_SCREEN_SIDE);
    let mut max_frames = opts.max_frames.clamp(1, MAX_INPUT_FRAMES).min(source.frames.len());
    let mut max_colors = opts.max_colors.clamp(16, 256);

    let (mut gif_bytes, mut max_frame_bytes, mut frames) =
        encode_pass(source, side, max_frames, max_colors, opts)?;
    let mut adjusted_steps: Vec<String> = Vec::new();

    if opts.auto_scale_to_budget {
        let needs_shrink = |bytes: usize, frame_max: usize| {
            bytes > DISC_SAFE_FILE_BYTES || frame_max > DISC_MAX_FRAME_BYTES
        };

        if needs_shrink(gif_bytes.len(), max_frame_bytes) && max_colors > 64 {
            max_colors = 64;
            let (b, mf, f) = encode_pass(source, side, max_frames, max_colors, opts)?;
            gif_bytes = b;
            max_frame_bytes = mf;
            frames = f;
            adjusted_steps.push("64 colors".into());
        }
        if needs_shrink(gif_bytes.len(), max_frame_bytes) && max_frames > 24 {
            max_frames = 24;
            let (b, mf, f) = encode_pass(source, side, max_frames, max_colors, opts)?;
            gif_bytes = b;
            max_frame_bytes = mf;
            frames = f;
            adjusted_steps.push("24 frames".into());
        }
        if needs_shrink(gif_bytes.len(), max_frame_bytes) && side > 240 {
            side = 240;
            let (b, mf, f) = encode_pass(source, side, max_frames, max_colors, opts)?;
            gif_bytes = b;
            max_frame_bytes = mf;
            frames = f;
            adjusted_steps.push("240×240".into());
        }
        if (gif_bytes.len() > DISC_MAX_FILE_BYTES || max_frame_bytes > DISC_MAX_FRAME_BYTES) && side > 180 {
            side = 180;
            max_frames = max_frames.min(16);
            max_colors = max_colors.min(48);
            let (b, mf, f) = encode_pass(source, side, max_frames, max_colors, opts)?;
            gif_bytes = b;
            max_frame_bytes = mf;
            frames = f;
            adjusted_steps.push("180×180 / 16 frames".into());
        }
    }

    let total_duration_ms: u64 = frames.iter().map(|f| u64::from(f.delay_ms)).sum();
    let effective_fps = if frames.len() <= 1 || total_duration_ms == 0 {
        0.0
    } else {
        (frames.len() as f32 * 1000.0) / total_duration_ms as f32
    };
    let (ram, grade, status_summary) = evaluate_budget(
        side,
        side,
        gif_bytes.len(),
        max_frame_bytes,
        source.truncated_frames,
    );
    let auto_adjusted_note = (!adjusted_steps.is_empty()).then(|| {
        format!("Auto-fitted to Disc budget ({})", adjusted_steps.join(", "))
    });
    let sha256 = sha256_hex(&gif_bytes);

    Ok(OptimizedAsset {
        width: side,
        height: side,
        frame_count: frames.len(),
        total_duration_ms,
        effective_fps,
        gif_bytes,
        max_frame_bytes,
        ram,
        grade,
        status_summary,
        auto_adjusted_note,
        frames,
        sha256,
    })
}

/// Validates a Disc `CustomCover` filename: `[A-Za-z0-9._-]`, lowercase `.gif` suffix,
/// no leading `.` or `-`, no `..`, no path separators.
pub fn validate_gif_filename(raw: &str) -> Result<String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err(Error::Image("Enter a .gif filename.".into()));
    }
    if trimmed.starts_with('.') || trimmed.starts_with('-') {
        return Err(Error::Image(
            "Filename cannot start with '.' or '-'.".into(),
        ));
    }
    if trimmed.contains("..") || trimmed.contains('/') || trimmed.contains('\\') {
        return Err(Error::Image(
            "Filename cannot contain path separators or '..'.".into(),
        ));
    }
    if !trimmed.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'_' | b'-')) {
        return Err(Error::Image(
            "Filename may only contain ASCII letters, digits, '.', '_', and '-'.".into(),
        ));
    }
    let normalized = if trimmed.ends_with(".gif") {
        trimmed.to_string()
    } else if let Some(stem) = trimmed.strip_suffix(".GIF") {
        format!("{stem}.gif")
    } else if trimmed.contains('.') {
        return Err(Error::Image("Filename must end with .gif.".into()));
    } else {
        format!("{trimmed}.gif")
    };
    let stem = &normalized[..normalized.len() - 4];
    if stem.is_empty() {
        return Err(Error::Image("Filename needs a non-empty name before .gif.".into()));
    }
    if normalized.len() > 128 {
        return Err(Error::Image("Filename must be 128 characters or fewer.".into()));
    }
    Ok(normalized)
}

/// Generates a safe default `.gif` filename from a local source path.
pub fn suggest_gif_filename(path: &Path) -> String {
    let raw_stem = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("custom-cover");
    let mut clean = String::with_capacity(48);
    let mut prev_sep = false;
    for ch in raw_stem.chars() {
        if ch.is_ascii_alphanumeric() {
            clean.push(ch);
            prev_sep = false;
        } else if matches!(ch, '-' | '_' | ' ') && !prev_sep && !clean.is_empty() {
            clean.push(if ch == ' ' { '-' } else { ch });
            prev_sep = true;
        }
    }
    let trimmed = clean.trim_matches(|c| c == '-' || c == '_' || c == '.');
    let stem = if trimmed.is_empty() {
        "custom-cover"
    } else {
        &trimmed[..trimmed.len().min(48)]
    };
    format!("{stem}.gif")
}

fn validate_gif_payload(gif_bytes: &[u8]) -> Result<()> {
    if gif_bytes.len() < 14 {
        return Err(Error::Image("GIF payload is truncated.".into()));
    }
    if !gif_bytes.starts_with(b"GIF89a") && !gif_bytes.starts_with(b"GIF87a") {
        return Err(Error::Image("Payload is not a valid GIF87a/GIF89a header.".into()));
    }
    let w = u32::from(u16::from_le_bytes([gif_bytes[6], gif_bytes[7]]));
    let h = u32::from(u16::from_le_bytes([gif_bytes[8], gif_bytes[9]]));
    if w == 0 || h == 0 || w > DISC_SCREEN_SIDE || h > DISC_SCREEN_SIDE {
        return Err(Error::Image(format!(
            "GIF dimensions {w}×{h} exceed Disc 360×360 limit."
        )));
    }
    if gif_bytes.len() > DISC_MAX_FILE_BYTES {
        return Err(Error::Image(format!(
            "GIF size ({}) exceeds Disc 2 MB limit.",
            format_kib(gif_bytes.len())
        )));
    }
    Ok(())
}

/// Atomically writes `gif_bytes` to `dest` after validating filename, payload, and symlinks.
pub fn save_gif_atomic(dest: &Path, gif_bytes: &[u8]) -> Result<()> {
    validate_gif_payload(gif_bytes)?;
    let name = dest
        .file_name()
        .and_then(|s| s.to_str())
        .ok_or_else(|| Error::Image("Invalid destination filename.".into()))?;
    validate_gif_filename(name)?;
    reject_links(dest)?;
    let parent = dest
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."));
    let tmp = tempfile::Builder::new()
        .prefix(".gif-studio-")
        .suffix(".tmp")
        .tempfile_in(parent)?;
    tmp.as_file().write_all(gif_bytes)?;
    tmp.as_file().sync_all()?;
    tmp.persist(dest).map_err(|e| Error::Io(e.error))?;
    Ok(())
}

const SD_COVER_GUARD: &str = r#"
    M=/media/sd; D="$M/CustomCover";
    fail() { printf '%s\n' "$1"; exit 1; }
    for p in /media "$M" "$D"; do
        [ ! -L "$p" ] || fail "SD CustomCover path contains a symbolic link";
    done
    MODE=$(awk '$2 == "/media/sd" {
        if ($1 ~ /^\/dev\/mmcblk0(p1)?$/ && $4 ~ /(^|,)rw(,|$)/) mode="rw";
        else if ($1 ~ /^\/dev\/mmcblk0(p1)?$/ && $4 ~ /(^|,)ro(,|$)/) mode="ro";
        else mode="";
    }
    $2 == "/media/sd/CustomCover" || index($2, "/media/sd/CustomCover/") == 1 { nested=1 }
    END { if (!nested) print mode }' /proc/mounts) || fail "Could not read SD mount state";
    [ -n "$MODE" ] || fail "Expected the Disc SD card mounted directly at /media/sd";
"#;

fn cover_command(shell: &mut dyn RemoteShell, op: &str, script: &str) -> Result<String> {
    match shell.run(&format!("{SD_COVER_GUARD}\n{script}"), SSH_TIMEOUT) {
        Ok((out, 0)) => Ok(out),
        Ok((out, code)) => Err(Error::Net(format!("{op} failed ({code}): {}", out.trim()))),
        Err(e) => Err(Error::Net(format!("{op} could not be confirmed: {e}"))),
    }
}

/// Uploads `gif_bytes` to `/media/sd/CustomCover/<filename>` via an existing `RemoteShell`
/// with `sha256sum` verification and safe read-only restoration.
pub fn upload_gif_with_shell(
    shell: &mut dyn RemoteShell,
    filename: &str,
    gif_bytes: &[u8],
    rep: &Reporter,
) -> Result<UploadResult> {
    let safe_name = validate_gif_filename(filename)?;
    validate_gif_payload(gif_bytes)?;
    let digest = sha256_hex(gif_bytes);
    let q_name = posix_shell_quote(&safe_name)?;

    rep.check()?;
    rep.stage("Checking Disc SD card");
    let mode = cover_command(shell, "SD card check", r#"printf '%s\n' "$MODE""#)?;
    let restore_ro = match mode.trim() {
        "ro" => true,
        "rw" => false,
        _ => return Err(Error::Net("Unexpected SD mount state.".into())),
    };

    rep.check()?;
    rep.commit();
    let upload_res: Result<UploadResult> = (|| {
        if restore_ro {
            rep.log("Remounting /media/sd read-write");
            cover_command(
                shell,
                "SD read-write remount",
                r#"[ "$MODE" = ro ] && mount -o remount,rw "$M" || fail "Could not remount SD card writable""#,
            )?;
        }
        rep.stage("Staging GIF on Disc SD card");
        let start = format!(
            r#"
            F="$D"/{q_name};
            [ "$MODE" = rw ] || fail "SD card is read-only";
            [ ! -L "$F" ] && {{ [ ! -e "$F" ] || [ -f "$F" ]; }} || fail "Unsafe CustomCover destination";
            mkdir -p "$D" || fail "Could not create CustomCover folder";
            mktemp -d "$D/.gif-studio-XXXXXX" || fail "Could not stage GIF upload";
            "#
        );
        let stage_raw = cover_command(shell, "GIF staging", &start)?;
        let stage = stage_raw.trim();
        let prefix = format!("{REMOTE_CUSTOM_COVER_DIR}/.gif-studio-");
        if !stage
            .strip_prefix(&prefix)
            .is_some_and(|s| s.len() == 6 && s.bytes().all(|b| b.is_ascii_alphanumeric()))
        {
            return Err(Error::Net("Unexpected CustomCover staging path.".into()));
        }
        let staged_file = format!("{stage}/payload.gif");
        let stage_arg = posix_shell_quote(stage)?;
        let file_arg = posix_shell_quote(&staged_file)?;
        let len = gif_bytes.len() as u64;

        let inner: Result<UploadResult> = (|| {
            rep.stage("Uploading GIF to CustomCover");
            let mut cursor = Cursor::new(gif_bytes);
            shell.stream_upload(&mut cursor, &staged_file, len, &mut |sent| {
                rep.progress(sent, len);
                Ok(())
            })?;

            rep.stage("Verifying SHA-256 on Disc");
            cover_command(
                shell,
                "GIF publish",
                &format!(
                    r#"
                    T={file_arg}; S={stage_arg}; F="$D"/{q_name};
                    [ "$MODE" = rw ] && [ ! -L "$S" ] && [ -d "$S" ] && [ ! -L "$T" ] && [ -f "$T" ] ||
                        fail "Unsafe staging path or SD card is read-only";
                    [ ! -L "$F" ] && {{ [ ! -e "$F" ] || [ -f "$F" ]; }} || fail "Unsafe CustomCover destination";
                    H=$(sha256sum "$T") && [ "${{H%% *}}" = '{digest}' ] || fail "GIF SHA-256 checksum mismatch";
                    mv -fT "$T" "$F" || fail "Could not publish GIF";
                    sync;
                    "#
                ),
            )?;
            Ok(UploadResult {
                remote_path: format!("{REMOTE_CUSTOM_COVER_DIR}/{safe_name}"),
                bytes_uploaded: gif_bytes.len(),
                sha256: digest,
                remounted_ro: restore_ro,
            })
        })();

        if let Err(cleanup_err) = cover_command(
            shell,
            "GIF staging cleanup",
            &format!(
                r#"
                S={stage_arg}; T={file_arg};
                if [ -d "$S" ] && [ ! -L "$S" ]; then
                    rm -f "$T" && rmdir "$S" || fail "Could not clean up staging directory";
                fi
                "#
            ),
        ) {
            rep.log(cleanup_err.to_string());
        }
        inner
    })();

    if restore_ro
        && let Err(restore_err) = cover_command(
            shell,
            "SD read-only restoration",
            r#"[ "$MODE" = ro ] || mount -o remount,ro "$M" || fail "Could not restore SD card read-only""#,
        )
    {
        let detail = match upload_res {
            Ok(_) => "GIF uploaded and verified.".to_owned(),
            Err(err) => err.to_string(),
        };
        return Err(Error::Net(format!("{detail} {restore_err}")));
    }
    upload_res
}

/// Connects to the Disc over SSH and uploads `gif_bytes` to `/media/sd/CustomCover/<filename>`.
pub fn upload_gif_over_ssh(
    host_input: &str,
    password: PasswordSource<'_>,
    filename: &str,
    gif_bytes: &[u8],
    rep: &Reporter,
) -> Result<UploadResult> {
    let safe_name = validate_gif_filename(filename)?;
    validate_gif_payload(gif_bytes)?;
    let (host, port) = parse_host(host_input)?;
    let label = host_label(&host, port);
    let _awake = power::keep_awake();

    rep.check()?;
    rep.stage("Connecting to Disc over Wi-Fi");
    rep.log(format!("ssh root@{label}"));
    let mut ssh = SshSession::connect(&host, port, password, rep)?;
    upload_gif_with_shell(&mut ssh, &safe_name, gif_bytes, rep)
}

#[cfg(test)]
mod tests {
    use super::*;
    use image::codecs::png::PngEncoder;
    use image::{ExtendedColorType, ImageEncoder};

    fn make_png_bytes(w: u32, h: u32) -> Vec<u8> {
        let mut rgba = Vec::with_capacity((w * h * 4) as usize);
        for y in 0..h {
            for x in 0..w {
                let r = ((x * 255) / w.max(1)) as u8;
                let g = ((y * 255) / h.max(1)) as u8;
                let b = 180u8;
                rgba.extend_from_slice(&[r, g, b, 255]);
            }
        }
        let mut out = Vec::new();
        PngEncoder::new(&mut out)
            .write_image(&rgba, w, h, ExtendedColorType::Rgba8)
            .unwrap();
        out
    }

    #[test]
    fn decompression_bomb_and_oversize_guards_reject_extreme_dimensions() {
        // Synthetic PNG IHDR claiming 20,000 x 20,000 (400 MP) without allocating huge memory.
        let mut ihdr = Vec::new();
        ihdr.extend_from_slice(&20_000u32.to_be_bytes());
        ihdr.extend_from_slice(&20_000u32.to_be_bytes());
        ihdr.extend_from_slice(&[8, 6, 0, 0, 0]);
        let mut png = Vec::new();
        png.extend_from_slice(b"\x89PNG\r\n\x1a\n");
        png.extend_from_slice(&(ihdr.len() as u32).to_be_bytes());
        png.extend_from_slice(b"IHDR");
        png.extend_from_slice(&ihdr);
        png.extend_from_slice(&[0, 0, 0, 0]); // dummy CRC (dimensions checked before decode)
        let err = inspect_source_bytes(&png, "bomb.png").unwrap_err();
        assert!(err.to_string().contains("safety cap") || err.to_string().contains("oversized"));

        assert!(inspect_source_bytes(&[], "empty.png").is_err());
        assert!(inspect_source_bytes(b"not an image", "bad.bin").is_err());
    }

    #[test]
    fn crop_cover_and_contain_geometry_preserve_expected_pixels() {
        // 4x2 image: left half red, right half blue.
        let mut src = Vec::new();
        for _y in 0..2 {
            for x in 0..4 {
                if x < 2 {
                    src.extend_from_slice(&[255, 0, 0, 255]);
                } else {
                    src.extend_from_slice(&[0, 0, 255, 255]);
                }
            }
        }
        // Cover crops center 2x2: col 1 (red) and col 2 (blue) -> scaled to 4x4.
        let cover = transform_frame_square(4, 2, &src, 4, FitMode::Cover, [0, 0, 0]).unwrap();
        assert_eq!(cover.len(), 4 * 4 * 4);
        assert!(cover[0] > 200 && cover[2] < 40);
        assert!(cover[3 * 4 + 2] > 200 && cover[3 * 4] < 40);

        // Contain scales 4x2 -> 4x2 centered vertically at row 1..3 on obsidian [10, 20, 30] bg.
        let contain = transform_frame_square(4, 2, &src, 4, FitMode::Contain, [10, 20, 30]).unwrap();
        assert_eq!(&contain[0..4], &[10, 20, 30, 255]);
        assert_eq!(&contain[3 * 4 * 4..3 * 4 * 4 + 4], &[10, 20, 30, 255]);
    }

    #[test]
    fn filename_validation_and_suggestion_enforce_custom_cover_rules() {
        for valid in ["anime-loop.gif", "disc_01.gif", "A1.GIF", "my-saver"] {
            let norm = validate_gif_filename(valid).unwrap();
            assert!(norm.ends_with(".gif"));
        }
        for bad in [
            "",
            ".hidden.gif",
            "-flag.gif",
            "../evil.gif",
            "sub/file.gif",
            "sub\\file.gif",
            "bad space.gif",
            "bad$name.gif",
            "image.png",
            ".gif",
        ] {
            assert!(validate_gif_filename(bad).is_err(), "should reject {bad:?}");
        }
        assert_eq!(
            suggest_gif_filename(Path::new("/tmp/My Cool Art!!.png")),
            "My-Cool-Art.gif"
        );
    }

    #[test]
    fn static_png_to_360_gif_round_trip_and_ram_estimate() {
        let png_bytes = make_png_bytes(640, 480);
        let source = inspect_source_bytes(&png_bytes, "wallpaper.png").unwrap();
        assert_eq!(source.format, SourceFormat::Png);
        assert_eq!((source.orig_width, source.orig_height), (640, 480));
        assert_eq!(source.frames.len(), 1);

        let opts = OptimizeOptions {
            target_side: 360,
            fit_mode: FitMode::Cover,
            max_colors: 96,
            ..Default::default()
        };
        let optimized = optimize_asset(&source, &opts).unwrap();
        assert_eq!((optimized.width, optimized.height), (360, 360));
        assert_eq!(optimized.frame_count, 1);
        assert!(optimized.gif_bytes.starts_with(b"GIF89a"));
        assert!(optimized.gif_bytes.len() <= DISC_MAX_FILE_BYTES);
        assert!(optimized.max_frame_bytes <= DISC_MAX_FRAME_BYTES);
        assert!(optimized.ram.total_ram_bytes <= DISC_SAFE_RAM_BUDGET_BYTES);
        assert_eq!(optimized.grade, BudgetGrade::Green);

        // Re-decode the encoded GIF to ensure valid GIF89a round-trip.
        let round_trip = inspect_source_bytes(&optimized.gif_bytes, "out.gif").unwrap();
        assert_eq!(round_trip.format, SourceFormat::Gif);
        assert_eq!((round_trip.orig_width, round_trip.orig_height), (360, 360));
        assert_eq!(round_trip.frames.len(), 1);
    }

    #[test]
    fn ram_estimate_matches_saver_gif_worst_case_bounds() {
        let no_restore = estimate_disc_ram(360, 360, false);
        assert_eq!(no_restore.lvgl_display_bytes, 259_200);
        assert_eq!(no_restore.decoder_canvas_bytes, 259_200);
        assert_eq!(no_restore.restore_buffer_bytes, 0);
        assert!(no_restore.total_ram_bytes < 600 * 1024);

        let with_restore = estimate_disc_ram(360, 360, true);
        assert_eq!(with_restore.restore_buffer_bytes, 259_200);
        assert!(with_restore.total_ram_bytes <= DISC_SAFE_RAM_BUDGET_BYTES);

        let compact = estimate_disc_ram(240, 240, false);
        assert_eq!(compact.decoder_canvas_bytes, 115_200);
        assert!(compact.total_ram_bytes < 420 * 1024);
    }

    #[test]
    fn atomic_save_and_mock_ssh_upload_verify_sha256() {
        let png_bytes = make_png_bytes(240, 240);
        let source = inspect_source_bytes(&png_bytes, "test.png").unwrap();
        let opt = optimize_asset(&source, &OptimizeOptions::default()).unwrap();

        let dir = std::env::temp_dir().join(format!("discfw-gif-studio-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let dest = dir.join("my-cover.gif");
        save_gif_atomic(&dest, &opt.gif_bytes).unwrap();
        assert_eq!(fs::read(&dest).unwrap(), opt.gif_bytes);
        let _ = fs::remove_dir_all(&dir);

        #[derive(Default)]
        struct MockShell {
            commands: Vec<String>,
            payload: Vec<u8>,
        }
        impl RemoteShell for MockShell {
            fn run(&mut self, cmd: &str, _: Duration) -> Result<(String, i32)> {
                self.commands.push(cmd.to_owned());
                let out = if cmd.contains("mktemp") {
                    format!("{REMOTE_CUSTOM_COVER_DIR}/.gif-studio-a1b2c3")
                } else if cmd.contains("mv -fT") {
                    let hash = sha256_hex(&self.payload);
                    assert!(command_has_sha(&cmd, &hash));
                    String::new()
                } else if cmd.contains(r#"printf '%s\n' "$MODE""#) {
                    "ro".into()
                } else {
                    String::new()
                };
                Ok((out, 0))
            }
            fn stream_upload(
                &mut self,
                reader: &mut dyn Read,
                path: &str,
                size: u64,
                progress: &mut dyn FnMut(u64) -> Result<()>,
            ) -> Result<()> {
                assert_eq!(path, format!("{REMOTE_CUSTOM_COVER_DIR}/.gif-studio-a1b2c3/payload.gif"));
                let n = reader.read_to_end(&mut self.payload)?;
                assert_eq!(n as u64, size);
                progress(size)
            }
            fn download_bytes(&mut self, _: &str, _: Duration) -> Result<Vec<u8>> {
                panic!("unexpected download")
            }
        }
        fn command_has_sha(cmd: &str, sha: &str) -> bool {
            cmd.contains(sha) && cmd.find("sha256sum") < cmd.find("mv -fT")
        }

        let mut shell = MockShell::default();
        let rep = Reporter::new(|_| {});
        let uploaded = upload_gif_with_shell(&mut shell, "my-cover.gif", &opt.gif_bytes, &rep).unwrap();
        assert_eq!(uploaded.remote_path, "/media/sd/CustomCover/my-cover.gif");
        assert_eq!(uploaded.sha256, opt.sha256);
        assert!(uploaded.remounted_ro);
        assert!(shell.commands.last().unwrap().contains("remount,ro"));
    }
}
