//! The tractor: an arcade raycast-style vehicle on the height grid, with an implement on the hitch
//! (plough, seeder or harvester; T switches, Q lowers it), a grain bin and a fuel tank.
//! Ported from `ALIVehicle` + `ALITractor` (UE used per-wheel ray suspension; here each wheel samples the
//! ground height, the body follows them on a spring, and slopes pull the tractor downhill).

use bevy::prelude::*;

use crate::farm::{Economy, Farm, SEED_COST, Tool, Worked};
use crate::player::{Driving, Toast};
use crate::scenery::Colliders;
use crate::valley::{RADIUS, Terrain};

pub const BIN_CAPACITY_KG: u32 = 2000;
pub const FUEL_CAPACITY: f32 = 60.0;
const ROAD_MAX_SPEED: f32 = 32.0 / 3.6;
const TURBO_MAX_SPEED: f32 = 48.0 / 3.6;
const WORKING_MAX_SPEED: f32 = 14.0 / 3.6;
const LIMP_MAX_SPEED: f32 = 1.5;
const REVERSE_MAX_SPEED: f32 = 3.0;
const ENGINE_ACCEL: f32 = 3.0;
const BRAKE_DECEL: f32 = 9.0;
const WHEELBASE: f32 = 2.4;
const TRACK: f32 = 1.9;
const MAX_STEER: f32 = 0.6;
const HITCH_Z: f32 = 2.6;

#[derive(Component)]
pub struct Tractor {
    pub speed: f32,
    pub steer: f32,
    pub yaw: f32,
    pub vel_y: f32,
    pub tool: Tool,
    pub lowered: bool,
    pub bin_kg: u32,
    pub fuel: f32,
    pub wheel_turn: f32,
    /// Shift held while driving: arcade boost (faster, thirstier).
    pub turbo: bool,
}

#[derive(Component)]
struct Wheel {
    front: bool,
    radius: f32,
}

/// The implement on the hitch; its children are the three tools, only the active one is shown.
#[derive(Component)]
struct Implement;

#[derive(Component)]
struct ToolModel(Tool);

/// The tractor's per-frame systems (missions run after them).
#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct TractorSystems;

pub struct TractorPlugin;

impl Plugin for TractorPlugin {
    fn build(&self, app: &mut App) {
        app.add_systems(Startup, spawn_tractor).add_systems(
            Update,
            (drive, work_the_ground, animate_parts)
                .chain()
                .in_set(TractorSystems),
        );
    }
}

fn spawn_tractor(
    mut commands: Commands,
    terrain: Res<Terrain>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let start = Vec2::new(2.0, 7.0);
    let yaw = -std::f32::consts::FRAC_PI_2; // facing +X, toward the east end of the main road
    let mut mat = |r: f32, g: f32, b: f32, rough: f32, metal: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: rough,
            metallic: metal,
            ..default()
        })
    };
    let paint = mat(0.78, 0.18, 0.10, 0.4, 0.2);
    let dark = mat(0.12, 0.12, 0.13, 0.6, 0.3);
    let tyre = mat(0.06, 0.06, 0.06, 0.95, 0.0);
    let rim = mat(0.85, 0.75, 0.2, 0.5, 0.4);
    let steel = mat(0.55, 0.56, 0.58, 0.35, 0.8);
    let seeder_paint = mat(0.15, 0.35, 0.62, 0.5, 0.2);
    let glass = materials.add(StandardMaterial {
        base_color: Color::srgba(0.6, 0.75, 0.85, 0.35),
        alpha_mode: AlphaMode::Blend,
        perceptual_roughness: 0.05,
        ..default()
    });
    let wheel_mesh = meshes.add(Cylinder::new(1.0, 1.0));
    let hub_mesh = meshes.add(Cylinder::new(0.55, 1.02));

    let y = terrain.height_at(start);
    let mut root = commands.spawn((
        Tractor {
            speed: 0.0,
            steer: 0.0,
            yaw,
            vel_y: 0.0,
            tool: Tool::Plough,
            lowered: false,
            bin_kg: 0,
            fuel: FUEL_CAPACITY,
            wheel_turn: 0.0,
            turbo: false,
        },
        Transform::from_xyz(start.x, y, start.y).with_rotation(Quat::from_rotation_y(yaw)),
        Visibility::Visible,
    ));
    root.with_children(|t| {
        // Chassis and engine hood (front is -Z).
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(0.9, 0.6, 3.4))),
            MeshMaterial3d(dark.clone()),
            Transform::from_xyz(0.0, 0.75, -0.3),
        ));
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(1.05, 0.85, 2.0))),
            MeshMaterial3d(paint.clone()),
            Transform::from_xyz(0.0, 1.3, -1.1),
        ));
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(1.1, 0.2, 0.15))),
            MeshMaterial3d(steel.clone()),
            Transform::from_xyz(0.0, 1.0, -2.1),
        ));
        // Exhaust pipe.
        t.spawn((
            Mesh3d(meshes.add(Cylinder::new(0.06, 1.0))),
            MeshMaterial3d(dark.clone()),
            Transform::from_xyz(0.35, 2.1, -1.6),
        ));
        // Cabin: floor, glass box, roof, mudguards.
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(1.5, 0.3, 1.5))),
            MeshMaterial3d(paint.clone()),
            Transform::from_xyz(0.0, 1.15, 0.6),
        ));
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(1.4, 1.3, 1.4))),
            MeshMaterial3d(glass),
            Transform::from_xyz(0.0, 1.95, 0.6),
        ));
        t.spawn((
            Mesh3d(meshes.add(Cuboid::new(1.6, 0.12, 1.6))),
            MeshMaterial3d(paint.clone()),
            Transform::from_xyz(0.0, 2.65, 0.6),
        ));
        for side in [-1.0, 1.0] {
            t.spawn((
                Mesh3d(meshes.add(Cuboid::new(0.55, 0.08, 1.6))),
                MeshMaterial3d(paint.clone()),
                Transform::from_xyz(side * 0.98, 1.62, 0.9),
            ));
            // Cabin pillars.
            for z in [-0.08, 1.28] {
                t.spawn((
                    Mesh3d(meshes.add(Cuboid::new(0.07, 1.3, 0.07))),
                    MeshMaterial3d(dark.clone()),
                    Transform::from_xyz(side * 0.68, 1.95, z),
                ));
            }
        }
        // Wheels: big at the back, small steering wheels at the front.
        for (front, x, z, r, w) in [(false, 0.98, 0.9, 0.82, 0.5), (true, 0.82, -1.5, 0.5, 0.32)] {
            for side in [-1.0, 1.0] {
                t.spawn((
                    Wheel { front, radius: r },
                    Transform::from_xyz(side * x, r, z),
                    Visibility::Inherited,
                    children![
                        (
                            Mesh3d(wheel_mesh.clone()),
                            MeshMaterial3d(tyre.clone()),
                            Transform::from_rotation(Quat::from_rotation_z(
                                std::f32::consts::FRAC_PI_2
                            ))
                            .with_scale(Vec3::new(r, w, r)),
                        ),
                        (
                            Mesh3d(hub_mesh.clone()),
                            MeshMaterial3d(rim.clone()),
                            Transform::from_rotation(Quat::from_rotation_z(
                                std::f32::consts::FRAC_PI_2
                            ))
                            .with_scale(Vec3::new(r, w, r)),
                        ),
                        // A tread block, so you can see the wheel turn.
                        (
                            Mesh3d(meshes.add(Cuboid::new(w * 1.04, 0.12, 0.2))),
                            MeshMaterial3d(dark.clone()),
                            Transform::from_xyz(0.0, r - 0.03, 0.0),
                        ),
                    ],
                ));
            }
        }
        // The implement on the three-point hitch.
        t.spawn((
            Implement,
            Transform::from_xyz(0.0, 0.6, HITCH_Z),
            Visibility::Inherited,
        ))
        .with_children(|imp| {
            imp.spawn((
                Mesh3d(meshes.add(Cuboid::new(0.2, 0.2, 1.2))),
                MeshMaterial3d(steel.clone()),
                Transform::from_xyz(0.0, 0.3, -0.6),
            ));
            // Plough: a beam with five angled shares.
            imp.spawn((
                ToolModel(Tool::Plough),
                Transform::default(),
                Visibility::Inherited,
            ))
            .with_children(|p| {
                p.spawn((
                    Mesh3d(meshes.add(Cuboid::new(2.8, 0.18, 0.18))),
                    MeshMaterial3d(paint.clone()),
                    Transform::from_xyz(0.0, 0.35, 0.0),
                ));
                for i in 0..5 {
                    let x = -1.1 + i as f32 * 0.55;
                    p.spawn((
                        Mesh3d(meshes.add(Cuboid::new(0.08, 0.55, 0.5))),
                        MeshMaterial3d(steel.clone()),
                        Transform::from_xyz(x, 0.05, 0.1 + i as f32 * 0.08)
                            .with_rotation(Quat::from_rotation_y(0.5)),
                    ));
                }
            });
            // Seeder: a hopper over a row of coulters.
            imp.spawn((
                ToolModel(Tool::Seeder),
                Transform::default(),
                Visibility::Hidden,
            ))
            .with_children(|p| {
                p.spawn((
                    Mesh3d(meshes.add(Cuboid::new(2.9, 0.7, 0.8))),
                    MeshMaterial3d(seeder_paint.clone()),
                    Transform::from_xyz(0.0, 0.6, 0.2),
                ));
                p.spawn((
                    Mesh3d(meshes.add(Cuboid::new(3.0, 0.1, 0.15))),
                    MeshMaterial3d(steel.clone()),
                    Transform::from_xyz(0.0, 0.05, 0.4),
                ));
            });
            // Harvester header: wide table with a reel.
            imp.spawn((
                ToolModel(Tool::Harvester),
                Transform::default(),
                Visibility::Hidden,
            ))
            .with_children(|p| {
                p.spawn((
                    Mesh3d(meshes.add(Cuboid::new(3.2, 0.25, 1.3))),
                    MeshMaterial3d(paint.clone()),
                    Transform::from_xyz(0.0, 0.1, 0.5),
                ));
                p.spawn((
                    Mesh3d(meshes.add(Cylinder::new(0.32, 3.1))),
                    MeshMaterial3d(rim.clone()),
                    Transform::from_xyz(0.0, 0.6, 0.7)
                        .with_rotation(Quat::from_rotation_z(std::f32::consts::FRAC_PI_2)),
                ));
            });
        });
    });
}

/// Four wheel contact points in tractor space (x, z): rear left/right, front left/right.
const CONTACTS: [Vec2; 4] = [
    Vec2::new(-TRACK * 0.5, 0.9),
    Vec2::new(TRACK * 0.5, 0.9),
    Vec2::new(-0.82, -1.5),
    Vec2::new(0.82, -1.5),
];

fn drive(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    driving: Res<Driving>,
    terrain: Res<Terrain>,
    colliders: Res<Colliders>,
    mut toast: ResMut<Toast>,
    mut tractor: Single<(&mut Tractor, &mut Transform)>,
) {
    let dt = time.delta_secs().min(0.05);
    let (t, tf) = &mut *tractor;
    let (mut throttle, mut steer_input, mut handbrake): (f32, f32, bool) = (0.0, 0.0, false);
    if driving.0 {
        if keys.pressed(KeyCode::KeyW) {
            throttle += 1.0;
        }
        if keys.pressed(KeyCode::KeyS) {
            throttle -= 1.0;
        }
        if keys.pressed(KeyCode::KeyA) {
            steer_input += 1.0;
        }
        if keys.pressed(KeyCode::KeyD) {
            steer_input -= 1.0;
        }
        handbrake = keys.pressed(KeyCode::Space);
        t.turbo = keys.pressed(KeyCode::ShiftLeft) && throttle > 0.0 && !t.lowered && t.fuel > 0.0;
        if keys.just_pressed(KeyCode::KeyT) {
            t.tool = t.tool.next();
            toast.show(format!("Unealtă: {}", t.tool.name()));
        }
        if keys.just_pressed(KeyCode::KeyQ) {
            t.lowered = !t.lowered;
            toast.show(if t.lowered {
                "Unealta coborâtă: lucrează la viteză mică"
            } else {
                "Unealta ridicată"
            });
        }
    }

    let pos = tf.translation.xz();
    let (grip, drag) = terrain.traction_at(pos);
    let forward = Vec3::new(-t.yaw.sin(), 0.0, -t.yaw.cos());

    // Engine, brakes and limits.
    if t.fuel <= 0.0 {
        t.fuel = 0.0;
    }
    let max_forward = if t.fuel <= 0.0 {
        LIMP_MAX_SPEED
    } else if t.lowered {
        WORKING_MAX_SPEED
    } else if t.turbo {
        TURBO_MAX_SPEED
    } else {
        ROAD_MAX_SPEED
    };
    let mut accel = 0.0;
    if throttle > 0.0 {
        accel = if t.speed < -0.2 {
            BRAKE_DECEL
        } else {
            ENGINE_ACCEL * grip.min(1.0) * if t.turbo { 1.8 } else { 1.0 }
        };
    } else if throttle < 0.0 {
        accel = if t.speed > 0.2 {
            -BRAKE_DECEL
        } else {
            -ENGINE_ACCEL * 0.7
        };
    }
    // Slopes pull the tractor downhill; rolling drag and engine braking slow it when coasting.
    let pitch_slope = {
        let ahead = pos + forward.xz() * 1.2;
        let behind = pos - forward.xz() * 1.2;
        (terrain.height_at(ahead) - terrain.height_at(behind)) / 2.4
    };
    accel -= 9.81 * pitch_slope / (1.0 + pitch_slope * pitch_slope).sqrt();
    let resist = drag * 9.81 + if throttle == 0.0 { 0.8 } else { 0.0 } + 0.02 * t.speed.abs();
    t.speed += accel * dt;
    t.speed -= t.speed.signum() * (resist * dt).min(t.speed.abs());
    if handbrake {
        t.speed -= t.speed.signum() * (BRAKE_DECEL * 1.2 * dt).min(t.speed.abs());
    }
    t.speed = t.speed.max(-REVERSE_MAX_SPEED);
    // Over the limit (implement just lowered, downhill): ease back instead of snapping.
    if t.speed > max_forward {
        t.speed = (t.speed - 4.0 * dt).max(max_forward);
    }

    // Steering: less lock at speed, on slippery ground the front wheels grip less.
    let lock = MAX_STEER / (1.0 + t.speed.abs() * 0.08);
    let target = steer_input * lock;
    t.steer += (target - t.steer).clamp(-2.5 * dt, 2.5 * dt);
    t.yaw += t.speed * t.steer.tan() / WHEELBASE * grip.min(1.0) * dt;

    // Fuel: idle plus throttle, more with a lowered implement.
    if driving.0 {
        let turbo = if t.turbo { 0.12 } else { 0.0 };
        t.fuel -= (0.01 + 0.06 * throttle.abs() + turbo + if t.lowered { 0.03 } else { 0.0 }) * dt;
    }

    let forward = Vec3::new(-t.yaw.sin(), 0.0, -t.yaw.cos());
    let mut next = pos + forward.xz() * t.speed * dt;
    if colliders.resolve(&mut next, 1.7) {
        t.speed *= -0.25;
    }
    if next.length() > RADIUS * 0.95 {
        next = next.clamp_length_max(RADIUS * 0.95);
        t.speed *= 0.5;
    }

    // Suspension: the body follows the four wheel contacts on a spring.
    let yaw_q = Quat::from_rotation_y(t.yaw);
    let h: Vec<f32> = CONTACTS
        .iter()
        .map(|c| terrain.height_at(next + (yaw_q * Vec3::new(c.x, 0.0, c.y)).xz()))
        .collect();
    let rear = (h[0] + h[1]) * 0.5;
    let front = (h[2] + h[3]) * 0.5;
    let left = (h[0] + h[2]) * 0.5;
    let right = (h[1] + h[3]) * 0.5;
    let ground = (rear + front) * 0.5;
    let pitch = ((front - rear) / WHEELBASE).atan();
    let roll = ((right - left) / TRACK).atan();

    let mut y = tf.translation.y;
    if y > ground + 0.05 {
        // In the air (over a crest): fall.
        t.vel_y -= 9.81 * dt;
        y += t.vel_y * dt;
    }
    if y <= ground + 0.05 {
        // Crest launch: if the ground drops away faster than gravity, keep the vertical speed.
        t.vel_y = ((ground - tf.translation.y) / dt.max(0.001)).clamp(-30.0, 6.0);
        y = y + (ground - y) * (dt * 18.0).min(1.0);
        if y < ground {
            y = ground;
        }
    }
    tf.translation = Vec3::new(next.x, y, next.y);
    let target_rot = yaw_q * Quat::from_rotation_x(pitch) * Quat::from_rotation_z(roll);
    tf.rotation = tf.rotation.slerp(target_rot, (dt * 10.0).min(1.0));
    t.wheel_turn += t.speed * dt;
}

/// The lowered implement works the patches it passes over (three points across its width).
fn work_the_ground(
    mut farm: ResMut<Farm>,
    mut economy: ResMut<Economy>,
    mut toast: ResMut<Toast>,
    mut last_full_warning: Local<f32>,
    time: Res<Time>,
    tractor: Single<(&mut Tractor, &Transform)>,
) {
    let (mut t, tf) = tractor.into_inner();
    *last_full_warning -= time.delta_secs();
    if !t.lowered || t.speed.abs() < 0.2 {
        return;
    }
    for x in [-1.1, 0.0, 1.1] {
        let p = (tf.translation + tf.rotation * Vec3::new(x, 0.0, HITCH_Z + 0.3)).xz();
        if t.tool == Tool::Harvester && t.bin_kg >= BIN_CAPACITY_KG {
            if *last_full_warning <= 0.0 && farm.would_work(p, Tool::Harvester) {
                toast.show("Buncărul e plin: du grâul la siloz");
                *last_full_warning = 4.0;
            }
            continue;
        }
        match farm.apply_at(p, t.tool) {
            Some(Worked::Harvested(kg)) => t.bin_kg = (t.bin_kg + kg).min(BIN_CAPACITY_KG),
            Some(Worked::Changed) if t.tool == Tool::Seeder => economy.coins -= SEED_COST,
            _ => {}
        }
    }
}

fn animate_parts(
    time: Res<Time>,
    tractor: Single<&Tractor>,
    mut wheels: Query<(&Wheel, &mut Transform), (Without<Implement>, Without<ToolModel>)>,
    mut implement: Single<&mut Transform, (With<Implement>, Without<Wheel>)>,
    mut tools: Query<(&ToolModel, &mut Visibility)>,
) {
    let dt = time.delta_secs();
    for (wheel, mut tf) in &mut wheels {
        let spin = Quat::from_rotation_x(-tractor.wheel_turn / wheel.radius);
        let steer = if wheel.front {
            Quat::from_rotation_y(tractor.steer)
        } else {
            Quat::IDENTITY
        };
        tf.rotation = steer * spin;
    }
    let target = if tractor.lowered { 0.05 } else { 0.6 };
    implement.translation.y += (target - implement.translation.y) * (dt * 6.0).min(1.0);
    for (model, mut vis) in &mut tools {
        *vis = if model.0 == tractor.tool {
            Visibility::Inherited
        } else {
            Visibility::Hidden
        };
    }
}
