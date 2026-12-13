//! Third-person camera behind Milo: mouse look (sensitivity and invert from settings), scroll zoom, smooth
//! follow, and collision: it moves in front of walls and furniture between it and Milo, and eases back out.

use bevy::input::mouse::{AccumulatedMouseMotion, AccumulatedMouseScroll};
use bevy::prelude::*;
use bevy::window::{CursorGrabMode, CursorOptions};

use crate::player::{Milo, PlayerSystems};
use crate::settings::Settings;
use crate::ui::Paused;
use crate::world::house::Level;

#[derive(Component)]
pub struct MainCamera;

/// Where the camera wants to be, set by input. `distance` is the zoom chosen by the player.
#[derive(Resource)]
pub struct CameraRig {
    pub yaw: f32,
    pub pitch: f32,
    pub distance: f32,
    /// Smoothed state.
    focus: Vec3,
    current_distance: f32,
    snap: bool,
}

impl CameraRig {
    pub fn new(yaw: f32, pitch: f32, distance: f32) -> Self {
        Self { yaw, pitch, distance, focus: Vec3::ZERO, current_distance: distance, snap: true }
    }
    /// Jump straight to the target next frame (after a teleport or a cut).
    pub fn snap(&mut self) {
        self.snap = true;
    }
}

const MIN_PITCH: f32 = -0.25;
const MAX_PITCH: f32 = 1.4;
/// Keep this far from surfaces (the near plane must not cut through them).
const CLEARANCE: f32 = 0.05;

pub struct CameraPlugin;

impl Plugin for CameraPlugin {
    fn build(&self, app: &mut App) {
        app.add_systems(Startup, spawn)
            .add_systems(Update, (grab_cursor, look.run_if(not_paused)).chain().before(PlayerSystems))
            .add_systems(PostUpdate, follow.before(TransformSystems::Propagate));
    }
}

fn not_paused(p: Res<Paused>) -> bool {
    !p.0
}

fn spawn(mut commands: Commands, settings: Res<Settings>) {
    commands.insert_resource(CameraRig::new(0.0, 0.35, settings.camera_distance));
    commands.spawn((
        MainCamera,
        Camera3d::default(),
        Projection::from(PerspectiveProjection { fov: settings.fov_degrees.to_radians(), near: 0.01, ..default() }),
        Transform::from_xyz(3.0, 1.0, 10.0).looking_at(Vec3::new(3.0, 0.0, 6.0), Vec3::Y),
    ));
}

fn grab_cursor(mut cursor: Single<&mut CursorOptions>, mouse: Res<ButtonInput<MouseButton>>, paused: Res<Paused>) {
    if paused.0 {
        cursor.visible = true;
        cursor.grab_mode = CursorGrabMode::None;
    } else if mouse.just_pressed(MouseButton::Left) {
        cursor.visible = false;
        cursor.grab_mode = CursorGrabMode::Locked;
    }
}

fn look(
    motion: Res<AccumulatedMouseMotion>,
    scroll: Res<AccumulatedMouseScroll>,
    cursor: Single<&CursorOptions>,
    settings: Res<Settings>,
    mut rig: ResMut<CameraRig>,
) {
    if cursor.grab_mode != CursorGrabMode::None {
        let k = 0.0025 * settings.sensitivity;
        let dy = if settings.invert_y { -motion.delta.y } else { motion.delta.y };
        rig.yaw -= motion.delta.x * k;
        rig.pitch = (rig.pitch + dy * k).clamp(MIN_PITCH, MAX_PITCH);
    }
    rig.distance = (rig.distance - scroll.delta.y * 0.15).clamp(0.5, 6.0);
}

/// How far the camera can go from `from` along `dir` (up to `max`) before getting too close to a surface.
pub fn clear_distance(level: &Level, from: Vec3, dir: Vec3, max: f32) -> f32 {
    let step = 0.02;
    let side = dir.cross(Vec3::Y).normalize_or(Vec3::X);
    let up = side.cross(dir).normalize_or(Vec3::Y);
    let probes = [Vec3::ZERO, side * CLEARANCE, -side * CLEARANCE, up * CLEARANCE, -up * CLEARANCE];
    let mut d = step;
    while d <= max {
        let p = from + dir * d;
        if p.y < CLEARANCE * 0.5 || probes.iter().any(|o| level.inside_any(p + *o)) {
            return (d - step).max(0.08);
        }
        d += step;
    }
    max
}

fn follow(
    time: Res<Time>,
    mut rig: ResMut<CameraRig>,
    level: Res<Level>,
    settings: Res<Settings>,
    milo: Single<(&Transform, &Milo), Without<MainCamera>>,
    mut camera: Single<&mut Transform, With<MainCamera>>,
) {
    let dt = time.delta_secs().min(0.05);
    let (tf, m) = *milo;
    let height = settings.camera_height * if m.crouching { 0.6 } else { 1.0 };
    let target = tf.translation + Vec3::Y * height;
    // Follow the target smoothly; snap if it jumped far (respawn) or on request.
    if rig.snap || rig.focus.distance(target) > 2.0 {
        rig.focus = target;
        rig.current_distance = rig.distance;
        rig.snap = false;
    } else {
        let f = 1.0 - (-18.0 * dt).exp();
        rig.focus = rig.focus.lerp(target, f);
    }
    let dir = Vec3::new(rig.pitch.cos() * rig.yaw.sin(), rig.pitch.sin(), rig.pitch.cos() * rig.yaw.cos());
    let focus = rig.focus;
    let allowed = clear_distance(&level, focus, dir, rig.distance);
    // Pull in at once when something is in the way, ease back out when it is clear.
    rig.current_distance = if allowed < rig.current_distance {
        allowed
    } else {
        rig.current_distance + (allowed - rig.current_distance) * (1.0 - (-4.0 * dt).exp())
    };
    let eye = focus + dir * rig.current_distance;
    **camera = Transform::from_translation(eye).looking_at(focus, Vec3::Y);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn camera_stays_in_front_of_walls() {
        let level = Level::build();
        // Milo against the inner side of the south wall, camera looking from outside: must stop at the wall.
        let from = Vec3::new(1.0, 0.1, 5.6);
        let d = clear_distance(&level, from, Vec3::Z, 3.0);
        assert!(d < 0.35, "camera went through the wall ({d})");
        // In the open middle of the living room it can go the full distance.
        assert_eq!(clear_distance(&level, Vec3::new(4.0, 0.3, 0.0), Vec3::new(0.0, 0.5, 0.86).normalize(), 1.5), 1.5);
    }
}
