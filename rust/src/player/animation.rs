//! Procedural animation for Milo, driven by the movement state: facing, body bob and lean, scurrying paws,
//! a tail that sways and trails behind, squash on landing and stretch in a jump, crouching low, sniffing,
//! ear twitches and blinking. Climbing turns him nose-up against the surface, paws reaching in turn. The blink after being caught flashes the whole model.

use bevy::prelude::*;

use super::model::{MiloEar, MiloEye, MiloHead, MiloNose, MiloPaw, MiloRig, TailSegment};
use super::movement::SPRINT;
use super::Milo;

#[derive(Default)]
pub(super) struct Gait {
    phase: f32,
    lean: f32,
    tail_lift: f32,
    climb: f32,
    last_y: f32,
}

pub fn animate(
    time: Res<Time>,
    mut gait: Local<Gait>,
    milo: Single<(&Milo, &mut Transform, &mut Visibility)>,
    mut parts: ParamSet<(
        Single<&mut Transform, (With<MiloRig>, Without<Milo>)>,
        Query<(&MiloPaw, &mut Transform), Without<Milo>>,
        Query<(&TailSegment, &mut Transform), Without<Milo>>,
        Query<&mut Transform, (With<MiloHead>, Without<Milo>)>,
        Query<(&MiloEar, &mut Transform), Without<Milo>>,
        Query<&mut Transform, (With<MiloEye>, Without<Milo>)>,
        Query<&mut Transform, (With<MiloNose>, Without<Milo>)>,
    )>,
    upright: Option<Res<super::model::Upright>>,
) {
    let dt = time.delta_secs().min(0.05);
    let t = time.elapsed_secs();
    let (m, mut root, mut vis) = milo.into_inner();
    root.rotation = Quat::from_rotation_y(m.yaw);
    *vis = if m.invulnerable > 0.0 && (t * 12.0).sin() < 0.0 { Visibility::Hidden } else { Visibility::Inherited };

    let climbing = m.climbing.is_some();
    let climb_speed = if climbing { (root.translation.y - gait.last_y).abs() / dt.max(1e-4) } else { 0.0 };
    gait.last_y = root.translation.y;
    gait.climb += ((climbing as u8 as f32) - gait.climb) * (dt * 12.0).min(1.0);
    let speed = if climbing { climb_speed } else { m.speed() };
    let moving = speed > 0.05 && (m.grounded || climbing);
    // Stride: a mouse scurries with quick short steps (about 0.05 m per step).
    gait.phase += dt * speed / 0.05 * std::f32::consts::PI;
    let run = (speed / SPRINT).min(1.0);
    let target_lean = if climbing { 0.0 } else if m.grounded { run * 0.12 } else { (-m.vel_y * 0.08).clamp(-0.3, 0.35) };
    gait.lean += (target_lean - gait.lean) * (dt * 10.0).min(1.0);
    gait.tail_lift += ((if moving { 0.25 + run * 0.2 } else { 0.05 }) - gait.tail_lift) * (dt * 5.0).min(1.0);

    // Body: bob, lean, squash/stretch, crouch.
    {
        let mut rig = parts.p0();
        let bob = if moving { gait.phase.sin().abs() * 0.006 * (0.4 + run) } else { (t * 2.2).sin() * 0.0012 };
        let stretch = if m.grounded { 0.0 } else { (m.vel_y * 0.03).clamp(-0.08, 0.15) };
        let squash = m.landing * 0.35 + if m.crouching { 0.32 } else { 0.0 };
        // On four legs Milo tips forward onto the surface he climbs; on two legs he stays upright, facing it.
        let (lift, pitch) = if upright.is_some() { (0.0, 0.0) } else { (0.05, 1.3) };
        rig.translation = Vec3::new(0.0, bob + gait.climb * lift, -gait.climb * 0.05);
        rig.rotation = Quat::from_rotation_x(-gait.lean + gait.climb * pitch);
        rig.scale = Vec3::new(1.0 + squash * 0.45 - stretch * 0.3, 1.0 - squash + stretch, 1.0 + squash * 0.25 + stretch * 0.4);
    }
    // Paws: diagonal pairs move together; tucked in the air.
    for (paw, mut tf) in &mut parts.p1() {
        let pair = if paw.front == (paw.side > 0.0) { 0.0 } else { std::f32::consts::PI };
        let (swing, lift) = if moving {
            let s = (gait.phase + pair).sin();
            (s * 0.014 * (0.5 + run), (gait.phase + pair).cos().max(0.0) * 0.008)
        } else if climbing {
            // Holding on: front paws up, back paws braced.
            (if paw.front { -0.008 } else { 0.004 }, 0.0)
        } else if !m.grounded {
            (if paw.front { -0.006 } else { 0.006 }, 0.01)
        } else {
            (0.0, 0.0)
        };
        tf.translation = paw.rest + Vec3::new(0.0, lift, swing);
    }
    // Tail: lifts when running, a travelling wave sways it, it droops when idle.
    let sway_speed = if moving { 9.0 + run * 8.0 } else { 2.5 };
    let sway_amp = if moving { 0.16 } else { 0.22 };
    for (seg, mut tf) in &mut parts.p2() {
        let i = seg.0 as f32;
        let wave = (t * sway_speed - i * 0.7).sin() * sway_amp * (0.3 + i * 0.08);
        let pitch = if seg.0 == 0 { gait.tail_lift } else { -0.04 * (1.0 - gait.tail_lift * 2.0) };
        tf.rotation = Quat::from_rotation_y(wave) * Quat::from_rotation_x(pitch);
    }
    // Head: looks up a little when idle, sniffs, bobs counter to the body.
    let idle = !moving && m.grounded;
    for mut tf in &mut parts.p3() {
        let look = if idle { (t * 0.7).sin() * 0.25 } else { 0.0 };
        let nod = if idle { (t * 1.3).sin() * 0.08 - 0.05 } else { -gait.lean * 0.6 + (gait.phase * 2.0).sin() * 0.03 };
        tf.rotation = Quat::from_rotation_y(look) * Quat::from_rotation_x(nod);
    }
    // Ears flatten when sprinting, twitch now and then.
    for (ear, mut tf) in &mut parts.p4() {
        let twitch = if (t * 0.9 + ear.side).sin() > 0.97 { (t * 40.0).sin() * 0.25 } else { 0.0 };
        let back = run * 0.6 + if m.crouching { 0.4 } else { 0.0 };
        tf.rotation = Quat::from_rotation_z(-ear.side * (0.35 + twitch)) * Quat::from_rotation_x(back);
    }
    // Blink every few seconds.
    let blink = (t % 3.7) < 0.12;
    for mut tf in &mut parts.p5() {
        tf.scale = Vec3::new(1.0, if blink { 0.12 } else { 1.0 }, 1.0);
    }
    // Nose twitches fast when sniffing (idle).
    for mut tf in &mut parts.p6() {
        let s = if idle { 1.0 + (t * 25.0).sin().max(0.0) * 0.25 } else { 1.0 };
        tf.scale = Vec3::splat(0.0052 * s);
    }
}
