//! Milo's movement: camera-relative WASD with acceleration and braking, walk (Ctrl) / run / sprint (Shift)
//! / crouch (C), gravity, a jump with coyote time, input buffering and variable height, landing impact.
//! Collision is the level's boxes (sub-stepped, see `house::move_body`). Running into something hanging
//! (tablecloth, towel, cable, sheet; see `house::Climb`) grabs it: W/S climb, A/D sideways, at the top Milo
//! pulls himself onto the surface, Space jumps off, C lets go. Grip runs out after a few seconds.

use bevy::prelude::*;

use super::{CROUCH_HEIGHT, HEIGHT, Milo, RADIUS};
use crate::camera::CameraRig;
use crate::world::house::{Level, move_body};

pub const WALK: f32 = 1.0;
pub const RUN: f32 = 2.2;
pub const SPRINT: f32 = 3.6;
pub const CROUCH: f32 = 0.7;
const ACCEL: f32 = 16.0;
const BRAKE: f32 = 22.0;
const AIR_ACCEL: f32 = 5.0;
pub const GRAVITY: f32 = 14.0;
/// A full jump (held) reaches this height: enough for a chair seat from the floor, a table from a chair.
pub const JUMP_HEIGHT: f32 = 0.6;
const COYOTE: f32 = 0.12;
const BUFFER: f32 = 0.12;
/// Ledges lower than this are walked onto.
const STEP: f32 = 0.05;
/// Landing faster than this (m/s) squashes Milo and makes noise.
const HARD_LANDING: f32 = 3.0;
pub const CLIMB_SPEED: f32 = 0.45;
/// Seconds of climbing on a full grip (hanging still uses it at half the rate).
pub const GRIP_SECS: f32 = 7.0;
/// Below this grip he can't grab on again.
const MIN_GRIP: f32 = 0.25;

/// What the player is asking for this frame (separate from the keyboard so tests and demos can drive it).
#[derive(Default, Clone, Copy, Debug)]
pub struct Intent {
    /// Desired direction in the world (x, z), length 0..1.
    pub dir: Vec2,
    pub walk: bool,
    pub sprint: bool,
    pub crouch: bool,
    pub jump_pressed: bool,
    pub jump_held: bool,
}

pub fn read_intent(keys: &ButtonInput<KeyCode>, cam_yaw: f32) -> Intent {
    let forward = Vec2::new(-cam_yaw.sin(), -cam_yaw.cos());
    let right = Vec2::new(-forward.y, forward.x);
    let mut dir = Vec2::ZERO;
    for (key, d) in [(KeyCode::KeyW, forward), (KeyCode::KeyS, -forward), (KeyCode::KeyD, right), (KeyCode::KeyA, -right)] {
        if keys.pressed(key) {
            dir += d;
        }
    }
    Intent {
        dir: dir.normalize_or_zero(),
        walk: keys.pressed(KeyCode::ControlLeft),
        sprint: keys.pressed(KeyCode::ShiftLeft),
        crouch: keys.pressed(KeyCode::KeyC),
        jump_pressed: keys.just_pressed(KeyCode::Space),
        jump_held: keys.pressed(KeyCode::Space),
    }
}

pub fn control(time: Res<Time>, keys: Res<ButtonInput<KeyCode>>, rig: Res<CameraRig>, level: Res<Level>, milo: Single<(&mut Milo, &mut Transform)>) {
    let dt = time.delta_secs().min(0.05);
    let (mut m, mut tf) = milo.into_inner();
    // Hidden Milo stays put (moving or jumping is handled by `stealth::hiding`, which unhides first).
    let intent = if m.hidden.is_some() { Intent { crouch: true, ..default() } } else { read_intent(&keys, rig.yaw) };
    let mut pos = tf.translation;
    step(&mut m, &mut pos, intent, &level, dt);
    tf.translation = pos;
}

fn approach(v: Vec3, target: Vec3, max: f32) -> Vec3 {
    let d = target - v;
    let len = d.length();
    if len <= max || len == 0.0 { target } else { v + d / len * max }
}

/// One movement step. Pure game logic on `Milo` and its feet position, so it can be tested without Bevy.
pub fn step(m: &mut Milo, pos: &mut Vec3, intent: Intent, level: &Level, dt: f32) {
    m.invulnerable = (m.invulnerable - dt).max(0.0);
    m.landing = (m.landing - dt * 4.0).max(0.0);
    if let Some(i) = m.climbing {
        climb(m, pos, intent, level, i, dt);
        return;
    }
    if m.grounded {
        m.grip = (m.grip + dt * 0.5).min(1.0);
    }

    // Crouch, but only stand up if there is head room.
    if intent.crouch {
        m.crouching = true;
    } else if m.crouching {
        let head = *pos + Vec3::Y * (HEIGHT + 0.005);
        let blocked = [Vec3::ZERO, Vec3::X * RADIUS * 0.7, -Vec3::X * RADIUS * 0.7, Vec3::Z * RADIUS * 0.7, -Vec3::Z * RADIUS * 0.7]
            .iter()
            .any(|o| level.inside_any(head + *o) || level.inside_any(*pos + Vec3::Y * (CROUCH_HEIGHT + 0.02) + *o));
        m.crouching = blocked;
    }
    let moving = intent.dir != Vec2::ZERO;
    m.sprinting = intent.sprint && moving && !m.crouching && m.can_sprint;
    let speed = if m.crouching {
        CROUCH
    } else if m.sprinting {
        SPRINT
    } else if intent.walk {
        WALK
    } else {
        RUN
    } * m.speed_scale;
    let target = Vec3::new(intent.dir.x, 0.0, intent.dir.y) * speed;
    let rate = if !m.grounded {
        AIR_ACCEL
    } else if moving {
        ACCEL
    } else {
        BRAKE
    };
    m.vel = approach(m.vel, target, rate * dt * speed.max(RUN));

    // Horizontal move against the level.
    let height = m.height();
    if m.vel != Vec3::ZERO {
        let before = *pos;
        move_body(level, pos, m.vel * dt, RADIUS, height, STEP);
        // Lose the speed that went into a wall (so Milo doesn't keep "pushing").
        if dt > 0.0 {
            let actual = (*pos - before) / dt;
            m.vel = Vec3::new(actual.x, 0.0, actual.z).clamp_length_max(m.vel.length());
        }
    }
    if moving {
        turn_to(m, f32::atan2(-intent.dir.x, -intent.dir.y), dt);
    }
    // Running into something hanging: grab it.
    if moving && !m.crouching && m.grip >= MIN_GRIP
        && let Some(i) = level.climb_near(*pos, RADIUS, m.height())
        && intent.dir.dot(-level.climbs[i].normal) > 0.6
        && !(m.grounded && pos.y >= level.climbs[i].area.max.y - 0.1)
    {
        m.climbing = Some(i);
        m.vel = Vec3::ZERO;
        m.vel_y = 0.0;
        m.grounded = false;
        m.jump_held = false;
        *pos = level.climbs[i].hang(*pos, RADIUS);
        return;
    }

    // Jump: buffered presses, coyote time after running off a ledge, cut short when released early.
    m.jump_buffer = if intent.jump_pressed { 0.0 } else { m.jump_buffer + dt };
    let can_jump = m.grounded || m.air_time < COYOTE;
    if m.jump_buffer < BUFFER && can_jump && m.vel_y <= 0.0 {
        m.vel_y = (2.0 * GRAVITY * JUMP_HEIGHT).sqrt();
        m.grounded = false;
        m.air_time = COYOTE; // no second jump from coyote time
        m.jump_buffer = f32::INFINITY;
        m.jump_held = true;
        m.crouching = false;
    }
    if m.jump_held && !intent.jump_held {
        m.jump_held = false;
        if m.vel_y > 0.0 {
            m.vel_y *= 0.45;
        }
    }

    // Gravity, landing on the highest surface under the feet, bumping ceilings.
    m.vel_y -= GRAVITY * dt;
    let old_y = pos.y;
    pos.y += m.vel_y * dt;
    let ground = level.ground_under(pos.xz(), RADIUS * 0.8, old_y, 0.001);
    let mut landing_noise = 0.0;
    if pos.y <= ground {
        if !m.grounded && -m.vel_y > HARD_LANDING {
            m.landing = ((-m.vel_y - HARD_LANDING) / 4.0 + 0.4).min(1.0);
            landing_noise = m.landing;
        }
        pos.y = ground;
        m.vel_y = 0.0;
        m.grounded = true;
        m.air_time = 0.0;
    } else {
        m.grounded = false;
        m.air_time += dt;
        if m.vel_y > 0.0 && level.inside_any(*pos + Vec3::Y * height) {
            pos.y = old_y;
            m.vel_y = 0.0;
        }
    }
    // Stay in the garden / house area (the fence).
    *pos = pos.clamp(Vec3::new(-10.0, -1.0, -8.0), Vec3::new(10.0, 10.0, 12.3));

    let gait: f32 = if !m.grounded || !moving || m.crouching {
        0.0
    } else if m.sprinting {
        1.0
    } else if intent.walk {
        0.2
    } else {
        0.4
    };
    m.noise = gait.max(landing_noise).max(m.noise - dt * 3.0);
    m.noisy = m.sprinting && m.grounded || landing_noise > 0.5;
}

fn turn_to(m: &mut Milo, face: f32, dt: f32) {
    let mut diff = (face - m.yaw).rem_euclid(std::f32::consts::TAU);
    if diff > std::f32::consts::PI {
        diff -= std::f32::consts::TAU;
    }
    m.yaw += diff * (dt * 14.0).min(1.0);
}

/// One step hanging on climbable `i`.
fn climb(m: &mut Milo, pos: &mut Vec3, intent: Intent, level: &Level, i: usize, dt: f32) {
    let c = level.climbs[i];
    let (n, t) = (c.normal, c.tangent());
    let up = intent.dir.dot(-n);
    let side = intent.dir.dot(t);
    let busy = up.abs() > 0.3 || side.abs() > 0.3;
    m.grip -= dt / GRIP_SECS * if busy { 1.0 } else { 0.5 };
    m.crouching = false;
    m.sprinting = false;
    m.grounded = false;
    m.air_time = 0.0;
    m.vel = Vec3::ZERO;
    m.vel_y = 0.0;
    turn_to(m, f32::atan2(n.x, n.y), dt);
    let let_go = |m: &mut Milo| {
        m.climbing = None;
        m.air_time = COYOTE;
    };
    m.jump_buffer = if intent.jump_pressed { 0.0 } else { m.jump_buffer + dt };
    if intent.jump_pressed {
        // Spring off backwards.
        let_go(m);
        m.vel = Vec3::new(n.x, 0.0, n.y) * 1.8;
        m.vel_y = 2.8;
        m.jump_buffer = f32::INFINITY;
        return;
    }
    if intent.crouch || m.grip <= 0.0 {
        let_go(m);
        m.grip = m.grip.max(0.0);
        return;
    }
    // Climb: W up, S down, A/D sideways (W/S already mean "toward/away from the wall" in camera space).
    let mut p = *pos;
    if up.abs() > 0.3 {
        p.y += up.signum() * CLIMB_SPEED * up.abs().min(1.0) * dt;
    }
    if side.abs() > 0.3 {
        let s = side * CLIMB_SPEED * 0.8 * dt;
        p.x += t.x * s;
        p.z += t.y * s;
    }
    p = c.hang(p, RADIUS);
    // At the top: pull up onto the surface it hangs from.
    let top = c.area.max.y;
    if p.y >= top - HEIGHT * 0.5 {
        let over = p.xz() - n * (RADIUS * 2.0 + 0.05);
        let g = level.ground_under(over, RADIUS * 0.8, top + 0.06, 0.001);
        if up > 0.3 && (g - top).abs() < 0.06 && !level.inside_any(Vec3::new(over.x, g + HEIGHT * 0.5, over.y)) {
            *pos = Vec3::new(over.x, g, over.y);
            m.climbing = None;
            m.grounded = true;
            return;
        }
        p.y = top - HEIGHT * 0.5;
    }
    // At the bottom: climbing down onto the ground lets go.
    let ground = level.ground_under(p.xz(), RADIUS * 0.8, pos.y, 0.001);
    if p.y <= ground {
        p.y = ground;
        if up < -0.3 {
            *pos = p;
            let_go(m);
            m.grounded = true;
            return;
        }
    }
    *pos = p;
    m.noise = (if busy { 0.12 } else { 0.0f32 }).max(m.noise - dt * 3.0);
    m.noisy = false;
}

#[cfg(test)]
mod tests {
    use super::*;

    fn run(m: &mut Milo, pos: &mut Vec3, level: &Level, intent: Intent, secs: f32) {
        let dt = 1.0 / 60.0;
        for _ in 0..(secs / dt) as usize {
            step(m, pos, intent, level, dt);
        }
    }

    fn open_floor() -> (Level, Vec3) {
        (Level::build(), Vec3::new(4.0, 0.0, 0.0))
    }

    #[test]
    fn accelerates_and_brakes_smoothly() {
        let (level, mut pos) = open_floor();
        let mut m = Milo::default();
        let fwd = Intent { dir: Vec2::new(0.0, -1.0), ..default() };
        step(&mut m, &mut pos, fwd, &level, 1.0 / 60.0);
        assert!(m.speed() > 0.0 && m.speed() < RUN * 0.5, "no instant full speed: {}", m.speed());
        run(&mut m, &mut pos, &level, fwd, 0.5);
        assert!((m.speed() - RUN).abs() < 0.01);
        run(&mut m, &mut pos, &level, Intent::default(), 0.3);
        assert!(m.speed() < 0.01, "stops when keys released");
        let sprint = Intent { sprint: true, ..fwd };
        run(&mut m, &mut pos, &level, sprint, 0.5);
        assert!((m.speed() - SPRINT).abs() < 0.01 && m.noisy);
    }

    #[test]
    fn jump_reaches_chair_height_and_lands() {
        let (level, mut pos) = open_floor();
        let mut m = Milo::default();
        let jump = Intent { jump_pressed: true, jump_held: true, ..default() };
        step(&mut m, &mut pos, jump, &level, 1.0 / 60.0);
        let mut top: f32 = 0.0;
        let hold = Intent { jump_held: true, ..default() };
        for _ in 0..90 {
            step(&mut m, &mut pos, hold, &level, 1.0 / 60.0);
            top = top.max(pos.y);
        }
        assert!(top > 0.55 && top < 0.65, "full jump height {top}");
        assert!(m.grounded && pos.y == 0.0);
        // A tap (released at once) jumps lower.
        let mut m = Milo::default();
        step(&mut m, &mut pos, jump, &level, 1.0 / 60.0);
        let mut low: f32 = 0.0;
        for _ in 0..90 {
            step(&mut m, &mut pos, Intent::default(), &level, 1.0 / 60.0);
            low = low.max(pos.y);
        }
        assert!(low < top * 0.5, "short hop {low} vs {top}");
    }

    #[test]
    fn buffered_jump_and_coyote_time() {
        let (level, mut pos) = open_floor();
        // Pressed slightly before landing: still jumps on touchdown.
        let mut m = Milo { grounded: false, vel_y: -1.0, ..default() };
        pos.y = 0.01;
        step(&mut m, &mut pos, Intent { jump_pressed: true, jump_held: true, ..default() }, &level, 1.0 / 60.0);
        step(&mut m, &mut pos, Intent { jump_held: true, ..default() }, &level, 1.0 / 60.0);
        step(&mut m, &mut pos, Intent { jump_held: true, ..default() }, &level, 1.0 / 60.0);
        assert!(m.vel_y > 0.0, "buffered jump fired");
        // Just walked off a ledge: a jump within the coyote window works.
        let mut m = Milo { grounded: false, air_time: 0.05, ..default() };
        let mut p = Vec3::new(4.0, 0.3, 0.0);
        step(&mut m, &mut p, Intent { jump_pressed: true, jump_held: true, ..default() }, &level, 1.0 / 60.0);
        assert!(m.vel_y > 0.0);
        let mut m = Milo { grounded: false, air_time: 0.3, ..default() };
        step(&mut m, &mut p, Intent { jump_pressed: true, jump_held: true, ..default() }, &level, 1.0 / 60.0);
        assert!(m.vel_y <= 0.0, "no jump long after leaving the ground");
    }

    #[test]
    fn hard_landing_is_loud_and_crouch_is_quiet() {
        let (level, mut pos) = open_floor();
        let mut m = Milo { grounded: false, ..default() };
        pos.y = 1.0;
        while !m.grounded {
            step(&mut m, &mut pos, Intent::default(), &level, 1.0 / 60.0);
        }
        assert!(m.landing > 0.8 && m.noise > 0.8 && m.noisy, "{m:?}");
        let mut m = Milo::default();
        let sneak = Intent { dir: Vec2::X, crouch: true, ..default() };
        run(&mut m, &mut pos, &level, sneak, 1.0);
        assert!(m.crouching && m.noise < 0.05 && (m.speed() - CROUCH).abs() < 0.01);
    }

    #[test]
    fn climbs_a_chair_then_the_table() {
        // From the floor west of the kitchen chair at (-3.6, -3.9): jump east onto the seat (0.47), then
        // south onto the table top (0.78).
        let level = Level::build();
        let mut m = Milo::default();
        let mut pos = Vec3::new(-4.1, 0.0, -3.9);
        let east = Intent { dir: Vec2::X, jump_pressed: true, jump_held: true, walk: true, ..default() };
        step(&mut m, &mut pos, east, &level, 1.0 / 60.0);
        run(&mut m, &mut pos, &level, Intent { jump_pressed: false, ..east }, 0.45);
        run(&mut m, &mut pos, &level, Intent::default(), 0.3);
        assert!((pos.y - 0.47).abs() < 0.01, "on the seat: {pos}");
        let south = Intent { dir: Vec2::Y, jump_pressed: true, jump_held: true, ..default() };
        step(&mut m, &mut pos, south, &level, 1.0 / 60.0);
        run(&mut m, &mut pos, &level, Intent { jump_pressed: false, ..south }, 0.3);
        run(&mut m, &mut pos, &level, Intent { jump_held: true, ..default() }, 0.5);
        assert!((pos.y - 0.78).abs() < 0.01, "on the table: {pos}");
    }

    #[test]
    fn crouched_milo_cannot_stand_under_low_furniture() {
        // Under the sofa (0.08 m clearance) Milo... can't fit even crouched; under the bed (0.15) crouching
        // is optional; under the box flap you must be below 0.15. Check stand-up blocking with a fake ceiling.
        let mut level = Level::default();
        level.boxes.push(crate::world::house::Aabb::new(Vec3::new(-1.0, 0.1, -1.0), Vec3::new(1.0, 0.2, 1.0)));
        let mut m = Milo::default();
        let mut pos = Vec3::ZERO;
        step(&mut m, &mut pos, Intent { crouch: true, ..default() }, &level, 1.0 / 60.0);
        step(&mut m, &mut pos, Intent::default(), &level, 1.0 / 60.0);
        assert!(m.crouching, "stood up into the ceiling");
    }

    #[test]
    fn climbs_the_tablecloth_onto_the_table() {
        let level = Level::build();
        let i = level.climbs.iter().position(|c| c.name == "fața de masă").unwrap();
        let c = level.climbs[i];
        // In front of the cloth, running at it (toward -z).
        let mut pos = Vec3::new(c.area.center().x, 0.0, c.area.max.z + 0.3);
        let mut m = Milo::default();
        let toward = Intent { dir: -c.normal, ..default() };
        run(&mut m, &mut pos, &level, toward, 0.5);
        assert_eq!(m.climbing, Some(i), "grabbed the cloth at {pos}");
        for _ in 0..180 {
            step(&mut m, &mut pos, toward, &level, 1.0 / 60.0);
            if m.climbing.is_none() {
                break;
            }
        }
        assert_eq!(m.climbing, None);
        assert!((pos.y - 0.78).abs() < 0.01 && m.grounded, "on the table: {pos}");
        assert!(m.grip > 0.0 && m.grip < 1.0);
    }

    #[test]
    fn grip_runs_out_and_space_jumps_off() {
        let level = Level::build();
        let i = level.climbs.iter().position(|c| c.name == "cablul încărcătorului").unwrap();
        let c = level.climbs[i];
        let mut pos = c.hang(Vec3::new(0.0, 0.3, 0.0), RADIUS);
        let mut m = Milo { climbing: Some(i), grounded: false, ..default() };
        // Hanging still: slips off after about two full grips' worth of time.
        run(&mut m, &mut pos, &level, Intent::default(), GRIP_SECS * 2.0 + 0.5);
        assert_eq!(m.climbing, None, "slipped off");
        assert!(pos.y < 0.01, "fell to the floor");
        // Can't grab on again straight away.
        let toward = Intent { dir: -c.normal, ..default() };
        run(&mut m, &mut pos, &level, toward, 0.2);
        assert_eq!(m.climbing, None);
        // Rested: climbs again, then jumps off backwards.
        run(&mut m, &mut pos, &level, Intent::default(), 3.0);
        run(&mut m, &mut pos, &level, toward, 1.0);
        assert_eq!(m.climbing, Some(i));
        let before = pos;
        step(&mut m, &mut pos, Intent { jump_pressed: true, jump_held: true, ..default() }, &level, 1.0 / 60.0);
        run(&mut m, &mut pos, &level, Intent::default(), 0.2);
        assert!(m.climbing.is_none() && (pos - before).xz().dot(c.normal) > 0.07, "jumped away from it");
    }
}
