//! The world: the house (layout, collision, hiding spots), its materials and objects, the garden and the
//! lights.

pub mod house;
pub mod materials;
pub mod objects;

use bevy::camera::visibility::RenderLayers;
use bevy::light::{CascadeShadowConfigBuilder, NotShadowCaster};
use bevy::prelude::*;
use std::path::PathBuf;

use house::{GARDEN_START, HOLE_X, Level, WALL_HEIGHT};
use objects::{HousePart, box_mesh, spawn_parts};

/// Where `assets/` is (next to the executable, or the crate folder when run with cargo).
#[derive(Resource, Clone)]
pub struct AssetRoot(pub PathBuf);

impl AssetRoot {
    pub fn find() -> Self {
        let mut candidates = Vec::new();
        if let Ok(dir) = std::env::var("BEVY_ASSET_ROOT") {
            candidates.push(PathBuf::from(dir));
        }
        if let Ok(dir) = std::env::var("CARGO_MANIFEST_DIR") {
            candidates.push(PathBuf::from(dir));
        }
        if let Some(dir) = std::env::current_exe().ok().and_then(|p| p.parent().map(PathBuf::from)) {
            // target/release/x.exe -> the crate folder two levels up holds assets/.
            candidates.extend(dir.ancestors().take(3).map(PathBuf::from));
        }
        if let Ok(dir) = std::env::current_dir() {
            candidates.push(dir);
        }
        let root = candidates
            .into_iter()
            .find(|d| d.join("assets").is_dir())
            .unwrap_or_else(|| PathBuf::from("."));
        Self(root.join("assets"))
    }
}

/// The sun, kept so graphics settings can change its shadows.
#[derive(Component)]
pub struct Sun;

/// Room lamps (point lights).
#[derive(Component)]
pub struct Lamp;

pub struct WorldPlugin;

impl Plugin for WorldPlugin {
    fn build(&self, app: &mut App) {
        app.insert_resource(Level::build()).add_systems(Startup, setup);
    }
}

fn setup(
    mut commands: Commands,
    level: Res<Level>,
    root: Res<AssetRoot>,
    assets: Res<AssetServer>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut images: ResMut<Assets<Image>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    // The cartoon look is the default; LI_STYLE=realistic gives the textured, PBR rooms.
    let mats = if std::env::var("LI_STYLE").is_ok_and(|v| v == "realistic") {
        materials::build(&mut images, &mut materials, &assets)
    } else {
        materials::build_cartoon(&mut materials)
    };
    spawn_parts(&mut commands, &level, &mats, &mut meshes, &assets, &root.0);

    // Floors (thin slabs just under y = 0, UVs in metres) and a ceiling that only faces down, so the camera
    // sees into the rooms from above but the rooms look closed from inside.
    let mut slab = |min: Vec2, max: Vec2, mat: Handle<StandardMaterial>, y0: f32, y1: f32| {
        let size = Vec3::new(max.x - min.x, y1 - y0, max.y - min.y);
        let at = Vec3::new((min.x + max.x) * 0.5, (y0 + y1) * 0.5, (min.y + max.y) * 0.5);
        commands.spawn((HousePart, Mesh3d(meshes.add(box_mesh(size, at, true))), MeshMaterial3d(mat), Transform::from_translation(at)));
    };
    slab(Vec2::new(-8.0, -6.0), Vec2::new(0.0, 0.0), mats.tiles.clone(), -0.02, 0.0);
    slab(Vec2::new(-8.0, 0.0), Vec2::new(0.0, 6.0), mats.carpet.clone(), -0.02, 0.0);
    slab(Vec2::new(0.0, -6.0), Vec2::new(8.0, 6.0), mats.boards.clone(), -0.02, 0.0);
    slab(Vec2::new(-40.0, -40.0), Vec2::new(40.0, 40.0), mats.grass.clone(), -0.06, -0.025);
    commands.spawn((
        HousePart,
        NotShadowCaster,
        Mesh3d(meshes.add(Plane3d::new(Vec3::NEG_Y, Vec2::new(8.1, 6.1)).mesh())),
        MeshMaterial3d(mats.get(materials::Mat::Wall)),
        Transform::from_xyz(0.0, WALL_HEIGHT, 0.0),
    ));

    // A shadow-only roof: on render layer 1, which no camera draws but the sun does, so the rooms are not
    // flooded with sunlight through the (one-sided) ceiling while the camera still looks in from above.
    commands.spawn((
        HousePart,
        RenderLayers::layer(1),
        Mesh3d(meshes.add(Cuboid::new(16.4, 0.1, 12.4))),
        MeshMaterial3d(mats.get(materials::Mat::Wall)),
        Transform::from_xyz(0.0, WALL_HEIGHT + 0.06, 0.0),
    ));

    garden(&mut commands, &mut meshes, &mut materials);

    // Sun low in the west-south-west, shining through the kitchen window side; soft sky light.
    commands.spawn((
        Sun,
        RenderLayers::from_layers(&[0, 1]),
        DirectionalLight { illuminance: 12_000.0, color: Color::srgb(1.0, 0.95, 0.85), shadow_maps_enabled: true, ..default() },
        Transform::from_xyz(-9.0, 12.0, 7.0).looking_at(Vec3::ZERO, Vec3::Y),
        CascadeShadowConfigBuilder { num_cascades: 3, first_cascade_far_bound: 3.0, maximum_distance: 30.0, ..default() }.build(),
    ));
    commands.insert_resource(GlobalAmbientLight { color: Color::srgb(0.85, 0.9, 1.0), brightness: 350.0, ..default() });
    // A warm lamp in each room, with a glowing shade under the ceiling.
    let shade = meshes.add(Sphere::new(0.18).mesh().uv(24, 12));
    let glow = materials.add(StandardMaterial { base_color: Color::srgb(1.0, 0.92, 0.75), emissive: LinearRgba::rgb(8.0, 6.5, 4.0), ..default() });
    for p in [Vec3::new(-4.0, 2.3, -3.0), Vec3::new(-4.0, 2.3, 3.0), Vec3::new(4.0, 2.3, -2.5), Vec3::new(4.5, 2.3, 3.0)] {
        commands.spawn((
            Lamp,
            PointLight { color: Color::srgb(1.0, 0.85, 0.65), intensity: 180_000.0, range: 9.0, radius: 0.15, shadow_maps_enabled: false, ..default() },
            Transform::from_translation(p),
        ));
        commands.spawn((HousePart, NotShadowCaster, Mesh3d(shade.clone()), MeshMaterial3d(glow.clone()), Transform::from_translation(p + Vec3::Y * 0.1)));
    }
    commands.insert_resource(mats);
}

/// The garden in front of the south wall: stepping stones to the mouse hole, bushes, flowers, a fence.
fn garden(commands: &mut Commands, meshes: &mut Assets<Mesh>, materials: &mut Assets<StandardMaterial>) {
    let mut mat = |r: f32, g: f32, b: f32, rough: f32| materials.add(StandardMaterial { base_color: Color::srgb(r, g, b), perceptual_roughness: rough, ..default() });
    let stone = mat(0.62, 0.6, 0.56, 0.85);
    let leaf = mat(0.18, 0.42, 0.16, 0.8);
    let leaf_dark = mat(0.12, 0.32, 0.12, 0.8);
    let petals = [mat(0.95, 0.3, 0.35, 0.6), mat(0.98, 0.85, 0.2, 0.6), mat(0.75, 0.5, 0.95, 0.6), mat(1.0, 1.0, 1.0, 0.6)];
    let stem = mat(0.2, 0.5, 0.15, 0.7);
    let wood = mat(0.55, 0.42, 0.3, 0.9);
    let ball = meshes.add(Sphere::new(1.0).mesh().ico(3).unwrap_or_else(|_| Sphere::new(1.0).mesh().uv(16, 12)));
    let disc = meshes.add(Cylinder::new(1.0, 1.0).mesh().resolution(20));
    let rnd = |i: u32, k: u32| ((i.wrapping_mul(2654435761) ^ k.wrapping_mul(40503)) % 1000) as f32 / 1000.0;
    // Stepping stones from the start to the hole.
    for i in 0..6 {
        let z = GARDEN_START.y + 1.5 - i as f32 * 0.55;
        let x = HOLE_X + (rnd(i, 1) - 0.5) * 0.3;
        commands.spawn((HousePart, Mesh3d(disc.clone()), MeshMaterial3d(stone.clone()), Transform::from_xyz(x, -0.02, z).with_scale(Vec3::new(0.22, 0.03, 0.18))));
    }
    // Bushes along the wall, leaving the hole free.
    for i in 0..14 {
        let x = -7.4 + i as f32 * 1.15;
        if (x - HOLE_X).abs() < 0.8 {
            continue;
        }
        let s = 0.35 + rnd(i, 2) * 0.25;
        let m = if i % 2 == 0 { leaf.clone() } else { leaf_dark.clone() };
        commands.spawn((HousePart, Mesh3d(ball.clone()), MeshMaterial3d(m), Transform::from_xyz(x, s * 0.7, 6.6 + rnd(i, 3) * 0.2).with_scale(Vec3::new(s * 1.2, s, s))));
    }
    // Flower patches: a stem, five petals around a yellow centre, two leaves.
    let centre = mat(0.95, 0.75, 0.15, 0.7);
    for i in 0..70 {
        let x = -7.0 + rnd(i, 4) * 15.0;
        let z = 7.0 + rnd(i, 5) * 5.0;
        if (x - HOLE_X).abs() < 0.7 {
            continue;
        }
        let h = 0.12 + rnd(i, 6) * 0.14;
        let head = Vec3::new(x, h, z);
        commands.spawn((HousePart, Mesh3d(disc.clone()), MeshMaterial3d(stem.clone()), Transform::from_xyz(x, h * 0.5, z).with_scale(Vec3::new(0.004, h, 0.004))));
        for k in 0..2 {
            let a = rnd(i, 7 + k) * std::f32::consts::TAU;
            let off = Vec3::new(a.cos(), 0.0, a.sin()) * 0.02;
            commands.spawn((
                HousePart,
                Mesh3d(ball.clone()),
                MeshMaterial3d(leaf.clone()),
                Transform::from_translation(Vec3::new(x, h * 0.3, z) + off).with_rotation(Quat::from_rotation_y(-a)).with_scale(Vec3::new(0.022, 0.003, 0.008)),
            ));
        }
        let petal = petals[i as usize % petals.len()].clone();
        let tilt = Quat::from_rotation_x(-0.5 + rnd(i, 9) * 0.3);
        for k in 0..5 {
            let a = k as f32 / 5.0 * std::f32::consts::TAU;
            let off = tilt * Vec3::new(a.cos(), 0.0, a.sin()) * 0.014;
            commands.spawn((
                HousePart,
                Mesh3d(ball.clone()),
                MeshMaterial3d(petal.clone()),
                Transform::from_translation(head + off).with_rotation(tilt * Quat::from_rotation_y(-a)).with_scale(Vec3::new(0.013, 0.003, 0.008)),
            ));
        }
        commands.spawn((HousePart, Mesh3d(ball.clone()), MeshMaterial3d(centre.clone()), Transform::from_translation(head + Vec3::Y * 0.002).with_scale(Vec3::splat(0.006))));
    }
    // A low picket fence around the garden.
    for i in 0..41 {
        let x = -10.0 + i as f32 * 0.5;
        commands.spawn((HousePart, Mesh3d(meshes.add(Cuboid::new(0.08, 0.8, 0.03))), MeshMaterial3d(wood.clone()), Transform::from_xyz(x, 0.4, 12.5)));
    }
    commands.spawn((HousePart, Mesh3d(meshes.add(Cuboid::new(20.0, 0.06, 0.03))), MeshMaterial3d(wood), Transform::from_xyz(0.0, 0.55, 12.48)));
}
