//! Small things Milo can find and keep in the inventory: food (crumbs, seeds, a raisin, bits of cheese)
//! and materials for later building (matchsticks = wood, thread = fabric, buttons and paper = household
//! objects). Each kind has its data here, a small model, and the places it lies around the house.

use bevy::prelude::*;
use std::collections::HashMap;

use crate::interaction::Pickup;

#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
pub enum ItemKind {
    Crumb,
    Seed,
    Raisin,
    CheeseBit,
    Matchstick,
    Thread,
    Button,
    Paper,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Category {
    Food,
    Wood,
    Fabric,
    Household,
}

impl Category {
    pub fn name(self) -> &'static str {
        match self {
            Category::Food => "mâncare",
            Category::Wood => "lemn",
            Category::Fabric => "material textil",
            Category::Household => "obiect din casă",
        }
    }
    pub fn color(self) -> Color {
        match self {
            Category::Food => Color::srgb(0.95, 0.75, 0.3),
            Category::Wood => Color::srgb(0.75, 0.5, 0.3),
            Category::Fabric => Color::srgb(0.85, 0.45, 0.6),
            Category::Household => Color::srgb(0.55, 0.7, 0.95),
        }
    }
}

impl ItemKind {
    #[cfg(test)]
    pub const ALL: [ItemKind; 8] = [
        ItemKind::Crumb,
        ItemKind::Seed,
        ItemKind::Raisin,
        ItemKind::CheeseBit,
        ItemKind::Matchstick,
        ItemKind::Thread,
        ItemKind::Button,
        ItemKind::Paper,
    ];
    pub fn name(self) -> &'static str {
        match self {
            ItemKind::Crumb => "Firimitură",
            ItemKind::Seed => "Sămânță",
            ItemKind::Raisin => "Stafidă",
            ItemKind::CheeseBit => "Bucățică de cașcaval",
            ItemKind::Matchstick => "Chibrit",
            ItemKind::Thread => "Ață",
            ItemKind::Button => "Nasture",
            ItemKind::Paper => "Hârtie",
        }
    }
    pub fn category(self) -> Category {
        match self {
            ItemKind::Crumb | ItemKind::Seed | ItemKind::Raisin | ItemKind::CheeseBit => Category::Food,
            ItemKind::Matchstick => Category::Wood,
            ItemKind::Thread => Category::Fabric,
            ItemKind::Button | ItemKind::Paper => Category::Household,
        }
    }
    /// How much eating one fills Milo up (0 = not food).
    pub fn nutrition(self) -> f32 {
        match self {
            ItemKind::Crumb => 8.0,
            ItemKind::Seed => 12.0,
            ItemKind::Raisin => 18.0,
            ItemKind::CheeseBit => 30.0,
            _ => 0.0,
        }
    }
    /// How many fit in one inventory slot.
    pub fn stack(self) -> u32 {
        match self {
            ItemKind::Crumb | ItemKind::Seed => 20,
            ItemKind::CheeseBit => 5,
            _ => 10,
        }
    }
}

/// Where things lie at the start: mostly the kitchen (on the floor, under the table, on the worktop, inside
/// the open cabinet, behind the fridge), a few in the bedroom. Positions are the surface they rest on.
pub const FINDS: &[(ItemKind, [f32; 3])] = &[
    (ItemKind::Crumb, [-4.1, 0.0, -3.3]),
    (ItemKind::Crumb, [-3.7, 0.0, -2.7]),
    (ItemKind::Crumb, [-2.0, 0.0, -4.8]),
    (ItemKind::Crumb, [-4.0, 0.78, -2.9]),
    (ItemKind::Seed, [-5.0, 0.9, -5.35]),
    (ItemKind::Seed, [-4.6, 0.9, -5.3]),
    (ItemKind::Raisin, [-6.3, 0.13, -5.5]),
    (ItemKind::CheeseBit, [-1.52, 0.0, -5.6]),
    (ItemKind::Matchstick, [-2.9, 0.9, -5.45]),
    (ItemKind::Matchstick, [-7.3, 0.0, -1.0]),
    (ItemKind::Thread, [-5.2, 0.0, -3.0]),
    (ItemKind::Thread, [-7.0, 0.0, 3.0]),
    (ItemKind::Button, [-6.9, 0.0, -0.7]),
    (ItemKind::Paper, [-7.0, 0.0, -5.1]),
    (ItemKind::Button, [-3.0, 1.0, 5.6]),
];

/// Meshes and materials for every item kind (several meshes each: e.g. a matchstick has a head).
#[derive(Resource)]
pub struct ItemAssets {
    parts: HashMap<ItemKind, Vec<(Handle<Mesh>, Handle<StandardMaterial>, Transform)>>,
}

pub struct ItemsPlugin;

impl Plugin for ItemsPlugin {
    fn build(&self, app: &mut App) {
        app.add_systems(PreStartup, build_assets).add_systems(Startup, spawn_finds);
    }
}

fn build_assets(mut commands: Commands, mut meshes: ResMut<Assets<Mesh>>, mut materials: ResMut<Assets<StandardMaterial>>) {
    // A faint glow helps spot tiny things on the floor.
    let mut mat = |r: f32, g: f32, b: f32, rough: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            emissive: LinearRgba::rgb(r * 0.25, g * 0.25, b * 0.25),
            perceptual_roughness: rough,
            ..default()
        })
    };
    let ball = meshes.add(Sphere::new(1.0).mesh().uv(16, 10));
    let cube = meshes.add(Cuboid::new(1.0, 1.0, 1.0));
    let disc = meshes.add(Cylinder::new(1.0, 1.0).mesh().resolution(20));
    let t = |x: f32, y: f32, z: f32, s: Vec3| Transform::from_xyz(x, y, z).with_scale(s);
    let mut parts = HashMap::new();
    parts.insert(ItemKind::Crumb, vec![(ball.clone(), mat(0.85, 0.62, 0.32, 0.9), t(0.0, 0.008, 0.0, Vec3::new(0.012, 0.008, 0.01)))]);
    parts.insert(
        ItemKind::Seed,
        vec![
            (ball.clone(), mat(0.12, 0.11, 0.1, 0.5), t(0.0, 0.006, 0.0, Vec3::new(0.007, 0.005, 0.013))),
            (ball.clone(), mat(0.85, 0.85, 0.8, 0.5), t(0.0, 0.0085, 0.0, Vec3::new(0.0015, 0.003, 0.011))),
        ],
    );
    parts.insert(ItemKind::Raisin, vec![(ball.clone(), mat(0.25, 0.08, 0.15, 0.6), t(0.0, 0.007, 0.0, Vec3::new(0.011, 0.007, 0.009)))]);
    parts.insert(ItemKind::CheeseBit, vec![(cube.clone(), mat(1.0, 0.8, 0.22, 0.6), t(0.0, 0.011, 0.0, Vec3::splat(0.022)))]);
    parts.insert(
        ItemKind::Matchstick,
        vec![
            (cube.clone(), mat(0.85, 0.7, 0.45, 0.8), t(0.0, 0.002, 0.0, Vec3::new(0.003, 0.003, 0.045))),
            (ball.clone(), mat(0.75, 0.08, 0.06, 0.6), t(0.0, 0.0025, -0.024, Vec3::new(0.003, 0.003, 0.004))),
        ],
    );
    parts.insert(
        ItemKind::Thread,
        vec![
            (disc.clone(), mat(0.9, 0.85, 0.75, 0.8), t(0.0, 0.012, 0.0, Vec3::new(0.012, 0.024, 0.012))),
            (disc.clone(), mat(0.85, 0.2, 0.3, 0.9), t(0.0, 0.012, 0.0, Vec3::new(0.01, 0.018, 0.01))),
        ],
    );
    parts.insert(ItemKind::Button, vec![(disc.clone(), mat(0.25, 0.4, 0.85, 0.3), t(0.0, 0.002, 0.0, Vec3::new(0.011, 0.004, 0.011)))]);
    parts.insert(ItemKind::Paper, vec![(cube.clone(), mat(0.95, 0.95, 0.92, 0.9), t(0.0, 0.001, 0.0, Vec3::new(0.05, 0.002, 0.04)))]);
    commands.insert_resource(ItemAssets { parts });
}

/// Spawn `count` of an item lying at `pos` (the surface it rests on), ready to be picked up.
pub fn spawn_pickup(commands: &mut Commands, assets: &ItemAssets, item: ItemKind, count: u32, pos: Vec3) -> Entity {
    let yaw = (pos.x * 7.3 + pos.z * 3.1).sin() * 3.0;
    let mut e = commands.spawn((Pickup { item, count }, Transform::from_translation(pos).with_rotation(Quat::from_rotation_y(yaw)), Visibility::Visible));
    if let Some(parts) = assets.parts.get(&item) {
        e.with_children(|c| {
            for (mesh, mat, tf) in parts {
                c.spawn((Mesh3d(mesh.clone()), MeshMaterial3d(mat.clone()), *tf));
            }
        });
    }
    e.id()
}

fn spawn_finds(mut commands: Commands, assets: Res<ItemAssets>) {
    for &(item, p) in FINDS {
        spawn_pickup(&mut commands, &assets, item, 1, Vec3::from(p));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::world::house::Level;

    #[test]
    fn item_data_is_consistent() {
        for k in ItemKind::ALL {
            assert_eq!(k.nutrition() > 0.0, k.category() == Category::Food, "{k:?}");
            assert!(k.stack() > 0);
        }
    }

    #[test]
    fn finds_rest_on_a_surface_and_are_reachable() {
        let level = Level::build();
        for &(item, p) in FINDS {
            let p = Vec3::from(p);
            // Not inside furniture (a little above the surface it lies on).
            assert!(!level.inside_any(p + Vec3::Y * 0.01), "{item:?} at {p} is inside something");
            // The surface under it is what it says (floor or a box top at that height).
            let ground = level.ground_under(p.xz(), 0.005, p.y, 0.001);
            assert!((ground - p.y).abs() < 0.005, "{item:?} at {p} floats (ground {ground})");
        }
    }
}
