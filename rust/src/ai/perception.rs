//! What the owner can sense. Sight: a cone in front (wide but weaker at the edges), limited range, blocked
//! by walls and furniture, scaled by how visible Milo is. Hearing: noise events, muffled by walls. The
//! owner never gets Milo's exact position from sound: only a guess near where the noise came from.

use bevy::prelude::*;

use crate::player::HEIGHT;
use crate::world::house::{Level, Room, room_at};

pub const EYE: f32 = 1.6;
pub const SIGHT_RANGE: f32 = 7.5;
/// Full attention within this angle of where he looks; up to `SIGHT_HALF_ANGLE` it counts half.
pub const FOCUS_HALF_ANGLE: f32 = 0.6;
pub const SIGHT_HALF_ANGLE: f32 = 1.05;
/// Right next to him he notices things all around (feels / hears them).
pub const CLOSE: f32 = 1.2;

/// How well the owner sees Milo at `mouse_pos` right now, 0 (not at all) to 1 (clearly, close, in front).
/// `visibility` comes from `stealth::detection::visibility`.
pub fn sight(level: &Level, owner_pos: Vec3, owner_yaw: f32, mouse_pos: Vec3, visibility: f32) -> f32 {
    if visibility <= 0.0 || room_at(mouse_pos.xz()) == Room::Outside {
        return 0.0;
    }
    let eye = owner_pos + Vec3::Y * EYE;
    let target = mouse_pos + Vec3::Y * HEIGHT * 0.6;
    let flat = (target - eye).xz();
    let dist = flat.length();
    if dist > SIGHT_RANGE {
        return 0.0;
    }
    let facing = Vec2::new(-owner_yaw.sin(), -owner_yaw.cos());
    let angle = facing.angle_to(flat.normalize_or_zero()).abs();
    let cone = if angle <= FOCUS_HALF_ANGLE {
        1.0
    } else if angle <= SIGHT_HALF_ANGLE {
        0.5
    } else if dist < CLOSE {
        0.4
    } else {
        return 0.0;
    };
    if level.solid_between(eye, target) {
        return 0.0;
    }
    let near = 0.35 + 0.65 * (1.0 - dist / SIGHT_RANGE);
    (visibility * cone * near).min(1.0)
}

/// A guess of where a heard noise came from: off by up to ~15% of the distance, the same for the same
/// place (so the owner walks to a plausible spot, not exactly onto Milo).
pub fn guess_from_sound(noise_pos: Vec2, ear: Vec2) -> Vec2 {
    let d = noise_pos.distance(ear);
    let h = ((noise_pos.x * 12.9898 + noise_pos.y * 78.233).sin() * 43758.547).fract();
    let a = h * std::f32::consts::TAU;
    noise_pos + Vec2::new(a.cos(), a.sin()) * d * 0.15
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sight_rules() {
        let level = Level::build();
        let owner = Vec3::new(4.0, 0.0, 2.0);
        // Facing -Z (yaw 0); a mouse 3 m ahead in the open is seen, better when closer.
        let far = sight(&level, owner, 0.0, Vec3::new(4.0, 0.0, -1.0), 1.0);
        let near = sight(&level, owner, 0.0, Vec3::new(4.0, 0.0, 0.5), 1.0);
        assert!(far > 0.3 && near > far);
        // At the edge of the view: weaker. Behind: nothing (unless very close).
        assert!(sight(&level, owner, 0.0, Vec3::new(6.0, 0.0, 0.5), 1.0) < near);
        assert_eq!(sight(&level, owner, 0.0, Vec3::new(4.0, 0.0, 5.0), 1.0), 0.0);
        assert!(sight(&level, owner, 0.0, Vec3::new(4.0, 0.0, 2.8), 1.0) > 0.0);
        // Hidden: nothing. Behind the sofa back, or through the kitchen wall: nothing.
        assert_eq!(sight(&level, owner, 0.0, Vec3::new(4.0, 0.0, -1.0), 0.0), 0.0);
        assert_eq!(sight(&level, Vec3::new(5.0, 0.0, -2.0), 0.0, Vec3::new(5.0, 0.0, -5.75), 1.0), 0.0);
        assert_eq!(sight(&level, Vec3::new(1.0, 0.0, -1.0), std::f32::consts::FRAC_PI_2, Vec3::new(-2.0, 0.0, -1.0), 1.0), 0.0);
    }

    #[test]
    fn sound_gives_only_a_rough_position() {
        let noise = Vec2::new(-4.0, -3.0);
        let g = guess_from_sound(noise, Vec2::new(0.0, -3.0));
        let err = g.distance(noise);
        assert!(err > 0.01 && err <= 0.6 + 1e-4, "{err}");
        assert_eq!(g, guess_from_sound(noise, Vec2::new(0.0, -3.0)));
    }
}
