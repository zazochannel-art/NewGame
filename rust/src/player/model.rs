//! Milo's built-in model: brown-grey fur, cream belly, pink ears, paws, nose and tail, glossy eyes with
//! highlights, whiskers. Made of scaled spheres and cylinders under a `MiloRig` so the animation can bend
//! and squash it without touching the collision transform. If `assets/models/milo.glb` exists it is shown
//! instead (origin at the feet, facing -Z, about 23 cm nose to tail tip); the procedural animation then moves it
//! as a whole, and its Idle/Walk/Run/Jump clips play if it has them (`clips.rs`).

use bevy::light::NotShadowCaster;
use bevy::prelude::*;

use crate::world::AssetRoot;
use crate::world::objects::model_file;

/// The animated root of the visible model (child of `Milo`).
#[derive(Component)]
pub struct MiloRig;

/// Set when Milo is a ready-made model, which stands on two legs (`assets/models/milo.glb`, made by
/// tools/blender_milo_biped.py): he then climbs upright instead of tipping onto the surface.
#[derive(Resource)]
pub struct Upright;

#[derive(Component)]
pub struct MiloHead;
#[derive(Component)]
pub struct MiloEar {
    pub side: f32,
}
#[derive(Component)]
pub struct MiloEye;
#[derive(Component)]
pub struct MiloNose;
#[derive(Component)]
pub struct MiloPaw {
    pub front: bool,
    pub side: f32,
    pub rest: Vec3,
}
#[derive(Component)]
pub struct TailSegment(pub usize);

pub const TAIL_SEGMENTS: usize = 10;
const TAIL_SEG_LEN: f32 = 0.011;

pub fn build(commands: &mut Commands, milo: Entity, meshes: &mut Assets<Mesh>, materials: &mut Assets<StandardMaterial>) {
    let mut mat = |r: f32, g: f32, b: f32, rough: f32| {
        materials.add(StandardMaterial { base_color: Color::srgb(r, g, b), perceptual_roughness: rough, ..default() })
    };
    let fur = mat(0.46, 0.41, 0.38, 0.88);
    let fur_dark = mat(0.36, 0.32, 0.30, 0.9);
    let cream = mat(0.93, 0.86, 0.74, 0.9);
    let pink = mat(0.96, 0.66, 0.68, 0.55);
    let ear_inner = mat(0.98, 0.58, 0.62, 0.5);
    let tail = mat(0.86, 0.66, 0.64, 0.6);
    let whisker = mat(0.15, 0.13, 0.12, 0.6);
    let eye = mat(0.02, 0.015, 0.015, 0.04);
    let shine = materials.add(StandardMaterial { base_color: Color::WHITE, emissive: LinearRgba::rgb(3.0, 3.0, 3.0), unlit: true, ..default() });
    let sphere = meshes.add(Sphere::new(1.0).mesh().uv(28, 18));
    let rod = meshes.add(Cylinder::new(1.0, 1.0).mesh().resolution(8));

    let ball = |m: &Handle<StandardMaterial>, at: Vec3, r: Vec3| (Mesh3d(sphere.clone()), MeshMaterial3d(m.clone()), Transform::from_translation(at).with_scale(r));

    let rig = commands.spawn((MiloRig, Transform::default(), Visibility::Inherited)).id();
    commands.entity(milo).add_child(rig);


    commands.entity(rig).with_children(|r| {
        // Body: fur on top, cream belly showing underneath and at the chest.
        r.spawn(ball(&fur, Vec3::new(0.0, 0.046, 0.012), Vec3::new(0.032, 0.03, 0.05)));
        r.spawn(ball(&fur_dark, Vec3::new(0.0, 0.056, 0.02), Vec3::new(0.024, 0.022, 0.038)));
        r.spawn(ball(&cream, Vec3::new(0.0, 0.036, -0.004), Vec3::new(0.025, 0.025, 0.042)));
        // Paws.
        for (front, z) in [(true, -0.028), (false, 0.04)] {
            for side in [-1.0f32, 1.0] {
                let rest = Vec3::new(side * if front { 0.016 } else { 0.021 }, 0.005, z);
                r.spawn((MiloPaw { front, side, rest }, ball(&pink, rest, Vec3::new(0.007, 0.005, 0.01))));
            }
        }
        // Head with snout, nose, eyes, ears and whiskers.
        r.spawn((MiloHead, Transform::from_xyz(0.0, 0.058, -0.045), Visibility::Inherited)).with_children(|h| {
            h.spawn(ball(&fur, Vec3::new(0.0, 0.0, -0.006), Vec3::new(0.024, 0.022, 0.026)));
            h.spawn(ball(&cream, Vec3::new(0.0, -0.008, -0.02), Vec3::new(0.016, 0.011, 0.02)));
            h.spawn(ball(&fur, Vec3::new(0.0, -0.004, -0.03), Vec3::new(0.013, 0.012, 0.018)));
            h.spawn((MiloNose, ball(&pink, Vec3::new(0.0, -0.003, -0.048), Vec3::splat(0.0052))));
            for side in [-1.0f32, 1.0] {
                h.spawn((MiloEye, Transform::from_xyz(side * 0.0135, 0.007, -0.021), Visibility::Inherited)).with_children(|e| {
                    e.spawn(ball(&eye, Vec3::ZERO, Vec3::splat(0.0066)));
                    e.spawn((ball(&shine, Vec3::new(side * 0.0012, 0.0028, -0.005), Vec3::splat(0.0018)), NotShadowCaster));
                });
                h.spawn((MiloEar { side }, Transform::from_xyz(side * 0.016, 0.019, 0.002), Visibility::Inherited)).with_children(|e| {
                    e.spawn(ball(&fur, Vec3::new(side * 0.004, 0.012, 0.0), Vec3::new(0.016, 0.017, 0.0045)));
                    e.spawn(ball(&ear_inner, Vec3::new(side * 0.004, 0.012, -0.0025), Vec3::new(0.012, 0.013, 0.003)));
                });
                for (k, tilt) in [-0.25f32, 0.0, 0.25].into_iter().enumerate() {
                    let len = 0.036 + k as f32 * 0.004;
                    let dir = Vec3::new(side, tilt, 0.25).normalize();
                    h.spawn((
                        Mesh3d(rod.clone()),
                        MeshMaterial3d(whisker.clone()),
                        NotShadowCaster,
                        Transform::from_translation(Vec3::new(side * 0.009, -0.004, -0.04) + dir * len * 0.5)
                            .with_rotation(Quat::from_rotation_arc(Vec3::Y, dir))
                            .with_scale(Vec3::new(0.00045, len, 0.00045)),
                    ));
                }
            }
        });
    });

    // Tail: a chain of tapering segments, each a child of the previous one.
    let mut parent = rig;
    for i in 0..TAIL_SEGMENTS {
        let t = i as f32 / TAIL_SEGMENTS as f32;
        let radius = 0.0042 * (1.0 - t) + 0.0012 * t;
        let at = if i == 0 { Vec3::new(0.0, 0.03, 0.058) } else { Vec3::new(0.0, 0.0, TAIL_SEG_LEN) };
        let seg = commands.spawn((TailSegment(i), Transform::from_translation(at), Visibility::Inherited, ChildOf(parent))).id();
        commands.spawn((
            Mesh3d(rod.clone()),
            MeshMaterial3d(tail.clone()),
            NotShadowCaster,
            Transform::from_xyz(0.0, 0.0, TAIL_SEG_LEN * 0.5)
                .with_rotation(Quat::from_rotation_x(std::f32::consts::FRAC_PI_2))
                .with_scale(Vec3::new(radius, TAIL_SEG_LEN * 1.15, radius)),
            ChildOf(seg),
        ));
        parent = seg;
    }

    // A ready-made model replaces the body parts but keeps the rig, so it still bobs and squashes. Queued
    // last, so every built-in part already exists when it is hidden.
    commands.queue(move |world: &mut World| {
        let Some(root) = world.get_resource::<AssetRoot>().map(|r| r.0.clone()) else { return };
        if let Some(file) = model_file(&root, "milo") {
            let handle = world.resource::<AssetServer>().load(GltfAssetLabel::Scene(0).from_asset(file.clone()));
            // Hide the built-in parts.
            let kids: Vec<Entity> = world.get::<Children>(rig).map(|c| c.iter().collect()).unwrap_or_default();
            for k in kids {
                if let Ok(mut e) = world.get_entity_mut(k) {
                    e.insert(Visibility::Hidden);
                }
            }
            world.spawn((WorldAssetRoot(handle), Transform::default(), ChildOf(rig)));
            // Its animation clips, if any (see `clips`).
            let gltf = world.resource::<AssetServer>().load(file);
            world.insert_resource(super::clips::MiloGltf(gltf));
            world.insert_resource(Upright);
        }
    });
}
