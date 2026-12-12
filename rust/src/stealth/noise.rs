//! Noise: everything loud Milo does becomes a `NoiseEvent` with a radius in metres. Footsteps are a
//! continuous trickle (sprinting is loud, running a little, walking barely, crouching silent); landings
//! and dropped things are one-off bangs. Walls muffle sound: each wall in between halves the radius.

use bevy::prelude::*;

use crate::player::Milo;
use crate::world::house::Level;

/// Footstep noise radius at `Milo::noise` = 1 (a sprint).
pub const SPRINT_RADIUS: f32 = 4.5;

#[derive(Message, Clone, Copy, Debug)]
pub struct NoiseEvent {
    pub pos: Vec3,
    pub radius: f32,
    /// A single bang (landing, dropping something) rather than continuous footsteps.
    pub impulse: bool,
}

/// How strongly a listener hears a noise: 0 = not at all, 1 = right next to it.
pub fn loudness_at(level: &Level, noise: &NoiseEvent, ear: Vec3) -> f32 {
    let walls = level.walls_crossed(noise.pos + Vec3::Y * 0.1, ear);
    let radius = noise.radius * 0.5f32.powi(walls as i32);
    let d = noise.pos.distance(ear);
    if d >= radius { 0.0 } else { 1.0 - d / radius }
}

/// Footsteps and landings from Milo's movement state.
pub fn milo_noise(mut noise: MessageWriter<NoiseEvent>, milo: Single<(&Milo, &Transform)>, mut was_landing: Local<f32>) {
    let (m, tf) = *milo;
    if m.hidden.is_some() {
        return;
    }
    // A fresh landing shows as `landing` jumping up.
    if m.landing > *was_landing + 0.2 {
        noise.write(NoiseEvent { pos: tf.translation, radius: 1.5 + m.landing * 3.0, impulse: true });
    }
    *was_landing = m.landing;
    let steps = if m.grounded { m.noise.min(if m.sprinting { 1.0 } else { 0.4 }) } else { 0.0 };
    if steps > 0.01 {
        noise.write(NoiseEvent { pos: tf.translation, radius: steps * SPRINT_RADIUS, impulse: false });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn walls_muffle_sound() {
        let level = Level::build();
        let n = NoiseEvent { pos: Vec3::new(2.0, 0.0, -1.0), radius: 4.0, impulse: false };
        // Same room, 2 m away: heard at half strength.
        let near = loudness_at(&level, &n, Vec3::new(4.0, 0.0, -1.0));
        assert!((near - 0.5).abs() < 0.01, "{near}");
        // Through the kitchen wall, 2.5 m away: radius halves to 2 m, so not heard.
        assert_eq!(loudness_at(&level, &n, Vec3::new(-0.5, 0.0, -1.0)), 0.0);
        assert!(level.walls_crossed(Vec3::new(2.0, 0.1, -1.0), Vec3::new(-0.5, 0.1, -1.0)) == 1);
    }
}
