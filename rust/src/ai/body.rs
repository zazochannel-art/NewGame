//! The homeowner's body: a man of about 1.8 m in a knitted sweater, jeans and red slippers, holding a broom.
//! Built from rounded shapes (capsules and scaled spheres) on a small skeleton of joints (hips, spine, head,
//! thighs, shins, upper arms, forearms) so it can be animated procedurally: walk and run cycles with bending
//! knees and swinging arms, leaning forward and scanning the floor while searching, swatting with the broom
//! while chasing, working with both hands at the counter, breathing when standing.
//! Placeholder-quality art made from primitives, not a sculpted character. If `assets/models/owner.glb`
//! exists (origin at the feet, facing -Z, 1.8 m tall) it is shown instead and only bobs as a whole.

use bevy::prelude::*;

use super::family::{Owner, OwnerState};
use crate::world::AssetRoot;
use crate::world::objects::model_file;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Joint {
    Hips,
    Spine,
    Head,
    Thigh(usize),
    Shin(usize),
    UpperArm(usize),
    Forearm(usize),
}

/// Rest position of a joint (relative to its parent), kept so the animation only rotates/offsets it.
#[derive(Component)]
pub struct Bone {
    joint: Joint,
    rest: Vec3,
}

/// Sides: 0 = left (+X... the owner faces -Z, so his left is -X), 1 = right.
const SIDE_X: [f32; 2] = [-1.0, 1.0];

/// Joint angles in radians (rotation about X: positive swings a limb forward and leans the trunk back).
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Pose {
    pub hips_drop: f32,
    pub spine: f32,
    pub head_pitch: f32,
    pub head_yaw: f32,
    pub thigh: [f32; 2],
    pub knee: [f32; 2],
    pub arm: [f32; 2],
    /// Upper arm raised out to the side (about Z), for the swat.
    pub arm_out: [f32; 2],
    pub elbow: [f32; 2],
    pub breath: f32,
}

/// The pose for a state. `phase` is the walk cycle, `moving` 0..1 how much he is walking, `t` the time.
pub fn pose(state: OwnerState, phase: f32, moving: f32, t: f32) -> Pose {
    use OwnerState::*;
    let (stride, lean, elbow) = match state {
        Chasing => (0.75, -0.28, 1.3),
        Searching => (0.4, -0.3, 0.35),
        Investigating => (0.33, -0.14, 0.3),
        _ => (0.42, -0.04, 0.22),
    };
    let amp = stride * moving;
    let mut p = Pose { spine: lean * (0.4 + 0.6 * moving), breath: (t * 1.6).sin() * (1.0 - moving), ..default() };
    for s in 0..2 {
        // The legs are half a cycle apart; arms swing against the leg on the same side.
        let ph = phase + s as f32 * std::f32::consts::PI;
        p.thigh[s] = ph.sin() * amp;
        // The knee bends while the leg swings forward (cos > 0) and stays a little soft on the ground.
        p.knee[s] = -(0.05 + amp * 1.3 * ph.cos().max(0.0)) * moving.max(0.15);
        p.arm[s] = -ph.sin() * amp * 0.7;
        p.elbow[s] = elbow + 0.4 * amp;
    }
    p.hips_drop = -(phase.sin().abs() * 0.035 * amp);
    match state {
        Chasing => {
            // Right arm high with the broom, beating down.
            let beat = (t * 9.0).sin();
            p.arm[1] = 2.5 + beat * 0.8;
            p.arm_out[1] = 0.25;
            p.elbow[1] = 0.25 + beat.max(0.0) * 0.6;
            p.head_pitch = -0.25;
        }
        Searching | Investigating => {
            p.head_pitch = -0.45;
            p.head_yaw = (t * 1.4).sin() * 0.7;
        }
        Suspicious => {
            p.head_yaw = (t * 0.9).sin() * 0.35;
            p.head_pitch = -0.15;
            // Broom held ready across the body.
            p.arm[1] = 0.6;
            p.elbow[1] = 1.0;
        }
        Routine => {
            // Working with both hands in front of him (cooking, washing up, the fridge...).
            for s in 0..2 {
                p.arm[s] = 0.45 + (t * 3.0 + s as f32 * 1.7).sin() * 0.12;
                p.elbow[s] = 1.1 + (t * 2.3 + s as f32).sin() * 0.15;
            }
            p.head_pitch = -0.3;
        }
        _ => {}
    }
    p
}

struct Mats {
    /// Cartoon ink: a black copy of each part, a little larger and drawn only at its rim (see `part`).
    ink: Handle<StandardMaterial>,
    skin: Handle<StandardMaterial>,
    sweater: Handle<StandardMaterial>,
    cuff: Handle<StandardMaterial>,
    jeans: Handle<StandardMaterial>,
    slipper: Handle<StandardMaterial>,
    hair: Handle<StandardMaterial>,
    white: Handle<StandardMaterial>,
    dark: Handle<StandardMaterial>,
    lips: Handle<StandardMaterial>,
    belt: Handle<StandardMaterial>,
    stick: Handle<StandardMaterial>,
    bristle: Handle<StandardMaterial>,
}

pub fn build(commands: &mut Commands, owner: Entity, meshes: &mut Assets<Mesh>, materials: &mut Assets<StandardMaterial>) {
    let ink = materials.add(StandardMaterial { base_color: Color::BLACK, unlit: true, cull_mode: Some(bevy::render::render_resource::Face::Front), ..default() });
    let mut mat = |r: f32, g: f32, b: f32, rough: f32| materials.add(StandardMaterial { base_color: Color::srgb(r, g, b), perceptual_roughness: rough, ..default() });
    let m = Mats {
        ink,
        skin: mat(0.87, 0.66, 0.53, 0.6),
        sweater: mat(0.72, 0.52, 0.18, 0.95),
        cuff: mat(0.6, 0.42, 0.14, 0.95),
        jeans: mat(0.2, 0.28, 0.46, 0.9),
        slipper: mat(0.62, 0.12, 0.14, 0.9),
        hair: mat(0.32, 0.3, 0.29, 0.85),
        white: mat(0.95, 0.95, 0.93, 0.2),
        dark: mat(0.08, 0.06, 0.05, 0.3),
        lips: mat(0.7, 0.42, 0.38, 0.6),
        belt: mat(0.25, 0.15, 0.08, 0.5),
        stick: mat(0.6, 0.45, 0.25, 0.6),
        bristle: mat(0.85, 0.72, 0.35, 0.95),
    };
    let ball = meshes.add(Sphere::new(1.0).mesh().uv(24, 16));
    let ellipsoid = |at: Vec3, size: Vec3| Transform::from_translation(at).with_scale(size);

    let hips = bone(commands, owner, Joint::Hips, Vec3::new(0.0, 0.95, 0.0));
    // Pelvis and belt.
    part(commands, &m.ink, hips, &ball, &m.jeans, ellipsoid(Vec3::new(0.0, -0.02, 0.0), Vec3::new(0.19, 0.13, 0.13)));
    part(commands, &m.ink, hips, &meshes.add(Cylinder::new(1.0, 1.0)), &m.belt, ellipsoid(Vec3::new(0.0, 0.07, 0.0), Vec3::new(0.185, 0.04, 0.128)));

    for (s, x) in SIDE_X.into_iter().enumerate() {
        let thigh = bone(commands, hips, Joint::Thigh(s), Vec3::new(x * 0.1, -0.03, 0.0));
        part(commands, &m.ink, thigh, &meshes.add(Capsule3d::new(0.078, 0.3)), &m.jeans, Transform::from_xyz(0.0, -0.22, 0.0));
        let shin = bone(commands, thigh, Joint::Shin(s), Vec3::new(0.0, -0.45, 0.0));
        part(commands, &m.ink, shin, &meshes.add(Capsule3d::new(0.063, 0.3)), &m.jeans, Transform::from_xyz(0.0, -0.2, 0.0));
        // Ankle, slipper with a pompom.
        part(commands, &m.ink, shin, &ball, &m.skin, ellipsoid(Vec3::new(0.0, -0.41, 0.0), Vec3::new(0.045, 0.03, 0.045)));
        part(commands, &m.ink, shin, &ball, &m.slipper, ellipsoid(Vec3::new(0.0, -0.445, -0.05), Vec3::new(0.06, 0.042, 0.135)));
        part(commands, &m.ink, shin, &ball, &m.white, ellipsoid(Vec3::new(0.0, -0.41, -0.15), Vec3::splat(0.025)));
    }

    let spine = bone(commands, hips, Joint::Spine, Vec3::new(0.0, 0.06, 0.0));
    // Belly and chest in a chunky sweater, ribbed hem, collar.
    part(commands, &m.ink, spine, &ball, &m.sweater, ellipsoid(Vec3::new(0.0, 0.15, -0.01), Vec3::new(0.2, 0.2, 0.15)));
    part(commands, &m.ink, spine, &ball, &m.sweater, ellipsoid(Vec3::new(0.0, 0.34, 0.0), Vec3::new(0.23, 0.2, 0.14)));
    part(commands, &m.ink, spine, &meshes.add(Cylinder::new(1.0, 1.0)), &m.cuff, ellipsoid(Vec3::new(0.0, 0.02, 0.0), Vec3::new(0.19, 0.05, 0.135)));
    part(commands, &m.ink, spine, &meshes.add(Torus::new(0.05, 0.075)), &m.cuff, Transform::from_xyz(0.0, 0.52, 0.0));
    part(commands, &m.ink, spine, &meshes.add(Cylinder::new(0.05, 0.1)), &m.skin, Transform::from_xyz(0.0, 0.56, 0.0));

    let head = bone(commands, spine, Joint::Head, Vec3::new(0.0, 0.6, 0.0));
    head_parts(commands, head, meshes, &ball, &m);

    for (s, x) in SIDE_X.into_iter().enumerate() {
        let upper = bone(commands, spine, Joint::UpperArm(s), Vec3::new(x * 0.24, 0.47, 0.0));
        part(commands, &m.ink, upper, &ball, &m.sweater, ellipsoid(Vec3::new(0.0, -0.02, 0.0), Vec3::splat(0.062)));
        part(commands, &m.ink, upper, &meshes.add(Capsule3d::new(0.058, 0.2)), &m.sweater, Transform::from_xyz(0.0, -0.15, 0.0));
        let fore = bone(commands, upper, Joint::Forearm(s), Vec3::new(0.0, -0.3, 0.0));
        part(commands, &m.ink, fore, &meshes.add(Capsule3d::new(0.05, 0.16)), &m.sweater, Transform::from_xyz(0.0, -0.1, 0.0));
        part(commands, &m.ink, fore, &meshes.add(Cylinder::new(0.054, 0.04)), &m.cuff, Transform::from_xyz(0.0, -0.2, 0.0));
        // Hand: palm and a thumb.
        part(commands, &m.ink, fore, &ball, &m.skin, ellipsoid(Vec3::new(0.0, -0.27, 0.0), Vec3::new(0.038, 0.055, 0.045)));
        part(commands, &m.ink, fore, &ball, &m.skin, ellipsoid(Vec3::new(-x * 0.03, -0.25, -0.025), Vec3::new(0.015, 0.03, 0.015)));
        if s == 1 {
            // The broom, held in the right hand, pointing down and forward.
            let tilt = Quat::from_rotation_x(0.5);
            let grip = Vec3::new(0.0, -0.28, 0.0);
            let along = tilt * Vec3::NEG_Y;
            part(commands, &m.ink, fore, &meshes.add(Cylinder::new(0.016, 1.3)), &m.stick, Transform::from_translation(grip + along * 0.45).with_rotation(tilt));
            part(commands, &m.ink, fore, &meshes.add(Cuboid::new(0.24, 0.06, 0.06)), &m.belt, Transform::from_translation(grip + along * 1.1).with_rotation(tilt));
            part(commands, &m.ink, fore, &meshes.add(Cuboid::new(0.28, 0.2, 0.05)), &m.bristle, Transform::from_translation(grip + along * 1.23).with_rotation(tilt));
        }
    }

    // A modeller's GLB replaces all of the above.
    let rig = hips;
    commands.queue(move |world: &mut World| {
        let Some(root) = world.get_resource::<AssetRoot>().map(|r| r.0.clone()) else { return };
        if let Some(file) = model_file(&root, "owner") {
            let handle = world.resource::<AssetServer>().load(GltfAssetLabel::Scene(0).from_asset(file));
            if let Ok(mut e) = world.get_entity_mut(rig) {
                e.insert(Visibility::Hidden);
            }
            world.spawn((WorldAssetRoot(handle), Transform::default(), Visibility::Inherited, ChildOf(owner)));
        }
    });
}

fn head_parts(commands: &mut Commands, head: Entity, meshes: &mut Assets<Mesh>, ball: &Handle<Mesh>, m: &Mats) {
    let ellipsoid = |at: Vec3, size: Vec3| Transform::from_translation(at).with_scale(size);
    part(commands, &m.ink, head, ball, &m.skin, ellipsoid(Vec3::new(0.0, 0.11, 0.0), Vec3::new(0.095, 0.12, 0.105)));
    // Jaw and cheeks, ears.
    part(commands, &m.ink, head, ball, &m.skin, ellipsoid(Vec3::new(0.0, 0.05, -0.02), Vec3::new(0.08, 0.06, 0.085)));
    for x in [-1.0f32, 1.0] {
        part(commands, &m.ink, head, ball, &m.skin, ellipsoid(Vec3::new(x * 0.095, 0.1, 0.0), Vec3::new(0.015, 0.03, 0.022)));
        // Eyes: white, dark pupil, bushy grey brow.
        part(commands, &m.ink, head, ball, &m.white, ellipsoid(Vec3::new(x * 0.036, 0.125, -0.088), Vec3::new(0.017, 0.015, 0.01)));
        part(commands, &m.ink, head, ball, &m.dark, ellipsoid(Vec3::new(x * 0.036, 0.125, -0.097), Vec3::splat(0.007)));
        part(commands, &m.ink, head, ball, &m.hair, ellipsoid(Vec3::new(x * 0.038, 0.152, -0.09), Vec3::new(0.024, 0.007, 0.01)));
    }
    // Big nose, moustache, mouth.
    part(commands, &m.ink, head, ball, &m.skin, ellipsoid(Vec3::new(0.0, 0.095, -0.108), Vec3::new(0.018, 0.026, 0.022)));
    part(commands, &m.ink, head, ball, &m.hair, ellipsoid(Vec3::new(0.0, 0.062, -0.098), Vec3::new(0.045, 0.012, 0.018)));
    part(commands, &m.ink, head, ball, &m.lips, ellipsoid(Vec3::new(0.0, 0.042, -0.094), Vec3::new(0.022, 0.006, 0.008)));
    // Grey hair: around the back and sides, thinning on top.
    part(commands, &m.ink, head, ball, &m.hair, ellipsoid(Vec3::new(0.0, 0.13, 0.025), Vec3::new(0.1, 0.1, 0.095)));
    part(commands, &m.ink, head, ball, &m.hair, ellipsoid(Vec3::new(0.0, 0.19, -0.005), Vec3::new(0.08, 0.05, 0.09)));
    // Round glasses.
    let rim = meshes.add(Torus::new(0.016, 0.019));
    for x in [-1.0f32, 1.0] {
        part(commands, &m.ink, head, &rim, &m.dark, Transform::from_xyz(x * 0.036, 0.125, -0.103).with_rotation(Quat::from_rotation_x(std::f32::consts::FRAC_PI_2)));
    }
    part(commands, &m.ink, head, &meshes.add(Cuboid::new(0.035, 0.004, 0.004)), &m.dark, Transform::from_xyz(0.0, 0.128, -0.104));
}

fn bone(commands: &mut Commands, parent: Entity, joint: Joint, rest: Vec3) -> Entity {
    commands.spawn((Bone { joint, rest }, Transform::from_translation(rest), Visibility::Inherited, ChildOf(parent))).id()
}

fn part(commands: &mut Commands, ink: &Handle<StandardMaterial>, parent: Entity, mesh: &Handle<Mesh>, mat: &Handle<StandardMaterial>, tf: Transform) {
    let body = commands.spawn((Mesh3d(mesh.clone()), MeshMaterial3d(mat.clone()), tf, ChildOf(parent))).id();
    // The ink: the same mesh 6% larger, single-sided from the inside, so only its rim shows.
    commands.spawn((Mesh3d(mesh.clone()), MeshMaterial3d(ink.clone()), Transform::from_scale(Vec3::splat(1.06)), ChildOf(body), bevy::light::NotShadowCaster));
}

/// Pose the skeleton every frame; blends smoothly in and out of walking.
pub fn animate(time: Res<Time>, owner: Single<&Owner>, mut bones: Query<(&Bone, &mut Transform)>, mut last: Local<(f32, f32)>) {
    let dt = time.delta_secs().clamp(1e-4, 0.1);
    let (last_phase, moving) = &mut *last;
    let walking = (owner.walk_anim - *last_phase).abs() > 1e-4;
    *last_phase = owner.walk_anim;
    *moving += ((walking as u8 as f32) - *moving) * (dt * 8.0).min(1.0);
    let p = pose(owner.state, owner.walk_anim, *moving, time.elapsed_secs());
    let k = (dt * 14.0).min(1.0);
    for (b, mut tf) in &mut bones {
        let (rot, offset) = match b.joint {
            Joint::Hips => (Quat::IDENTITY, Vec3::Y * p.hips_drop),
            Joint::Spine => (Quat::from_rotation_x(p.spine + p.breath * 0.015), Vec3::ZERO),
            Joint::Head => (Quat::from_rotation_y(p.head_yaw) * Quat::from_rotation_x(p.head_pitch), Vec3::ZERO),
            Joint::Thigh(s) => (Quat::from_rotation_x(p.thigh[s]), Vec3::ZERO),
            Joint::Shin(s) => (Quat::from_rotation_x(p.knee[s]), Vec3::ZERO),
            Joint::UpperArm(s) => (Quat::from_rotation_z(SIDE_X[s] * (0.08 + p.arm_out[s])) * Quat::from_rotation_x(p.arm[s]), Vec3::ZERO),
            Joint::Forearm(s) => (Quat::from_rotation_x(p.elbow[s]), Vec3::ZERO),
        };
        tf.rotation = tf.rotation.slerp(rot, k);
        tf.translation = b.rest + offset;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(state: OwnerState, moving: f32) -> impl Iterator<Item = Pose> {
        (0..64).map(move |i| pose(state, i as f32 * 0.1, moving, i as f32 * 0.05))
    }

    #[test]
    fn knees_never_bend_the_wrong_way_and_legs_alternate() {
        for state in [OwnerState::Walking, OwnerState::Chasing, OwnerState::Searching, OwnerState::Idle] {
            for p in sample(state, 1.0) {
                assert!(p.knee.iter().all(|k| *k <= 0.0), "{state:?}: {:?}", p.knee);
                assert!(p.thigh[0] * p.thigh[1] <= 1e-6, "legs swing in opposite directions");
            }
        }
    }

    #[test]
    fn running_has_a_longer_stride_and_standing_is_still() {
        let max = |s, m| sample(s, m).map(|p| p.thigh[0].abs()).fold(0.0, f32::max);
        assert!(max(OwnerState::Chasing, 1.0) > max(OwnerState::Walking, 1.0) * 1.5);
        assert!(max(OwnerState::Routine, 0.0) < 0.01, "no leg swing standing still");
    }

    #[test]
    fn swats_with_the_broom_when_chasing_and_looks_down_when_searching() {
        assert!(sample(OwnerState::Chasing, 1.0).all(|p| p.arm[1] > 1.5), "broom arm raised");
        assert!(sample(OwnerState::Walking, 1.0).all(|p| p.arm[1] < 1.0));
        assert!(sample(OwnerState::Searching, 0.5).all(|p| p.head_pitch < -0.3 && p.spine < -0.1));
    }
}
