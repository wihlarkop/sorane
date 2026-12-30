//! Smoothed ETA calculation and progress formatting for long-running device operations.

use std::time::{Duration, Instant};

const MIN_PROGRESS: f64 = 0.05;
const MAX_PROGRESS: f64 = 0.99;
const MIN_ELAPSED_SECS: f64 = 1.0;
const MAX_ETA_SECS: f64 = 86_400.0;
const SMOOTH_ALPHA: f64 = 0.30;

/// Tracks stage progress rate and produces a smoothed remaining-time estimate.
#[derive(Debug, Clone)]
pub struct EtaTracker {
    stage_started: Instant,
    smoothed_rate: Option<f64>,
    last_frac: f64,
    last_sample_at: Option<Instant>,
}

impl Default for EtaTracker {
    fn default() -> Self {
        Self::new()
    }
}

impl EtaTracker {
    pub fn new() -> Self {
        Self::with_start(Instant::now())
    }

    pub fn with_start(now: Instant) -> Self {
        Self {
            stage_started: now,
            smoothed_rate: None,
            last_frac: 0.0,
            last_sample_at: None,
        }
    }

    pub fn reset(&mut self) {
        self.reset_at(Instant::now());
    }

    pub fn reset_at(&mut self, now: Instant) {
        self.stage_started = now;
        self.smoothed_rate = None;
        self.last_frac = 0.0;
        self.last_sample_at = None;
    }

    pub fn update(&mut self, done: u64, total: u64) -> Option<Duration> {
        self.update_at(done, total, Instant::now())
    }

    pub fn update_at(&mut self, done: u64, total: u64, now: Instant) -> Option<Duration> {
        if total == 0 {
            return None;
        }
        let frac = (done as f64 / total as f64).clamp(0.0, 1.0);
        if !(frac > MIN_PROGRESS && frac < MAX_PROGRESS) {
            return None;
        }
        let elapsed = now.saturating_duration_since(self.stage_started).as_secs_f64();
        if elapsed < MIN_ELAPSED_SECS {
            return None;
        }
        let inst_rate = frac / elapsed;
        if inst_rate <= 1e-9 {
            return None;
        }
        match self.smoothed_rate {
            None => {
                self.smoothed_rate = Some(inst_rate);
                self.last_frac = frac;
                self.last_sample_at = Some(now);
            }
            Some(prev) => {
                let dt = self
                    .last_sample_at
                    .map(|t| now.saturating_duration_since(t).as_secs_f64())
                    .unwrap_or(0.0);
                if frac > self.last_frac + 1e-4 || dt >= 0.5 {
                    let next = prev * (1.0 - SMOOTH_ALPHA) + inst_rate * SMOOTH_ALPHA;
                    self.smoothed_rate = Some(next);
                    self.last_frac = frac;
                    self.last_sample_at = Some(now);
                }
            }
        }
        let rate = self.smoothed_rate?;
        if rate <= 1e-9 {
            return None;
        }
        let rem = ((1.0 - frac) / rate).round().max(1.0);
        if !rem.is_finite() || rem > MAX_ETA_SECS {
            return None;
        }
        Some(Duration::from_secs(rem as u64))
    }
}

pub fn format_remaining(d: Duration) -> String {
    let s = d.as_secs();
    format!("~{}:{:02} left", s / 60, s % 60)
}

pub fn format_progress_line(
    progress: Option<(u64, u64)>,
    total_elapsed: Duration,
    eta: Option<Duration>,
) -> String {
    let pct = match progress {
        Some((d, t)) if t > 0 => format!("{}%  ·  ", d * 100 / t),
        _ => String::new(),
    };
    let secs = total_elapsed.as_secs();
    let eta_part = match eta {
        Some(rem) => format!("  ·  {}", format_remaining(rem)),
        None => String::new(),
    };
    format!("{pct}{}:{:02} elapsed{eta_part}", secs / 60, secs % 60)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn suppresses_eta_outside_bounds() {
        let t0 = Instant::now();
        let mut tracker = EtaTracker::with_start(t0);
        let t = t0 + Duration::from_secs(42);
        assert_eq!(tracker.update_at(0, 100, t), None);
        assert_eq!(tracker.update_at(5, 100, t), None);
        assert_eq!(tracker.update_at(99, 100, t), None);
        assert_eq!(tracker.update_at(100, 100, t), None);
        assert_eq!(tracker.update_at(50, 0, t), None);
    }

    #[test]
    fn suppresses_eta_before_one_second() {
        let t0 = Instant::now();
        let mut tracker = EtaTracker::with_start(t0);
        assert_eq!(
            tracker.update_at(20, 100, t0 + Duration::from_millis(500)),
            None
        );
    }

    #[test]
    fn computes_realistic_eta_and_formats_line() {
        let t0 = Instant::now();
        let mut tracker = EtaTracker::with_start(t0);
        let eta = tracker.update_at(64, 100, t0 + Duration::from_secs(42)).unwrap();
        assert_eq!(eta, Duration::from_secs(24));
        assert_eq!(format_remaining(eta), "~0:24 left");
        assert_eq!(
            format_progress_line(Some((64, 100)), Duration::from_secs(42), Some(eta)),
            "64%  ·  0:42 elapsed  ·  ~0:24 left"
        );
        assert_eq!(
            format_progress_line(Some((64, 100)), Duration::from_secs(42), None),
            "64%  ·  0:42 elapsed"
        );
        assert_eq!(
            format_progress_line(None, Duration::from_secs(5), None),
            "0:05 elapsed"
        );
    }

    #[test]
    fn smooths_rate_changes_and_resets_cleanly() {
        let t0 = Instant::now();
        let mut tracker = EtaTracker::with_start(t0);
        let e1 = tracker.update_at(20, 100, t0 + Duration::from_secs(10)).unwrap();
        assert_eq!(e1, Duration::from_secs(40));

        // Sudden burst shouldn't cause an unsmoothed jump.
        let e2 = tracker.update_at(50, 100, t0 + Duration::from_secs(15)).unwrap();
        assert!(e2.as_secs() > 15 && e2.as_secs() < 30, "got {e2:?}");

        tracker.reset_at(t0 + Duration::from_secs(20));
        assert_eq!(tracker.update_at(50, 100, t0 + Duration::from_secs(20)), None);
        let e3 = tracker.update_at(50, 100, t0 + Duration::from_secs(30)).unwrap();
        assert_eq!(e3, Duration::from_secs(10));
    }
}
