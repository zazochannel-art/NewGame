//! Arcade mode: a chain of timed missions on the farm (drive through gates, plough, sow, harvest, deliver,
//! collect coins, rally round the valley) with a score, a combo multiplier, lives and a saved record.
//! Every mission sets up its own field / grain / tool, so it can be played in any state of the farm.
//! After the last mission the chain starts again one level harder (more work, less time).
//! F2 turns the arcade off (the plain farm game) and on again; Enter starts a new game after "Game over".

use std::f32::consts::{FRAC_PI_2, TAU};

use bevy::prelude::*;

use crate::farm::{CellState, Economy, Farm, Tool, YIELD_PER_CELL};
use crate::hud::{HudSetup, UiFont};
use crate::noise::rand01;
use crate::player::{Driving, Player, Toast};
use crate::scenery::{Colliders, SILO_POS};
use crate::tractor::{BIN_CAPACITY_KG, FUEL_CAPACITY, Tractor};
use crate::valley::{self, Terrain};

pub const START_LIVES: u32 = 3;
const MAX_LIVES: u32 = 5;
const INTRO_SECONDS: f32 = 4.0;
const RESULT_SECONDS: f32 = 4.0;
/// Scoring events closer together than this keep the combo going.
pub const COMBO_WINDOW: f32 = 3.0;
pub const MAX_MULTIPLIER: u64 = 5;
const GATE_RADIUS: f32 = 3.4;
const GATE_PASS_DISTANCE: f32 = 4.6;
const COIN_PICKUP_DISTANCE: f32 = 3.2;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Route {
    /// East along the main road from the yard, onto the loop.
    MainRoad,
    /// Almost all the way round the loop road.
    RingRoad,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Gates(Route),
    Plough(usize),
    Sow(usize),
    Harvest(usize),
    Deliver,
    Coins,
}

pub struct MissionDef {
    pub title: &'static str,
    pub kind: Kind,
    /// Gates, patches, kg or coins at level 1.
    pub goal: u32,
    /// Time limit at level 1.
    pub seconds: f32,
    /// Coins paid into the farm on success (times the level).
    pub reward: i64,
}

pub static MISSIONS: [MissionDef; 7] = [
    MissionDef {
        title: "Încălzirea",
        kind: Kind::Gates(Route::MainRoad),
        goal: 6,
        seconds: 50.0,
        reward: 40,
    },
    MissionDef {
        title: "Arătura fulger",
        kind: Kind::Plough(0),
        goal: 30,
        seconds: 75.0,
        reward: 60,
    },
    MissionDef {
        title: "Semănătorul grăbit",
        kind: Kind::Sow(1),
        goal: 30,
        seconds: 75.0,
        reward: 60,
    },
    MissionDef {
        title: "Recolta de aur",
        kind: Kind::Harvest(2),
        goal: 500,
        seconds: 80.0,
        reward: 80,
    },
    MissionDef {
        title: "Livrare expres",
        kind: Kind::Deliver,
        goal: 600,
        seconds: 55.0,
        reward: 70,
    },
    MissionDef {
        title: "Vânătoarea de monede",
        kind: Kind::Coins,
        goal: 10,
        seconds: 100.0,
        reward: 90,
    },
    MissionDef {
        title: "Raliul văii",
        kind: Kind::Gates(Route::RingRoad),
        goal: 12,
        seconds: 110.0,
        reward: 120,
    },
];

/// "30 de petice", "5 porți": Romanian puts "de" after numbers from 20 up (except 101-119 and so on).
fn count(n: u32, noun: &str) -> String {
    let rest = n % 100;
    if n >= 20 && (rest == 0 || rest >= 20) {
        format!("{n} de {noun}")
    } else {
        format!("{n} {noun}")
    }
}

impl MissionDef {
    pub fn goal_at(&self, level: u32) -> u32 {
        let l = level.saturating_sub(1);
        match self.kind {
            Kind::Gates(Route::MainRoad) => self.goal,
            Kind::Gates(Route::RingRoad) => self.goal,
            Kind::Plough(_) | Kind::Sow(_) => (self.goal + 10 * l).min(100),
            Kind::Harvest(_) => (self.goal + 250 * l).min(BIN_CAPACITY_KG),
            Kind::Deliver => (self.goal + 300 * l).min(BIN_CAPACITY_KG),
            Kind::Coins => (self.goal + 3 * l).min(30),
        }
    }

    /// More work gets proportionally more time, then every level takes 15 % off (down to half).
    pub fn seconds_at(&self, level: u32) -> f32 {
        let l = level.saturating_sub(1) as i32;
        let work = self.goal_at(level) as f32 / self.goal as f32;
        self.seconds * work * 0.85f32.powi(l).max(0.5)
    }

    pub fn description(&self, goal: u32) -> String {
        match self.kind {
            Kind::Gates(Route::MainRoad) => format!(
                "Urcă în tractor (E) și treci prin {} aurii de pe drumul mare. Shift = turbo!",
                count(goal, "porți")
            ),
            Kind::Gates(Route::RingRoad) => format!(
                "Treci prin {} de pe drumul de centură, în ordine. Turbo cu Shift!",
                count(goal, "porți")
            ),
            Kind::Plough(f) => format!(
                "Ară {} pe câmpul {}. Plugul e pregătit: coboară-l cu Q.",
                count(goal, "petice"),
                f + 1
            ),
            Kind::Sow(f) => format!(
                "Seamănă {} pe câmpul {}. Semănătoarea e pregătită: Q.",
                count(goal, "petice"),
                f + 1
            ),
            Kind::Harvest(f) => format!(
                "Recoltează {} kg de grâu copt pe câmpul {}. Combina e pregătită: Q.",
                goal,
                f + 1
            ),
            Kind::Deliver => format!(
                "Ai {goal} kg în buncăr: oprește lângă siloz, coboară (E) și descarcă (E)."
            ),
            Kind::Coins => format!(
                "Adună {} de aur din vale, pe jos sau cu tractorul.",
                count(goal, "monede")
            ),
        }
    }

    pub fn progress_label(&self, progress: u32, goal: u32) -> String {
        match self.kind {
            Kind::Gates(_) => format!("Porți: {progress} / {goal}"),
            Kind::Plough(_) => format!("Petice arate: {progress} / {goal}"),
            Kind::Sow(_) => format!("Petice semănate: {progress} / {goal}"),
            Kind::Harvest(_) => format!("Grâu recoltat: {progress} / {goal} kg"),
            Kind::Deliver => format!("Grâu descărcat: {progress} / {goal} kg"),
            Kind::Coins => format!("Monede: {progress} / {goal}"),
        }
    }

    /// Points for one unit of progress (before the combo and the level).
    pub fn unit_points(&self) -> u64 {
        match self.kind {
            Kind::Gates(_) => 150,
            Kind::Plough(_) | Kind::Sow(_) => 10,
            Kind::Harvest(_) | Kind::Deliver => 1,
            Kind::Coins => 75,
        }
    }

    /// How much `units` of progress feed the combo chain.
    pub fn combo_weight(&self, units: u32) -> u32 {
        match self.kind {
            Kind::Gates(_) => 6 * units,
            Kind::Plough(_) | Kind::Sow(_) => units,
            Kind::Harvest(_) => (units / YIELD_PER_CELL).max(1),
            Kind::Deliver => 6,
            Kind::Coins => 3 * units,
        }
    }
}

/// Quick work in a row raises the multiplier: x2 after 6 hits, up to x5. A pause of 3 s ends the chain.
#[derive(Clone, Copy, Default, Debug)]
pub struct Combo {
    pub chain: u32,
    pub timer: f32,
}

impl Combo {
    pub fn multiplier(&self) -> u64 {
        (1 + self.chain as u64 / 6).min(MAX_MULTIPLIER)
    }
    pub fn hit(&mut self, weight: u32) {
        self.chain += weight;
        self.timer = COMBO_WINDOW;
    }
    pub fn tick(&mut self, dt: f32) {
        if self.timer > 0.0 {
            self.timer -= dt;
            if self.timer <= 0.0 {
                self.chain = 0;
            }
        }
    }
}

/// 3 stars with more than half the time left, 2 with more than a quarter, else 1.
pub fn stars(time_left: f32, total: f32) -> u32 {
    let f = time_left / total.max(0.001);
    if f > 0.5 {
        3
    } else if f > 0.25 {
        2
    } else {
        1
    }
}

/// The gate centres on the ground (x, z), in the order they must be passed.
pub fn gate_points(route: Route) -> Vec<Vec2> {
    match route {
        Route::MainRoad => {
            let mut p: Vec<Vec2> = [14.0, 30.0, 46.0, 62.0, 76.0]
                .iter()
                .map(|&x| Vec2::new(x, valley::main_road_z(x)))
                .collect();
            p.push(valley::ring_road_point(0.42));
            p
        }
        Route::RingRoad => (0..12)
            .map(|i| valley::ring_road_point(0.3 + i as f32 * TAU / 13.0))
            .collect(),
    }
}

/// Coin spots on the valley floor, away from buildings, trees, water and each other.
pub fn coin_spots(n: u32, seed: i64, terrain: &Terrain, colliders: &[(Vec2, f32)]) -> Vec<Vec2> {
    let mut spots: Vec<Vec2> = Vec::new();
    let mut i = 0i64;
    while spots.len() < n as usize && i < 20_000 {
        let s = seed * 100_003 + i * 3;
        i += 1;
        let angle = rand01(s) * TAU;
        let r = 20.0 + rand01(s + 1) * 85.0;
        let p = Vec2::new(angle.cos(), angle.sin()) * r;
        let ok = valley::rim_weight(p) < 0.05
            && terrain.height_at(p) > valley::WATER_LEVEL + 1.5
            && colliders.iter().all(|&(c, cr)| c.distance(p) > cr + 2.0)
            && spots.iter().all(|q| q.distance(p) > 14.0);
        if ok {
            spots.push(p);
        }
    }
    spots
}

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Phase {
    /// Showing the mission card; the clock has not started.
    Intro(f32),
    Running,
    Success(f32),
    Failed(f32),
    GameOver,
}

#[derive(Resource)]
pub struct Arcade {
    pub enabled: bool,
    pub phase: Phase,
    pub index: usize,
    pub level: u32,
    pub lives: u32,
    pub score: u64,
    pub best: u64,
    pub new_best: bool,
    pub goal: u32,
    pub progress: u32,
    pub baseline: u32,
    pub time_left: f32,
    pub total_time: f32,
    pub combo: Combo,
    pub last_bonus: u64,
    pub last_stars: u32,
    /// "+150 x2" over the action for a moment.
    pub popup: (String, f32),
    /// Where the guide arrow points, and how far it is.
    pub target: Option<Vec3>,
    pub target_distance: f32,
    pub running_for: f32,
    needs_setup: bool,
    has_objects: bool,
}

impl Arcade {
    pub fn new() -> Self {
        // LI_MISSION=4 starts at mission 4 (for the scripted screenshots).
        let index = std::env::var("LI_MISSION")
            .ok()
            .and_then(|s| s.parse::<usize>().ok())
            .map(|m| m.clamp(1, MISSIONS.len()) - 1)
            .unwrap_or(0);
        Self {
            enabled: true,
            phase: Phase::Intro(INTRO_SECONDS),
            index,
            level: 1,
            lives: START_LIVES,
            score: 0,
            best: load_record(),
            new_best: false,
            goal: 0,
            progress: 0,
            baseline: 0,
            time_left: 0.0,
            total_time: 1.0,
            combo: Combo::default(),
            last_bonus: 0,
            last_stars: 0,
            popup: (String::new(), 0.0),
            target: None,
            target_distance: 0.0,
            running_for: 0.0,
            needs_setup: true,
            has_objects: false,
        }
    }

    pub fn mission(&self) -> &'static MissionDef {
        &MISSIONS[self.index]
    }

    /// Score `units` of new progress; returns the points.
    pub fn gain(&mut self, units: u32) -> u64 {
        let def = self.mission();
        self.combo.hit(def.combo_weight(units));
        let points = def.unit_points() * units as u64 * self.combo.multiplier() * self.level as u64;
        self.score += points;
        let m = self.combo.multiplier();
        self.popup = (
            if m > 1 {
                format!("+{points}   COMBO x{m}")
            } else {
                format!("+{points}")
            },
            1.2,
        );
        points
    }

    /// The mission is done: time bonus, stars, coins for the farm. Returns the coins paid.
    pub fn complete(&mut self) -> i64 {
        self.last_stars = stars(self.time_left, self.total_time);
        self.last_bonus = (self.time_left.max(0.0) * 20.0) as u64 * self.level as u64
            + 100 * self.last_stars as u64 * self.level as u64;
        self.score += self.last_bonus;
        self.phase = Phase::Success(RESULT_SECONDS);
        self.check_record();
        self.mission().reward * self.level as i64
    }

    pub fn fail(&mut self) {
        self.lives = self.lives.saturating_sub(1);
        if self.lives == 0 {
            self.phase = Phase::GameOver;
            self.check_record();
        } else {
            self.phase = Phase::Failed(RESULT_SECONDS);
        }
    }

    /// After the result card: the next mission (or the same one again after a failure).
    pub fn advance(&mut self, success: bool) {
        if success {
            self.index += 1;
            if self.index == MISSIONS.len() {
                self.index = 0;
                self.level += 1;
                self.lives = (self.lives + 1).min(MAX_LIVES);
            }
        }
        self.needs_setup = true;
    }

    pub fn restart(&mut self) {
        self.index = 0;
        self.level = 1;
        self.lives = START_LIVES;
        self.score = 0;
        self.new_best = false;
        self.needs_setup = true;
    }

    fn check_record(&mut self) {
        if self.score > self.best {
            self.best = self.score;
            self.new_best = true;
            save_record(self.best);
        }
    }
}

impl Default for Arcade {
    fn default() -> Self {
        Self::new()
    }
}

/// The record is kept in a text file next to the game.
fn record_path() -> Option<std::path::PathBuf> {
    Some(
        std::env::current_exe()
            .ok()?
            .parent()?
            .join("arcade_record.txt"),
    )
}

fn load_record() -> u64 {
    if cfg!(test) {
        return 0;
    }
    record_path()
        .and_then(|p| std::fs::read_to_string(p).ok())
        .and_then(|s| s.trim().parse().ok())
        .unwrap_or(0)
}

fn save_record(best: u64) {
    if cfg!(test) {
        return;
    }
    if let Some(p) = record_path() {
        let _ = std::fs::write(p, best.to_string());
    }
}

// ---------------------------------------------------------------------------------------------
// Bevy side.
// ---------------------------------------------------------------------------------------------

#[derive(Component)]
struct MissionObject;

#[derive(Component)]
struct Gate(u32);

#[derive(Component)]
struct Coin {
    base_y: f32,
    phase: f32,
}

#[derive(Component)]
struct GuideArrow;

#[derive(Component)]
struct ArcadePanel;
#[derive(Component)]
struct BannerText;
#[derive(Component)]
struct PopupText;

#[derive(Resource)]
struct ArcadeAssets {
    gate: Handle<Mesh>,
    coin: Handle<Mesh>,
    beacon: Handle<Mesh>,
    gate_next: Handle<StandardMaterial>,
    gate_later: Handle<StandardMaterial>,
    gold: Handle<StandardMaterial>,
    beacon_mat: Handle<StandardMaterial>,
}

pub struct ArcadePlugin;

impl Plugin for ArcadePlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Arcade>()
            .add_systems(Startup, (load_assets, spawn_ui.after(HudSetup)))
            .add_systems(
                Update,
                (arcade_keys, run_arcade, animate_objects, update_ui).chain(),
            );
    }
}

fn load_assets(
    mut commands: Commands,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let glow = |materials: &mut Assets<StandardMaterial>, c: Color, e: LinearRgba, a: f32| {
        materials.add(StandardMaterial {
            base_color: c.with_alpha(a),
            emissive: e,
            alpha_mode: if a < 1.0 {
                AlphaMode::Blend
            } else {
                AlphaMode::Opaque
            },
            perceptual_roughness: 0.35,
            metallic: 0.3,
            ..default()
        })
    };
    let gold = glow(
        &mut materials,
        Color::srgb(1.0, 0.8, 0.2),
        LinearRgba::rgb(2.5, 1.7, 0.3),
        1.0,
    );
    let arrow_mat = glow(
        &mut materials,
        Color::srgb(1.0, 0.45, 0.1),
        LinearRgba::rgb(3.0, 1.0, 0.1),
        1.0,
    );
    commands.insert_resource(ArcadeAssets {
        gate: meshes.add(Torus::new(GATE_RADIUS - 0.35, GATE_RADIUS + 0.35)),
        coin: meshes.add(Cylinder::new(0.9, 0.2)),
        beacon: meshes.add(Cylinder::new(0.8, 60.0)),
        gate_next: gold.clone(),
        gate_later: glow(
            &mut materials,
            Color::srgb(0.3, 0.6, 1.0),
            LinearRgba::rgb(0.2, 0.5, 1.2),
            0.55,
        ),
        gold,
        beacon_mat: glow(
            &mut materials,
            Color::srgb(0.4, 1.0, 0.4),
            LinearRgba::rgb(0.5, 2.0, 0.5),
            0.3,
        ),
    });
    // The guide arrow over the farmer / tractor, pointing at what to do next.
    commands.spawn((
        GuideArrow,
        Mesh3d(meshes.add(Cone {
            radius: 0.45,
            height: 1.3,
        })),
        MeshMaterial3d(arrow_mat),
        Transform::default(),
        Visibility::Hidden,
    ));
}

fn spawn_ui(mut commands: Commands, font: Res<UiFont>) {
    let dark = BackgroundColor(Color::srgba(0.05, 0.02, 0.12, 0.62));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: px(10),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            ArcadePanel,
            Text::new(""),
            font.at(20.0),
            TextColor(Color::WHITE),
            TextLayout::justify(Justify::Center),
            Node {
                padding: UiRect::axes(px(18), px(8)),
                ..default()
            },
            dark,
        ));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: percent(15),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            BannerText,
            Text::new(""),
            font.at(34.0),
            TextColor(Color::srgb(1.0, 0.88, 0.35)),
            TextLayout::justify(Justify::Center),
            Node {
                padding: UiRect::axes(px(28), px(16)),
                max_width: px(1000),
                ..default()
            },
            dark,
        ));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: percent(22),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            PopupText,
            Text::new(""),
            font.at(30.0),
            TextColor(Color::srgb(1.0, 0.95, 0.4)),
            TextShadow::default(),
        ));
}

fn arcade_keys(keys: Res<ButtonInput<KeyCode>>, mut arcade: ResMut<Arcade>, mut toast: ResMut<Toast>) {
    if keys.just_pressed(KeyCode::F2) {
        arcade.enabled = !arcade.enabled;
        if arcade.enabled {
            arcade.needs_setup = true;
            toast.show("Arcade pornit: misiunile continuă");
        } else {
            toast.show("Arcade oprit: ferma liberă (F2 pornește iar misiunile)");
        }
    }
    if arcade.enabled
        && arcade.phase == Phase::GameOver
        && (keys.just_pressed(KeyCode::Enter) || keys.just_pressed(KeyCode::NumpadEnter))
    {
        arcade.restart();
    }
}

fn run_arcade(
    mut commands: Commands,
    time: Res<Time>,
    mut arcade: ResMut<Arcade>,
    assets: Res<ArcadeAssets>,
    mut farm: ResMut<Farm>,
    mut economy: ResMut<Economy>,
    mut toast: ResMut<Toast>,
    driving: Res<Driving>,
    terrain: Res<Terrain>,
    colliders: Res<Colliders>,
    mut tractor: Single<(&mut Tractor, &Transform)>,
    player: Single<&Transform, (With<Player>, Without<Tractor>)>,
    gates: Query<(Entity, &Gate, &Transform), (Without<Tractor>, Without<Player>)>,
    coins: Query<(Entity, &Transform), (With<Coin>, Without<Tractor>, Without<Player>)>,
    objects: Query<Entity, With<MissionObject>>,
) {
    let dt = time.delta_secs().min(0.1);
    if !arcade.enabled || arcade.needs_setup {
        if arcade.has_objects {
            for e in &objects {
                commands.entity(e).despawn();
            }
            arcade.has_objects = false;
        }
        if !arcade.enabled {
            arcade.target = None;
            return;
        }
        arcade.needs_setup = false;
        let (t, _) = &mut *tractor;
        setup_mission(
            &mut arcade,
            &mut commands,
            &assets,
            &mut farm,
            &mut economy,
            t,
            &terrain,
            &colliders,
            &mut toast,
        );
        return;
    }
    arcade.popup.1 -= dt;

    let def = arcade.mission();
    let body = if driving.0 {
        tractor.1.translation
    } else {
        player.translation
    };
    match arcade.phase {
        Phase::Intro(t) => {
            arcade.phase = if t - dt <= 0.0 {
                arcade.running_for = 0.0;
                Phase::Running
            } else {
                Phase::Intro(t - dt)
            };
        }
        Phase::Success(t) | Phase::Failed(t) => {
            let success = matches!(arcade.phase, Phase::Success(_));
            if t - dt <= 0.0 {
                arcade.advance(success);
            } else {
                arcade.phase = if success {
                    Phase::Success(t - dt)
                } else {
                    Phase::Failed(t - dt)
                };
            }
            arcade.target = None;
            return;
        }
        Phase::GameOver => {
            arcade.target = None;
            return;
        }
        Phase::Running => {
            arcade.time_left -= dt;
            arcade.running_for += dt;
            arcade.combo.tick(dt);
        }
    }
    let running = arcade.phase == Phase::Running;
    // Gates and coins already count during the countdown, so setting off early is never punished.
    let collecting = running || matches!(arcade.phase, Phase::Intro(_));

    // Progress, and where the arrow points.
    let mut target: Option<Vec3> = None;
    let progress = match def.kind {
        Kind::Gates(_) => {
            let mut passed = arcade.progress;
            if let Some((e, _, tf)) = gates.iter().find(|(_, g, _)| g.0 == arcade.progress) {
                target = Some(tf.translation);
                if collecting && tf.translation.xz().distance(body.xz()) < GATE_PASS_DISTANCE {
                    commands.entity(e).despawn();
                    passed += 1;
                }
            }
            passed
        }
        Kind::Plough(f) | Kind::Sow(f) | Kind::Harvest(f) => {
            let field = &farm.fields[f];
            if !field.rect.contains(body.xz()) {
                let c = field.rect.center();
                target = Some(Vec3::new(c.x, field.height + 1.0, c.y));
            }
            match def.kind {
                Kind::Plough(_) => field.count(CellState::Plowed) as u32,
                Kind::Sow(_) => {
                    (field.count(CellState::Sown)
                        + field.count(CellState::Sprout)
                        + field.count(CellState::Growing)
                        + field.count(CellState::Ripe)) as u32
                }
                _ => field.count(CellState::Stubble) as u32 * YIELD_PER_CELL,
            }
        }
        Kind::Deliver => {
            // Selling empties the silo: the count goes on from what is left.
            arcade.baseline = arcade.baseline.min(economy.silo_kg);
            if body.xz().distance(SILO_POS) > 6.0 {
                target = Some(Vec3::new(SILO_POS.x, terrain.height_at(SILO_POS), SILO_POS.y));
            }
            economy.silo_kg - arcade.baseline
        }
        Kind::Coins => {
            let mut got = arcade.progress;
            let mut nearest = f32::MAX;
            for (e, tf) in &coins {
                let d = tf.translation.xz().distance(body.xz());
                if collecting && d < COIN_PICKUP_DISTANCE {
                    commands.entity(e).despawn();
                    got += 1;
                } else if d < nearest {
                    nearest = d;
                    target = Some(tf.translation);
                }
            }
            got
        }
    };
    arcade.target = target;
    arcade.target_distance = target.map_or(0.0, |t| t.xz().distance(body.xz()));
    if progress > arcade.progress {
        let units = progress - arcade.progress;
        arcade.progress = progress;
        arcade.gain(units);
    }
    if !running {
        return;
    }
    if arcade.progress >= arcade.goal {
        let coins_paid = arcade.complete();
        economy.coins += coins_paid;
        toast.show(format!("Ferma primește {coins_paid} monede ca premiu"));
    } else if arcade.time_left <= 0.0 {
        arcade.time_left = 0.0;
        arcade.fail();
    }
}

fn setup_mission(
    arcade: &mut Arcade,
    commands: &mut Commands,
    assets: &ArcadeAssets,
    farm: &mut Farm,
    economy: &mut Economy,
    tractor: &mut Tractor,
    terrain: &Terrain,
    colliders: &Colliders,
    toast: &mut Toast,
) {
    let def = arcade.mission();
    arcade.goal = def.goal_at(arcade.level);
    arcade.total_time = def.seconds_at(arcade.level);
    arcade.time_left = arcade.total_time;
    arcade.progress = 0;
    arcade.baseline = 0;
    arcade.combo = Combo::default();
    arcade.phase = Phase::Intro(INTRO_SECONDS);
    arcade.has_objects = true;
    // Arcade rules: every mission starts with a full tank and the implement raised.
    tractor.fuel = FUEL_CAPACITY;
    tractor.lowered = false;

    let beacon = |commands: &mut Commands, p: Vec2| {
        commands.spawn((
            MissionObject,
            Mesh3d(assets.beacon.clone()),
            MeshMaterial3d(assets.beacon_mat.clone()),
            Transform::from_xyz(p.x, terrain.height_at(p) + 30.0, p.y),
        ));
    };
    match def.kind {
        Kind::Gates(route) => {
            let points = gate_points(route);
            for (i, &p) in points.iter().enumerate() {
                // Each ring faces the way to the next one.
                let dir = if i + 1 < points.len() {
                    points[i + 1] - p
                } else {
                    p - points[i - 1]
                };
                let yaw = f32::atan2(-dir.x, -dir.y);
                commands.spawn((
                    MissionObject,
                    Gate(i as u32),
                    Mesh3d(assets.gate.clone()),
                    MeshMaterial3d(assets.gate_later.clone()),
                    Transform::from_xyz(p.x, terrain.height_at(p) + GATE_RADIUS + 0.2, p.y)
                        .with_rotation(Quat::from_rotation_y(yaw) * Quat::from_rotation_x(FRAC_PI_2)),
                ));
            }
        }
        Kind::Plough(f) => {
            farm.set_field(f, CellState::Grass);
            tractor.tool = Tool::Plough;
            beacon(commands, farm.fields[f].rect.center());
        }
        Kind::Sow(f) => {
            farm.set_field(f, CellState::Plowed);
            tractor.tool = Tool::Seeder;
            beacon(commands, farm.fields[f].rect.center());
        }
        Kind::Harvest(f) => {
            if tractor.bin_kg + arcade.goal > BIN_CAPACITY_KG {
                economy.silo_kg += tractor.bin_kg;
                toast.show(format!(
                    "Cele {} kg din buncăr au fost mutate în siloz",
                    tractor.bin_kg
                ));
                tractor.bin_kg = 0;
            }
            farm.set_field(f, CellState::Ripe);
            tractor.tool = Tool::Harvester;
            beacon(commands, farm.fields[f].rect.center());
        }
        Kind::Deliver => {
            tractor.bin_kg = tractor.bin_kg.max(arcade.goal);
            arcade.baseline = economy.silo_kg;
            beacon(commands, SILO_POS);
        }
        Kind::Coins => {
            let seed = arcade.level as i64 * 31 + 7;
            for (i, p) in coin_spots(arcade.goal, seed, terrain, &colliders.0)
                .into_iter()
                .enumerate()
            {
                let y = terrain.height_at(p) + 1.4;
                commands.spawn((
                    MissionObject,
                    Coin {
                        base_y: y,
                        phase: i as f32 * 0.7,
                    },
                    Mesh3d(assets.coin.clone()),
                    MeshMaterial3d(assets.gold.clone()),
                    Transform::from_xyz(p.x, y, p.y),
                ));
            }
        }
    }
}

fn animate_objects(
    time: Res<Time>,
    arcade: Res<Arcade>,
    assets: Res<ArcadeAssets>,
    driving: Res<Driving>,
    tractor: Single<&Transform, (With<Tractor>, Without<GuideArrow>, Without<Coin>, Without<Gate>)>,
    player: Single<
        &Transform,
        (
            With<Player>,
            Without<Tractor>,
            Without<GuideArrow>,
            Without<Coin>,
            Without<Gate>,
        ),
    >,
    mut coins: Query<(&Coin, &mut Transform), (Without<Gate>, Without<GuideArrow>)>,
    mut gates: Query<
        (&Gate, &mut MeshMaterial3d<StandardMaterial>, &mut Transform),
        (Without<Coin>, Without<GuideArrow>),
    >,
    mut arrow: Single<(&mut Transform, &mut Visibility), With<GuideArrow>>,
) {
    let t = time.elapsed_secs();
    for (coin, mut tf) in &mut coins {
        tf.translation.y = coin.base_y + (t * 2.0 + coin.phase).sin() * 0.25;
        tf.rotation = Quat::from_rotation_y(t * 2.5 + coin.phase) * Quat::from_rotation_x(FRAC_PI_2);
    }
    for (gate, mut mat, mut tf) in &mut gates {
        let next = gate.0 == arcade.progress;
        let want = if next {
            &assets.gate_next
        } else {
            &assets.gate_later
        };
        if mat.0 != *want {
            mat.0 = want.clone();
        }
        tf.scale = Vec3::splat(if next { 1.0 + (t * 6.0).sin() * 0.06 } else { 0.85 });
    }

    let (atf, vis) = &mut *arrow;
    let body = if driving.0 {
        tractor.translation + Vec3::Y * 4.4
    } else {
        player.translation + Vec3::Y * 2.9
    };
    let shown = arcade.enabled
        && matches!(arcade.phase, Phase::Running | Phase::Intro(_))
        && arcade.target.is_some_and(|p| p.xz().distance(body.xz()) > 2.0);
    **vis = if shown {
        Visibility::Visible
    } else {
        Visibility::Hidden
    };
    if let Some(target) = arcade.target.filter(|_| shown) {
        let d = (target - body).xz().normalize_or_zero();
        let yaw = f32::atan2(-d.x, -d.y);
        atf.translation = body + Vec3::Y * ((t * 3.0).sin() * 0.15);
        atf.rotation = Quat::from_rotation_y(yaw) * Quat::from_rotation_x(-FRAC_PI_2);
    }
}

fn update_ui(
    arcade: Res<Arcade>,
    mut texts: ParamSet<(
        Single<(&mut Text, &mut TextColor, &mut Node), With<ArcadePanel>>,
        Single<(&mut Text, &mut TextColor, &mut Node), With<BannerText>>,
        Single<(&mut Text, &mut Node), With<PopupText>>,
    )>,
) {
    let def = arcade.mission();
    let lives = arcade.lives;
    {
        let mut p = texts.p0();
        let (text, color, node) = &mut *p;
        node.display = if arcade.enabled {
            Display::Flex
        } else {
            Display::None
        };
        let secs = arcade.time_left.max(0.0).ceil() as u32;
        let mut s = format!(
            "ARCADE   Nivel {}   Misiunea {} / {}   Vieți: {}\n{}   ·   {}\nTimp: {}:{:02}",
            arcade.level,
            arcade.index + 1,
            MISSIONS.len(),
            lives,
            def.title,
            def.progress_label(arcade.progress, arcade.goal),
            secs / 60,
            secs % 60,
        );
        if arcade.target.is_some() && arcade.phase == Phase::Running {
            s += &format!("   ·   Ținta: {:.0} m", arcade.target_distance);
        }
        s += &format!(
            "\nScor: {}   Combo x{}   Record: {}",
            arcade.score,
            arcade.combo.multiplier(),
            arcade.best
        );
        text.0 = s;
        color.0 = if arcade.phase == Phase::Running && arcade.time_left < 10.0 {
            Color::srgb(1.0, 0.45, 0.4)
        } else {
            Color::WHITE
        };
    }
    {
        let mut p = texts.p1();
        let (text, color, node) = &mut *p;
        let (banner, c) = match arcade.phase {
            Phase::Intro(t) => (
                format!(
                    "MISIUNEA {}   ·   Nivel {}\n{}\n{}\n{}",
                    arcade.index + 1,
                    arcade.level,
                    def.title.to_uppercase(),
                    def.description(arcade.goal),
                    if t > 1.0 {
                        format!("Începe în {}", (t - 1.0).ceil() as u32)
                    } else {
                        "START!".to_string()
                    }
                ),
                Color::srgb(1.0, 0.88, 0.35),
            ),
            Phase::Running if arcade.running_for < 1.0 => {
                ("START!".to_string(), Color::srgb(0.5, 1.0, 0.5))
            }
            Phase::Success(_) => (
                format!(
                    "MISIUNE COMPLETĂ!\nStele: {} / 3   ·   Bonus timp: +{}\nScor: {}{}",
                    arcade.last_stars,
                    arcade.last_bonus,
                    arcade.score,
                    if arcade.index + 1 == MISSIONS.len() {
                        format!("\nNivelul {} terminat: urmează nivelul {}, +1 viață!", arcade.level, arcade.level + 1)
                    } else {
                        String::new()
                    }
                ),
                Color::srgb(0.55, 1.0, 0.55),
            ),
            Phase::Failed(_) => (
                format!(
                    "TIMPUL A EXPIRAT!\nMai ai {} {}. Reîncercăm misiunea...",
                    lives,
                    if lives == 1 { "viață" } else { "vieți" }
                ),
                Color::srgb(1.0, 0.5, 0.45),
            ),
            Phase::GameOver => (
                format!(
                    "JOC TERMINAT\nScor: {}   ·   Record: {}{}\nApasă Enter pentru un joc nou",
                    arcade.score,
                    arcade.best,
                    if arcade.new_best { "   RECORD NOU!" } else { "" }
                ),
                Color::srgb(1.0, 0.5, 0.45),
            ),
            _ => (String::new(), Color::WHITE),
        };
        node.display = if arcade.enabled && !banner.is_empty() {
            Display::Flex
        } else {
            Display::None
        };
        text.0 = banner;
        color.0 = c;
    }
    {
        let mut p = texts.p2();
        let (text, node) = &mut *p;
        let show = arcade.enabled && arcade.popup.1 > 0.0 && arcade.phase == Phase::Running;
        node.display = if show { Display::Flex } else { Display::None };
        if show {
            text.0 = arcade.popup.0.clone();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn combo_builds_and_breaks() {
        let mut c = Combo::default();
        assert_eq!(c.multiplier(), 1);
        for _ in 0..6 {
            c.hit(1);
        }
        assert_eq!(c.multiplier(), 2);
        c.hit(100);
        assert_eq!(c.multiplier(), MAX_MULTIPLIER, "capped");
        c.tick(COMBO_WINDOW + 0.1);
        assert_eq!(c.multiplier(), 1, "a pause ends the chain");
    }

    #[test]
    fn levels_get_harder_but_stay_possible() {
        for m in &MISSIONS {
            assert!(!m.description(m.goal).is_empty());
            for level in 1..12 {
                let goal = m.goal_at(level);
                assert!(goal >= m.goal);
                match m.kind {
                    Kind::Plough(_) | Kind::Sow(_) => assert!(goal <= 100, "a field has 100 patches"),
                    Kind::Harvest(_) | Kind::Deliver => assert!(goal <= BIN_CAPACITY_KG),
                    _ => {}
                }
                // Less time per unit of work at every level.
                let per_unit = m.seconds_at(level) / goal as f32;
                let next = m.seconds_at(level + 1) / m.goal_at(level + 1) as f32;
                assert!(next <= per_unit + 1e-4, "{} level {level}", m.title);
            }
        }
    }

    #[test]
    fn scoring_and_lives() {
        let mut a = Arcade::new();
        a.index = 0;
        a.goal = 6;
        a.total_time = 50.0;
        a.time_left = 40.0;
        assert_eq!(a.gain(1), 150 * 2, "a gate fills the first combo step");
        a.progress = 6;
        a.complete();
        assert_eq!(a.last_stars, 3);
        assert!(a.score > 300);
        a.advance(true);
        assert_eq!(a.index, 1);
        a.fail();
        a.fail();
        assert_eq!(a.phase, Phase::Failed(RESULT_SECONDS));
        a.fail();
        assert_eq!(a.phase, Phase::GameOver);
        a.restart();
        assert_eq!((a.index, a.level, a.lives, a.score), (0, 1, START_LIVES, 0));
    }

    #[test]
    fn level_loop_gives_a_life() {
        let mut a = Arcade::new();
        a.index = MISSIONS.len() - 1;
        a.advance(true);
        assert_eq!((a.index, a.level, a.lives), (0, 2, START_LIVES + 1));
    }

    #[test]
    fn gates_sit_on_the_road() {
        for route in [Route::MainRoad, Route::RingRoad] {
            for p in gate_points(route) {
                assert!(valley::road_weight(p) > 0.9, "{route:?} gate at {p} is off the road");
            }
        }
    }

    #[test]
    fn coins_are_spread_on_open_ground() {
        let terrain = Terrain::generate();
        let spots = coin_spots(30, 7, &terrain, &[]);
        assert_eq!(spots.len(), 30);
        for (i, p) in spots.iter().enumerate() {
            assert!(terrain.height_at(*p) > valley::WATER_LEVEL);
            for q in &spots[i + 1..] {
                assert!(p.distance(*q) > 14.0);
            }
        }
    }

    #[test]
    fn romanian_counts() {
        assert_eq!(count(6, "porți"), "6 porți");
        assert_eq!(count(30, "petice"), "30 de petice");
        assert_eq!(count(105, "monede"), "105 monede");
    }
}
