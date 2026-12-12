//! The farmer on foot, the third-person camera, and the E key (enter/leave the tractor, unload and sell grain
//! at the silo, fill up at the fuel pump). Ported from `ALICharacter`, `ALIPlayerController` and the
//! interactables of the UE version.

use bevy::input::mouse::{AccumulatedMouseMotion, AccumulatedMouseScroll};
use bevy::prelude::*;
use bevy::window::{CursorGrabMode, CursorOptions};

use crate::farm::Economy;
use crate::scenery::{Colliders, PUMP_POS, SILO_POS};
use crate::tractor::{FUEL_CAPACITY, Tractor};
use crate::valley::{RADIUS, Terrain};

pub const FUEL_PRICE_PER_LITRE: f32 = 1.2;
const WALK_SPEED: f32 = 4.5;
const RUN_SPEED: f32 = 8.0;
const GRAVITY: f32 = 20.0;

#[derive(Component, Default)]
pub struct Player {
    pub vel_y: f32,
    pub grounded: bool,
}

/// Whether the player is in the tractor (one tractor for now, like the start of the UE farm).
#[derive(Resource, Default)]
pub struct Driving(pub bool);

#[derive(Resource)]
pub struct CameraRig {
    pub yaw: f32,
    pub pitch: f32,
    pub distance: f32,
}

impl Default for CameraRig {
    fn default() -> Self {
        Self {
            yaw: -0.9,
            pitch: 0.35,
            distance: 6.0,
        }
    }
}

impl CameraRig {
    /// Horizontal forward of the camera (where W walks).
    pub fn forward(&self) -> Vec3 {
        Vec3::new(-self.yaw.sin(), 0.0, -self.yaw.cos())
    }
}

/// What E does right now, shown at the bottom of the screen.
#[derive(Resource, Default)]
pub struct Prompt(pub Option<String>);

/// A short message in the middle of the screen ("Sold 500 kg ...").
#[derive(Resource, Default)]
pub struct Toast {
    pub text: String,
    pub seconds_left: f32,
}

impl Toast {
    pub fn show(&mut self, text: impl Into<String>) {
        self.text = text.into();
        self.seconds_left = 3.5;
    }
}

#[derive(Component)]
pub struct MainCamera;

pub struct PlayerPlugin;

impl Plugin for PlayerPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Driving>()
            .init_resource::<CameraRig>()
            .init_resource::<Prompt>()
            .init_resource::<Toast>()
            .add_systems(Startup, spawn_player)
            .add_systems(Update, (grab_mouse, look, walk, interact).chain())
            .add_systems(
                PostUpdate,
                follow_camera.before(TransformSystems::Propagate),
            );
    }
}

fn spawn_player(
    mut commands: Commands,
    terrain: Res<Terrain>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let start = Vec2::new(-2.0, 4.0);
    let mut mat = |r: f32, g: f32, b: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: 0.85,
            ..default()
        })
    };
    let shirt = mat(0.20, 0.36, 0.62);
    let skin = mat(0.86, 0.66, 0.50);
    let hat = mat(0.80, 0.68, 0.38);
    let trousers = mat(0.28, 0.24, 0.20);
    commands.spawn((
        Player::default(),
        Transform::from_xyz(start.x, terrain.height_at(start), start.y),
        Visibility::Visible,
        children![
            (
                Mesh3d(meshes.add(Capsule3d::new(0.3, 0.6))),
                MeshMaterial3d(shirt),
                Transform::from_xyz(0.0, 1.15, 0.0)
            ),
            (
                Mesh3d(meshes.add(Cuboid::new(0.5, 0.75, 0.3))),
                MeshMaterial3d(trousers),
                Transform::from_xyz(0.0, 0.4, 0.0)
            ),
            (
                Mesh3d(meshes.add(Sphere::new(0.2))),
                MeshMaterial3d(skin.clone()),
                Transform::from_xyz(0.0, 1.78, 0.0)
            ),
            // Nose, so you can see which way the farmer faces.
            (
                Mesh3d(meshes.add(Sphere::new(0.05))),
                MeshMaterial3d(skin),
                Transform::from_xyz(0.0, 1.78, -0.2)
            ),
            (
                Mesh3d(meshes.add(Cylinder::new(0.36, 0.05))),
                MeshMaterial3d(hat.clone()),
                Transform::from_xyz(0.0, 1.92, 0.0)
            ),
            (
                Mesh3d(meshes.add(Cylinder::new(0.18, 0.18))),
                MeshMaterial3d(hat),
                Transform::from_xyz(0.0, 2.02, 0.0)
            ),
        ],
    ));
    commands.spawn((
        MainCamera,
        Camera3d::default(),
        Projection::from(PerspectiveProjection {
            fov: 70f32.to_radians(),
            far: 1500.0,
            ..default()
        }),
        DistanceFog {
            color: Color::srgba(0.62, 0.74, 0.88, 1.0),
            falloff: FogFalloff::Linear {
                start: 140.0,
                end: 520.0,
            },
            ..default()
        },
        Transform::from_xyz(0.0, 20.0, 20.0).looking_at(Vec3::ZERO, Vec3::Y),
    ));
}

fn grab_mouse(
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
    driving: Res<Driving>,
    mut rig: ResMut<CameraRig>,
) {
    if cursor.grab_mode != CursorGrabMode::None {
        rig.yaw -= motion.delta.x * 0.003;
        rig.pitch = (rig.pitch + motion.delta.y * 0.003).clamp(-0.25, 1.3);
    }
    let (min, max) = if driving.0 { (6.0, 25.0) } else { (2.5, 14.0) };
    rig.distance = (rig.distance - scroll.delta.y * 0.8).clamp(min, max);
}

fn walk(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    driving: Res<Driving>,
    rig: Res<CameraRig>,
    terrain: Res<Terrain>,
    colliders: Res<Colliders>,
    mut player: Single<(&mut Player, &mut Transform)>,
) {
    if driving.0 {
        return;
    }
    let dt = time.delta_secs();
    let (p, tf) = &mut *player;
    let forward = rig.forward();
    let right = forward.cross(Vec3::Y);
    let mut wish = Vec3::ZERO;
    if keys.pressed(KeyCode::KeyW) {
        wish += forward;
    }
    if keys.pressed(KeyCode::KeyS) {
        wish -= forward;
    }
    if keys.pressed(KeyCode::KeyD) {
        wish += right;
    }
    if keys.pressed(KeyCode::KeyA) {
        wish -= right;
    }
    let speed = if keys.pressed(KeyCode::ShiftLeft) {
        RUN_SPEED
    } else {
        WALK_SPEED
    };
    if wish != Vec3::ZERO {
        let dir = wish.normalize();
        // Slower uphill on steep slopes.
        let next = Vec2::new(
            tf.translation.x + dir.x * 0.5,
            tf.translation.z + dir.z * 0.5,
        );
        let climb = (terrain.height_at(next) - terrain.height_at(tf.translation.xz())) / 0.5;
        let slow = (1.0 - climb.max(0.0) * 0.8).clamp(0.15, 1.0);
        tf.translation += dir * speed * slow * dt;
        let target = Quat::from_rotation_y(f32::atan2(-dir.x, -dir.z));
        tf.rotation = tf.rotation.slerp(target, (dt * 12.0).min(1.0));
    }
    let mut xz = tf.translation.xz();
    colliders.resolve(&mut xz, 0.35);
    xz = xz.clamp_length_max(RADIUS * 0.97);
    tf.translation.x = xz.x;
    tf.translation.z = xz.y;

    let ground = terrain.height_at(xz);
    if p.grounded && keys.just_pressed(KeyCode::Space) {
        p.vel_y = 7.0;
        p.grounded = false;
    }
    p.vel_y -= GRAVITY * dt;
    tf.translation.y += p.vel_y * dt;
    if tf.translation.y <= ground {
        tf.translation.y = ground;
        p.vel_y = 0.0;
        p.grounded = true;
    } else if tf.translation.y - ground > 0.3 {
        p.grounded = false;
    } else if p.vel_y <= 0.0 {
        // Walking down a slope: stick to it instead of hopping.
        tf.translation.y = ground;
        p.vel_y = 0.0;
        p.grounded = true;
    }
}

enum Action {
    Exit,
    Enter,
    Unload,
    Sell,
    Refuel,
}

fn interact(
    keys: Res<ButtonInput<KeyCode>>,
    mut driving: ResMut<Driving>,
    mut economy: ResMut<Economy>,
    mut prompt: ResMut<Prompt>,
    mut toast: ResMut<Toast>,
    mut rig: ResMut<CameraRig>,
    terrain: Res<Terrain>,
    colliders: Res<Colliders>,
    mut player: Single<(&mut Transform, &mut Visibility), (With<Player>, Without<Tractor>)>,
    mut tractor: Single<(&mut Tractor, &Transform), Without<Player>>,
) {
    let (ptf, pvis) = &mut *player;
    let (tractor, ttf) = &mut *tractor;
    let me = ptf.translation.xz();
    let tractor_xz = ttf.translation.xz();

    let action = if driving.0 {
        Some(Action::Exit)
    } else if me.distance(SILO_POS) < 7.0
        && tractor.bin_kg > 0
        && tractor_xz.distance(SILO_POS) < 16.0
    {
        Some(Action::Unload)
    } else if me.distance(SILO_POS) < 7.0 && economy.silo_kg > 0 {
        Some(Action::Sell)
    } else if me.distance(PUMP_POS) < 3.0
        && tractor_xz.distance(PUMP_POS) < 9.0
        && tractor.fuel < FUEL_CAPACITY - 0.5
    {
        Some(Action::Refuel)
    } else if me.distance(tractor_xz) < 3.8 {
        Some(Action::Enter)
    } else {
        None
    };

    let missing_fuel = FUEL_CAPACITY - tractor.fuel;
    prompt.0 = action.as_ref().map(|a| match a {
        Action::Exit => "[E] Coboară din tractor".to_string(),
        Action::Enter => "[E] Urcă în tractor".to_string(),
        Action::Unload => format!("[E] Descarcă {} kg de grâu în siloz", tractor.bin_kg),
        Action::Sell => format!(
            "[E] Vinde {} kg de grâu pentru {} monede (100 kg = {}, {})",
            economy.silo_kg,
            economy.grain_value(economy.silo_kg),
            economy.grain_value(100),
            economy.trend()
        ),
        Action::Refuel => format!(
            "[E] Alimentează tractorul: {:.0} L pentru {:.0} monede",
            missing_fuel,
            missing_fuel * FUEL_PRICE_PER_LITRE
        ),
    });

    if !keys.just_pressed(KeyCode::KeyE) {
        return;
    }
    match action {
        Some(Action::Exit) => {
            driving.0 = false;
            let left = ttf.rotation * Vec3::NEG_X;
            let mut spot = (ttf.translation + left * 2.3).xz();
            colliders.resolve(&mut spot, 0.4);
            ptf.translation = Vec3::new(spot.x, terrain.height_at(spot), spot.y);
            **pvis = Visibility::Visible;
            rig.distance = 6.0;
        }
        Some(Action::Enter) => {
            driving.0 = true;
            **pvis = Visibility::Hidden;
            rig.distance = 11.0;
        }
        Some(Action::Unload) => {
            economy.delivered_kg += tractor.bin_kg;
            economy.silo_kg += tractor.bin_kg;
            toast.show(format!(
                "Ai descărcat {} kg. În siloz: {} kg",
                tractor.bin_kg, economy.silo_kg
            ));
            tractor.bin_kg = 0;
        }
        Some(Action::Sell) => {
            let kg = economy.silo_kg;
            let earned = economy.sell_silo();
            toast.show(format!("Ai vândut {kg} kg pentru {earned} monede"));
        }
        Some(Action::Refuel) => {
            economy.coins -= (missing_fuel * FUEL_PRICE_PER_LITRE).round() as i64;
            tractor.fuel = FUEL_CAPACITY;
            toast.show("Rezervor plin");
        }
        None => {}
    }
}

fn follow_camera(
    rig: Res<CameraRig>,
    driving: Res<Driving>,
    terrain: Res<Terrain>,
    player: Single<&Transform, (With<Player>, Without<MainCamera>, Without<Tractor>)>,
    tractor: Single<&Transform, (With<Tractor>, Without<MainCamera>)>,
    mut camera: Single<&mut Transform, With<MainCamera>>,
) {
    let target = if driving.0 {
        tractor.translation + Vec3::Y * 2.2
    } else {
        player.translation + Vec3::Y * 1.6
    };
    let offset = Vec3::new(
        rig.pitch.cos() * rig.yaw.sin(),
        rig.pitch.sin(),
        rig.pitch.cos() * rig.yaw.cos(),
    ) * rig.distance;
    let mut eye = target + offset;
    // Never under the ground.
    eye.y = eye.y.max(terrain.height_at(eye.xz()) + 0.5);
    **camera = Transform::from_translation(eye).looking_at(target, Vec3::Y);
}
