//! The owner of the house: patrols the rooms, notices the mouse (sight cone, blocked by walls, not under
//! tables; sprinting is heard), gets suspicious, chases with a broom, searches where it last saw the mouse,
//! and gives up after a while. Catching the mouse costs a life.

use bevy::prelude::*;

use crate::missions::{Caught, Game};
use crate::world::house::{Level, Room, doorway, move_body, room_at};
use crate::player::{HEIGHT, Milo, PlayerSystems};

const RADIUS: f32 = 0.3;
const TALL: f32 = 1.8;
const EYE: f32 = 1.6;
const SIGHT_RANGE: f32 = 7.5;
const SIGHT_HALF_ANGLE: f32 = 1.05; // 60 degrees each side
const HEAR_RANGE: f32 = 4.0;
const PATROL_SPEED: f32 = 1.1;
pub const CHASE_SPEED: f32 = 2.7;
const CATCH_RANGE: f32 = 0.55;
const CATCH_HEIGHT: f32 = 1.3;

const PATROL: [Vec2; 9] = [
    Vec2::new(4.0, 1.5),
    Vec2::new(2.5, -1.5),
    Vec2::new(-1.5, -2.0),
    Vec2::new(-5.5, -1.2),
    Vec2::new(-2.5, -4.2),
    Vec2::new(-3.0, 1.8),
    Vec2::new(-5.0, 2.0),
    Vec2::new(-1.5, 3.8),
    Vec2::new(4.5, 4.8),
];

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Mood {
    Patrol,
    /// Heard or glimpsed something: stops and turns toward it.
    Suspicious,
    Chase,
    /// Lost the mouse: goes to where it was last seen and looks around.
    Search,
}

#[derive(Component)]
pub struct Owner {
    pub mood: Mood,
    /// 0..1: how sure the owner is that a mouse is there. At 1 the chase starts.
    pub alert: f32,
    pub yaw: f32,
    pub waypoint: usize,
    pub wait: f32,
    pub last_seen: Vec2,
    pub lost_for: f32,
    pub walk_anim: f32,
    pub sees_mouse: bool,
}

#[derive(Component)]
struct Leg(f32);
#[derive(Component)]
struct Broom;
#[derive(Component)]
struct MoodLamp;

pub struct OwnerPlugin;

impl Plugin for OwnerPlugin {
    fn build(&self, app: &mut App) {
        app.add_systems(Startup, spawn_owner)
            .add_systems(Update, (senses, act, animate).chain().after(PlayerSystems).run_if(|p: Res<crate::ui::Paused>| !p.0));
    }
}

fn spawn_owner(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let mut mat = |r: f32, g: f32, b: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: 0.8,
            ..default()
        })
    };
    let jeans = mat(0.22, 0.30, 0.52);
    let shirt = mat(0.85, 0.55, 0.20);
    let skin = mat(0.88, 0.68, 0.54);
    let hair = mat(0.25, 0.17, 0.10);
    let slipper = mat(0.75, 0.15, 0.2);
    let stick = mat(0.6, 0.45, 0.25);
    let bristle = mat(0.85, 0.75, 0.35);
    let lamp = materials.add(StandardMaterial {
        base_color: Color::srgb(1.0, 0.9, 0.2),
        emissive: LinearRgba::rgb(4.0, 3.0, 0.3),
        unlit: true,
        ..default()
    });
    let start = PATROL[0];
    commands
        .spawn((
            Owner {
                mood: Mood::Patrol,
                alert: 0.0,
                yaw: 0.0,
                waypoint: 1,
                wait: 0.0,
                last_seen: Vec2::ZERO,
                lost_for: 0.0,
                walk_anim: 0.0,
                sees_mouse: false,
            },
            Transform::from_xyz(start.x, 0.0, start.y),
            Visibility::Visible,
        ))
        .with_children(|o| {
            for side in [-1.0f32, 1.0] {
                o.spawn((
                    Leg(side),
                    Transform::from_xyz(side * 0.12, 0.9, 0.0),
                    Visibility::Inherited,
                ))
                .with_children(|leg| {
                    leg.spawn((
                        Mesh3d(meshes.add(Cuboid::new(0.16, 0.85, 0.18))),
                        MeshMaterial3d(jeans.clone()),
                        Transform::from_xyz(0.0, -0.45, 0.0),
                    ));
                    leg.spawn((
                        Mesh3d(meshes.add(Cuboid::new(0.17, 0.1, 0.3))),
                        MeshMaterial3d(slipper.clone()),
                        Transform::from_xyz(0.0, -0.85, -0.05),
                    ));
                });
            }
            o.spawn((
                Mesh3d(meshes.add(Cuboid::new(0.48, 0.62, 0.28))),
                MeshMaterial3d(shirt.clone()),
                Transform::from_xyz(0.0, 1.22, 0.0),
            ));
            o.spawn((
                Mesh3d(meshes.add(Cuboid::new(0.12, 0.6, 0.12))),
                MeshMaterial3d(shirt),
                Transform::from_xyz(-0.31, 1.2, 0.0),
            ));
            o.spawn((
                Mesh3d(meshes.add(Sphere::new(0.14))),
                MeshMaterial3d(skin.clone()),
                Transform::from_xyz(0.0, 1.66, 0.0),
            ));
            o.spawn((
                Mesh3d(meshes.add(Cuboid::new(0.3, 0.08, 0.3))),
                MeshMaterial3d(hair),
                Transform::from_xyz(0.0, 1.78, 0.02),
            ));
            o.spawn((
                Mesh3d(meshes.add(Sphere::new(0.025))),
                MeshMaterial3d(skin),
                Transform::from_xyz(0.0, 1.66, -0.14),
            ));
            // Right arm holding the broom; the whole arm swings when it swats.
            o.spawn((
                Broom,
                Transform::from_xyz(0.31, 1.45, 0.0),
                Visibility::Inherited,
            ))
            .with_children(|arm| {
                arm.spawn((
                    Mesh3d(meshes.add(Cuboid::new(0.12, 0.6, 0.12))),
                    MeshMaterial3d(materials.add(Color::srgb(0.85, 0.55, 0.2))),
                    Transform::from_xyz(0.0, -0.25, 0.0),
                ));
                arm.spawn((
                    Mesh3d(meshes.add(Cylinder::new(0.025, 1.4))),
                    MeshMaterial3d(stick),
                    Transform::from_xyz(0.05, -0.5, -0.15)
                        .with_rotation(Quat::from_rotation_x(0.35)),
                ));
                arm.spawn((
                    Mesh3d(meshes.add(Cuboid::new(0.3, 0.25, 0.08))),
                    MeshMaterial3d(bristle),
                    Transform::from_xyz(0.05, -1.15, -0.38)
                        .with_rotation(Quat::from_rotation_x(0.35)),
                ));
            });
            o.spawn((
                MoodLamp,
                Mesh3d(meshes.add(Sphere::new(0.09))),
                MeshMaterial3d(lamp),
                Transform::from_xyz(0.0, 2.1, 0.0),
                Visibility::Hidden,
            ));
        });
}

/// Can the owner see the mouse right now?
pub fn can_see(level: &Level, owner_pos: Vec3, owner_yaw: f32, mouse_pos: Vec3) -> bool {
    let eye = owner_pos + Vec3::Y * EYE;
    let target = mouse_pos + Vec3::Y * HEIGHT * 0.6;
    let to = target - eye;
    let flat = to.xz();
    if flat.length() > SIGHT_RANGE || room_at(mouse_pos.xz()) == Room::Outside {
        return false;
    }
    let facing = Vec2::new(-owner_yaw.sin(), -owner_yaw.cos());
    let angle = facing.angle_to(flat.normalize_or_zero()).abs();
    // Right next to the owner, it notices anything that is not hidden.
    if angle > SIGHT_HALF_ANGLE && flat.length() > 1.2 {
        return false;
    }
    // Hiding spots hide completely; walls and furniture in between block the view.
    level.hide_at(mouse_pos).is_none() && !level.solid_between(eye, target)
}

fn senses(
    time: Res<Time>,
    level: Res<Level>,
    game: Res<Game>,
    mouse: Single<(&Milo, &Transform), Without<Owner>>,
    owner: Single<(&mut Owner, &Transform)>,
) {
    let dt = time.delta_secs();
    let (m, mtf) = *mouse;
    let (mut o, otf) = owner.into_inner();
    let mpos = mtf.translation;
    let dist = otf.translation.xz().distance(mpos.xz());
    o.sees_mouse =
        game.playing() && m.invulnerable <= 0.0 && can_see(&level, otf.translation, o.yaw, mpos);
    let heard =
        game.playing() && m.noisy && dist < HEAR_RANGE && room_at(mpos.xz()) != Room::Outside;
    if o.sees_mouse {
        // Fills faster close up, and faster on later missions.
        let rate = (1.2 + 3.0 * (1.0 - dist / SIGHT_RANGE)) * game.difficulty();
        o.alert = (o.alert + rate * dt).min(1.0);
        o.last_seen = mpos.xz();
        o.lost_for = 0.0;
    } else {
        if heard {
            o.alert = (o.alert + 0.8 * dt).min(0.95);
            o.last_seen = mpos.xz();
        } else if o.mood != Mood::Chase {
            o.alert = (o.alert - 0.25 * dt).max(0.0);
        }
        o.lost_for += dt;
    }
    o.mood = match o.mood {
        _ if !game.playing() => Mood::Patrol,
        Mood::Chase if o.lost_for > 2.5 => Mood::Search,
        Mood::Chase => Mood::Chase,
        _ if o.alert >= 1.0 => Mood::Chase,
        Mood::Search if o.lost_for > 7.0 && o.alert < 0.3 => Mood::Patrol,
        Mood::Search => Mood::Search,
        _ if o.alert > 0.3 => Mood::Suspicious,
        _ => Mood::Patrol,
    };
    if o.mood == Mood::Search && o.alert >= 0.6 && o.sees_mouse {
        o.mood = Mood::Chase;
    }
    if o.mood != Mood::Chase && o.mood != Mood::Search {
        o.alert = o.alert.min(0.999);
    }
    if o.mood == Mood::Patrol && o.alert <= 0.0 {
        o.lost_for = 0.0;
    }
}

/// Head for `goal`, going through the doorway when it is in another room. Returns the next point.
fn route(from: Vec2, goal: Vec2) -> Vec2 {
    let (a, b) = (room_at(from), room_at(goal));
    if a == b || a == Room::Outside || b == Room::Outside {
        return goal;
    }
    // Kitchen <-> living and bedroom <-> living are direct doors; kitchen <-> bedroom too.
    match doorway(a, b) {
        Some((near, far)) => {
            if from.distance(near) < 0.35 {
                far
            } else {
                near
            }
        }
        None => goal,
    }
}

fn act(
    time: Res<Time>,
    level: Res<Level>,
    mut game: ResMut<Game>,
    mut caught: MessageWriter<Caught>,
    mouse: Single<(&Milo, &Transform), Without<Owner>>,
    owner: Single<(&mut Owner, &mut Transform)>,
) {
    let dt = time.delta_secs().min(0.05);
    let (m, mtf) = *mouse;
    let (mut o, mut tf) = owner.into_inner();
    let here = tf.translation.xz();
    let mut goal = None;
    let mut speed = PATROL_SPEED * game.difficulty();
    match o.mood {
        Mood::Patrol => {
            if o.wait > 0.0 {
                o.wait -= dt;
            } else {
                let wp = PATROL[o.waypoint];
                if here.distance(wp) < 0.3 {
                    o.waypoint = (o.waypoint + 1) % PATROL.len();
                    o.wait = if o.waypoint % 3 == 0 { 1.5 } else { 0.0 };
                } else {
                    goal = Some(wp);
                }
            }
        }
        Mood::Suspicious => {
            // Stop and stare at the noise.
            let d = o.last_seen - here;
            if d.length() > 0.1 {
                let target = f32::atan2(-d.x, -d.y);
                o.yaw = turn_toward(o.yaw, target, 3.0 * dt);
            }
        }
        Mood::Chase => {
            goal = Some(if o.sees_mouse {
                mtf.translation.xz()
            } else {
                o.last_seen
            });
            speed = CHASE_SPEED * game.difficulty();
        }
        Mood::Search => {
            if here.distance(o.last_seen) > 0.4 {
                goal = Some(o.last_seen);
                speed *= 1.4;
            } else {
                o.yaw += dt * 1.6; // look around
            }
        }
    }
    if let Some(g) = goal {
        let next = route(here, g);
        let d = next - here;
        if d.length() > 0.05 {
            let dir = d.normalize();
            o.yaw = turn_toward(o.yaw, f32::atan2(-dir.x, -dir.y), 8.0 * dt);
            let mut pos = tf.translation;
            let step = Vec3::new(dir.x, 0.0, dir.y) * speed * dt;
            if move_body(&level, &mut pos, step, RADIUS, TALL, 0.02) {
                // Blocked by furniture: try sliding sideways a bit.
                let side = Vec3::new(-dir.y, 0.0, dir.x) * speed * dt;
                move_body(&level, &mut pos, side, RADIUS, TALL, 0.02);
            }
            pos.y = 0.0;
            tf.translation = pos;
            o.walk_anim += dt * speed * 5.0;
        }
    }
    tf.rotation = Quat::from_rotation_y(o.yaw);

    // Swat!
    let mpos = mtf.translation;
    if game.playing()
        && m.invulnerable <= 0.0
        && o.mood == Mood::Chase
        && here.distance(mpos.xz()) < CATCH_RANGE + RADIUS
        && mpos.y < CATCH_HEIGHT
    {
        caught.write(Caught);
        o.mood = Mood::Patrol;
        o.alert = 0.0;
        o.wait = 2.0;
        game.swats += 1;
    }
}

fn turn_toward(yaw: f32, target: f32, max: f32) -> f32 {
    let mut d = (target - yaw) % std::f32::consts::TAU;
    if d > std::f32::consts::PI {
        d -= std::f32::consts::TAU;
    } else if d < -std::f32::consts::PI {
        d += std::f32::consts::TAU;
    }
    yaw + d.clamp(-max, max)
}

fn animate(
    time: Res<Time>,
    owner: Single<&Owner>,
    mut legs: Query<(&Leg, &mut Transform), (Without<Broom>, Without<MoodLamp>)>,
    mut broom: Single<&mut Transform, (With<Broom>, Without<MoodLamp>)>,
    lamp: Single<(&mut Visibility, &mut MeshMaterial3d<StandardMaterial>), With<MoodLamp>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    for (leg, mut tf) in &mut legs {
        tf.rotation = Quat::from_rotation_x((owner.walk_anim).sin() * 0.5 * leg.0);
    }
    let swing = if owner.mood == Mood::Chase {
        -1.2 + (time.elapsed_secs() * 9.0).sin() * 0.8
    } else {
        0.0
    };
    broom.rotation = Quat::from_rotation_x(swing);
    let (mut vis, mat) = lamp.into_inner();
    *vis = match owner.mood {
        Mood::Patrol if owner.alert < 0.05 => Visibility::Hidden,
        _ => Visibility::Visible,
    };
    if let Some(mut m) = materials.get_mut(&mat.0) {
        let (c, e) = match owner.mood {
            Mood::Chase => (Color::srgb(1.0, 0.1, 0.05), LinearRgba::rgb(6.0, 0.3, 0.2)),
            Mood::Search => (Color::srgb(1.0, 0.5, 0.0), LinearRgba::rgb(5.0, 2.0, 0.0)),
            _ => (
                Color::srgb(1.0, 0.9, 0.2),
                LinearRgba::rgb(4.0 * owner.alert + 0.5, 3.0 * owner.alert + 0.4, 0.2),
            ),
        };
        m.base_color = c;
        m.emissive = e;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sight_rules() {
        let level = Level::build();
        let owner = Vec3::new(4.0, 0.0, 2.0);
        // Facing -Z (yaw 0); a mouse 3 m ahead in the open is seen.
        assert!(can_see(&level, owner, 0.0, Vec3::new(4.0, 0.0, -1.0)));
        // Behind the owner: not seen.
        assert!(!can_see(&level, owner, 0.0, Vec3::new(4.0, 0.0, 5.0)));
        // Under the coffee table: hidden.
        assert!(!can_see(&level, owner, 0.0, Vec3::new(4.6, 0.0, -3.2)));
        // Behind the sofa back (owner in the living room looking north at the sofa: a mouse
        // between the backrest and the wall is covered).
        assert!(!can_see(&level, Vec3::new(5.0, 0.0, -2.0), 0.0, Vec3::new(5.0, 0.0, -5.75)));
        // In the kitchen behind the wall: not seen.
        assert!(!can_see(
            &level,
            Vec3::new(1.0, 0.0, -1.0),
            std::f32::consts::FRAC_PI_2,
            Vec3::new(-2.0, 0.0, -1.0)
        ));
    }

    #[test]
    fn routes_go_through_doors() {
        let next = route(Vec2::new(4.0, -1.0), Vec2::new(-4.0, -4.0));
        assert_eq!(next, Vec2::new(0.6, -3.0));
        assert_eq!(
            route(Vec2::new(0.6, -3.0), Vec2::new(-4.0, -4.0)),
            Vec2::new(-0.6, -3.0)
        );
        assert_eq!(
            route(Vec2::new(4.0, -1.0), Vec2::new(5.0, 2.0)),
            Vec2::new(5.0, 2.0)
        );
    }
}
