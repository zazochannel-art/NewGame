//! The mouse: run, sprint (noisy), jump onto furniture, carry one piece of loot. Third-person camera that
//! stays out of walls.

use bevy::input::mouse::{AccumulatedMouseMotion, AccumulatedMouseScroll};
use bevy::prelude::*;
use bevy::window::{CursorGrabMode, CursorOptions};

use crate::house::{GARDEN_START, Level, move_body};

pub const RADIUS: f32 = 0.08;
pub const HEIGHT: f32 = 0.14;
const STEP: f32 = 0.06;
const WALK: f32 = 2.2;
const SPRINT: f32 = 3.6;
const GRAVITY: f32 = 14.0;
pub const JUMP_HEIGHT: f32 = 0.6;

#[derive(Component)]
pub struct Mouse {
    pub vel_y: f32,
    pub grounded: bool,
    /// Sprinting right now: the owner hears it from a few metres away.
    pub noisy: bool,
    pub yaw: f32,
    pub step_anim: f32,
    /// Seconds left of the blink after being caught (cannot be caught again meanwhile).
    pub invulnerable: f32,
}

#[derive(Component)]
pub struct MouseTail;

#[derive(Resource)]
pub struct Cam {
    pub yaw: f32,
    pub pitch: f32,
    pub distance: f32,
}

#[derive(Component)]
pub struct MainCamera;

pub struct MousePlugin;

impl Plugin for MousePlugin {
    fn build(&self, app: &mut App) {
        app.insert_resource(Cam {
            yaw: 0.0,
            pitch: 0.5,
            distance: 2.0,
        })
        .add_systems(Startup, spawn_mouse)
        .add_systems(
            Update,
            (grab_cursor, look, run).chain().in_set(MouseSystems),
        )
        .add_systems(
            PostUpdate,
            follow_camera.before(TransformSystems::Propagate),
        );
    }
}

#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct MouseSystems;

fn spawn_mouse(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let mut mat = |r: f32, g: f32, b: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: 0.9,
            ..default()
        })
    };
    let fur = mat(0.55, 0.52, 0.50);
    let pink = mat(0.95, 0.62, 0.66);
    let black = mat(0.03, 0.03, 0.03);
    let sphere = meshes.add(Sphere::new(1.0).mesh().uv(16, 10));
    commands
        .spawn((
            Mouse {
                vel_y: 0.0,
                grounded: true,
                noisy: false,
                yaw: 0.0,
                step_anim: 0.0,
                invulnerable: 0.0,
            },
            Transform::from_xyz(GARDEN_START.x, 0.0, GARDEN_START.y),
            Visibility::Visible,
        ))
        .with_children(|m| {
            // Body (an egg), head, ears, eyes, nose, tail. Faces -Z.
            m.spawn((
                Mesh3d(sphere.clone()),
                MeshMaterial3d(fur.clone()),
                Transform::from_xyz(0.0, 0.065, 0.02).with_scale(Vec3::new(0.065, 0.06, 0.1)),
            ));
            m.spawn((
                Mesh3d(sphere.clone()),
                MeshMaterial3d(fur.clone()),
                Transform::from_xyz(0.0, 0.08, -0.09).with_scale(Vec3::new(0.045, 0.042, 0.055)),
            ));
            for side in [-1.0, 1.0] {
                m.spawn((
                    Mesh3d(sphere.clone()),
                    MeshMaterial3d(pink.clone()),
                    Transform::from_xyz(side * 0.035, 0.125, -0.085)
                        .with_scale(Vec3::new(0.028, 0.03, 0.008)),
                ));
                m.spawn((
                    Mesh3d(sphere.clone()),
                    MeshMaterial3d(black.clone()),
                    Transform::from_xyz(side * 0.022, 0.095, -0.13).with_scale(Vec3::splat(0.008)),
                ));
            }
            m.spawn((
                Mesh3d(sphere.clone()),
                MeshMaterial3d(pink.clone()),
                Transform::from_xyz(0.0, 0.075, -0.147).with_scale(Vec3::splat(0.011)),
            ));
            m.spawn((
                MouseTail,
                Mesh3d(meshes.add(Cylinder::new(0.006, 0.16))),
                MeshMaterial3d(pink),
                Transform::from_xyz(0.0, 0.05, 0.18).with_rotation(Quat::from_rotation_x(1.25)),
            ));
        });
    commands.spawn((
        MainCamera,
        Camera3d::default(),
        Projection::from(PerspectiveProjection {
            fov: 70f32.to_radians(),
            near: 0.02,
            ..default()
        }),
        Transform::from_xyz(3.0, 2.0, 10.0).looking_at(Vec3::new(3.0, 0.0, 6.0), Vec3::Y),
    ));
}

fn grab_cursor(
    mut cursor: Single<&mut CursorOptions>,
    mouse: Res<ButtonInput<MouseButton>>,
    keys: Res<ButtonInput<KeyCode>>,
) {
    if mouse.just_pressed(MouseButton::Left) {
        cursor.visible = false;
        cursor.grab_mode = CursorGrabMode::Locked;
    }
    if keys.just_pressed(KeyCode::Escape) {
        cursor.visible = true;
        cursor.grab_mode = CursorGrabMode::None;
    }
}

fn look(
    motion: Res<AccumulatedMouseMotion>,
    scroll: Res<AccumulatedMouseScroll>,
    cursor: Single<&CursorOptions>,
    mut cam: ResMut<Cam>,
) {
    if cursor.grab_mode != CursorGrabMode::None {
        cam.yaw -= motion.delta.x * 0.003;
        cam.pitch = (cam.pitch + motion.delta.y * 0.003).clamp(-0.1, 1.45);
    }
    cam.distance = (cam.distance - scroll.delta.y * 0.25).clamp(0.6, 7.0);
}

fn run(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    cam: Res<Cam>,
    level: Res<Level>,
    mouse: Single<(&mut Mouse, &mut Transform), Without<MouseTail>>,
    mut tail: Single<&mut Transform, With<MouseTail>>,
) {
    let dt = time.delta_secs().min(0.05);
    let (mut m, mut tf) = mouse.into_inner();
    m.invulnerable = (m.invulnerable - dt).max(0.0);
    let forward = Vec3::new(-cam.yaw.sin(), 0.0, -cam.yaw.cos());
    let right = forward.cross(Vec3::Y);
    let mut wish = Vec3::ZERO;
    for (key, dir) in [
        (KeyCode::KeyW, forward),
        (KeyCode::KeyS, -forward),
        (KeyCode::KeyD, right),
        (KeyCode::KeyA, -right),
    ] {
        if keys.pressed(key) {
            wish += dir;
        }
    }
    let sprint = keys.pressed(KeyCode::ShiftLeft);
    m.noisy = sprint && wish != Vec3::ZERO && m.grounded;
    let mut pos = tf.translation;
    if wish != Vec3::ZERO {
        let dir = wish.normalize();
        let speed = if sprint { SPRINT } else { WALK };
        move_body(&level, &mut pos, dir * speed * dt, RADIUS, HEIGHT, STEP);
        let target = f32::atan2(-dir.x, -dir.z);
        let mut diff = (target - m.yaw) % std::f32::consts::TAU;
        if diff > std::f32::consts::PI {
            diff -= std::f32::consts::TAU;
        } else if diff < -std::f32::consts::PI {
            diff += std::f32::consts::TAU;
        }
        m.yaw += diff * (dt * 14.0).min(1.0);
        m.step_anim += dt * speed * 12.0;
    }
    if m.grounded && keys.just_pressed(KeyCode::Space) {
        m.vel_y = (2.0 * GRAVITY * JUMP_HEIGHT).sqrt();
        m.grounded = false;
    }
    m.vel_y -= GRAVITY * dt;
    let old_y = pos.y;
    pos.y += m.vel_y * dt;
    // Land on whatever is below (a box top no higher than where the feet were), or bump a ceiling.
    let ground = level.ground_under(pos.xz(), RADIUS * 0.8, old_y, 0.001);
    if pos.y <= ground {
        pos.y = ground;
        m.vel_y = 0.0;
        m.grounded = true;
    } else {
        m.grounded = false;
        let head = pos + Vec3::Y * HEIGHT;
        if m.vel_y > 0.0 && level.inside_any(head) {
            pos.y = old_y;
            m.vel_y = 0.0;
        }
    }
    pos = pos.clamp(Vec3::new(-30.0, -1.0, -30.0), Vec3::new(30.0, 10.0, 30.0));
    tf.translation = pos;
    tf.rotation = Quat::from_rotation_y(m.yaw) * Quat::from_rotation_x((m.step_anim).sin() * 0.06);
    tail.rotation = Quat::from_rotation_x(1.25)
        * Quat::from_rotation_z((time.elapsed_secs() * 6.0).sin() * 0.35);
}

fn follow_camera(
    cam: Res<Cam>,
    level: Res<Level>,
    mouse: Single<&Transform, (With<Mouse>, Without<MainCamera>)>,
    mut camera: Single<&mut Transform, With<MainCamera>>,
) {
    let target = mouse.translation + Vec3::Y * 0.12;
    let dir = Vec3::new(
        cam.pitch.cos() * cam.yaw.sin(),
        cam.pitch.sin(),
        cam.pitch.cos() * cam.yaw.cos(),
    );
    // Pull the camera in front of any wall or furniture between it and the mouse.
    let mut dist = cam.distance;
    let steps = (cam.distance / 0.04) as usize;
    for i in 1..=steps {
        let d = i as f32 * 0.04;
        if level.inside_any(target + dir * d) {
            dist = (d - 0.08).max(0.15);
            break;
        }
    }
    let eye = target + dir * dist;
    **camera = Transform::from_translation(Vec3::new(eye.x, eye.y.max(0.03), eye.z))
        .looking_at(target, Vec3::Y);
}
