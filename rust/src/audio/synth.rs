//! A tiny synthesiser: every sound in the game is generated here at start-up (no sound files), as mono
//! 16-bit WAV in memory. Noise bursts, decaying tones, sweeps, a crude voice (buzz through two resonant
//! filters) and two short music loops.

pub const RATE: u32 = 22_050;

/// Deterministic noise (xorshift), so the sounds are the same every run.
struct Noise(u32);

impl Noise {
    fn next(&mut self) -> f32 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 17;
        self.0 ^= self.0 << 5;
        (self.0 as f32 / u32::MAX as f32) * 2.0 - 1.0
    }
}

fn len(secs: f32) -> usize {
    (secs * RATE as f32) as usize
}

fn t(i: usize) -> f32 {
    i as f32 / RATE as f32
}

/// Attack-then-exponential-decay envelope.
fn env(time: f32, attack: f32, decay: f32) -> f32 {
    if time < attack { time / attack } else { (-(time - attack) / decay).exp() }
}

/// One-pole low-pass, in place.
fn lowpass(s: &mut [f32], cutoff: f32) {
    let a = 1.0 - (-std::f32::consts::TAU * cutoff / RATE as f32).exp();
    let mut y = 0.0;
    for x in s.iter_mut() {
        y += a * (*x - y);
        *x = y;
    }
}

/// Two-pole resonant band-pass (a formant), returns a new buffer.
fn bandpass(s: &[f32], freq: f32, q: f32) -> Vec<f32> {
    let w = std::f32::consts::TAU * freq / RATE as f32;
    let alpha = w.sin() / (2.0 * q);
    let (b0, b2, a0, a1, a2) = (alpha, -alpha, 1.0 + alpha, -2.0 * w.cos(), 1.0 - alpha);
    let (mut x1, mut x2, mut y1, mut y2) = (0.0, 0.0, 0.0, 0.0);
    s.iter()
        .map(|&x| {
            let y = (b0 * x + b2 * x2 - a1 * y1 - a2 * y2) / a0;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            y
        })
        .collect()
}

fn normalize(mut s: Vec<f32>, peak: f32) -> Vec<f32> {
    let m = s.iter().fold(0.0f32, |m, x| m.max(x.abs()));
    if m > 0.0 {
        for x in &mut s {
            *x *= peak / m;
        }
    }
    s
}

/// A plucked/mallet note: a few decaying harmonics.
fn pluck(out: &mut [f32], start: f32, freq: f32, amp: f32, decay: f32) {
    let s = len(start);
    for (i, o) in out.iter_mut().enumerate().skip(s) {
        let tt = t(i - s);
        let e = env(tt, 0.004, decay);
        if e < 1e-4 && tt > 0.01 {
            break;
        }
        let w = std::f32::consts::TAU * freq * tt;
        *o += amp * e * (w.sin() + 0.35 * (2.0 * w).sin() * (-tt * 6.0).exp() + 0.12 * (3.0 * w).sin() * (-tt * 10.0).exp());
    }
}

/// Mouse footstep: a tiny soft tick.
pub fn patter() -> Vec<f32> {
    let mut n = Noise(7);
    let mut s: Vec<f32> = (0..len(0.03)).map(|i| n.next() * env(t(i), 0.001, 0.006)).collect();
    lowpass(&mut s, 3500.0);
    normalize(s, 0.5)
}

/// Owner footstep: a low thud with a little scuff of the slipper.
pub fn thump() -> Vec<f32> {
    let mut n = Noise(11);
    let mut s: Vec<f32> = (0..len(0.18))
        .map(|i| {
            let tt = t(i);
            let f = 55.0 + 40.0 * (-tt * 30.0).exp();
            (std::f32::consts::TAU * f * tt).sin() * env(tt, 0.003, 0.05) + n.next() * 0.25 * env(tt, 0.001, 0.02)
        })
        .collect();
    lowpass(&mut s, 900.0);
    normalize(s, 0.9)
}

/// Milo landing from a jump.
pub fn land() -> Vec<f32> {
    let mut n = Noise(13);
    let mut s: Vec<f32> = (0..len(0.08)).map(|i| n.next() * env(t(i), 0.001, 0.015)).collect();
    lowpass(&mut s, 900.0);
    normalize(s, 0.7)
}

/// Broom swing: a band of noise sweeping up then down.
pub fn swoosh() -> Vec<f32> {
    let mut n = Noise(17);
    let total = 0.32;
    let raw: Vec<f32> = (0..len(total)).map(|_| n.next()).collect();
    let mut s = bandpass(&raw, 900.0, 0.7);
    for (i, x) in s.iter_mut().enumerate() {
        let p = t(i) / total;
        *x *= (p * std::f32::consts::PI).sin().powi(2);
    }
    normalize(s, 0.7)
}

/// Mousetrap: a sharp crack and a ringing spring.
pub fn snap() -> Vec<f32> {
    let mut n = Noise(19);
    let s: Vec<f32> = (0..len(0.5))
        .map(|i| {
            let tt = t(i);
            n.next() * env(tt, 0.0005, 0.008) + 0.4 * (std::f32::consts::TAU * 1250.0 * tt).sin() * env(tt, 0.001, 0.12)
                + 0.2 * (std::f32::consts::TAU * 1975.0 * tt).sin() * env(tt, 0.001, 0.08)
        })
        .collect();
    normalize(s, 0.95)
}

/// Picked something up: two quick rising notes.
pub fn pickup() -> Vec<f32> {
    let mut s = vec![0.0; len(0.3)];
    pluck(&mut s, 0.0, 880.0, 0.6, 0.06);
    pluck(&mut s, 0.07, 1318.5, 0.6, 0.1);
    normalize(s, 0.6)
}

/// Eating: three little crunches.
pub fn munch() -> Vec<f32> {
    let mut n = Noise(23);
    let mut s = vec![0.0; len(0.42)];
    for k in 0..3 {
        let start = len(0.13 * k as f32);
        for i in start..(start + len(0.07)).min(s.len()) {
            s[i] += n.next() * env(t(i - start), 0.002, 0.018);
        }
    }
    let mut s = bandpass(&s, 2200.0, 1.2);
    lowpass(&mut s, 6000.0);
    normalize(s, 0.6)
}

/// Milo caught: a startled squeak.
pub fn squeak() -> Vec<f32> {
    let total = 0.22;
    let mut phase = 0.0;
    let s: Vec<f32> = (0..len(total))
        .map(|i| {
            let p = t(i) / total;
            let f = 2600.0 + 1400.0 * (p * std::f32::consts::PI).sin();
            phase += std::f32::consts::TAU * f / RATE as f32;
            phase.sin() * (p * std::f32::consts::PI).sin()
        })
        .collect();
    normalize(s, 0.5)
}

/// A crude voiced syllable: a buzz at a gliding pitch through two vowel formants.
fn voice(total: f32, pitch: impl Fn(f32) -> f32, formants: (f32, f32), amp: impl Fn(f32) -> f32, seed: u32) -> Vec<f32> {
    let mut n = Noise(seed);
    let mut phase = 0.0f32;
    let buzz: Vec<f32> = (0..len(total))
        .map(|i| {
            let p = t(i) / total;
            phase = (phase + pitch(p) / RATE as f32).fract();
            (2.0 * phase - 1.0 + n.next() * 0.08) * amp(p)
        })
        .collect();
    let a = bandpass(&buzz, formants.0, 5.0);
    let b = bandpass(&buzz, formants.1, 7.0);
    normalize(a.iter().zip(&b).map(|(x, y)| x + 0.6 * y).collect(), 0.8)
}

/// The owner noticed something: "Hm?" with a rising pitch.
pub fn hmm() -> Vec<f32> {
    voice(0.45, |p| 105.0 + 45.0 * p * p, (300.0, 900.0), |p| (p * 8.0).min(1.0) * (1.0 - p).powf(0.6), 29)
}

/// The owner saw Milo: "Hey!" falling and loud.
pub fn hey() -> Vec<f32> {
    voice(0.38, |p| 175.0 - 60.0 * p, (650.0, 1750.0), |p| (p * 14.0).min(1.0) * (1.0 - p).powf(0.4), 31)
}

/// Mission done: a little arpeggio.
pub fn success() -> Vec<f32> {
    let mut s = vec![0.0; len(1.3)];
    for (k, f) in [523.25, 659.25, 783.99, 1046.5].iter().enumerate() {
        pluck(&mut s, k as f32 * 0.11, *f, 0.5, 0.35);
    }
    normalize(s, 0.6)
}

/// Brushing against cloth while climbing.
pub fn rustle() -> Vec<f32> {
    let mut n = Noise(37);
    let total = 0.16;
    let raw: Vec<f32> = (0..len(total)).map(|i| n.next() * (t(i) / total * std::f32::consts::PI).sin()).collect();
    normalize(bandpass(&raw, 3000.0, 0.8), 0.4)
}

/// Fridge hum and a ticking clock, 2 s, loops seamlessly (whole cycles of 50 Hz).
pub fn ambience() -> Vec<f32> {
    let mut n = Noise(41);
    let total = 2.0;
    let mut s: Vec<f32> = (0..len(total))
        .map(|i| {
            let tt = t(i);
            let hum = 0.25 * (std::f32::consts::TAU * 50.0 * tt).sin() + 0.12 * (std::f32::consts::TAU * 100.0 * tt).sin();
            let tick = (0..2).map(|k| {
                let d = tt - k as f32;
                if d >= 0.0 { n.next() * env(d, 0.0005, 0.004) * if k == 0 { 0.6 } else { 0.45 } } else { 0.0 }
            });
            hum + tick.sum::<f32>()
        })
        .collect();
    lowpass(&mut s, 5000.0);
    normalize(s, 0.5)
}

/// Calm, sneaky music: plucked notes walking a minor pentatonic over a soft bass, 9.6 s loop.
pub fn music_calm() -> Vec<f32> {
    let beat = 0.3;
    let mut s = vec![0.0; len(beat * 32.0)];
    // A minor pentatonic, in steps (0 = rest).
    let tune = [1, 0, 3, 0, 2, 0, 4, 3, 0, 2, 0, 1, 0, 0, 5, 4, 1, 0, 3, 0, 2, 4, 0, 5, 6, 0, 5, 3, 0, 2, 0, 0];
    let notes = [0.0, 440.0, 523.25, 587.33, 659.25, 783.99, 880.0];
    for (k, &n) in tune.iter().enumerate() {
        if n > 0 {
            pluck(&mut s, k as f32 * beat, notes[n], 0.3, 0.18);
        }
    }
    for (k, f) in [110.0, 110.0, 98.0, 130.81].iter().enumerate() {
        for b in 0..2 {
            pluck(&mut s, (k * 8 + b * 4) as f32 * beat, *f, 0.35, 0.5);
        }
    }
    normalize(s, 0.5)
}

/// Chase music: driving bass eighths and hi-hats at 150 bpm, 3.2 s loop.
pub fn music_chase() -> Vec<f32> {
    let eighth = 0.2;
    let mut s = vec![0.0; len(eighth * 16.0)];
    let bass = [110.0, 110.0, 220.0, 110.0, 130.81, 110.0, 220.0, 123.47];
    for k in 0..16 {
        pluck(&mut s, k as f32 * eighth, bass[k % 8], 0.5, 0.09);
    }
    let mut n = Noise(43);
    for k in 0..16 {
        let start = len(k as f32 * eighth + eighth * 0.5);
        for (i, x) in s.iter_mut().enumerate().skip(start).take(len(0.04)) {
            *x += n.next() * 0.25 * env(t(i - start), 0.001, 0.01);
        }
    }
    for k in [0, 4, 8, 12] {
        pluck(&mut s, k as f32 * eighth, 880.0, 0.12, 0.05);
    }
    normalize(s, 0.55)
}

/// Mono 16-bit PCM WAV file bytes.
pub fn wav(samples: &[f32]) -> Vec<u8> {
    let data_len = (samples.len() * 2) as u32;
    let mut out = Vec::with_capacity(44 + data_len as usize);
    out.extend_from_slice(b"RIFF");
    out.extend_from_slice(&(36 + data_len).to_le_bytes());
    out.extend_from_slice(b"WAVEfmt ");
    out.extend_from_slice(&16u32.to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes()); // PCM
    out.extend_from_slice(&1u16.to_le_bytes()); // mono
    out.extend_from_slice(&RATE.to_le_bytes());
    out.extend_from_slice(&(RATE * 2).to_le_bytes());
    out.extend_from_slice(&2u16.to_le_bytes());
    out.extend_from_slice(&16u16.to_le_bytes());
    out.extend_from_slice(b"data");
    out.extend_from_slice(&data_len.to_le_bytes());
    for s in samples {
        out.extend_from_slice(&((s.clamp(-1.0, 1.0) * 32767.0) as i16).to_le_bytes());
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_sound_is_sane() {
        let all: [(&str, fn() -> Vec<f32>); 15] = [
            ("patter", patter),
            ("thump", thump),
            ("land", land),
            ("swoosh", swoosh),
            ("snap", snap),
            ("pickup", pickup),
            ("munch", munch),
            ("squeak", squeak),
            ("hmm", hmm),
            ("hey", hey),
            ("success", success),
            ("rustle", rustle),
            ("ambience", ambience),
            ("calm", music_calm),
            ("chase", music_chase),
        ];
        for (name, f) in all {
            let s = f();
            assert!(!s.is_empty() && s.len() < len(12.0), "{name}: length {}", s.len());
            assert!(s.iter().all(|x| x.is_finite() && x.abs() <= 1.0), "{name}: bad samples");
            let peak = s.iter().fold(0.0f32, |m, x| m.max(x.abs()));
            assert!(peak > 0.3, "{name}: silent ({peak})");
        }
    }

    /// `LI_SOUND_DIR=out cargo test dump_sounds -- --ignored` writes every sound as a .wav file to listen to.
    #[test]
    #[ignore]
    fn dump_sounds() {
        let dir = std::env::var("LI_SOUND_DIR").unwrap_or_else(|_| "sounds".into());
        std::fs::create_dir_all(&dir).unwrap();
        let all: [(&str, fn() -> Vec<f32>); 15] = [
            ("patter", patter), ("thump", thump), ("land", land), ("swoosh", swoosh), ("snap", snap),
            ("pickup", pickup), ("munch", munch), ("squeak", squeak), ("hmm", hmm), ("hey", hey),
            ("success", success), ("rustle", rustle), ("ambience", ambience), ("music_calm", music_calm), ("music_chase", music_chase),
        ];
        for (name, f) in all {
            std::fs::write(format!("{dir}/{name}.wav"), wav(&f())).unwrap();
        }
    }

    #[test]
    fn loops_are_whole_beats_and_wav_header_is_right() {
        assert_eq!(music_calm().len(), len(9.6));
        assert_eq!(music_chase().len(), len(3.2));
        let w = wav(&[0.0, 1.0, -1.0]);
        assert_eq!(&w[0..4], b"RIFF");
        assert_eq!(&w[8..12], b"WAVE");
        assert_eq!(w.len(), 44 + 6);
        assert_eq!(i16::from_le_bytes([w[46], w[47]]), 32767);
        assert_eq!(u32::from_le_bytes([w[24], w[25], w[26], w[27]]), RATE);
    }
}
