//! The homeowner: lives a routine (cooks, washes up, checks the fridge, watches TV, reads, looks out of the
//! window), and reacts to Milo through what he senses. States:
//! Idle → Walking → Routine → Idle ... (calm);
//! Suspicious (stops, turns to the noise or glimpse) → Investigating (goes to look) → Searching (checks
//! around the last known spot) → Returning (back to his routine); Chasing when he clearly sees Milo.
//! He never knows exactly where Milo is unless he sees him: sounds give only a rough guess. If he sees Milo
//! slip into a hiding spot he goes and checks it.

use bevy::prelude::*;

use super::navigation::{TALL, turn_toward, walk, yaw_to};
use super::perception::{guess_from_sound, sight};
use crate::missions::{Caught, Game};
use crate::player::Milo;
use crate::stealth::detection::visibility;
use crate::stealth::noise::{NoiseEvent, loudness_at};
use crate::ui::Toast;
use crate::world::house::Level;

const WALK_SPEED: f32 = 1.0;
const SEARCH_SPEED: f32 = 1.3;
const INVESTIGATE_SPEED: f32 = 0.8;
pub const CHASE_SPEED: f32 = 2.6;
const CATCH_RANGE: f32 = 0.85;
const CATCH_HEIGHT: f32 = 1.3;
const SUSPICIOUS_AT: f32 = 0.3;
const INVESTIGATE_AT: f32 = 0.6;

#[derive(Clone, Copy, Debug)]
pub struct Activity {
    pub name: &'static str,
    pub spot: Vec2,
    pub yaw: f32,
    pub secs: f32,
}

const HALF_PI: f32 = std::f32::consts::FRAC_PI_2;
pub const ROUTINE: [Activity; 6] = [
    Activity { name: "gătește la plită", spot: Vec2::new(-3.4, -4.75), yaw: 0.0, secs: 14.0 },
    Activity { name: "spală vasele", spot: Vec2::new(-6.2, -4.75), yaw: 0.0, secs: 9.0 },
    Activity { name: "se uită pe fereastră", spot: Vec2::new(-7.3, -3.2), yaw: HALF_PI, secs: 6.0 },
    Activity { name: "citește în dormitor", spot: Vec2::new(-5.8, 3.0), yaw: HALF_PI, secs: 12.0 },
    Activity { name: "se uită la televizor", spot: Vec2::new(6.2, 0.5), yaw: -HALF_PI, secs: 14.0 },
    Activity { name: "ia ceva din frigider", spot: Vec2::new(-0.5, -4.75), yaw: 0.0, secs: 5.0 },
];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum OwnerState {
    Idle,
    Walking,
    Routine,
    Suspicious,
    Investigating,
    Searching,
    Chasing,
    Returning,
}

impl OwnerState {
    pub fn calm(self) -> bool {
        matches!(self, OwnerState::Idle | OwnerState::Walking | OwnerState::Routine | OwnerState::Returning)
    }
    pub fn describe(self, o: &Owner) -> String {
        let act = ROUTINE[o.routine].name;
        match self {
            OwnerState::Idle => "se odihnește".into(),
            OwnerState::Walking => format!("pleacă: {act}"),
            OwnerState::Routine => act.into(),
            OwnerState::Suspicious => "a auzit ceva...".into(),
            OwnerState::Investigating => "vine să vadă ce e".into(),
            OwnerState::Searching => "te caută!".into(),
            OwnerState::Chasing => "TE FUGĂREȘTE!".into(),
            OwnerState::Returning => "se întoarce la treburile lui".into(),
        }
    }
}

#[derive(Component, Debug)]
pub struct Owner {
    pub state: OwnerState,
    /// 0..1: how sure he is that a mouse is about. Sight fills it fast, sound slower; it fades when calm.
    pub awareness: f32,
    pub yaw: f32,
    /// Seconds left in the current state (Idle, Routine, Suspicious, looking around, Searching).
    pub timer: f32,
    pub routine: usize,
    /// Where he thinks Milo is (last seen, or a guess from a sound).
    pub interest: Vec2,
    pub since_seen: f32,
    pub sees_mouse: bool,
    /// He saw Milo hide here: he will check this spot.
    pub saw_hide: Option<Vec2>,
    search: [Vec2; 4],
    search_i: usize,
    look: f32,
    stuck: f32,
    pub walk_anim: f32,
}

impl Default for Owner {
    fn default() -> Self {
        Self {
            state: OwnerState::Walking,
            awareness: 0.0,
            yaw: 0.0,
            timer: 0.0,
            routine: 0,
            interest: Vec2::ZERO,
            since_seen: f32::INFINITY,
            sees_mouse: false,
            saw_hide: None,
            search: [Vec2::ZERO; 4],
            search_i: 0,
            look: 0.0,
            stuck: 0.0,
            walk_anim: 0.0,
        }
    }
}

/// What the owner perceived this frame.
#[derive(Clone, Copy, Debug, Default)]
pub struct Senses {
    /// 0..1 how well he sees Milo.
    pub sight: f32,
    pub mouse: Vec2,
    /// Loudest noise heard: (guessed position, strength 0..1, one-off bang?).
    pub heard: Option<(Vec2, f32, bool)>,
}

impl Owner {
    /// Where he is walking to, if anywhere.
    pub fn goal(&self) -> Option<Vec2> {
        match self.state {
            OwnerState::Walking | OwnerState::Returning => Some(ROUTINE[self.routine].spot),
            OwnerState::Investigating if self.look <= 0.0 => Some(self.interest),
            OwnerState::Chasing => Some(self.interest),
            OwnerState::Searching if self.look <= 0.0 => Some(self.search[self.search_i]),
            _ => None,
        }
    }

    pub fn speed(&self) -> f32 {
        match self.state {
            OwnerState::Chasing => CHASE_SPEED,
            OwnerState::Searching => SEARCH_SPEED,
            OwnerState::Investigating => INVESTIGATE_SPEED,
            _ => WALK_SPEED,
        }
    }

    fn enter(&mut self, state: OwnerState) {
        self.state = state;
        self.look = 0.0;
        self.stuck = 0.0;
        self.timer = match state {
            OwnerState::Idle => 2.0,
            OwnerState::Routine => ROUTINE[self.routine].secs,
            OwnerState::Suspicious => 2.5,
            OwnerState::Searching => 14.0,
            _ => 0.0,
        };
        if state == OwnerState::Searching {
            // Look around the last known spot: four points about a metre away.
            let c = self.interest;
            self.search = [c + Vec2::new(0.9, 0.3), c + Vec2::new(-0.3, 0.9), c + Vec2::new(-0.9, -0.3), c + Vec2::new(0.3, -0.9)];
            self.search_i = 0;
            self.awareness = self.awareness.max(0.7);
        }
    }

    /// Update awareness and state from what he senses. `at_goal`: he reached where he was walking.
    pub fn think(&mut self, s: Senses, at_goal: bool, dt: f32, difficulty: f32) {
        use OwnerState::*;
        self.sees_mouse = s.sight > 0.0;
        if self.sees_mouse {
            self.awareness += s.sight * 2.2 * difficulty * dt;
            self.interest = s.mouse;
            self.since_seen = 0.0;
        } else {
            self.since_seen += dt;
        }
        if let Some((guess, strength, bang)) = s.heard {
            self.awareness += if bang { strength * 0.45 } else { strength * 0.9 * dt };
            if !self.sees_mouse && self.state != Chasing {
                self.interest = guess;
            }
        }
        let stimulus = self.sees_mouse || s.heard.is_some();
        if !stimulus && self.state != Chasing {
            let fade = if self.state == Searching { 0.04 } else { 0.1 };
            self.awareness -= fade * dt;
        }
        // Only seeing Milo can make him certain.
        let cap = if self.sees_mouse || self.state == Chasing { 1.0 } else { 0.95 };
        self.awareness = self.awareness.clamp(0.0, cap);
        self.timer -= dt;

        if self.awareness >= 1.0 && self.sees_mouse && self.state != Chasing {
            self.enter(Chasing);
            return;
        }
        match self.state {
            Idle | Walking | Routine | Returning if self.awareness >= SUSPICIOUS_AT => self.enter(Suspicious),
            Idle if self.timer <= 0.0 => {
                self.routine = (self.routine + 1) % ROUTINE.len();
                self.enter(Walking);
            }
            Walking | Returning if at_goal => self.enter(Routine),
            Routine if self.timer <= 0.0 => self.enter(Idle),
            Suspicious if self.awareness >= INVESTIGATE_AT => self.enter(Investigating),
            Suspicious if self.timer <= 0.0 => {
                let next = if self.awareness >= SUSPICIOUS_AT { Investigating } else { Returning };
                self.enter(next);
            }
            Investigating if self.awareness < 0.2 => self.enter(Returning),
            Investigating if at_goal && self.look <= 0.0 => self.look = 3.0,
            Investigating if self.look > 0.0 => {
                self.look -= dt;
                if self.look <= 0.0 {
                    let next = if self.awareness >= INVESTIGATE_AT { Searching } else { Returning };
                    self.enter(next);
                }
            }
            Chasing if !self.sees_mouse && (at_goal || self.since_seen > 6.0) => self.enter(Searching),
            Searching if self.timer <= 0.0 => self.enter(Returning),
            Searching if self.look > 0.0 => {
                self.look -= dt;
                if self.look <= 0.0 {
                    self.search_i = (self.search_i + 1) % self.search.len();
                }
            }
            Searching if at_goal => self.look = 1.5,
            _ => {}
        }
    }
}

#[derive(Component)]
struct Leg(f32);
#[derive(Component)]
struct Broom;
#[derive(Component)]
struct MoodLamp;

pub(super) fn plugin(app: &mut App) {
    app.add_systems(Startup, spawn_owner).add_systems(Update, (brain, animate).chain().in_set(super::OwnerSystems));
}

/// Sense, think, move, and swat.
fn brain(
    time: Res<Time>,
    level: Res<Level>,
    mut game: ResMut<Game>,
    mut toast: ResMut<Toast>,
    mut noises: MessageReader<NoiseEvent>,
    mut caught: MessageWriter<Caught>,
    milo: Single<(&Milo, &Transform), Without<Owner>>,
    owner: Single<(&mut Owner, &mut Transform)>,
) {
    let dt = time.delta_secs().min(0.05);
    let (m, mtf) = *milo;
    let (mut o, mut tf) = owner.into_inner();
    let mpos = mtf.translation;
    let ear = tf.translation + Vec3::Y * TALL * 0.9;
    let active = game.playing() && m.invulnerable <= 0.0;

    // He saw Milo slip into a hiding spot: remember it.
    if m.hidden.is_some() && o.sees_mouse && o.saw_hide.is_none() {
        o.saw_hide = Some(mpos.xz());
        o.interest = mpos.xz();
    } else if m.hidden.is_none() {
        o.saw_hide = None;
    }

    let mut senses = Senses { mouse: mpos.xz(), ..default() };
    if active {
        senses.sight = sight(&level, tf.translation, o.yaw, mpos, visibility(m, level.hide_at(mpos)));
        for n in noises.read() {
            let loud = loudness_at(&level, n, ear);
            if loud > senses.heard.map_or(0.0, |h| h.1) {
                senses.heard = Some((guess_from_sound(n.pos.xz(), ear.xz()), loud, n.impulse));
            }
        }
    } else {
        noises.clear();
    }
    let here = tf.translation.xz();
    let at_goal = o.goal().is_some_and(|g| here.distance(g) < 0.4) || o.stuck > 2.5;
    o.think(senses, at_goal, dt, game.difficulty());

    // Move toward the goal, or turn as the state wants.
    if let Some(goal) = o.goal() {
        let speed = o.speed() * game.difficulty();
        let before = tf.translation;
        let mut pos = tf.translation;
        if let Some(dir) = walk(&level, &mut pos, goal, speed, dt) {
            o.yaw = turn_toward(o.yaw, yaw_to(dir), 8.0 * dt);
            let moved = pos.distance(before);
            o.stuck = if moved < speed * dt * 0.3 { o.stuck + dt } else { 0.0 };
            o.walk_anim += dt * speed * 5.0;
        }
        tf.translation = pos;
    } else {
        o.stuck = 0.0;
        let target = match o.state {
            OwnerState::Routine => Some(ROUTINE[o.routine].yaw),
            OwnerState::Suspicious => Some(yaw_to(o.interest - here)),
            _ => None,
        };
        match target {
            Some(t) => o.yaw = turn_toward(o.yaw, t, 3.0 * dt),
            None if o.state != OwnerState::Idle => o.yaw += dt * 1.8, // looking around
            None => {}
        }
    }
    tf.rotation = Quat::from_rotation_y(o.yaw);

    // Swat! (chasing and close), or found Milo in the hiding spot he saw him enter.
    let close = here.distance(mpos.xz()) < CATCH_RANGE && mpos.y < CATCH_HEIGHT;
    let found = o.saw_hide.is_some_and(|p| p.distance(mpos.xz()) < 0.5) && m.hidden.is_some();
    if active && close && (o.state == OwnerState::Chasing || found) {
        if found {
            toast.show("Te-a văzut când te-ai ascuns!");
        }
        caught.write(Caught);
        o.awareness = 0.0;
        o.saw_hide = None;
        o.enter_returning();
        game.swats += 1;
    }
}

impl Owner {
    pub fn enter_returning(&mut self) {
        self.enter(OwnerState::Returning);
    }
    /// Start a chase toward `at` (used by the demo scenes).
    pub fn alarm(&mut self, at: Vec2) {
        self.awareness = 1.0;
        self.interest = at;
        self.since_seen = 0.0;
        self.enter(OwnerState::Chasing);
    }
    /// Make him suspicious of `at` (used by the demo scenes).
    pub fn alert_to(&mut self, at: Vec2) {
        self.awareness = 0.5;
        self.interest = at;
        self.enter(OwnerState::Suspicious);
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
    let start = ROUTINE[ROUTINE.len() - 1].spot;
    commands
        .spawn((
            Owner::default(),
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
    let swing = if owner.state == OwnerState::Chasing {
        -1.2 + (time.elapsed_secs() * 9.0).sin() * 0.8
    } else {
        0.0
    };
    broom.rotation = Quat::from_rotation_x(swing);
    let (mut vis, mat) = lamp.into_inner();
    *vis = if owner.awareness < 0.05 && owner.state.calm() { Visibility::Hidden } else { Visibility::Visible };
    if let Some(mut m) = materials.get_mut(&mat.0) {
        let (c, e) = match owner.state {
            OwnerState::Chasing => (Color::srgb(1.0, 0.1, 0.05), LinearRgba::rgb(6.0, 0.3, 0.2)),
            OwnerState::Searching | OwnerState::Investigating => (Color::srgb(1.0, 0.5, 0.0), LinearRgba::rgb(5.0, 2.0, 0.0)),
            _ => (Color::srgb(1.0, 0.9, 0.2), LinearRgba::rgb(4.0 * owner.awareness + 0.5, 3.0 * owner.awareness + 0.4, 0.2)),
        };
        m.base_color = c;
        m.emissive = e;
    }
}


#[cfg(test)]
mod tests {
    use super::*;

    fn run(o: &mut Owner, s: Senses, at_goal: bool, secs: f32) {
        let dt = 1.0 / 30.0;
        for _ in 0..(secs / dt) as usize {
            o.think(s, at_goal, dt, 1.0);
        }
    }

    #[test]
    fn calm_routine_cycles() {
        let mut o = Owner::default();
        o.think(Senses::default(), true, 0.1, 1.0);
        assert_eq!(o.state, OwnerState::Routine);
        run(&mut o, Senses::default(), false, ROUTINE[0].secs + 0.5);
        assert_eq!(o.state, OwnerState::Idle);
        run(&mut o, Senses::default(), false, 2.5);
        assert_eq!((o.state, o.routine), (OwnerState::Walking, 1));
    }

    #[test]
    fn a_noise_makes_him_suspicious_then_investigate_but_not_chase() {
        let mut o = Owner { state: OwnerState::Routine, timer: 10.0, ..default() };
        let noise = Senses { heard: Some((Vec2::new(1.0, 2.0), 0.8, false)), ..default() };
        run(&mut o, noise, false, 0.6);
        assert_eq!(o.state, OwnerState::Suspicious);
        assert_eq!(o.interest, Vec2::new(1.0, 2.0), "goes by the guess, not Milo's real position");
        run(&mut o, noise, false, 3.0);
        assert_eq!(o.state, OwnerState::Investigating);
        run(&mut o, noise, false, 5.0);
        assert!(o.awareness < 1.0 && o.state != OwnerState::Chasing, "sound alone never gives a chase");
        // Arrives, looks around, finds nothing more: searches (still quite sure), later goes back.
        run(&mut o, Senses::default(), true, 3.5);
        assert_eq!(o.state, OwnerState::Searching);
        run(&mut o, Senses::default(), false, 15.0);
        assert_eq!(o.state, OwnerState::Returning);
    }

    #[test]
    fn seeing_milo_leads_to_a_chase_and_losing_him_to_a_search() {
        let mut o = Owner { state: OwnerState::Routine, timer: 10.0, ..default() };
        let seen = Senses { sight: 0.8, mouse: Vec2::new(3.0, 1.0), ..default() };
        run(&mut o, seen, false, 1.0);
        assert_eq!(o.state, OwnerState::Chasing);
        // Milo vanishes: he runs to where he last saw him, then searches around it.
        run(&mut o, Senses::default(), false, 1.0);
        assert_eq!(o.state, OwnerState::Chasing);
        assert_eq!(o.goal(), Some(Vec2::new(3.0, 1.0)));
        o.think(Senses::default(), true, 0.03, 1.0);
        assert_eq!(o.state, OwnerState::Searching);
        assert!(o.goal().is_some_and(|g| g.distance(Vec2::new(3.0, 1.0)) < 1.0));
    }

    #[test]
    fn a_quick_glimpse_only_makes_him_suspicious() {
        let mut o = Owner { state: OwnerState::Walking, ..default() };
        let glimpse = Senses { sight: 0.3, ..default() };
        run(&mut o, glimpse, false, 0.5);
        assert_eq!(o.state, OwnerState::Suspicious);
        run(&mut o, Senses::default(), false, 8.0);
        assert!(o.state.calm(), "calms down: {:?}", o.state);
    }

    #[test]
    fn every_routine_spot_is_reachable_from_the_previous_one() {
        let level = Level::build();
        for i in 0..ROUTINE.len() {
            let from = ROUTINE[(i + ROUTINE.len() - 1) % ROUTINE.len()].spot;
            let to = ROUTINE[i].spot;
            let mut pos = Vec3::new(from.x, 0.0, from.y);
            assert!(!level.inside_any(pos + Vec3::Y * 0.5), "{} spot is inside furniture", ROUTINE[i].name);
            for _ in 0..3000 {
                walk(&level, &mut pos, to, WALK_SPEED, 1.0 / 30.0);
            }
            assert!(pos.xz().distance(to) < 0.4, "stuck going to '{}' at {pos}", ROUTINE[i].name);
        }
    }
}
