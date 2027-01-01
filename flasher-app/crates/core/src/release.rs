//! The discfw image of a release channel, authenticated by its signed manifest.

use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};

use serde_json::Value;

use crate::{Error, Reporter, Result, cache, manifest};

pub const REPO: &str = match option_env!("DISCFW_REPO") {
    Some(r) => r,
    None => "wihlarkop/sorane",
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Channel {
    Stable,
    Nightly,
}

impl Channel {
    pub fn name(self) -> &'static str {
        match self {
            Channel::Stable => "stable",
            Channel::Nightly => "nightly",
        }
    }

    fn url(self) -> String {
        match self {
            Channel::Stable => format!("https://api.github.com/repos/{REPO}/releases/latest"),
            Channel::Nightly => format!("https://api.github.com/repos/{REPO}/releases/tags/nightly"),
        }
    }

    fn missing(self) -> &'static str {
        match self {
            Channel::Stable => "No stable Sorane release yet. Choose Nightly, or an image file.",
            Channel::Nightly => "The nightly release is being rebuilt. Try again in a minute.",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StudioUpdate {
    pub version: String,
    pub url: String,
    pub is_newer: bool,
}

fn parse_semver(s: &str) -> Option<(u64, u64, u64)> {
    let mut parts = s.trim().split('.');
    let major = parts.next()?.parse::<u64>().ok()?;
    let minor = parts.next()?.parse::<u64>().ok()?;
    let patch = parts.next()?.parse::<u64>().ok()?;
    if parts.next().is_some() {
        return None;
    }
    Some((major, minor, patch))
}

fn pick_studio_update(releases: &[Value], current_version: &str) -> Option<StudioUpdate> {
    let current = parse_semver(current_version)?;
    let (best_ver, best_url) = releases
        .iter()
        .filter(|r| !r["draft"].as_bool().unwrap_or(false))
        .filter(|r| !r["prerelease"].as_bool().unwrap_or(false))
        .filter_map(|r| {
            let tag = r["tag_name"].as_str()?;
            let ver_str = tag.strip_prefix("studio-v")?;
            let ver = parse_semver(ver_str)?;
            let url = r["html_url"].as_str().filter(|u| !u.is_empty())?.to_string();
            Some((ver, url))
        })
        .max_by_key(|(ver, _)| *ver)?;
    let (maj, min, pat) = best_ver;
    Some(StudioUpdate {
        version: format!("{maj}.{min}.{pat}"),
        url: best_url,
        is_newer: best_ver > current,
    })
}

/// Checks GitHub Releases for the newest non-draft, non-prerelease `studio-v*` release.
pub fn check_studio_update(current_version: &str) -> Result<Option<StudioUpdate>> {
    let url = format!("https://api.github.com/repos/{REPO}/releases?per_page=20");
    let mut resp = cache::agent()
        .get(&url)
        .header("Accept", "application/vnd.github+json")
        .call()
        .map_err(|e| Error::Net(format!("Could not check for updates: {e}")))?;
    let body = resp
        .body_mut()
        .read_to_string()
        .map_err(|e| Error::Net(format!("Could not read update response: {e}")))?;
    let value: Value = serde_json::from_str(&body)
        .map_err(|e| Error::Net(format!("Invalid update response: {e}")))?;
    let list = value
        .as_array()
        .ok_or_else(|| Error::Net("Invalid update response: expected release list".into()))?;
    Ok(pick_studio_update(list, current_version))
}

#[derive(Debug, Clone)]
pub struct Release {
    pub channel: Channel,
    pub name: String,
    pub tag: String,
    pub published: String,
    pub asset: String,
    pub url: String,
    pub size: u64,
    pub sha256: String,
    pub seq: u64,
    pub previous_seq: u64,
}

fn assets(release: &Value) -> Vec<Value> {
    release["assets"].as_array().cloned().unwrap_or_default()
}

fn url_of(assets: &[Value], name: &str) -> Option<String> {
    assets.iter().find(|a| a["name"].as_str() == Some(name)).and_then(|a| a["browser_download_url"].as_str()).map(str::to_string)
}

fn verified_asset(bytes: &[u8], assets: &[Value]) -> Result<(Value, manifest::Manifest)> {
    if manifest::TRUSTED_KEYS.is_empty() {
        return Err(Error::Net("This version of the flasher has no release key yet".into()));
    }
    let m = manifest::verify(bytes, 0, manifest::TRUSTED_KEYS)
        .map_err(|e| Error::Net(format!("Invalid ota.txt: {e}")))?;
    let asset = assets.iter().find(|a| a["name"].as_str() == Some(&m.name))
        .cloned().ok_or_else(|| Error::Net(format!("ota.txt image {} is missing from the release", m.name)))?;
    Ok((asset, m))
}

fn pick(release: &Value, m: &manifest::Manifest, channel: Channel) -> Option<Release> {
    assets(release).iter().find_map(|a| {
        let name = a["name"].as_str()?;
        if name != m.name {
            return None;
        }
        let tag = release["tag_name"].as_str().unwrap_or("").to_string();
        Some(Release {
            channel,
            name: release["name"].as_str().filter(|n| !n.is_empty()).unwrap_or(&tag).to_string(),
            tag,
            published: release["published_at"].as_str().unwrap_or("").get(..10).unwrap_or("").to_string(),
            asset: name.to_string(),
            url: a["browser_download_url"].as_str()?.to_string(),
            size: m.size as u64,
            sha256: m.sha256.clone(),
            seq: m.seq.unwrap_or(0),
            previous_seq: 0,
        })
    })
}

pub fn latest(channel: Channel) -> Result<Release> {
    let missing = || Error::Net(channel.missing().into());
    let r = cache::get_json(&channel.url())?.ok_or_else(missing)?;
    if manifest::TRUSTED_KEYS.is_empty() {
        return Err(Error::Net("This version of the flasher has no release key yet".into()));
    }
    let url = url_of(&assets(&r), "ota.txt").ok_or_else(|| Error::Net("Release is missing ota.txt".into()))?;
    let mut response = cache::agent().get(&url).call().map_err(|e| Error::Net(format!("Could not download ota.txt: {e}")))?;
    let mut bytes = Vec::new();
    response.body_mut().with_config().limit(1024).reader().read_to_end(&mut bytes)
        .map_err(|e| Error::Net(format!("Could not read ota.txt: {e}")))?;
    if bytes.len() > 1024 { return Err(Error::Net("Invalid ota.txt: too large".into())); }
    let (_, m) = verified_asset(&bytes, &assets(&r))?;
    let mut rel = pick(&r, &m, channel).ok_or_else(|| Error::Net("Invalid ota.txt image asset".into()))?;
    rel.previous_seq = remember(channel, rel.seq)?;
    Ok(rel)
}

fn history_dir(channel: Channel) -> Result<PathBuf> {
    Ok(cache::data_dir()?.join("release-sequences").join(channel.name()))
}

pub fn highest(channel: Channel) -> Result<u64> {
    let dir = history_dir(channel)?;
    fs::create_dir_all(&dir)?;
    let mut highest = 0;
    for entry in fs::read_dir(&dir)? {
        let entry = entry?;
        let name = entry.file_name();
        let value = name.to_str().and_then(|s| s.parse::<u64>().ok())
            .ok_or_else(|| Error::Net("Invalid release sequence history".into()))?;
        highest = highest.max(value);
    }
    Ok(highest)
}

fn remember(channel: Channel, seq: u64) -> Result<u64> {
    let highest = highest(channel)?;
    let dir = history_dir(channel)?;
    let file = fs::OpenOptions::new().write(true).create_new(true).open(dir.join(seq.to_string()));
    match file {
        Ok(f) => f.sync_all()?,
        Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {},
        Err(e) => return Err(e.into()),
    }
    Ok(highest)
}

pub fn check_image(r: &Release, image: &crate::image::Image) -> Result<()> {
    if image.seq != Some(r.seq) {
        return Err(Error::Image("image release sequence does not match signed manifest".into()));
    }
    Ok(())
}

/// Downloads the image into the channel's cache folder and removes other discfw images there.
pub fn download(r: &Release, rep: &Reporter) -> Result<PathBuf> {
    let dir = cache::dir().join(r.channel.name());
    let path = cache::fetch(&dir, &r.url, &r.asset, &r.sha256, rep)?;
    if fs::metadata(&path)?.len() != r.size || cache::file_sha256(&path)? != r.sha256 {
        return Err(Error::Net(format!("{}: image size or SHA-256 does not match ota.txt", r.asset)));
    }
    prune(&dir, &r.asset);
    prune(&cache::dir(), "");
    Ok(path)
}

fn prune(dir: &Path, keep: &str) {
    for e in fs::read_dir(dir).into_iter().flatten().flatten() {
        let name = e.file_name().to_string_lossy().into_owned();
        if name != keep && name.starts_with("discfw-") && name.ends_with(".squashfs") {
            let _ = fs::remove_file(e.path());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const SHA: &str = "4f1c0d9e2b7a6c5d4e3f2a1b0c9d8e7f6a5b4c3d2e1f0a9b8c7d6e5f4a3b2c1d";

    fn manifest(name: &str, size: u32) -> manifest::Manifest {
        manifest::Manifest { name: name.into(), sha256: SHA.into(), size, built: "2026-12-03T18:00:00Z".into(), commit: "abc1234".into(), version: String::new(), seq: None, keyid: None, sig: None }
    }

    fn nightly() -> Value {
        serde_json::json!({
            "tag_name": "nightly",
            "prerelease": true,
            "published_at": "2026-12-03T18:00:00Z",
            "assets": [
                {"name": "discfw-flasher-linux-x86_64.tar.gz", "browser_download_url": "https://x/f.tar.gz", "size": 1},
                {"name": "discfw-20261202-0000000.squashfs", "browser_download_url": "https://x/old.squashfs", "size": 2},
                {"name": "discfw-20261203-abc1234.squashfs", "browser_download_url": "https://x/new.squashfs", "size": 23000000},
                {"name": "sha256sums.txt", "browser_download_url": "https://x/sha256sums.txt", "size": 3}
            ]
        })
    }

    #[test]
    fn picks_the_listed_image() {
        let r = pick(&nightly(), &manifest("discfw-20261203-abc1234.squashfs", 23000000), Channel::Nightly).unwrap();
        assert_eq!(r.tag, "nightly");
        assert_eq!(r.name, "nightly");
        assert_eq!(r.channel, Channel::Nightly);
        assert_eq!(r.published, "2026-12-03");
        assert_eq!(r.asset, "discfw-20261203-abc1234.squashfs");
        assert_eq!(r.url, "https://x/new.squashfs");
        assert_eq!(r.size, 23000000);
        assert_eq!(r.sha256, SHA);
    }

    #[test]
    fn no_release_key_refuses_manifest() {
        assert!(verified_asset(b"", &assets(&nightly())).is_err());
    }

    #[test]
    fn no_image_without_matching_name() {
        assert!(pick(&nightly(), &manifest("discfw-missing.squashfs", 4), Channel::Nightly).is_none());
    }

    #[test]
    fn stable_release() {
        let rel = serde_json::json!({
            "tag_name": "1.0.0",
            "name": "discfw 1.0.0",
            "published_at": "2026-12-10T12:00:00Z",
            "assets": [{"name": "discfw-1.0.0.squashfs", "browser_download_url": "https://x/1.0.0.squashfs", "size": 4}]
        });
        let r = pick(&rel, &manifest("discfw-1.0.0.squashfs", 4), Channel::Stable).unwrap();
        assert_eq!((r.name.as_str(), r.tag.as_str(), r.asset.as_str()), ("discfw 1.0.0", "1.0.0", "discfw-1.0.0.squashfs"));
        assert!(Channel::Stable.url().ends_with("/releases/latest"));
        assert!(Channel::Nightly.url().ends_with("/releases/tags/nightly"));
    }

    #[test]
    fn prunes_other_images_only() {
        let dir = std::env::temp_dir().join(format!("discfw-prune-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        for f in ["discfw-1.0.0.squashfs", "discfw-0.9.0.squashfs", "discfw-flasher.zip", "stock.bin"] {
            fs::write(dir.join(f), b"x").unwrap();
        }
        prune(&dir, "discfw-1.0.0.squashfs");
        let mut left: Vec<_> = fs::read_dir(&dir).unwrap().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
        left.sort();
        fs::remove_dir_all(&dir).unwrap();
        assert_eq!(left, ["discfw-1.0.0.squashfs", "discfw-flasher.zip", "stock.bin"]);
    }

    #[test]
    fn finds_newer_studio_release_and_skips_others() {
        let releases = serde_json::json!([
            {"tag_name": "v1.2.0", "draft": false, "prerelease": false, "html_url": "https://x/fw-1.2.0"},
            {"tag_name": "studio-v1.3.0", "draft": true, "prerelease": false, "html_url": "https://x/studio-1.3.0"},
            {"tag_name": "studio-v1.4.0", "draft": false, "prerelease": true, "html_url": "https://x/studio-1.4.0"},
            {"tag_name": "studio-v1.2.0", "draft": false, "prerelease": false, "html_url": "https://x/studio-1.2.0"}
        ]);
        let upd = pick_studio_update(releases.as_array().unwrap(), "1.1.0").unwrap();
        assert_eq!(upd, StudioUpdate {
            version: "1.2.0".into(),
            url: "https://x/studio-1.2.0".into(),
            is_newer: true,
        });
    }

    #[test]
    fn studio_update_equal_version_is_not_newer() {
        let releases = serde_json::json!([
            {"tag_name": "studio-v1.1.0", "draft": false, "prerelease": false, "html_url": "https://x/studio-1.1.0"}
        ]);
        let upd = pick_studio_update(releases.as_array().unwrap(), "1.1.0").unwrap();
        assert!(!upd.is_newer);
        assert_eq!(upd.version, "1.1.0");
    }

    #[test]
    fn studio_update_older_version_is_not_newer() {
        let releases = serde_json::json!([
            {"tag_name": "studio-v1.0.0", "draft": false, "prerelease": false, "html_url": "https://x/studio-1.0.0"}
        ]);
        let upd = pick_studio_update(releases.as_array().unwrap(), "1.1.0").unwrap();
        assert!(!upd.is_newer);
        assert_eq!(upd.version, "1.0.0");
    }

    #[test]
    fn studio_update_skips_invalid_tags() {
        let releases = serde_json::json!([
            {"tag_name": "studio-v1.2", "draft": false, "prerelease": false, "html_url": "https://x/a"},
            {"tag_name": "studio-v1.2.3.4", "draft": false, "prerelease": false, "html_url": "https://x/b"},
            {"tag_name": "studio-vfoo", "draft": false, "prerelease": false, "html_url": "https://x/c"},
            {"tag_name": "studio-v1.2.0-beta.1", "draft": false, "prerelease": false, "html_url": "https://x/d"},
            {"tag_name": "v2.0.0", "draft": false, "prerelease": false, "html_url": "https://x/e"}
        ]);
        assert!(pick_studio_update(releases.as_array().unwrap(), "1.1.0").is_none());
    }
}
