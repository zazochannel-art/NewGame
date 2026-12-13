//! Saved progress: how many missions are unlocked and the best stars for each, in `progress.cfg` next to
//! the executable (plain text, like `settings.cfg`).

use std::path::PathBuf;

use bevy::prelude::*;

use super::QUESTS;

/// Par times in seconds for the time star, per mission.
pub const PAR: [f32; 4] = [300.0, 180.0, 240.0, 200.0];

#[derive(Resource, Clone, Debug, PartialEq)]
pub struct Progress {
    /// Missions 0..unlocked can be played.
    pub unlocked: usize,
    pub stars: [u32; QUESTS.len()],
}

impl Default for Progress {
    fn default() -> Self {
        Self { unlocked: 1, stars: [0; QUESTS.len()] }
    }
}

/// 1 for finishing, +1 if the owner never chased Milo, +1 within par time.
pub fn stars(chases: u32, secs: f32, par: f32) -> u32 {
    1 + (chases == 0) as u32 + (secs <= par) as u32
}

pub fn star_text(n: u32) -> String {
    (0..3).map(|i| if i < n { "*" } else { "-" }).collect::<Vec<_>>().join(" ")
}

impl Progress {
    /// Record a finished mission: keep the best stars, unlock the next one. Returns true for a new record.
    pub fn record(&mut self, mission: usize, stars: u32) -> bool {
        let best = stars > self.stars[mission];
        self.stars[mission] = self.stars[mission].max(stars.min(3));
        self.unlocked = self.unlocked.max((mission + 2).min(QUESTS.len()));
        best
    }

    pub fn total(&self) -> u32 {
        self.stars.iter().sum()
    }

    pub fn parse(text: &str) -> Self {
        let mut p = Progress::default();
        for line in text.lines() {
            let Some((k, v)) = line.split_once('=') else { continue };
            let (k, v) = (k.trim(), v.trim());
            if k == "unlocked" {
                p.unlocked = v.parse().unwrap_or(1).clamp(1, QUESTS.len());
            } else if let Some(i) = k.strip_prefix("stars").and_then(|i| i.trim().parse::<usize>().ok())
                && i < QUESTS.len()
            {
                p.stars[i] = v.parse::<u32>().unwrap_or(0).min(3);
            }
        }
        p
    }

    pub fn to_text(&self) -> String {
        let mut s = format!("# MOUSE: Life in the House progress\nunlocked = {}\n", self.unlocked);
        for (i, n) in self.stars.iter().enumerate() {
            s += &format!("stars{i} = {n}\n");
        }
        s
    }
}

fn path() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.join("progress.cfg")))
        .unwrap_or_else(|| PathBuf::from("progress.cfg"))
}

pub fn load() -> Progress {
    std::fs::read_to_string(path()).map(|t| Progress::parse(&t)).unwrap_or_default()
}

pub fn save(p: &Progress) {
    if let Err(e) = std::fs::write(path(), p.to_text()) {
        warn!("could not save progress: {e}");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn record_unlocks_and_keeps_best() {
        let mut p = Progress::default();
        assert!(p.record(0, 2));
        assert_eq!((p.unlocked, p.stars[0]), (2, 2));
        assert!(!p.record(0, 1), "a worse run doesn't overwrite");
        assert_eq!(p.stars[0], 2);
        p.record(3, 3);
        assert_eq!(p.unlocked, QUESTS.len(), "never past the last mission");
        assert_eq!(p.total(), 5);
    }

    #[test]
    fn save_text_round_trip_and_bad_input() {
        let mut p = Progress::default();
        p.record(0, 3);
        p.record(1, 1);
        assert_eq!(Progress::parse(&p.to_text()), p);
        let bad = Progress::parse("unlocked = 99\nstars0 = 7\nstars9 = 2\nstars1 = x\njunk");
        assert_eq!(bad.unlocked, QUESTS.len());
        assert_eq!(bad.stars, [3, 0, 0, 0]);
        assert_eq!(Progress::parse("").unlocked, 1);
    }

    #[test]
    fn star_rules() {
        assert_eq!(stars(0, 100.0, 180.0), 3);
        assert_eq!(stars(2, 100.0, 180.0), 2);
        assert_eq!(stars(1, 500.0, 180.0), 1);
        assert_eq!(star_text(2), "* * -");
    }
}
