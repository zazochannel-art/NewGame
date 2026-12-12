//! Everything around the fields: the terrain mesh, water, sun and sky (day/night), the grain silo,
//! the barn and farmhouse, the fuel pump by the yard road, and a forest on the valley slopes.

use bevy::light::CascadeShadowConfigBuilder;
use bevy::prelude::*;

use crate::farm::Economy;
use crate::noise::{rand01, smoothstep};
use crate::valley::{self, RADIUS, Terrain, WATER_LEVEL};

/// Ground positions of fixed buildings (x, z), from the UE layout (cm / 100).
pub const SILO_POS: Vec2 = Vec2::new(-15.0, 15.0);
pub const PUMP_POS: Vec2 = Vec2::new(7.0, -5.0);
pub const BARN_POS: Vec2 = Vec2::new(12.0, -14.0);
pub const HOUSE_POS: Vec2 = Vec2::new(-13.0, -12.0);

/// Round obstacles the player and the tractor bump into: (centre, radius).
#[derive(Resource, Default)]
pub struct Colliders(pub Vec<(Vec2, f32)>);

impl Colliders {
    /// Push a circle of `radius` at `p` out of every obstacle. Returns whether it hit something.
    pub fn resolve(&self, p: &mut Vec2, radius: f32) -> bool {
        let mut hit = false;
        for &(c, r) in &self.0 {
            let d = *p - c;
            let min = r + radius;
            if d.length_squared() < min * min {
                let len = d.length().max(0.001);
                *p = c + d / len * min;
                hit = true;
            }
        }
        hit
    }
}

#[derive(Component)]
struct Sun;

pub struct SceneryPlugin;

impl Plugin for SceneryPlugin {
    fn build(&self, app: &mut App) {
        app.insert_resource(ClearColor(Color::srgb(0.55, 0.72, 0.92)))
            .init_resource::<Colliders>()
            .add_systems(Startup, spawn_scenery)
            .add_systems(Update, day_night);
    }
}

fn spawn_scenery(
    mut commands: Commands,
    terrain: Res<Terrain>,
    mut colliders: ResMut<Colliders>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    // Ground.
    commands.spawn((
        Mesh3d(meshes.add(terrain.build_mesh())),
        MeshMaterial3d(materials.add(StandardMaterial {
            base_color: Color::WHITE,
            perceptual_roughness: 0.95,
            ..default()
        })),
    ));
    // Lake water around the valley.
    commands.spawn((
        Mesh3d(meshes.add(Plane3d::default().mesh().size(1200.0, 1200.0))),
        MeshMaterial3d(materials.add(StandardMaterial {
            base_color: Color::srgba(0.12, 0.38, 0.55, 0.85),
            perceptual_roughness: 0.08,
            alpha_mode: AlphaMode::Blend,
            ..default()
        })),
        Transform::from_xyz(0.0, WATER_LEVEL, 0.0),
    ));

    // Sun.
    commands.spawn((
        Sun,
        DirectionalLight {
            illuminance: 12_000.0,
            shadow_maps_enabled: true,
            ..default()
        },
        Transform::default(),
        CascadeShadowConfigBuilder {
            first_cascade_far_bound: 25.0,
            maximum_distance: 260.0,
            ..default()
        }
        .build(),
    ));
    commands.insert_resource(GlobalAmbientLight {
        color: Color::srgb(0.75, 0.82, 1.0),
        brightness: 600.0,
        ..default()
    });

    let mut mat = |r: f32, g: f32, b: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: 0.8,
            ..default()
        })
    };
    let metal = mat(0.72, 0.74, 0.76);
    let red_wood = mat(0.62, 0.16, 0.12);
    let white = mat(0.92, 0.90, 0.85);
    let roof = mat(0.25, 0.25, 0.28);
    let wood = mat(0.45, 0.30, 0.18);
    let leaves = [
        mat(0.18, 0.38, 0.14),
        mat(0.22, 0.44, 0.16),
        mat(0.15, 0.32, 0.15),
    ];
    let pump_red = mat(0.80, 0.12, 0.10);
    let ground = |p: Vec2| terrain.height_at(p);

    // Grain silo (the grain buyer) in the north-west corner of the yard.
    let y = ground(SILO_POS);
    commands.spawn((
        Mesh3d(meshes.add(Cylinder::new(3.2, 11.0))),
        MeshMaterial3d(metal.clone()),
        Transform::from_xyz(SILO_POS.x, y + 5.5, SILO_POS.y),
        children![(
            Mesh3d(meshes.add(Cone {
                radius: 3.4,
                height: 2.4
            })),
            MeshMaterial3d(roof.clone()),
            Transform::from_xyz(0.0, 6.7, 0.0),
        )],
    ));
    colliders.0.push((SILO_POS, 3.3));

    // Barn and farmhouse (boxes with a pitched roof).
    let mut building =
        |pos: Vec2, size: Vec3, wall: &Handle<StandardMaterial>, colliders: &mut Colliders| {
            let y = ground(pos);
            let roof_mesh = meshes.add(Cuboid::new(size.x * 1.08, 0.25, size.z * 0.62));
            let lean = 0.62;
            commands.spawn((
                Mesh3d(meshes.add(Cuboid::from_size(size))),
                MeshMaterial3d(wall.clone()),
                Transform::from_xyz(pos.x, y + size.y * 0.5, pos.y),
                children![
                    (
                        Mesh3d(roof_mesh.clone()),
                        MeshMaterial3d(roof.clone()),
                        Transform::from_xyz(0.0, size.y * 0.5 + size.z * 0.2, size.z * 0.24)
                            .with_rotation(Quat::from_rotation_x(lean)),
                    ),
                    (
                        Mesh3d(roof_mesh),
                        MeshMaterial3d(roof.clone()),
                        Transform::from_xyz(0.0, size.y * 0.5 + size.z * 0.2, -size.z * 0.24)
                            .with_rotation(Quat::from_rotation_x(-lean)),
                    ),
                ],
            ));
            // Two circles cover a box well enough for bumping into it.
            let r = size.z * 0.5;
            colliders.0.push((pos + Vec2::X * (size.x * 0.5 - r), r));
            colliders.0.push((pos - Vec2::X * (size.x * 0.5 - r), r));
        };
    building(
        BARN_POS,
        Vec3::new(12.0, 6.0, 8.0),
        &red_wood,
        &mut colliders,
    );
    building(HOUSE_POS, Vec3::new(9.0, 4.5, 7.0), &white, &mut colliders);

    // Fuel pump by the yard road.
    let y = ground(PUMP_POS);
    commands.spawn((
        Mesh3d(meshes.add(Cuboid::new(0.7, 1.8, 0.5))),
        MeshMaterial3d(pump_red),
        Transform::from_xyz(PUMP_POS.x, y + 0.9, PUMP_POS.y),
        children![(
            Mesh3d(meshes.add(Cuboid::new(0.5, 0.35, 0.52))),
            MeshMaterial3d(white.clone()),
            Transform::from_xyz(0.0, 0.5, 0.0),
        )],
    ));
    colliders.0.push((PUMP_POS, 0.5));

    // Forest on the slopes and scattered trees on the meadows (never on roads, the yard or fields).
    let trunk = meshes.add(Cylinder::new(0.22, 2.4));
    let crowns = [
        meshes.add(Cone {
            radius: 1.9,
            height: 5.5,
        }),
        meshes.add(Sphere::new(2.2).mesh().ico(2).unwrap()),
    ];
    let mut placed = 0;
    for i in 0..4000 {
        if placed >= 700 {
            break;
        }
        let seed = i as i64 * 5 + 11;
        let p = (Vec2::new(rand01(seed), rand01(seed + 1)) * 2.0 - 1.0) * RADIUS;
        let h = terrain.height_at(p);
        if h < WATER_LEVEL + 1.0 || h > 34.0 || terrain.normal_at(p).y < 0.8 {
            continue;
        }
        let blocked = valley::road_weight(p) > 0.0
            || valley::yard_weight(p) > 0.0
            || valley::field_weight(p) > 0.0
            || valley::road_weight(p + Vec2::X * 3.0) > 0.0
            || valley::road_weight(p - Vec2::X * 3.0) > 0.0
            || valley::road_weight(p + Vec2::Y * 3.0) > 0.0
            || valley::road_weight(p - Vec2::Y * 3.0) > 0.0
            // Keep the farm (yard and the four fields) open, so the tractor has room to turn.
            || p.x.abs().max(p.y.abs()) < valley::FIELD_OFFSET + valley::FIELD_SIZE * 0.5 + 10.0;
        // Dense in the forest belt on the rim, rare on the open floor.
        let density = 0.08 + 0.92 * smoothstep(0.35, 0.6, p.length() / RADIUS);
        if blocked || rand01(seed + 2) > density {
            continue;
        }
        let scale = 0.7 + rand01(seed + 3) * 0.7;
        let pine = rand01(seed + 4) < 0.6;
        let crown = if pine {
            crowns[0].clone()
        } else {
            crowns[1].clone()
        };
        let crown_y = if pine { 4.3 } else { 4.0 };
        commands.spawn((
            Mesh3d(trunk.clone()),
            MeshMaterial3d(wood.clone()),
            Transform::from_xyz(p.x, h + 1.2 * scale, p.y).with_scale(Vec3::splat(scale)),
            children![(
                Mesh3d(crown),
                MeshMaterial3d(leaves[i % 3].clone()),
                Transform::from_xyz(0.0, crown_y - 1.2, 0.0),
            )],
        ));
        colliders.0.push((p, 0.35 * scale));
        placed += 1;
    }
}

/// Sun arc and sky colour from the in-game hour (night 21:00 - 5:00 like the UE defaults).
fn day_night(
    economy: Res<Economy>,
    mut sun: Single<(&mut Transform, &mut DirectionalLight), With<Sun>>,
    mut ambient: ResMut<GlobalAmbientLight>,
    mut clear: ResMut<ClearColor>,
) {
    let hour = economy.hour_of_day();
    // 6:00 sunrise in the east (+X), 18:00 sunset in the west.
    let angle = (hour - 6.0) / 12.0 * std::f32::consts::PI;
    let elevation = angle.sin();
    let dir = Vec3::new(angle.cos(), elevation.max(-0.2), 0.35).normalize();
    let (tf, light) = &mut *sun;
    **tf = Transform::from_translation(dir * 100.0).looking_at(Vec3::ZERO, Vec3::Y);
    let day = smoothstep(-0.1, 0.25, elevation);
    let dusk = smoothstep(0.45, 0.0, elevation.abs()) * smoothstep(-0.15, 0.05, elevation);
    light.illuminance = 300.0 + 14_000.0 * day;
    light.color = Color::srgb(1.0, 0.85 + 0.15 * (1.0 - dusk), 0.7 + 0.3 * (1.0 - dusk));
    ambient.brightness = 120.0 + 600.0 * day;
    let night_sky = Vec3::new(0.03, 0.05, 0.12);
    let day_sky = Vec3::new(0.55, 0.72, 0.92);
    let dusk_sky = Vec3::new(0.90, 0.55, 0.35);
    let sky = night_sky.lerp(day_sky, day).lerp(dusk_sky, dusk * 0.6);
    clear.0 = Color::srgb(sky.x, sky.y, sky.z);
}
