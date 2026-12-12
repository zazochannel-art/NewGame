//! Small deterministic value noise, so the valley looks the same on every machine and every run
//! (the UE version used its own seeded Perlin noise; the shapes here are similar, not identical).

use bevy::math::Vec2;

fn hash(ix: i32, iy: i32) -> f32 {
    let mut h = (ix as u32).wrapping_mul(0x8da6_b343) ^ (iy as u32).wrapping_mul(0xd816_3841);
    h = (h ^ (h >> 13)).wrapping_mul(0x5bd1_e995);
    h ^= h >> 15;
    (h & 0x00ff_ffff) as f32 / 0x0080_0000 as f32 - 1.0 // -1..1
}

fn smooth(t: f32) -> f32 {
    t * t * (3.0 - 2.0 * t)
}

/// Value noise in -1..1 with a period of one unit.
pub fn value(p: Vec2) -> f32 {
    let (x0, y0) = (p.x.floor(), p.y.floor());
    let (fx, fy) = (smooth(p.x - x0), smooth(p.y - y0));
    let (ix, iy) = (x0 as i32, y0 as i32);
    let a = hash(ix, iy);
    let b = hash(ix + 1, iy);
    let c = hash(ix, iy + 1);
    let d = hash(ix + 1, iy + 1);
    let top = a + (b - a) * fx;
    let bottom = c + (d - c) * fx;
    top + (bottom - top) * fy
}

/// Fractal sum of `octaves` layers, roughly -1..1 (same role as the UE generator's Fbm).
pub fn fbm(p: Vec2, octaves: u32) -> f32 {
    let (mut sum, mut amp, mut freq, mut norm) = (0.0, 1.0, 1.0, 0.0);
    for i in 0..octaves {
        // Rotate and offset each octave a little so the grid does not show.
        let q = Vec2::new(p.x * freq + i as f32 * 17.3, p.y * freq - i as f32 * 9.1);
        sum += value(q) * amp;
        norm += amp;
        amp *= 0.5;
        freq *= 2.03;
    }
    sum / norm
}

/// GLSL-style smoothstep.
pub fn smoothstep(edge0: f32, edge1: f32, x: f32) -> f32 {
    let t = ((x - edge0) / (edge1 - edge0)).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// A tiny seeded random stream (used for the daily grain market).
pub fn rand01(seed: i64) -> f32 {
    let mut x = seed as u64 ^ 0x9e37_79b9_7f4a_7c15;
    x = (x ^ (x >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
    x = (x ^ (x >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
    x ^= x >> 31;
    (x >> 40) as f32 / (1u64 << 24) as f32
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn noise_stays_in_range_and_is_deterministic() {
        for i in 0..500 {
            let p = Vec2::new(i as f32 * 0.37, i as f32 * -0.21);
            let v = fbm(p, 4);
            assert!((-1.0..=1.0).contains(&v));
            assert_eq!(v, fbm(p, 4));
        }
        assert!((0.0..1.0).contains(&rand01(42)));
    }
}
