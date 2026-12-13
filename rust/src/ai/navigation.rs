//! Getting around the house: rooms are joined by doorways, so the owner walks to the doorway first when
//! the goal is in another room. Furniture is avoided by sliding along it.

use bevy::prelude::*;

use crate::world::house::{Level, Room, doorway, move_body, room_at};

pub const RADIUS: f32 = 0.3;
pub const TALL: f32 = 1.8;

/// Head for `goal`, going through the doorway when it is in another room. Returns the next point.
pub fn route(from: Vec2, goal: Vec2) -> Vec2 {
    let (a, b) = (room_at(from), room_at(goal));
    if a == b || a == Room::Outside || b == Room::Outside {
        return goal;
    }
    match doorway(a, b) {
        Some((near, far)) => {
            // Once at (or past) the near side of the doorway, go on through it.
            if from.distance(near) < 0.35 || (from - near).dot(far - near) > 0.0 { far } else { near }
        }
        None => goal,
    }
}

/// Walk from `pos` toward `goal` at `speed` for `dt`. Returns the direction walked (for facing), if any.
pub fn walk(level: &Level, pos: &mut Vec3, goal: Vec2, speed: f32, dt: f32) -> Option<Vec2> {
    let here = pos.xz();
    let next = route(here, goal);
    let d = next - here;
    if d.length() < 0.05 {
        return None;
    }
    let dir = d.normalize();
    let len = (speed * dt).min(d.length());
    // Straight on if possible; otherwise steer around furniture, trying wider angles on both sides.
    for angle in [0.0f32, 0.5, -0.5, 1.0, -1.0, 1.5, -1.5] {
        let v = Vec2::from_angle(angle).rotate(dir);
        let mut p = *pos;
        move_body(level, &mut p, Vec3::new(v.x, 0.0, v.y) * len, RADIUS, TALL, 0.02);
        if p.xz().distance(pos.xz()) > len * 0.5 {
            *pos = Vec3::new(p.x, 0.0, p.z);
            return Some(v);
        }
    }
    Some(dir)
}

/// Turn `yaw` toward `target` by at most `max` radians.
pub fn turn_toward(yaw: f32, target: f32, max: f32) -> f32 {
    let mut d = (target - yaw).rem_euclid(std::f32::consts::TAU);
    if d > std::f32::consts::PI {
        d -= std::f32::consts::TAU;
    }
    yaw + d.clamp(-max, max)
}

pub fn yaw_to(dir: Vec2) -> f32 {
    f32::atan2(-dir.x, -dir.y)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn routes_go_through_doors() {
        assert_eq!(route(Vec2::new(4.0, -1.0), Vec2::new(-4.0, -4.0)), Vec2::new(0.6, -3.0));
        assert_eq!(route(Vec2::new(0.6, -3.0), Vec2::new(-4.0, -4.0)), Vec2::new(-0.6, -3.0));
        assert_eq!(route(Vec2::new(4.0, -1.0), Vec2::new(5.0, 2.0)), Vec2::new(5.0, 2.0));
    }

    #[test]
    fn walks_from_living_room_to_the_hob() {
        let level = Level::build();
        let mut pos = Vec3::new(4.0, 0.0, -1.0);
        let goal = Vec2::new(-3.4, -4.9);
        for _ in 0..2000 {
            walk(&level, &mut pos, goal, 1.2, 1.0 / 30.0);
        }
        assert!(pos.xz().distance(goal) < 0.2, "stuck at {pos}");
    }

    #[test]
    fn turning_takes_the_short_way() {
        let y = turn_toward(3.0, -3.0, 0.1);
        assert!(y > 3.0, "turns across ±π instead of all the way round: {y}");
    }
}
