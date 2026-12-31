//! Read-only previews and verified local replacement for audio tags and album covers.

use std::ffi::OsString;
use std::fs::{self, File, Metadata};
use std::io::{self, Cursor, Read, Seek, SeekFrom, Write};
use std::path::{Component, Path, PathBuf};
use std::sync::Mutex;

use image::{DynamicImage, ImageFormat, ImageReader, Limits, imageops::FilterType};
use sha2::{Digest, Sha256};

use crate::library_doctor::AUDIO_EXTS;

const MAX_METADATA: usize = 32 * 1024 * 1024;
const MAX_ITEMS: usize = 65_536;
const MAX_TEXT: usize = 256 * 1024;
const MAX_COVER_INPUT: u64 = 24 * 1024 * 1024;
const MAX_COVER_EDGE: u32 = 600;
const FLAC_BLOCK_MAX: usize = 0xff_ffff;
static APPLY_LOCK: Mutex<()> = Mutex::new(());

type DigestBytes = [u8; 32];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Field {
    Title,
    Artist,
    Album,
    AlbumArtist,
    Track,
    Disc,
    Date,
    Genre,
}

impl Field {
    pub const ALL: [Self; 8] = [
        Self::Title, Self::Artist, Self::Album, Self::AlbumArtist, Self::Track, Self::Disc,
        Self::Date, Self::Genre,
    ];

    pub fn label(self) -> &'static str {
        match self {
            Self::Title => "Title",
            Self::Artist => "Artist",
            Self::Album => "Album",
            Self::AlbumArtist => "Album artist",
            Self::Track => "Track",
            Self::Disc => "Disc",
            Self::Date => "Year / date",
            Self::Genre => "Genre",
        }
    }

    fn vorbis(self) -> &'static str {
        match self {
            Self::Title => "TITLE",
            Self::Artist => "ARTIST",
            Self::Album => "ALBUM",
            Self::AlbumArtist => "ALBUMARTIST",
            Self::Track => "TRACKNUMBER",
            Self::Disc => "DISCNUMBER",
            Self::Date => "DATE",
            Self::Genre => "GENRE",
        }
    }

    fn matches_vorbis(self, key: &str) -> bool {
        key.eq_ignore_ascii_case(self.vorbis())
            || (self == Self::Date && key.eq_ignore_ascii_case("YEAR"))
            || (self == Self::AlbumArtist
                && (key.eq_ignore_ascii_case("ALBUM ARTIST")
                    || key.eq_ignore_ascii_case("ALBUM_ARTIST")))
    }

    fn id(self, version: u8) -> &'static [u8; 4] {
        match self {
            Self::Title => b"TIT2",
            Self::Artist => b"TPE1",
            Self::Album => b"TALB",
            Self::AlbumArtist => b"TPE2",
            Self::Track => b"TRCK",
            Self::Disc => b"TPOS",
            Self::Date if version == 3 => b"TYER",
            Self::Date => b"TDRC",
            Self::Genre => b"TCON",
        }
    }
}

/// Omit a field to keep it. None removes every stored value for this field.
#[derive(Debug, Clone)]
pub struct TagEdit {
    pub field: Field,
    pub value: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TagDiff {
    pub field: Field,
    pub before: Vec<String>,
    pub after: Vec<String>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CoverFormat {
    Jpeg,
    Png,
}

impl CoverFormat {
    pub fn filename(self) -> &'static str {
        match self {
            Self::Jpeg => "cover.jpg",
            Self::Png => "cover.png",
        }
    }

    fn image_format(self) -> ImageFormat {
        match self {
            Self::Jpeg => ImageFormat::Jpeg,
            Self::Png => ImageFormat::Png,
        }
    }
}

pub struct CoverAction {
    /// None uses the existing sidecar as the image source.
    pub source: Option<PathBuf>,
    pub format: CoverFormat,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FixOutcome {
    Applied,
    Skipped,
    Unsupported,
    Failed,
}

impl FixOutcome {
    pub fn label(self) -> &'static str {
        match self {
            Self::Applied => "APPLIED",
            Self::Skipped => "SKIPPED",
            Self::Unsupported => "UNSUPPORTED",
            Self::Failed => "FAILED",
        }
    }
}

#[derive(Debug)]
pub struct FixResult {
    pub path: PathBuf,
    pub outcome: FixOutcome,
    pub detail: String,
}

#[derive(Debug, Clone)]
pub struct TrackInfo {
    pub format: &'static str,
    pub values: Vec<Vec<String>>,
    pub read_only: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MojibakeSuggestion {
    pub before: String,
    pub after: String,
    pub confidence: &'static str,
}

/// Reverse byte mappings only when they produce valid, printable UTF-8.
pub fn suggest_mojibake(value: &str) -> Option<MojibakeSuggestion> {
    const CP1252: [char; 32] = [
        '€', '\u{81}', '‚', 'ƒ', '„', '…', '†', '‡', 'ˆ', '‰', 'Š', '‹', 'Œ', '\u{8d}',
        'Ž', '\u{8f}', '\u{90}', '‘', '’', '“', '”', '•', '–', '—', '˜', '™', 'š', '›',
        'œ', '\u{9d}', 'ž', 'Ÿ',
    ];
    let raw: Vec<u8> = value
        .chars()
        .map(|ch| {
            u8::try_from(u32::from(ch))
                .ok()
                .or_else(|| CP1252.iter().position(|&c| c == ch).map(|i| 0x80 + i as u8))
        })
        .collect::<Option<_>>()?;
    let after = String::from_utf8(raw).ok()?;
    if after == value || after.chars().any(char::is_control) {
        return None;
    }
    Some(MojibakeSuggestion {
        before: value.into(),
        after,
        confidence: if value.contains(['Ã', 'Â', 'â', 'ð']) { "High" } else { "Possible" },
    })
}

fn invalid(detail: impl Into<String>) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, detail.into())
}

fn unsupported(detail: impl Into<String>) -> io::Error {
    io::Error::new(io::ErrorKind::Unsupported, detail.into())
}

fn plain_path(path: &Path) -> io::Result<()> {
    if path.as_os_str().to_string_lossy().chars().any(char::is_control)
        || path.components().any(|c| matches!(c, Component::ParentDir))
    {
        return Err(invalid("Traversal and control characters are forbidden in paths"));
    }
    #[cfg(windows)]
    for component in path.components() {
        use std::path::Prefix;
        match component {
            Component::Prefix(prefix)
                if !matches!(prefix.kind(), Prefix::Disk(_) | Prefix::VerbatimDisk(_)
                    | Prefix::UNC(_, _) | Prefix::VerbatimUNC(_, _)) =>
            {
                return Err(invalid("Windows device paths are forbidden"));
            }
            Component::Normal(name) if name.to_string_lossy().contains(':')
                || name.to_string_lossy().ends_with(['.', ' ']) =>
            {
                return Err(invalid("Windows alternate streams and ambiguous path names are forbidden"));
            }
            _ => {}
        }
    }
    Ok(())
}

fn is_link(meta: &Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        // Includes junctions and mounted-directory reparse points.
        meta.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    {
        meta.file_type().is_symlink()
    }
}

pub fn checked_root(path: &Path) -> io::Result<PathBuf> {
    plain_path(path)?;
    if !path.is_absolute() {
        return Err(invalid("Choose an absolute folder path"));
    }
    for ancestor in path.ancestors() {
        if is_link(&fs::symlink_metadata(ancestor)?) {
            return Err(invalid("Symbolic links and reparse points are forbidden"));
        }
    }
    let canonical = path.canonicalize()?;
    plain_path(&canonical)?;
    if !canonical.is_dir() {
        return Err(invalid("Choose a folder"));
    }
    Ok(canonical)
}

/// Only the leaf may be missing, and only callers creating a new sidecar allow it.
fn checked_target(root: &Path, relative: &Path, missing: bool) -> io::Result<PathBuf> {
    plain_path(relative)?;
    let canonical_root = checked_root(root)?;
    let mut path = canonical_root.clone();
    let mut parts = relative.components().peekable();
    if parts.peek().is_none() || !relative.components().all(|c| matches!(c, Component::Normal(_))) {
        return Err(invalid("Choose a file inside the selected folder"));
    }
    while let Some(Component::Normal(part)) = parts.next() {
        path.push(part);
        let leaf = parts.peek().is_none();
        match fs::symlink_metadata(&path) {
            Ok(meta) => {
                if is_link(&meta) || (leaf && !meta.is_file()) || (!leaf && !meta.is_dir()) {
                    return Err(invalid("Target must be a regular file under the selected folder, with no symlinks"));
                }
                if !path.canonicalize()?.starts_with(&canonical_root) {
                    return Err(invalid("Path escaped the selected folder"));
                }
            }
            Err(e) if missing && leaf && e.kind() == io::ErrorKind::NotFound => {}
            Err(e) => return Err(e),
        }
    }
    Ok(path)
}

fn extension(path: &Path) -> String {
    path.extension().and_then(|ext| ext.to_str()).unwrap_or("").to_ascii_lowercase()
}

pub fn is_audio(path: &Path) -> bool {
    AUDIO_EXTS.contains(&extension(path).as_str())
}

#[derive(Clone, Copy)]
enum Format {
    Flac,
    Mp3,
}

impl Format {
    fn from_path(path: &Path) -> Option<Self> {
        match extension(path).as_str() {
            "flac" => Some(Self::Flac),
            "mp3" => Some(Self::Mp3),
            _ => None,
        }
    }
}

enum Tags {
    Flac(Flac),
    Mp3(Id3),
}

impl Tags {
    fn read(file: &mut File, format: Format) -> io::Result<Self> {
        file.rewind()?;
        let len = file.metadata()?.len();
        let tags = match format {
            Format::Flac => Self::Flac(Flac::read(file, len)?),
            Format::Mp3 => Self::Mp3(Id3::read(file, len)?),
        };
        let offset = tags.offset();
        let mut sync = [0; 4];
        if len.saturating_sub(offset) < 6 {
            return Err(invalid("Missing audio stream"));
        }
        file.seek(SeekFrom::Start(offset))?;
        file.read_exact(&mut sync)?;
        let valid = match format {
            Format::Flac => sync[0] == 0xff && sync[1] & 0xfe == 0xf8,
            Format::Mp3 => {
                sync[0] == 0xff && sync[1] & 0xe0 == 0xe0 && sync[1] & 0x18 != 0x08
                    && sync[1] & 0x06 == 0x02 && sync[2] >> 4 != 0x0f && sync[2] & 0x0c != 0x0c
            }
        };
        if !valid {
            return Err(invalid("Audio frame sync is missing at the tag boundary"));
        }
        Ok(tags)
    }

    fn offset(&self) -> u64 {
        match self {
            Self::Flac(tags) => tags.offset as u64,
            Self::Mp3(tags) => tags.offset as u64,
        }
    }

    fn info(&self) -> io::Result<TrackInfo> {
        match self {
            Self::Flac(tags) => Ok(TrackInfo {
                format: "Native FLAC",
                values: tags.values(),
                read_only: None,
            }),
            Self::Mp3(tags) => Ok(TrackInfo {
                format: match (tags.offset, tags.version) {
                    (0, _) => "MP3 without a leading ID3v2 tag",
                    (_, 3) => "MP3 / ID3v2.3",
                    _ => "MP3 / ID3v2.4",
                },
                values: tags.values()?,
                read_only: tags.read_only.map(str::to_owned),
            }),
        }
    }

    fn rewrite(&self, diffs: &[TagDiff]) -> io::Result<Vec<u8>> {
        match self {
            Self::Flac(tags) => tags.rewrite(diffs),
            Self::Mp3(tags) => tags.rewrite(diffs),
        }
    }
}

pub fn inspect(root: &Path, relative: &Path) -> io::Result<TrackInfo> {
    let target = checked_target(root, relative, false)?;
    if !is_audio(&target) {
        return Err(invalid("Choose a supported audio file extension"));
    }
    match Format::from_path(&target) {
        Some(format) => match Tags::read(&mut File::open(target)?, format).and_then(|t| t.info()) {
            Ok(info) => Ok(info),
            Err(e) => Ok(TrackInfo {
                format: "FLAC / MP3",
                values: vec![vec![]; Field::ALL.len()],
                read_only: Some(e.to_string()),
            }),
        },
        None => Ok(TrackInfo {
            format: "Sidecar-only / read-only",
            values: vec![vec![]; Field::ALL.len()],
            read_only: Some("Tag inspection and writing are available for native FLAC and supported MP3 layouts".into()),
        }),
    }
}

fn read_bytes(reader: &mut impl Read, size: usize) -> io::Result<Vec<u8>> {
    let mut data = vec![0; size];
    reader.read_exact(&mut data)?;
    Ok(data)
}

fn take<'a>(data: &mut &'a [u8], size: usize) -> io::Result<&'a [u8]> {
    let (head, rest) = data.split_at_checked(size).ok_or_else(|| invalid("Truncated metadata"))?;
    *data = rest;
    Ok(head)
}

fn le32(data: &mut &[u8]) -> io::Result<usize> {
    Ok(u32::from_le_bytes(take(data, 4)?.try_into().unwrap()) as usize)
}

fn utf8(data: &[u8]) -> io::Result<&str> {
    std::str::from_utf8(data).map_err(|_| invalid("Invalid UTF-8 metadata"))
}

struct Comments {
    vendor: Vec<u8>,
    entries: Vec<String>,
}

impl Comments {
    fn read(mut data: &[u8]) -> io::Result<Self> {
        let size = le32(&mut data)?;
        let vendor = take(&mut data, size)?.to_vec();
        utf8(&vendor)?;
        let count = le32(&mut data)?;
        if count > MAX_ITEMS || count > data.len() / 4 {
            return Err(invalid("Too many Vorbis comments"));
        }
        let mut entries = Vec::with_capacity(count);
        for _ in 0..count {
            let size = le32(&mut data)?;
            let entry = utf8(take(&mut data, size)?)?;
            let (key, _) = entry.split_once('=').ok_or_else(|| invalid("Invalid Vorbis comment"))?;
            if key.is_empty() || !key.bytes().all(|b| (0x20..=0x7d).contains(&b) && b != b'=') {
                return Err(invalid("Invalid Vorbis comment key"));
            }
            entries.push(entry.into());
        }
        if !data.is_empty() {
            return Err(invalid("Unexpected bytes after Vorbis comments"));
        }
        Ok(Self { vendor, entries })
    }

    fn rewrite(&self, diffs: &[TagDiff]) -> io::Result<Vec<u8>> {
        let keep = |entry: &&String| {
            let key = entry.split_once('=').unwrap().0;
            !diffs.iter().any(|diff| diff.field.matches_vorbis(key))
        };
        let added: Vec<String> = diffs.iter().flat_map(|diff| {
            diff.after.iter().map(move |value| format!("{}={value}", diff.field.vorbis()))
        }).collect();
        let entries: Vec<_> = self.entries.iter().filter(keep).chain(&added).collect();
        if entries.len() > MAX_ITEMS {
            return Err(invalid("Too many Vorbis comments after editing"));
        }
        let mut out = Vec::new();
        out.extend_from_slice(&(self.vendor.len() as u32).to_le_bytes());
        out.extend_from_slice(&self.vendor);
        out.extend_from_slice(&(entries.len() as u32).to_le_bytes());
        for entry in entries {
            out.extend_from_slice(&(entry.len() as u32).to_le_bytes());
            out.extend_from_slice(entry.as_bytes());
        }
        Ok(out)
    }
}

struct Flac {
    blocks: Vec<(u8, Vec<u8>)>,
    comments: Option<Comments>,
    offset: usize,
}

impl Flac {
    fn read(file: &mut File, len: u64) -> io::Result<Self> {
        let mut header = [0; 4];
        file.read_exact(&mut header)?;
        if &header != b"fLaC" {
            return Err(unsupported("Expected native FLAC starting with fLaC"));
        }
        let mut blocks = Vec::new();
        let mut comments = None;
        let mut offset = 4;
        loop {
            file.read_exact(&mut header)?;
            let kind = header[0] & 0x7f;
            let size = u32::from_be_bytes([0, header[1], header[2], header[3]]) as usize;
            offset += 4 + size;
            if offset > MAX_METADATA || offset as u64 >= len || blocks.len() >= MAX_ITEMS {
                return Err(invalid("FLAC metadata exceeds file or editor bounds"));
            }
            if (blocks.is_empty() && (kind != 0 || size != 34))
                || (!blocks.is_empty() && kind == 0) || kind == 127
            {
                return Err(invalid("Invalid FLAC metadata block layout"));
            }
            let payload = read_bytes(file, size)?;
            if kind == 4 {
                if comments.is_some() {
                    return Err(invalid("Multiple FLAC Vorbis comment blocks"));
                }
                comments = Some(Comments::read(&payload)?);
            }
            if kind == 1 && payload.iter().any(|&byte| byte != 0) {
                return Err(invalid("Nonzero FLAC padding"));
            }
            blocks.push((kind, payload));
            if header[0] & 0x80 != 0 {
                break;
            }
        }
        Ok(Self { blocks, comments, offset })
    }

    fn values(&self) -> Vec<Vec<String>> {
        Field::ALL.iter().map(|field| {
            self.comments.iter().flat_map(|c| &c.entries).filter_map(|entry| {
                let (key, value) = entry.split_once('=')?;
                field.matches_vorbis(key).then(|| value.to_owned())
            }).collect()
        }).collect()
    }

    fn rewrite(&self, diffs: &[TagDiff]) -> io::Result<Vec<u8>> {
        let empty = Comments { vendor: b"Sorane".to_vec(), entries: Vec::new() };
        let comment = self.comments.as_ref().unwrap_or(&empty).rewrite(diffs)?;
        let mut blocks: Vec<(u8, &[u8])> = self.blocks.iter()
            .filter(|(kind, _)| *kind != 1)
            .map(|(kind, data)| (*kind, if *kind == 4 { comment.as_slice() } else { data.as_slice() }))
            .collect();
        if self.comments.is_none() {
            blocks.push((4, &comment));
        }
        let base = 4 + blocks.iter().map(|(_, data)| 4 + data.len()).sum::<usize>();
        let mut padding = self.offset.saturating_sub(base);
        // A legal padding block requires at least its four-byte header.
        if padding < 4 {
            padding = 0;
        }
        if (base + padding != self.offset) && blocks.iter().any(|(kind, _)| *kind == 2 || *kind >= 7) {
            return Err(unsupported("Application or reserved FLAC blocks require enough space to keep the audio offset fixed"));
        }
        if base + padding > MAX_METADATA || blocks.iter().any(|(_, data)| data.len() > FLAC_BLOCK_MAX) {
            return Err(invalid("Updated FLAC metadata exceeds size limits"));
        }
        let mut out = Vec::with_capacity(base + padding);
        out.extend_from_slice(b"fLaC");
        for (index, &(kind, data)) in blocks.iter().enumerate() {
            let last = index + 1 == blocks.len() && padding == 0;
            push_flac_header(&mut out, kind, last, data.len());
            out.extend_from_slice(data);
        }
        while padding > 0 {
            let mut total = padding.min(FLAC_BLOCK_MAX + 4);
            if (1..4).contains(&(padding - total)) {
                total -= 4;
            }
            padding -= total;
            push_flac_header(&mut out, 1, padding == 0, total - 4);
            out.resize(out.len() + total - 4, 0);
        }
        Ok(out)
    }
}

fn push_flac_header(out: &mut Vec<u8>, kind: u8, last: bool, size: usize) {
    out.push(kind | if last { 0x80 } else { 0 });
    out.extend_from_slice(&(size as u32).to_be_bytes()[1..]);
}

struct Id3Frame {
    raw: Vec<u8>,
    value: Option<Vec<String>>,
}

impl Id3Frame {
    fn id(&self) -> &[u8] {
        &self.raw[..4]
    }
}

struct Id3 {
    version: u8,
    frames: Vec<Id3Frame>,
    offset: usize,
    read_only: Option<&'static str>,
}

fn synchsafe(bytes: &[u8]) -> io::Result<usize> {
    if bytes.iter().any(|&b| b >= 128) {
        return Err(invalid("Non-synchsafe ID3 size"));
    }
    Ok(bytes.iter().fold(0, |size, &b| (size << 7) | usize::from(b)))
}

fn encode_synchsafe(size: usize) -> [u8; 4] {
    [21, 14, 7, 0].map(|shift| ((size >> shift) & 127) as u8)
}

fn undo_unsync(bytes: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(bytes.len());
    let mut pos = 0;
    while pos < bytes.len() {
        let byte = bytes[pos];
        out.push(byte);
        pos += 1;
        if byte == 0xff && bytes.get(pos) == Some(&0) {
            pos += 1;
        }
    }
    out
}

fn id3_text(payload: &[u8], version: u8) -> io::Result<Vec<String>> {
    let (&encoding, text) = payload.split_first().ok_or_else(|| invalid("Empty ID3 text frame"))?;
    let value = match encoding {
        0 => text.iter().copied().map(char::from).collect(),
        3 if version == 4 => utf8(text)?.to_owned(),
        1 | 2 if encoding == 1 || version == 4 => {
            let (little_endian, units) = match (encoding, text) {
                (1, [0xff, 0xfe, rest @ ..]) => (true, rest),
                (1, [0xfe, 0xff, rest @ ..]) => (false, rest),
                (2, rest) => (false, rest),
                _ => return Err(invalid("Missing ID3 Unicode byte-order mark")),
            };
            if !units.len().is_multiple_of(2) {
                return Err(invalid("Truncated UTF-16 ID3 text"));
            }
            let decoded = units.chunks_exact(2).map(|pair| {
                let bytes = [pair[0], pair[1]];
                if little_endian { u16::from_le_bytes(bytes) } else { u16::from_be_bytes(bytes) }
            });
            char::decode_utf16(decoded).collect::<Result<String, _>>()
                .map_err(|_| invalid("Invalid UTF-16 ID3 text"))?
        }
        _ => return Err(invalid("Unsupported ID3 text encoding")),
    };
    let value = value.strip_suffix('\0').unwrap_or(&value);
    if version == 3 && value.contains('\0') {
        return Err(invalid("Unexpected multiple strings in an ID3v2.3 text frame"));
    }
    let values = value.split('\0').enumerate().map(|(index, part)| {
        if encoding == 1 && index > 0 {
            part.strip_prefix('\u{feff}').unwrap_or(part).to_owned()
        } else {
            part.to_owned()
        }
    }).collect();
    Ok(values)
}

impl Id3 {
    fn read(file: &mut File, len: u64) -> io::Result<Self> {
        let mut magic = [0; 3];
        file.read_exact(&mut magic)?;
        if &magic != b"ID3" {
            return Ok(Self { version: 4, frames: vec![], offset: 0, read_only: None });
        }
        let mut header = [0; 7];
        file.read_exact(&mut header)?;
        let [version, revision, flags, ..] = header;
        if !matches!(version, 3 | 4) || revision != 0 {
            return Err(unsupported("Only ID3v2.3.0 and ID3v2.4.0 are supported"));
        }
        if flags & 0x7f != 0 {
            return Err(unsupported("ID3 extended headers, footers and experimental layouts are sidecar-only"));
        }
        let size = synchsafe(&header[3..])?;
        let offset = 10 + size;
        if size > MAX_METADATA || offset as u64 >= len {
            return Err(invalid("ID3 tag exceeds file or editor bounds"));
        }
        let raw = read_bytes(file, size)?;
        let tag_unsync = flags & 0x80 != 0;
        let decoded;
        let mut body = if version == 3 && tag_unsync {
            decoded = undo_unsync(&raw);
            decoded.as_slice()
        } else {
            raw.as_slice()
        };
        let mut frames = Vec::new();
        let mut read_only = tag_unsync.then_some("Tag-wide ID3 unsynchronization is read-only");
        while !body.is_empty() && body[0] != 0 {
            if frames.len() == MAX_ITEMS {
                return Err(invalid("Too many ID3 frames"));
            }
            let start = body;
            let header = take(&mut body, 10)?;
            let id = &header[..4];
            if !id.iter().all(|b| b.is_ascii_uppercase() || b.is_ascii_digit()) {
                return Err(invalid("Invalid ID3 frame identifier"));
            }
            let size = if version == 4 {
                synchsafe(&header[4..8])?
            } else {
                u32::from_be_bytes(header[4..8].try_into().unwrap()) as usize
            };
            let payload = take(&mut body, size)?;
            if size == 0 {
                return Err(invalid("Empty ID3 frame"));
            }
            let (status_mask, format_mask, tag_alter) = if version == 4 {
                (0x70, 0x4f, 0x40)
            } else {
                (0xe0, 0xe0, 0x80)
            };
            if header[8] & !status_mask != 0 || header[9] & !format_mask != 0 {
                return Err(unsupported("Reserved ID3 frame flags"));
            }
            if header[8] & tag_alter != 0 {
                read_only.get_or_insert("An ID3 frame requires discarding on tag edits");
            }
            let mut value = None;
            if Field::ALL.iter().any(|field| id == field.id(version)) {
                let format = header[9];
                if (version == 3 && format != 0) || (version == 4 && format & !0x03 != 0) {
                    return Err(unsupported("Grouped, encrypted or compressed text frames are sidecar-only"));
                }
                let decoded;
                let mut text = if version == 4 && (tag_unsync || format & 0x02 != 0) {
                    decoded = undo_unsync(payload);
                    decoded.as_slice()
                } else {
                    payload
                };
                if version == 4 && format & 0x01 != 0 {
                    let data_len = synchsafe(take(&mut text, 4)?)?;
                    if data_len != text.len() {
                        return Err(invalid("ID3 frame data length does not match"));
                    }
                }
                value = Some(id3_text(text, version)?);
            }
            frames.push(Id3Frame { raw: start[..10 + size].to_vec(), value });
        }
        if body.iter().any(|&b| b != 0) {
            return Err(invalid("Invalid ID3 padding"));
        }
        Ok(Self { version, frames, offset, read_only })
    }

    fn values(&self) -> Vec<Vec<String>> {
        Field::ALL.iter().map(|field| {
            self.frames.iter()
                .filter(|frame| frame.id() == field.id(self.version))
                .filter_map(|frame| frame.value.as_ref())
                .flatten()
                .cloned()
                .collect()
        }).collect()
    }

    fn rewrite(&self, diffs: &[TagDiff]) -> io::Result<Vec<u8>> {
        if let Some(reason) = self.read_only {
            return Err(unsupported(reason));
        }
        let mut body = Vec::new();
        let mut opaque = false;
        for frame in &self.frames {
            if diffs.iter().any(|diff| frame.id() == diff.field.id(self.version)) {
                if frame.raw[8] != 0 {
                    return Err(unsupported("An edited ID3 frame has status flags"));
                }
            } else {
                opaque |= frame.value.is_none();
                body.extend_from_slice(&frame.raw);
            }
        }
        for diff in diffs {
            if let Some(value) = diff.after.first() {
                let payload = self.encode_text(diff.field, value)?;
                body.extend_from_slice(diff.field.id(self.version));
                let size = if self.version == 4 {
                    encode_synchsafe(payload.len())
                } else {
                    (payload.len() as u32).to_be_bytes()
                };
                body.extend_from_slice(&size);
                body.extend_from_slice(&[0, 0]);
                body.extend_from_slice(&payload);
            }
        }
        if body.is_empty() {
            return Ok(Vec::new());
        }
        if 10 + body.len() > self.offset && opaque {
            return Err(unsupported("Unedited ID3 frames may contain absolute offsets. This edit needs more padding"));
        }
        body.resize(body.len().max(self.offset.saturating_sub(10)), 0);
        if body.len() > MAX_METADATA {
            return Err(invalid("Updated ID3 metadata exceeds size limits"));
        }
        let mut out = Vec::with_capacity(10 + body.len());
        out.extend_from_slice(b"ID3");
        out.extend_from_slice(&[self.version, 0, 0]);
        out.extend_from_slice(&encode_synchsafe(body.len()));
        out.extend_from_slice(&body);
        Ok(out)
    }

    fn encode_text(&self, field: Field, value: &str) -> io::Result<Vec<u8>> {
        if field == Field::Date && self.version == 3
            && (value.len() != 4 || !value.bytes().all(|b| b.is_ascii_digit()))
        {
            return Err(invalid("ID3v2.3 year must have four digits"));
        }
        if field == Field::Date && self.version == 4 && !valid_timestamp(value) {
            return Err(invalid("Enter an ID3 date as YYYY, YYYY-MM, YYYY-MM-DD, or an ISO local timestamp"));
        }
        if self.version == 4 {
            let mut bytes = vec![3];
            bytes.extend_from_slice(value.as_bytes());
            return Ok(bytes);
        }
        if let Some(latin1) = value.chars().map(|ch| u8::try_from(u32::from(ch)).ok())
            .collect::<Option<Vec<_>>>()
        {
            let mut bytes = vec![0];
            bytes.extend(latin1);
            return Ok(bytes);
        }
        let mut bytes = vec![1, 0xff, 0xfe];
        for ch in value.chars() {
            let unit = u16::try_from(u32::from(ch))
                .map_err(|_| unsupported("ID3v2.3 cannot store characters outside the Unicode BMP"))?;
            bytes.extend_from_slice(&unit.to_le_bytes());
        }
        Ok(bytes)
    }
}

fn valid_timestamp(value: &str) -> bool {
    let bytes = value.as_bytes();
    if !matches!(bytes.len(), 4 | 7 | 10 | 13 | 16 | 19) {
        return false;
    }
    for (i, &byte) in bytes.iter().enumerate() {
        let valid = match i {
            4 | 7 => byte == b'-',
            10 => byte == b'T',
            13 | 16 => byte == b':',
            _ => byte.is_ascii_digit(),
        };
        if !valid {
            return false;
        }
    }
    let number = |start: usize, end: usize| value[start..end].parse::<u16>().unwrap();
    if bytes.len() < 7 {
        return true;
    }
    let month = number(5, 7);
    let year = number(0, 4);
    let days = match month {
        2 if year.is_multiple_of(400) || (!year.is_multiple_of(100) && year.is_multiple_of(4)) => 29,
        2 => 28,
        4 | 6 | 9 | 11 => 30,
        1 | 3 | 5 | 7 | 8 | 10 | 12 => 31,
        _ => return false,
    };
    (bytes.len() < 10 || (1..=days).contains(&number(8, 10)))
        && (bytes.len() < 13 || number(11, 13) < 24)
        && (bytes.len() < 16 || number(14, 16) < 60)
        && (bytes.len() < 19 || number(17, 19) < 60)
}

enum Replacement {
    Audio { format: Format, source_offset: u64, prefix: Vec<u8> },
    Cover { bytes: Vec<u8>, format: CoverFormat },
}

/// Opaque writable plan tied to a specific on-disk snapshot.
pub struct Preview {
    root: PathBuf,
    relative: PathBuf,
    expected: Option<DigestBytes>,
    replacement: Replacement,
    pub detail: String,
}

pub enum PreviewItem {
    Change(Preview),
    Status(FixResult),
}

fn result(path: &Path, outcome: FixOutcome, detail: impl Into<String>) -> FixResult {
    FixResult { path: path.to_owned(), outcome, detail: detail.into() }
}

fn error_result(path: &Path, error: io::Error) -> FixResult {
    let outcome = if error.kind() == io::ErrorKind::Unsupported {
        FixOutcome::Unsupported
    } else {
        FixOutcome::Failed
    };
    result(path, outcome, error.to_string())
}

pub fn preview_tags(root: &Path, relative: &Path, edits: &[TagEdit]) -> PreviewItem {
    match build_tag_preview(root, relative, edits) {
        Ok(Some(preview)) => PreviewItem::Change(preview),
        Ok(None) => PreviewItem::Status(result(relative, FixOutcome::Skipped, "No tag changes")),
        Err(e) => PreviewItem::Status(error_result(relative, e)),
    }
}

fn build_tag_preview(root: &Path, relative: &Path, edits: &[TagEdit]) -> io::Result<Option<Preview>> {
    if edits.is_empty() {
        return Ok(None);
    }
    let format = Format::from_path(relative).ok_or_else(|| unsupported("Sidecar-only / read-only"))?;
    let root = checked_root(root)?;
    let target = checked_target(&root, relative, false)?;
    let mut file = File::open(&target)?;
    let expected = digest(&mut file)?;
    let tags = Tags::read(&mut file, format)?;
    let info = tags.info()?;
    let mut diffs = Vec::new();
    for (index, field) in Field::ALL.into_iter().enumerate() {
        let mut matching = edits.iter().filter(|edit| edit.field == field);
        let Some(edit) = matching.next() else { continue };
        if matching.next().is_some() {
            return Err(invalid("Each field can be edited only once per preview"));
        }
        if let Some(value) = &edit.value
            && (value.is_empty() || value.len() > MAX_TEXT || value.chars().any(char::is_control))
        {
            return Err(invalid("Tag values must be nonempty text without control characters, up to 256 KiB"));
        }
        let before = &info.values[index];
        let after: Vec<_> = edit.value.iter().cloned().collect();
        if before != &after {
            diffs.push(TagDiff { field, before: before.clone(), after });
        }
    }
    if diffs.is_empty() {
        return Ok(None);
    }
    let prefix = tags.rewrite(&diffs)?;
    if digest(&mut file)? != expected {
        return Err(invalid("Audio file changed during preview"));
    }
    let source_offset = tags.offset();
    let detail = diffs.iter().map(|diff| {
        format!("{}: {:?} → {:?}", diff.field.label(), diff.before, diff.after)
    }).chain(std::iter::once(format!("First audio byte: {source_offset} → {}", prefix.len())))
        .collect::<Vec<_>>().join("\n");
    Ok(Some(Preview {
        root, relative: relative.to_owned(), expected: Some(expected),
        replacement: Replacement::Audio { format, source_offset, prefix }, detail,
    }))
}

fn cover_reader(input: Cursor<&[u8]>) -> io::Result<ImageReader<Cursor<&[u8]>>> {
    let mut reader = ImageReader::new(input).with_guessed_format()?;
    if !matches!(reader.format(), Some(ImageFormat::Jpeg | ImageFormat::Png)) {
        return Err(unsupported("Choose a JPEG or PNG cover image"));
    }
    let mut limits = Limits::default();
    limits.max_image_width = Some(8192);
    limits.max_image_height = Some(8192);
    limits.max_alloc = Some(192 * 1024 * 1024);
    reader.limits(limits);
    Ok(reader)
}

fn read_cover(path: &Path) -> io::Result<DynamicImage> {
    let mut bytes = Vec::new();
    File::open(path)?.take(MAX_COVER_INPUT + 1).read_to_end(&mut bytes)?;
    if bytes.len() as u64 > MAX_COVER_INPUT {
        return Err(invalid("Cover input exceeds 24 MiB"));
    }
    let (width, height) = cover_reader(Cursor::new(bytes.as_slice()))?.into_dimensions()
        .map_err(|e| invalid(e.to_string()))?;
    if width == 0 || height == 0 || u64::from(width) * u64::from(height) > 24_000_000 {
        return Err(invalid("Cover image exceeds the 24-megapixel limit"));
    }
    cover_reader(Cursor::new(bytes.as_slice()))?.decode().map_err(|e| invalid(e.to_string()))
}

pub fn preview_cover(root: &Path, folder: &Path, action: &CoverAction) -> PreviewItem {
    let relative = folder.join(action.format.filename());
    match build_cover_preview(root, &relative, action) {
        Ok(Some(preview)) => PreviewItem::Change(preview),
        Ok(None) => PreviewItem::Status(result(&relative, FixOutcome::Skipped, "Cover already matches or optimization would not reduce its size")),
        Err(e) => PreviewItem::Status(error_result(&relative, e)),
    }
}

fn build_cover_preview(root: &Path, relative: &Path, action: &CoverAction) -> io::Result<Option<Preview>> {
    let root = checked_root(root)?;
    let target = checked_target(&root, relative, true)?;
    let before = open_optional(&target)?.map(|mut file| -> io::Result<_> {
        let size = file.metadata()?.len();
        Ok((size, digest(&mut file)?))
    }).transpose()?;
    let source = match &action.source {
        Some(path) => {
            let parent = path.parent().ok_or_else(|| invalid("Choose a cover file"))?;
            let name = path.file_name().ok_or_else(|| invalid("Choose a cover file"))?;
            checked_target(parent, Path::new(name), false)?
        }
        None => {
            if before.is_none() {
                return Err(invalid(format!("No existing {} in the selected folder", action.format.filename())));
            }
            target.clone()
        }
    };
    let image = read_cover(&source)?;
    let dimensions = (image.width(), image.height());
    let image = if dimensions.0 > MAX_COVER_EDGE || dimensions.1 > MAX_COVER_EDGE {
        image.resize(MAX_COVER_EDGE, MAX_COVER_EDGE, FilterType::Lanczos3)
    } else {
        image
    };
    let mut output = Cursor::new(Vec::new());
    let new_size = (image.width(), image.height());
    let image = match action.format {
        CoverFormat::Jpeg => DynamicImage::ImageRgb8(image.to_rgb8()),
        CoverFormat::Png => DynamicImage::ImageRgba8(image.to_rgba8()),
    };
    image.write_to(&mut output, action.format.image_format()).map_err(|e| invalid(e.to_string()))?;
    let bytes = output.into_inner();
    let replacement_hash: DigestBytes = Sha256::digest(&bytes).into();
    if before.is_some_and(|(size, hash)| hash == replacement_hash
        || (action.source.is_none() && new_size == dimensions && bytes.len() as u64 >= size))
    {
        return Ok(None);
    }
    let previous = before.map_or_else(|| "absent".into(), |(size, hash)| {
        format!("{size} bytes, SHA-256 {}", crate::image::hex(&hash))
    });
    let other = match action.format {
        CoverFormat::Jpeg => CoverFormat::Png,
        CoverFormat::Png => CoverFormat::Jpeg,
    };
    let other_path = target.with_file_name(other.filename());
    let mut detail = format!(
        "{previous} → {}×{} px, {} bytes, SHA-256 {}\nSource: {} ({}×{} px)",
        new_size.0, new_size.1, bytes.len(), crate::image::hex(&replacement_hash),
        source.display(), dimensions.0, dimensions.1,
    );
    if fs::symlink_metadata(other_path).is_ok() {
        detail.push_str(&format!("\n{} also exists. Your player may display that cover.", other.filename()));
    }
    let expected = before.map(|(_, hash)| hash);
    verify_snapshot(&root, relative, expected)?;
    Ok(Some(Preview {
        root, relative: relative.to_owned(), expected, detail,
        replacement: Replacement::Cover { bytes, format: action.format },
    }))
}

fn digest(file: &mut File) -> io::Result<DigestBytes> {
    let len = file.metadata()?.len();
    file.rewind()?;
    let mut hash = Sha256::new();
    let mut data = [0; 64 * 1024];
    let mut left = len;
    while left > 0 {
        let count = left.min(data.len() as u64) as usize;
        file.read_exact(&mut data[..count])?;
        hash.update(&data[..count]);
        left -= count as u64;
    }
    if file.metadata()?.len() != len {
        return Err(invalid("File size changed while reading"));
    }
    Ok(hash.finalize().into())
}

fn open_optional(path: &Path) -> io::Result<Option<File>> {
    match File::open(path) {
        Ok(file) => Ok(Some(file)),
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(e),
    }
}

fn verify_snapshot(root: &Path, relative: &Path, expected: Option<DigestBytes>) -> io::Result<PathBuf> {
    let target = checked_target(root, relative, expected.is_none())?;
    let actual = open_optional(&target)?.map(|mut file| digest(&mut file)).transpose()?;
    if actual != expected {
        return Err(invalid("File changed after preview. Preview again before applying"));
    }
    Ok(target)
}

fn compare_remaining(original: &mut File, updated: &mut File, mut size: u64) -> io::Result<()> {
    let mut left = [0; 64 * 1024];
    let mut right = [0; 64 * 1024];
    while size > 0 {
        let count = size.min(left.len() as u64) as usize;
        original.read_exact(&mut left[..count])?;
        updated.read_exact(&mut right[..count])?;
        if left[..count] != right[..count] {
            return Err(invalid("Staged audio bytes differ from the source"));
        }
        size -= count as u64;
    }
    Ok(())
}

fn backup_path(target: &Path) -> PathBuf {
    let mut name = OsString::from(target.file_name().unwrap());
    name.push(".orig");
    target.with_file_name(name)
}

#[cfg(unix)]
fn sync_parent(parent: &Path) -> io::Result<()> {
    File::open(parent)?.sync_all()
}

#[cfg(not(unix))]
fn sync_parent(_: &Path) -> io::Result<()> {
    Ok(())
}

impl Preview {
    pub fn path(&self) -> &Path {
        &self.relative
    }

    /// A preview performs no writes. Applying consumes it so the caller must preview again to retry.
    pub fn apply(self, backup: bool) -> FixResult {
        match self.replace(backup) {
            Ok(detail) => result(&self.relative, FixOutcome::Applied, detail),
            Err(e) => error_result(&self.relative, e),
        }
    }

    fn replace(&self, backup: bool) -> io::Result<String> {
        let _guard = APPLY_LOCK.lock().map_err(|_| invalid("Another tag fixer operation failed"))?;
        let target = verify_snapshot(&self.root, &self.relative, self.expected)?;
        let parent = target.parent().ok_or_else(|| invalid("Target has no parent folder"))?;
        let backup_path = backup_path(&target);
        let mut original = match self.expected {
            Some(_) => Some(File::open(&target)?),
            None => None,
        };
        let permissions = original.as_ref().map(|file| file.metadata().map(|m| m.permissions())).transpose()?;
        if backup && original.is_some() {
            match fs::symlink_metadata(&backup_path) {
                Ok(_) => return Err(io::Error::new(io::ErrorKind::AlreadyExists, "A .orig backup already exists. Move it aside to keep another backup")),
                Err(e) if e.kind() == io::ErrorKind::NotFound => {}
                Err(e) => return Err(e),
            }
        }
        let mut staged = tempfile::NamedTempFile::new_in(parent)?;
        match &self.replacement {
            Replacement::Audio { format, source_offset, prefix } => {
                let original = original.as_mut().ok_or_else(|| invalid("Audio source is missing"))?;
                if Tags::read(original, *format)?.offset() != *source_offset {
                    return Err(invalid("Original audio offset changed"));
                }
                let audio_len = original.metadata()?.len().checked_sub(*source_offset)
                    .ok_or_else(|| invalid("Original audio size changed"))?;
                staged.write_all(prefix)?;
                original.seek(SeekFrom::Start(*source_offset))?;
                let copied = io::copy(&mut (&mut *original).take(audio_len), &mut staged)?;
                let expected_size = prefix.len() as u64 + audio_len;
                staged.flush()?;
                let output = staged.as_file_mut();
                let parsed = Tags::read(output, *format)?;
                parsed.info()?;
                if parsed.offset() != prefix.len() as u64 || copied != audio_len
                    || output.metadata()?.len() != expected_size || audio_len == 0
                {
                    return Err(invalid("Staged audio offset or size does not match"));
                }
                output.rewind()?;
                if read_bytes(output, prefix.len())? != *prefix {
                    return Err(invalid("Staged metadata differs from the preview"));
                }
                original.seek(SeekFrom::Start(*source_offset))?;
                compare_remaining(original, output, audio_len)?;
            }
            Replacement::Cover { bytes, format } => {
                staged.write_all(bytes)?;
                staged.flush()?;
                staged.rewind()?;
                let output = read_bytes(&mut staged, bytes.len())?;
                if output != *bytes || staged.as_file().metadata()?.len() != bytes.len() as u64
                    || image::guess_format(&output).ok() != Some(format.image_format())
                {
                    return Err(invalid("Staged cover header, bytes or size do not match the preview"));
                }
            }
        }
        if let Some(permissions) = permissions {
            staged.as_file().set_permissions(permissions)?;
        }
        staged.as_file().sync_all()?;

        let mut backed_up = false;
        if backup && let (Some(file), Some(expected)) = (original.as_mut(), self.expected) {
            let mut copy = tempfile::NamedTempFile::new_in(parent)?;
            file.rewind()?;
            let size = file.metadata()?.len();
            io::copy(&mut file.take(size), &mut copy)?;
            copy.flush()?;
            if digest(copy.as_file_mut())? != expected {
                return Err(invalid("Backup bytes differ from the preview source"));
            }
            copy.as_file().sync_all()?;
            verify_snapshot(&self.root, &self.relative, self.expected)?;
            drop(copy.persist_noclobber(&backup_path).map_err(|e| e.error)?);
            backed_up = true;
            sync_parent(parent)?;
        }
        drop(original);
        verify_snapshot(&self.root, &self.relative, self.expected)?;
        if self.expected.is_some() {
            drop(staged.persist(&target).map_err(|e| e.error)?);
        } else {
            drop(staged.persist_noclobber(&target).map_err(|e| e.error)?);
        }
        let mut detail = if backed_up {
            format!("Saved and verified. Backup: {}", backup_path.display())
        } else if self.expected.is_none() {
            "Created and verified".to_owned()
        } else {
            "Saved and verified with backup disabled".to_owned()
        };
        if let Err(e) = sync_parent(parent) {
            detail.push_str(&format!(". Directory sync failed: {e}"));
        }
        Ok(detail)
    }
}


#[cfg(test)]
mod tests {
    use super::*;

    fn tempdir() -> tempfile::TempDir {
        tempfile::tempdir_in(std::env::temp_dir().canonicalize().unwrap()).unwrap()
    }

    fn change(item: PreviewItem) -> Preview {
        match item {
            PreviewItem::Change(preview) => preview,
            PreviewItem::Status(status) => panic!("Unexpected preview result: {status:?}"),
        }
    }

    fn title(value: &str) -> TagEdit {
        TagEdit { field: Field::Title, value: Some(value.into()) }
    }

    fn flac_sample() -> (Vec<u8>, Vec<u8>) {
        let mut bytes = b"fLaC".to_vec();
        push_flac_header(&mut bytes, 0, false, 34);
        bytes.extend_from_slice(&[0; 34]);
        let comments = Comments {
            vendor: b"test encoder".to_vec(),
            entries: vec!["TITLE=Before".into(), "X-CUSTOM=keep me".into()],
        }.rewrite(&[]).unwrap();
        push_flac_header(&mut bytes, 4, false, comments.len());
        bytes.extend_from_slice(&comments);
        push_flac_header(&mut bytes, 8, false, 3);
        bytes.extend_from_slice(&[1, 2, 3]);
        push_flac_header(&mut bytes, 1, true, 256);
        bytes.resize(bytes.len() + 256, 0);
        let audio = vec![0xff, 0xf8, 0x69, 0x08, 0, 15, 0xc9, 0x42, 0x85];
        bytes.extend_from_slice(&audio);
        (bytes, audio)
    }

    #[test]
    fn flac_round_trip_keeps_audio_and_unknown_metadata() {
        let dir = tempdir();
        let relative = Path::new("track.flac");
        let path = dir.path().join(relative);
        let (bytes, audio) = flac_sample();
        fs::write(&path, &bytes).unwrap();
        let plan = change(preview_tags(dir.path(), relative, &[title("Après")]));
        assert!(plan.detail.contains(r#"["Before"] → ["Après"]"#));
        assert_eq!(fs::read(&path).unwrap(), bytes);
        assert!(!backup_path(&path).exists());
        assert_eq!(plan.apply(true).outcome, FixOutcome::Applied);
        assert_eq!(fs::read(backup_path(&path)).unwrap(), bytes);
        let file = fs::read(&path).unwrap();
        let offset = bytes.len() - audio.len();
        assert_eq!(file.len(), bytes.len());
        assert_eq!(&file[offset..], audio.as_slice());
        let mut file = File::open(&path).unwrap();
        let Tags::Flac(parsed) = Tags::read(&mut file, Format::Flac).unwrap() else { panic!() };
        assert_eq!(parsed.offset, offset);
        assert_eq!(parsed.blocks.iter().find(|(id, _)| *id == 8).unwrap().1, vec![1, 2, 3]);
        let comments = parsed.comments.unwrap();
        assert_eq!(comments.vendor, b"test encoder");
        assert_eq!(comments.entries, ["X-CUSTOM=keep me", "TITLE=Après"]);
    }

    fn id3_frame(version: u8, id: &[u8; 4], flags: u8, payload: &[u8]) -> Vec<u8> {
        let mut raw = id.to_vec();
        raw.extend_from_slice(&if version == 4 {
            encode_synchsafe(payload.len())
        } else {
            (payload.len() as u32).to_be_bytes()
        });
        raw.extend_from_slice(&[0, flags]);
        raw.extend_from_slice(payload);
        raw
    }

    fn mp3_sample(version: u8, flags: u8, mut frames: Vec<u8>) -> (Vec<u8>, Vec<u8>) {
        frames.resize(frames.len() + 160, 0);
        let mut bytes = b"ID3".to_vec();
        bytes.extend_from_slice(&[version, 0, flags]);
        bytes.extend_from_slice(&encode_synchsafe(frames.len()));
        bytes.extend_from_slice(&frames);
        let mut audio = vec![0xff, 0xfb, 0x90, 0x64];
        audio.resize(417, 0);
        audio.extend_from_within(..);
        bytes.extend_from_slice(&audio);
        (bytes, audio)
    }

    #[test]
    fn both_id3_versions_keep_mpeg_bytes_and_unknown_frame() {
        let dir = tempdir();
        for version in [3, 4] {
            let name = format!("v{version}.mp3");
            let relative = Path::new(&name);
            let path = dir.path().join(relative);
            let (flags, old): (_, &[u8]) = if version == 4 {
                (0x02, b"\x00Before\xff\x00\xe0")
            } else {
                (0, b"\x00Before")
            };
            let mut frames = id3_frame(version, b"TIT2", flags, old);
            let unknown = id3_frame(version, b"XZZZ", 0, &[8; 140]);
            frames.extend_from_slice(&unknown);
            let (input, audio) = mp3_sample(version, 0, frames);
            fs::write(&path, &input).unwrap();
            let old_title = if version == 3 { "Before" } else { "Beforeÿà" };
            assert_eq!(inspect(dir.path(), relative).unwrap().values[0], [old_title]);
            let new_title = if version == 3 { "雪" } else { "雪🌸" };
            let preview = change(preview_tags(dir.path(), relative, &[title(new_title)]));
            assert_eq!(preview.apply(true).outcome, FixOutcome::Applied);
            let bytes = fs::read(&path).unwrap();
            assert_eq!(bytes.len(), input.len());
            assert_eq!(&bytes[input.len() - audio.len()..], audio.as_slice());
            assert_eq!(&bytes[10..10 + unknown.len()], unknown.as_slice());
            assert_eq!(inspect(dir.path(), relative).unwrap().values[0], [new_title]);
        }
    }

    #[test]
    fn id3v23_tag_wide_unsync_is_decoded_and_write_is_refused() {
        let dir = tempdir();
        let relative = Path::new("unsync.mp3");
        let mut frame = id3_frame(3, b"TIT2", 0, b"\x00A\xff\xe0");
        frame.insert(13, 0);
        let (input, _) = mp3_sample(3, 0x80, frame);
        let path = dir.path().join(relative);
        fs::write(&path, &input).unwrap();
        let info = inspect(dir.path(), relative).unwrap();
        assert_eq!(info.values[0], ["Aÿà"]);
        assert!(info.read_only.is_some());
        assert!(matches!(preview_tags(dir.path(), relative, &[title("Changed")]),
            PreviewItem::Status(FixResult { outcome: FixOutcome::Unsupported, .. })));
        assert_eq!(fs::read(path).unwrap(), input);
    }

    #[test]
    fn new_id3_tag_moves_audio_boundary_without_changing_audio_bytes() {
        let dir = tempdir();
        let (_, audio) = mp3_sample(4, 0, vec![]);
        let relative = Path::new("no-tag.mp3");
        let path = dir.path().join(relative);
        fs::write(&path, &audio).unwrap();
        let plan = change(preview_tags(dir.path(), relative, &[title("New tag")]));
        assert_eq!(plan.apply(false).outcome, FixOutcome::Applied);
        let written = fs::read(path).unwrap();
        assert_eq!(&written[written.len() - audio.len()..], &audio);
        assert_eq!(inspect(dir.path(), relative).unwrap().values[0], ["New tag"]);
    }

    #[test]
    fn id3_refuses_offset_changes_with_opaque_frames_and_invalid_sizes() {
        let dir = tempdir();
        let relative = Path::new("opaque.mp3");
        let path = dir.path().join(relative);
        let (mut bytes, _) = mp3_sample(4, 0, id3_frame(4, b"CHAP", 0, b"opaque"));
        fs::write(&path, &bytes).unwrap();
        assert!(matches!(preview_tags(dir.path(), relative, &[title(&"x".repeat(512))]),
            PreviewItem::Status(FixResult { outcome: FixOutcome::Unsupported, .. })));
        bytes[6] = 0x80;
        fs::write(&path, &bytes).unwrap();
        assert!(inspect(dir.path(), relative).unwrap().read_only.is_some());
        assert!(matches!(preview_tags(dir.path(), relative, &[title("Edit")]),
            PreviewItem::Status(FixResult { outcome: FixOutcome::Failed, .. })));
        assert_eq!(fs::read(&path).unwrap(), bytes);
    }

    #[test]
    fn backup_collision_and_stale_preview_fail_without_replacing_audio() {
        let dir = tempdir();
        let relative = Path::new("track.flac");
        let path = dir.path().join(relative);
        let (input, _) = flac_sample();
        fs::write(&path, &input).unwrap();
        fs::write(backup_path(&path), b"old backup").unwrap();
        let plan = change(preview_tags(dir.path(), relative, &[title("Collision")]));
        assert_eq!(plan.apply(true).outcome, FixOutcome::Failed);
        assert_eq!(fs::read(backup_path(&path)).unwrap(), b"old backup");
        assert_eq!(fs::read(&path).unwrap(), input);
        let plan = change(preview_tags(dir.path(), relative, &[title("Stale")]));
        let mut updated = input;
        *updated.last_mut().unwrap() = 7;
        fs::write(&path, &updated).unwrap();
        assert_eq!(plan.apply(false).outcome, FixOutcome::Failed);
        assert_eq!(fs::read(&path).unwrap(), updated);
    }

    #[test]
    fn mojibake_suggestions_are_lossless_byte_round_trips() {
        assert_eq!(suggest_mojibake("BeyoncÃ©").unwrap().after, "Beyoncé");
        assert_eq!(suggest_mojibake("Itâ€™s").unwrap().after, "It’s");
        assert!(suggest_mojibake("Beyoncé").is_none());
        assert!(suggest_mojibake("bad \u{fffd}").is_none());
    }

    #[test]
    fn rejects_traversal_controls_and_absolute_paths() {
        let dir = tempdir();
        for path in [Path::new("../track.flac"), Path::new("bad\nname.mp3"), dir.path()] {
            assert!(checked_target(dir.path(), path, true).is_err());
        }
    }

    #[cfg(unix)]
    #[test]
    fn rejects_symlink_escapes_for_audio_and_cover() {
        let outside = tempdir();
        let root = tempdir();
        let outside_file = outside.path().join("track.flac");
        fs::write(&outside_file, flac_sample().0).unwrap();
        std::os::unix::fs::symlink(&outside_file, root.path().join("track.flac")).unwrap();
        std::os::unix::fs::symlink(outside.path(), root.path().join("album")).unwrap();
        assert!(inspect(root.path(), Path::new("track.flac")).is_err());
        assert!(checked_target(root.path(), Path::new("album/cover.jpg"), true).is_err());
    }

    #[test]
    fn cover_resize_preserves_aspect_and_existing_file_as_backup() {
        let dir = tempdir();
        let source = dir.path().join("art.png");
        let target = dir.path().join("cover.jpg");
        DynamicImage::new_rgb8(1200, 600).save(&source).unwrap();
        DynamicImage::new_rgb8(32, 32).save(&target).unwrap();
        let original = fs::read(&target).unwrap();
        let plan = change(preview_cover(dir.path(), Path::new(""), &CoverAction {
            source: Some(source),
            format: CoverFormat::Jpeg,
        }));
        assert_eq!(fs::read(&target).unwrap(), original);
        assert_eq!(plan.apply(true).outcome, FixOutcome::Applied);
        assert_eq!(image::image_dimensions(&target).unwrap(), (600, 300));
        assert_eq!(fs::read(backup_path(&target)).unwrap(), original);
    }
}
