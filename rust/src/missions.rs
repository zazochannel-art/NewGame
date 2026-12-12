//! Arcade missions: timed challenges with a 3-2-1 start, an objective counter, gold/silver/bronze stars,
//! coin rewards and a running score. Plus the arcade extras that run all the time: a combo for working
//! patches back to back, and a floating arrow that points at the current target.
//!
//! M starts the next mission (or replays a failed one), Backspace gives up.

use bevy::prelude::*;

use crate::farm::{CellState, Economy, Farm, Tool, WorkStats};
use crate::hud::UiFont;
use crate::player::{CameraRig, Driving, Player, Toast};
use crate::scenery::{Colliders, SILO_POS};
use crate::tractor::{FUEL_CAPACITY, Tractor};
use crate::valley::{self, Terrain};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Goal {
    Plough(u32),
    Sow(u32),
    HarvestKg(u32),
    DeliverKg(u32),
    /// Drive through the ring-road checkpoints in order (true = clockwise).
    Lap {
        checkpoints: usize,
        clockwise: bool,
    },
    Coins(usize),
}

#[derive(Clone, Copy, Debug)]
pub struct MissionDef {
    pub title: &'static str,
    pub goal: Goal,
    /// Field the mission is played on (prepared at the start).
    pub field: Option<usize>,
    pub tool: Tool,
    pub limit: f32,
    /// At or under these times: 3 stars, then 2 stars; any finish in time is 1 star.
    pub gold: f32,
    pub silver: f32,
}

pub const MISSIONS: [MissionDef; 7] = [
    MissionDef {
        title: "Prima brazdă",
        goal: Goal::Plough(25),
        field: Some(0),
        tool: Tool::Plough,
        limit: 90.0,
        gold: 40.0,
        silver: 60.0,
    },
    MissionDef {
        title: "Cursa pe buclă",
        goal: Goal::Lap {
            checkpoints: 8,
            clockwise: false,
        },
        field: None,
        tool: Tool::Plough,
        limit: 120.0,
        gold: 60.0,
        silver: 80.0,
    },
    MissionDef {
        title: "Semănat rapid",
        goal: Goal::Sow(25),
        field: Some(1),
        tool: Tool::Seeder,
        limit: 90.0,
        gold: 40.0,
        silver: 60.0,
    },
    MissionDef {
        title: "Vânătoarea de monede",
        goal: Goal::Coins(10),
        field: None,
        tool: Tool::Plough,
        limit: 120.0,
        gold: 60.0,
        silver: 85.0,
    },
    MissionDef {
        title: "Recolta",
        goal: Goal::HarvestKg(400),
        field: Some(2),
        tool: Tool::Harvester,
        limit: 90.0,
        gold: 32.0,
        silver: 50.0,
    },
    MissionDef {
        title: "Livrare la siloz",
        goal: Goal::DeliverKg(600),
        field: Some(3),
        tool: Tool::Harvester,
        limit: 150.0,
        gold: 75.0,
        silver: 105.0,
    },
    MissionDef {
        title: "Sprint invers",
        goal: Goal::Lap {
            checkpoints: 8,
            clockwise: true,
        },
        field: None,
        tool: Tool::Plough,
        limit: 95.0,
        gold: 52.0,
        silver: 68.0,
    },
];

impl MissionDef {
    pub fn target(&self) -> u32 {
        match self.goal {
            Goal::Plough(n) | Goal::Sow(n) | Goal::HarvestKg(n) | Goal::DeliverKg(n) => n,
            Goal::Lap { checkpoints, .. } => checkpoints as u32,
            Goal::Coins(n) => n as u32,
        }
    }

    pub fn stars(&self, time: f32) -> u8 {
        if time <= self.gold {
            3
        } else if time <= self.silver {
            2
        } else {
            1
        }
    }

    /// Coins paid for finishing.
    pub fn reward(&self, stars: u8) -> i64 {
        50 + 50 * stars as i64
    }

    fn objective(&self) -> String {
        match self.goal {
            Goal::Plough(n) => format!("Ară {n} petice pe câmpul {}", self.field.unwrap_or(0) + 1),
            Goal::Sow(n) => format!(
                "Seamănă {n} petice pe câmpul {}",
                self.field.unwrap_or(0) + 1
            ),
            Goal::HarvestKg(n) => format!(
                "Recoltează {n} kg de pe câmpul {}",
                self.field.unwrap_or(0) + 1
            ),
            Goal::DeliverKg(n) => {
                format!("Recoltează și descarcă {n} kg la siloz (coboară și apasă E)")
            }
            Goal::Lap { checkpoints, .. } => {
                format!("Treci prin cele {checkpoints} porți de pe drumul-buclă")
            }
            Goal::Coins(n) => format!("Strânge {n} monede din vale"),
        }
    }
}

/// Checkpoint gates around the ring road, ending back at the start (angle 0, east).
pub fn lap_points(checkpoints: usize, clockwise: bool) -> Vec<Vec2> {
    let dir = if clockwise { -1.0 } else { 1.0 };
    (1..=checkpoints)
        .map(|k| {
            valley::ring_road_point(
                dir * k as f32 / checkpoints as f32 * std::f32::consts::TAU - dir * 0.06,
            )
        })
        .collect()
}

/// Coins spread over the valley floor, kept clear of buildings and trees.
pub fn coin_points(count: usize, colliders: &Colliders) -> Vec<Vec2> {
    (0..count)
        .map(|i| {
            let angle = i as f32 / count as f32 * std::f32::consts::TAU + 0.3;
            let radius = [28.0, 52.0, 72.0][i % 3];
            let mut p = Vec2::new(angle.cos(), angle.sin()) * radius;
            colliders.resolve(&mut p, 2.5);
            p
        })
        .collect()
}

struct Active {
    index: usize,
    countdown: f32,
    time: f32,
    base: WorkStats,
    base_delivered: u32,
    targets: Vec<Vec2>,
    collected: Vec<bool>,
    markers: Vec<Entity>,
}

impl Active {
    fn def(&self) -> &'static MissionDef {
        &MISSIONS[self.index]
    }
    fn collected_count(&self) -> u32 {
        self.collected.iter().filter(|c| **c).count() as u32
    }
}

#[derive(Resource, Default)]
pub struct Missions {
    pub next: usize,
    pub best_stars: [u8; MISSIONS.len()],
    pub score: u64,
    active: Option<Active>,
    /// Result banner: text and seconds left on screen.
    banner: Option<(String, f32)>,
    combo: u32,
    combo_timer: f32,
    last_stats: WorkStats,
}

#[derive(Component)]
struct Marker {
    coin: bool,
}

#[derive(Component)]
struct Pointer;

#[derive(Component)]
struct MissionText;

#[derive(Component)]
struct BannerText;

pub struct MissionsPlugin;

impl Plugin for MissionsPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Missions>()
            .add_systems(PostStartup, spawn_mission_ui)
            .add_systems(
                Update,
                (
                    start_or_abort,
                    run_mission,
                    combo,
                    animate_markers_and_pointer,
                    mission_ui,
                )
                    .chain()
                    .after(crate::tractor::TractorSystems),
            );
    }
}

#[derive(Resource)]
struct MarkerAssets {
    coin_mesh: Handle<Mesh>,
    coin_mat: Handle<StandardMaterial>,
    gate_mesh: Handle<Mesh>,
    gate_next: Handle<StandardMaterial>,
    gate_later: Handle<StandardMaterial>,
}

fn spawn_mission_ui(
    mut commands: Commands,
    font: Res<UiFont>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let text_font = |size: f32| TextFont {
        font: font.0.clone().into(),
        font_size: FontSize::Px(size),
        ..default()
    };
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: px(12),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            MissionText,
            Text::new(""),
            text_font(22.0),
            TextColor(Color::srgb(1.0, 0.92, 0.45)),
            TextLayout::justify(Justify::Center),
            Node {
                padding: UiRect::axes(px(16), px(8)),
                ..default()
            },
            BackgroundColor(Color::srgba(0.05, 0.02, 0.0, 0.6)),
        ));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: percent(42),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            BannerText,
            Text::new(""),
            text_font(46.0),
            TextColor(Color::WHITE),
            TextLayout::justify(Justify::Center),
            TextShadow::default(),
            Node {
                display: Display::None,
                ..default()
            },
        ));

    let glow =
        |materials: &mut Assets<StandardMaterial>, r: f32, g: f32, b: f32, a: f32, e: f32| {
            materials.add(StandardMaterial {
                base_color: Color::srgba(r, g, b, a),
                emissive: LinearRgba::rgb(r * e, g * e, b * e),
                alpha_mode: if a < 1.0 {
                    AlphaMode::Blend
                } else {
                    AlphaMode::Opaque
                },
                unlit: a < 1.0,
                ..default()
            })
        };
    let assets = MarkerAssets {
        coin_mesh: meshes.add(Cylinder::new(0.8, 0.18)),
        coin_mat: materials.add(StandardMaterial {
            base_color: Color::srgb(1.0, 0.8, 0.2),
            emissive: LinearRgba::rgb(0.8, 0.5, 0.05),
            metallic: 0.9,
            perceptual_roughness: 0.25,
            ..default()
        }),
        gate_mesh: meshes.add(Cylinder::new(3.5, 40.0)),
        gate_next: glow(&mut materials, 1.0, 0.85, 0.2, 0.35, 2.0),
        gate_later: glow(&mut materials, 0.3, 0.7, 1.0, 0.12, 0.5),
    };
    commands.insert_resource(assets);

    // The arrow: a cone lying along -Z, so `looking_at` points its tip at the target.
    commands.spawn((
        Pointer,
        Mesh3d(meshes.add(Cone {
            radius: 0.45,
            height: 1.4,
        })),
        MeshMaterial3d(glow(&mut materials, 1.0, 0.55, 0.1, 1.0, 1.5)),
        Transform::default(),
        Visibility::Hidden,
    ));
}

fn yaw_facing(dir: Vec2) -> f32 {
    f32::atan2(-dir.x, -dir.y)
}

fn start_or_abort(
    mut commands: Commands,
    keys: Res<ButtonInput<KeyCode>>,
    mut missions: ResMut<Missions>,
    mut farm: ResMut<Farm>,
    economy: Res<Economy>,
    mut driving: ResMut<Driving>,
    mut rig: ResMut<CameraRig>,
    mut toast: ResMut<Toast>,
    terrain: Res<Terrain>,
    colliders: Res<Colliders>,
    assets: Res<MarkerAssets>,
    mut player: Single<&mut Visibility, (With<Player>, Without<Tractor>)>,
    mut tractor: Single<(&mut Tractor, &mut Transform), Without<Player>>,
) {
    if keys.just_pressed(KeyCode::Backspace)
        && let Some(active) = missions.active.take()
    {
        for e in active.markers {
            commands.entity(e).despawn();
        }
        toast.show("Ai renunțat la misiune");
        return;
    }
    if !keys.just_pressed(KeyCode::KeyM) || missions.active.is_some() {
        return;
    }
    let index = missions.next;
    let def = &MISSIONS[index];

    // Start pose: at the field's south edge, or on the ring road at the east end of the main road.
    let (start, facing) = if let Some(f) = def.field {
        let rect = farm.fields[f].rect;
        (Vec2::new(rect.center().x, rect.min.y - 5.0), Vec2::Y)
    } else if let Goal::Lap { clockwise, .. } = def.goal {
        let dir = if clockwise { -1.0 } else { 1.0 };
        let a = -dir * 0.06;
        (
            valley::ring_road_point(a),
            Vec2::new(-a.sin(), a.cos()) * dir,
        )
    } else {
        (Vec2::new(4.0, 0.0), Vec2::X)
    };

    if let Some(f) = def.field {
        let (state, progress) = match def.goal {
            Goal::Plough(_) => (CellState::Grass, 0.0),
            Goal::Sow(_) => (CellState::Plowed, 0.0),
            _ => (CellState::Ripe, 1.0),
        };
        farm.set_field(f, state, progress);
    }

    let (t, tf) = &mut *tractor;
    t.speed = 0.0;
    t.steer = 0.0;
    t.yaw = yaw_facing(facing);
    t.tool = def.tool;
    t.lowered = false;
    t.fuel = FUEL_CAPACITY;
    t.bin_kg = 0;
    tf.translation = Vec3::new(start.x, terrain.height_at(start) + 0.1, start.y);
    tf.rotation = Quat::from_rotation_y(t.yaw);
    driving.0 = true;
    **player = Visibility::Hidden;
    *rig = CameraRig {
        yaw: t.yaw,
        pitch: 0.35,
        distance: 12.0,
    };

    let targets = match def.goal {
        Goal::Lap {
            checkpoints,
            clockwise,
        } => lap_points(checkpoints, clockwise),
        Goal::Coins(n) => coin_points(n, &colliders),
        _ => Vec::new(),
    };
    let coin = matches!(def.goal, Goal::Coins(_));
    let markers = targets
        .iter()
        .map(|p| {
            let y = terrain.height_at(*p);
            if coin {
                commands
                    .spawn((
                        Marker { coin: true },
                        Mesh3d(assets.coin_mesh.clone()),
                        MeshMaterial3d(assets.coin_mat.clone()),
                        Transform::from_xyz(p.x, y + 1.4, p.y),
                    ))
                    .id()
            } else {
                commands
                    .spawn((
                        Marker { coin: false },
                        Mesh3d(assets.gate_mesh.clone()),
                        MeshMaterial3d(assets.gate_later.clone()),
                        Transform::from_xyz(p.x, y + 19.0, p.y),
                    ))
                    .id()
            }
        })
        .collect();
    missions.active = Some(Active {
        index,
        countdown: 3.0,
        time: 0.0,
        base: farm.stats,
        base_delivered: economy.delivered_kg,
        collected: vec![false; targets.len()],
        targets,
        markers,
    });
    missions.banner = None;
}

fn run_mission(
    mut commands: Commands,
    time: Res<Time>,
    mut missions: ResMut<Missions>,
    farm: Res<Farm>,
    mut economy: ResMut<Economy>,
    driving: Res<Driving>,
    assets: Res<MarkerAssets>,
    player: Single<&Transform, (With<Player>, Without<Tractor>)>,
    mut tractor: Single<(&mut Tractor, &Transform), Without<Player>>,
    mut gate_mats: Query<&mut MeshMaterial3d<StandardMaterial>, With<Marker>>,
) {
    let dt = time.delta_secs();
    if let Some((_, left)) = &mut missions.banner {
        *left -= dt;
        if *left <= 0.0 {
            missions.banner = None;
        }
    }
    let Some(active) = missions.active.as_mut() else {
        return;
    };
    let (t, ttf) = &mut *tractor;
    if active.countdown > -1.0 {
        active.countdown -= dt; // keeps going a little below 0 so "START!" stays up for a moment
    }
    if active.countdown > 0.0 {
        t.speed = 0.0; // engines revving, wait for GO
        return;
    }
    active.time += dt;
    let def = *active.def();

    // Gates: the next one in order, within 7 m of the tractor. Coins: any, near the tractor or the farmer.
    let me = if driving.0 {
        ttf.translation.xz()
    } else {
        player.translation.xz()
    };
    let mut bonus = 0;
    match def.goal {
        Goal::Lap { .. } => {
            if let Some(next) = active.collected.iter().position(|c| !c)
                && ttf.translation.xz().distance(active.targets[next]) < 7.0
            {
                active.collected[next] = true;
                commands.entity(active.markers[next]).despawn();
                bonus += 100;
                if let Some(after) = active.markers.get(next + 1)
                    && let Ok(mut m) = gate_mats.get_mut(*after)
                {
                    m.0 = assets.gate_next.clone();
                }
            } else if let Some(next) = active.collected.iter().position(|c| !c)
                && let Ok(mut m) = gate_mats.get_mut(active.markers[next])
            {
                m.0 = assets.gate_next.clone();
            }
        }
        Goal::Coins(_) => {
            for i in 0..active.targets.len() {
                if !active.collected[i]
                    && me.distance(active.targets[i]) < (if driving.0 { 3.5 } else { 2.0 })
                {
                    active.collected[i] = true;
                    commands.entity(active.markers[i]).despawn();
                    bonus += 50;
                }
            }
        }
        _ => {}
    }

    let progress = progress_of(active, &farm.stats, economy.delivered_kg);
    let target = def.target();
    let index = active.index;
    let elapsed = active.time;
    missions.score += bonus;

    if progress >= target {
        let stars = def.stars(elapsed);
        let reward = def.reward(stars);
        economy.coins += reward;
        let time_bonus = ((def.limit - elapsed).max(0.0) * 10.0) as u64;
        missions.score += 500 * stars as u64 + time_bonus;
        missions.best_stars[index] = missions.best_stars[index].max(stars);
        missions.next = (index + 1) % MISSIONS.len();
        let stars_text = "★".repeat(stars as usize) + &"☆".repeat(3 - stars as usize);
        missions.banner = Some((
            format!(
                "MISIUNE REUȘITĂ!\n{stars_text}\n{elapsed:.1} s   +{reward} monede   +{} puncte",
                500 * stars as u64 + time_bonus
            ),
            5.0,
        ));
        finish(&mut commands, &mut missions);
    } else if elapsed >= def.limit {
        missions.banner = Some(("TIMP EXPIRAT!\nApasă M ca să încerci din nou".into(), 5.0));
        finish(&mut commands, &mut missions);
    }
}

fn progress_of(active: &Active, stats: &WorkStats, delivered: u32) -> u32 {
    match active.def().goal {
        Goal::Plough(_) => stats.plowed - active.base.plowed,
        Goal::Sow(_) => stats.sown - active.base.sown,
        Goal::HarvestKg(_) => stats.harvested_kg - active.base.harvested_kg,
        Goal::DeliverKg(_) => delivered - active.base_delivered,
        Goal::Lap { .. } | Goal::Coins(_) => active.collected_count(),
    }
}

fn finish(commands: &mut Commands, missions: &mut Missions) {
    if let Some(active) = missions.active.take() {
        for (i, e) in active.markers.into_iter().enumerate() {
            if !active.collected[i] {
                commands.entity(e).despawn();
            }
        }
    }
}

/// Patches worked within 1.5 s of each other build a combo: each one scores 10 x combo (up to x10).
fn combo(time: Res<Time>, farm: Res<Farm>, mut missions: ResMut<Missions>) {
    let s = farm.stats;
    let last = missions.last_stats;
    let units =
        (s.plowed - last.plowed) + (s.sown - last.sown) + (s.harvested_kg - last.harvested_kg) / 25;
    missions.last_stats = s;
    for _ in 0..units {
        missions.combo += 1;
        missions.combo_timer = 1.5;
        missions.score += 10 * missions.combo.min(10) as u64;
    }
    missions.combo_timer -= time.delta_secs();
    if missions.combo_timer <= 0.0 {
        missions.combo = 0;
    }
}

fn animate_markers_and_pointer(
    time: Res<Time>,
    missions: Res<Missions>,
    farm: Res<Farm>,
    driving: Res<Driving>,
    mut markers: Query<
        (&Marker, &mut Transform),
        (Without<Pointer>, Without<Tractor>, Without<Player>),
    >,
    mut pointer: Single<
        (&mut Transform, &mut Visibility),
        (With<Pointer>, Without<Tractor>, Without<Player>),
    >,
    tractor: Single<(&Tractor, &Transform), Without<Player>>,
    player: Single<&Transform, (With<Player>, Without<Tractor>)>,
) {
    let t = time.elapsed_secs();
    for (m, mut tf) in &mut markers {
        if m.coin {
            tf.rotation =
                Quat::from_rotation_y(t * 3.0) * Quat::from_rotation_z(std::f32::consts::FRAC_PI_2);
        }
    }
    let (tr, ttf) = *tractor;
    let anchor = if driving.0 {
        ttf.translation + Vec3::Y * 3.6
    } else {
        player.translation + Vec3::Y * 2.6
    };
    let target = missions.active.as_ref().and_then(|a| {
        let def = a.def();
        match def.goal {
            Goal::Lap { .. } => a.collected.iter().position(|c| !c).map(|i| a.targets[i]),
            Goal::Coins(_) => a
                .targets
                .iter()
                .zip(&a.collected)
                .filter(|(_, c)| !**c)
                .map(|(p, _)| *p)
                .min_by(|x, y| x.distance(anchor.xz()).total_cmp(&y.distance(anchor.xz()))),
            Goal::DeliverKg(_) if tr.bin_kg >= 150 || !driving.0 => Some(SILO_POS),
            _ => def.field.map(|f| farm.fields[f].rect.center()),
        }
    });
    let (ptf, pvis) = &mut *pointer;
    match target {
        Some(p) if p.distance(anchor.xz()) > 4.0 => {
            **pvis = Visibility::Visible;
            let bob = (t * 4.0).sin() * 0.12;
            ptf.translation = anchor + Vec3::Y * bob;
            ptf.look_at(Vec3::new(p.x, anchor.y + bob, p.y), Vec3::Y);
            // Cones point along +Y: tip it over so it points where the transform looks (-Z).
            ptf.rotate_local_x(-std::f32::consts::FRAC_PI_2);
        }
        _ => **pvis = Visibility::Hidden,
    }
}

fn mission_ui(
    missions: Res<Missions>,
    farm: Res<Farm>,
    economy: Res<Economy>,
    mut text: Single<&mut Text, (With<MissionText>, Without<BannerText>)>,
    mut banner: Single<(&mut Text, &mut Node), (With<BannerText>, Without<MissionText>)>,
) {
    let combo = if missions.combo >= 2 {
        format!("   COMBO x{}", missions.combo.min(10))
    } else {
        String::new()
    };
    text.0 = match &missions.active {
        Some(a) => {
            let def = a.def();
            let progress = progress_of(a, &farm.stats, economy.delivered_kg).min(def.target());
            let unit = if matches!(def.goal, Goal::HarvestKg(_) | Goal::DeliverKg(_)) {
                " kg"
            } else {
                ""
            };
            let next_star = if a.time <= def.gold {
                format!("3 stele sub {:.0} s", def.gold)
            } else if a.time <= def.silver {
                format!("2 stele sub {:.0} s", def.silver)
            } else {
                "1 stea".to_string()
            };
            format!(
                "MISIUNEA {}/{}: {}\n{}   {progress}/{}{unit}\nTimp {:.1} / {:.0} s   ({next_star})   Scor {}{combo}",
                a.index + 1,
                MISSIONS.len(),
                def.title,
                def.objective(),
                def.target(),
                a.time,
                def.limit,
                missions.score,
            )
        }
        None => {
            let def = &MISSIONS[missions.next];
            let total: u32 = missions.best_stars.iter().map(|s| *s as u32).sum();
            format!(
                "[M] Misiunea {}/{}: {} – {}\nStele: {total}/{}   Scor {}{combo}",
                missions.next + 1,
                MISSIONS.len(),
                def.title,
                def.objective(),
                MISSIONS.len() * 3,
                missions.score,
            )
        }
    };

    let (btext, bnode) = &mut *banner;
    let countdown = missions
        .active
        .as_ref()
        .map(|a| a.countdown)
        .filter(|c| *c > -0.8);
    let shown = match (countdown, &missions.banner) {
        (Some(c), _) if c > 0.0 => Some(format!("{}", c.ceil() as u32)),
        (Some(_), _) => Some("START!".to_string()),
        (None, Some((text, _))) => Some(text.clone()),
        _ => None,
    };
    bnode.display = if shown.is_some() {
        Display::Flex
    } else {
        Display::None
    };
    btext.0 = shown.unwrap_or_default();
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stars_and_rewards() {
        let m = &MISSIONS[0];
        assert_eq!(m.stars(m.gold), 3);
        assert_eq!(m.stars(m.gold + 1.0), 2);
        assert_eq!(m.stars(m.limit - 1.0), 1);
        assert!(m.reward(3) > m.reward(1));
        for m in &MISSIONS {
            assert!(m.gold < m.silver && m.silver < m.limit, "{}", m.title);
        }
    }

    #[test]
    fn lap_gates_sit_on_the_road() {
        for clockwise in [false, true] {
            let gates = lap_points(8, clockwise);
            assert_eq!(gates.len(), 8);
            assert!(gates.iter().all(|g| valley::road_weight(*g) > 0.9));
            // The last gate is back near the start.
            assert!(gates[7].distance(valley::ring_road_point(0.0)) < 10.0);
        }
    }

    #[test]
    fn coins_avoid_obstacles() {
        let colliders = Colliders(vec![(Vec2::new(28.0, 0.0), 3.0)]);
        let coins = coin_points(10, &colliders);
        assert_eq!(coins.len(), 10);
        assert!(
            coins
                .iter()
                .all(|c| c.distance(Vec2::new(28.0, 0.0)) >= 5.4)
        );
    }
}
