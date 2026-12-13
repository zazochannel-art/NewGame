//! Missions, loot, traps, lives and the on-screen text.
//!
//! The mouse starts in the garden. Missions in order: "A New Home" (get in through the mouse hole, explore
//! the kitchen, find food, bring the cheese from the kitchen table to the nest; see `new_home.rs`), collect
//! the crumbs in the living room, fetch the cookie from the top of the bedroom bookshelf, and finally steal
//! the owner's key. Loot must be carried back to the nest (just inside
//! the hole). Caught by the owner or snapped by a trap: lose a life, drop the loot, start again in the
//! garden. Three lives; losing them all restarts the current mission.

mod menu;
pub mod new_home;
pub mod progress;

use bevy::prelude::*;

pub use new_home::NewHome;
use progress::{PAR, Progress, star_text, stars};
use new_home::{Observed, Step};

use crate::ai::OwnerState;
use crate::audio::{PlaySfx, Sfx};
use crate::items::Category;
use crate::world::house::{GARDEN_START, NEST, Room, room_at};
use crate::ai::{Owner, OwnerSystems};
use crate::camera::CameraRig;
use crate::interaction::{Carryable, Carrying, InteractionSystems, PickedUp};
use crate::items::{ItemAssets, ItemKind, spawn_pickup};
use crate::player::Milo;
use crate::ui::{Paused, UiFont};

pub const LIVES: u32 = 3;
const NEST_RANGE: f32 = 0.45;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Cheese,
    Cookie,
    Key,
}

#[derive(Clone, Copy, Debug)]
pub struct Quest {
    pub title: &'static str,
    pub hint: &'static str,
}

pub const QUESTS: [Quest; 4] = [
    Quest {
        title: "O casă nouă",
        hint: "Urcă pe masa din bucătărie (pe scaun sau cățărat pe fața de masă) la cașcaval. Ascunde-te (Q) dacă vine stăpânul",
    },
    Quest {
        title: "Firimiturile",
        hint: "Strânge cu E cele 6 firimituri din sufragerie (intră în inventar)",
    },
    Quest {
        title: "Biscuitul de pe raft",
        hint: "În dormitor: cutia de jucării, comoda, apoi raftul. Adu biscuitul în cuib",
    },
    Quest {
        title: "Cheia stăpânului",
        hint: "Fură cheia de pe măsuța din sufragerie și du-o în cuib. Stăpânul e mai atent acum!",
    },
];

#[derive(Resource)]
pub struct Game {
    pub quest: usize,
    pub lives: u32,
    pub score: u32,
    pub time: f32,
    /// The living-room crumbs of mission 3 and how many were picked up.
    pub crumbs: Vec<Entity>,
    pub crumbs_found: usize,
    pub won: bool,
    pub swats: u32,
    /// Food items picked up since the missions last looked (for "A New Home").
    pub food_picked: u32,
    /// Time and owner chases in the current mission (for its stars).
    pub mission_time: f32,
    pub mission_chases: u32,
    banner: Option<(String, f32)>,
}

impl Default for Game {
    fn default() -> Self {
        Self {
            quest: 0,
            lives: LIVES,
            score: 0,
            time: 0.0,
            crumbs: Vec::new(),
            crumbs_found: 0,
            won: false,
            swats: 0,
            food_picked: 0,
            mission_time: 0.0,
            mission_chases: 0,
            banner: None,
        }
    }
}

impl Game {
    pub fn playing(&self) -> bool {
        !self.won
    }
    /// The owner gets quicker and sharper with each mission.
    pub fn difficulty(&self) -> f32 {
        1.0 + self.quest as f32 * 0.07
    }
    pub fn show(&mut self, text: impl Into<String>, seconds: f32) {
        self.banner = Some((text.into(), seconds));
    }
}

/// The owner swatted the mouse (or a trap snapped).
#[derive(Message)]
pub struct Caught;

#[derive(Component)]
pub struct Loot {
    pub kind: Kind,
    pub home: Vec3,
    pub delivered: bool,
    pub name: &'static str,
    pub weight: f32,
}

#[derive(Component)]
pub struct Trap {
    cooldown: f32,
}

/// The trap is a ready-made model: its snapped steel bar is hidden while it is armed.
#[derive(Component)]
struct TrapModel;

#[derive(Component)]
struct StatusText;
#[derive(Component)]
struct BannerText;
#[derive(Component)]
struct HelpText;

const HELP: &str = "W A S D: fugi   Shift: sprint (face zgomot!)   Ctrl: pas încet   C: ghemuit   Q: ascunde-te   Spațiu: sari\n\
E: ia / lasă   Tab: inventar   Click: prinde cursorul   Esc: pauză și setări   Rotița: zoom   F1: închide   F10: grafică\n\
Fugi spre o față de masă, un prosop sau un cablu ca să te cațeri. Ascunde-te (Q) sub mese, sub pat, în cutie sau în dulap, dar nu sub ochii lui. Sus vezi ce face stăpânul și cât de atent e.";

/// What the help panel shows when folded away (the default, so the screen stays clean).
const HELP_SHORT: &str = "F1 – taste și ajutor";

pub struct GamePlugin;

impl Plugin for GamePlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Game>()
            .add_message::<Caught>()
            .init_resource::<NewHome>()
            .add_systems(Startup, (spawn_loot, spawn_nest, spawn_hud))
            .add_plugins(menu::plugin)
            .add_systems(Update, glow_nest)
            .add_systems(
                Update,
                (count_crumbs, traps, progress, on_caught, hud)
                    .chain()
                    .after(InteractionSystems)
                    .after(OwnerSystems)
                    .run_if(|p: Res<Paused>| !p.0),
            );
    }
}

fn spawn_loot(
    mut commands: Commands,
    mut game: ResMut<Game>,
    items: Res<ItemAssets>,
    assets: Res<AssetServer>,
    root: Res<crate::world::AssetRoot>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let mut mat = |c: Color, e: f32| {
        let l = LinearRgba::from(c);
        materials.add(StandardMaterial {
            base_color: c,
            emissive: LinearRgba::rgb(l.red * e, l.green * e, l.blue * e),
            perceptual_roughness: 0.5,
            ..default()
        })
    };
    // Big quest things, carried in the mouth. Their origin is at the bottom so they sit on surfaces.
    // `assets/models/item_<model>.glb` (bottom-centre origin, metres) replaces the built-in shape.
    let mut big = |kind: Kind, name: &'static str, weight: f32, home: Vec3, mesh: Mesh, m: Handle<StandardMaterial>, h: f32| {
        let model = match kind {
            Kind::Cheese => "item_cheese",
            Kind::Cookie => "item_cookie",
            Kind::Key => "item_key",
        };
        let mut e = commands.spawn((Loot { kind, home, delivered: false, name, weight }, Carryable { name, weight }, Transform::from_translation(home), Visibility::Visible));
        match crate::world::objects::model_file(&root.0, model) {
            Some(file) => e.with_child((WorldAssetRoot(assets.load(GltfAssetLabel::Scene(0).from_asset(file))), Transform::default())),
            None => e.with_child((Mesh3d(meshes.add(mesh)), MeshMaterial3d(m), Transform::from_xyz(0.0, h * 0.5, 0.0))),
        };
    };
    let cheese = mat(Color::srgb(1.0, 0.82, 0.2), 0.2);
    big(Kind::Cheese, "cașcavalul", 0.3, Vec3::new(-4.2, 0.78, -3.1), Cuboid::new(0.1, 0.05, 0.07).into(), cheese, 0.05);
    let cookie = mat(Color::srgb(0.7, 0.45, 0.2), 0.2);
    big(Kind::Cookie, "biscuitul", 0.2, Vec3::new(-1.85, 1.45, 5.7), Cylinder::new(0.045, 0.015).into(), cookie, 0.015);
    let key = mat(Color::srgb(0.95, 0.8, 0.3), 0.4);
    big(Kind::Key, "cheia", 0.15, Vec3::new(4.8, 0.42, -3.1), Cuboid::new(0.025, 0.008, 0.09).into(), key, 0.008);
    respawn_crumbs(&mut commands, &items, &mut game);

    // Milo traps: a wooden board with a steel bar. Jump over them!
    let board = meshes.add(Cuboid::new(0.12, 0.015, 0.22));
    let bar = meshes.add(Cuboid::new(0.11, 0.012, 0.012));
    let wood = materials.add(Color::srgb(0.8, 0.65, 0.4));
    let steel = materials.add(StandardMaterial {
        base_color: Color::srgb(0.7, 0.7, 0.75),
        metallic: 0.9,
        perceptual_roughness: 0.3,
        ..default()
    });
    let trap_model = crate::world::objects::model_file(&root.0, "trap");
    for p in [
        Vec2::new(-2.4, -1.4),
        Vec2::new(2.2, 0.6),
        Vec2::new(-4.0, 0.9),
        Vec2::new(5.4, -2.0),
    ] {
        // The steel bar is the first child (it snaps); a ready-made trap model replaces the board and its
        // own armed bar, so the steel bar then only shows when the trap has snapped.
        let bar_part = (Mesh3d(bar.clone()), MeshMaterial3d(steel.clone()), Transform::from_xyz(0.0, 0.012, -0.05));
        match &trap_model {
            Some(file) => {
                commands.spawn((
                    Trap { cooldown: 0.0 },
                    TrapModel,
                    Transform::from_xyz(p.x, 0.0, p.y),
                    Visibility::Visible,
                    children![(bar_part.0, bar_part.1, bar_part.2.with_translation(Vec3::new(0.0, 0.02, -0.05)), Visibility::Hidden), (
                        WorldAssetRoot(assets.load(GltfAssetLabel::Scene(0).from_asset(file.clone()))),
                        Transform::default()
                    )],
                ));
            }
            None => {
                commands.spawn((Trap { cooldown: 0.0 }, Mesh3d(board.clone()), MeshMaterial3d(wood.clone()), Transform::from_xyz(p.x, 0.008, p.y), children![bar_part]));
            }
        }
    }
}

/// The living-room crumbs of the crumbs mission (they go into the inventory, and are food).
const CRUMBS: [Vec3; 6] = [
    Vec3::new(2.0, 0.0, -1.0),
    Vec3::new(5.8, 0.45, -5.1), // on the sofa
    Vec3::new(6.5, 0.0, 1.5),
    Vec3::new(1.6, 0.45, -5.2), // on the armchair
    Vec3::new(3.2, 0.0, 2.6),
    Vec3::new(7.0, 0.55, 0.5), // on the TV stand
];

/// Put all the mission crumbs back (removing any left over).
pub(crate) fn respawn_crumbs(commands: &mut Commands, items: &ItemAssets, game: &mut Game) {
    for e in game.crumbs.drain(..) {
        commands.entity(e).try_despawn();
    }
    for p in CRUMBS {
        let e = spawn_pickup(commands, items, ItemKind::Crumb, 1, p);
        game.crumbs.push(e);
    }
    game.crumbs_found = 0;
}

fn spawn_hud(mut commands: Commands, ui: Res<UiFont>) {
    let font = |size: f32| ui.text(size);
    let panel = BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.5));
    commands.spawn((
        StatusText,
        Text::new(""),
        font(17.0),
        TextColor(Color::WHITE),
        Node {
            position_type: PositionType::Absolute,
            top: px(12),
            left: px(12),
            padding: UiRect::all(px(10)),
            max_width: px(470),
            ..default()
        },
        panel,
    ));
    commands.spawn((
        HelpText,
        Text::new(HELP_SHORT),
        font(15.0),
        TextColor(Color::srgb(0.95, 0.95, 0.85)),
        Node {
            position_type: PositionType::Absolute,
            bottom: px(12),
            left: px(12),
            padding: UiRect::all(px(8)),
            ..default()
        },
        panel,
    ));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: percent(35),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            BannerText,
            Text::new(""),
            font(44.0),
            TextColor(Color::srgb(1.0, 0.95, 0.6)),
            TextLayout::justify(Justify::Center),
            TextShadow::default(),
            Node {
                display: Display::None,
                ..default()
            },
        ));
}

fn quest_item(quest: usize) -> Option<Kind> {
    match quest {
        0 => Some(Kind::Cheese),
        2 => Some(Kind::Cookie),
        3 => Some(Kind::Key),
        _ => None,
    }
}

/// Mission 1 counts food found, mission 2 the living-room crumbs, as they go into the inventory.
fn count_crumbs(mut picked: MessageReader<PickedUp>, mut game: ResMut<Game>) {
    for p in picked.read() {
        if p.item.category() == Category::Food {
            game.food_picked += 1;
        }
        if game.crumbs.contains(&p.entity) {
            game.crumbs.retain(|e| *e != p.entity);
            game.crumbs_found += 1;
            game.score += 50;
        }
    }
}

fn traps(
    time: Res<Time>,
    mut caught: MessageWriter<Caught>,
    mut sfx: MessageWriter<PlaySfx>,
    mouse: Single<(&Milo, &Transform)>,
    mut traps: Query<(&mut Trap, &Transform, &Children, Has<TrapModel>)>,
    mut bars: Query<(&mut Transform, &mut Visibility), (Without<Trap>, Without<Milo>)>,
    mut game: ResMut<Game>,
) {
    let (m, mtf) = *mouse;
    for (mut trap, tf, children, model) in &mut traps {
        trap.cooldown = (trap.cooldown - time.delta_secs()).max(0.0);
        let snapped = trap.cooldown > 2.0;
        if let Some(bar) = children.first()
            && let Ok((mut b, mut vis)) = bars.get_mut(*bar)
        {
            b.translation.z = if snapped { 0.07 } else { -0.05 };
            b.translation.y = if snapped { 0.02 } else { 0.012 } + if model { 0.008 } else { 0.0 };
            if model {
                *vis = if snapped { Visibility::Inherited } else { Visibility::Hidden };
            }
        }
        if trap.cooldown <= 0.0
            && m.invulnerable <= 0.0
            && m.grounded
            && mtf.translation.y < 0.05
            && mtf.translation.xz().distance(tf.translation.xz()) < 0.12
        {
            trap.cooldown = 4.0;
            caught.write(Caught);
            sfx.write(PlaySfx(Sfx::Snap, 1.0));
            game.show("CLAC! O capcană!", 2.0);
        }
    }
}

fn progress(
    mut commands: Commands,
    time: Res<Time>,
    mut game: ResMut<Game>,
    mut carrying: ResMut<Carrying>,
    mouse: Single<&Transform, With<Milo>>,
    mut loot: Query<(Entity, &mut Loot, &mut Transform), Without<Milo>>,
    mut home: ResMut<NewHome>,
    owner: Single<&Owner>,
    mut was_chasing: Local<bool>,
    mut saved: ResMut<Progress>,
) {
    let chasing = owner.state == OwnerState::Chasing;
    let chase_started = chasing && !*was_chasing;
    *was_chasing = chasing;
    let food_picked = std::mem::take(&mut game.food_picked);
    if game.won {
        return;
    }
    game.time += time.delta_secs();
    game.mission_time += time.delta_secs();
    game.mission_chases += chase_started as u32;
    let me = mouse.translation;
    let want = quest_item(game.quest);
    let carrying_want = carrying.0.and_then(|e| loot.get(e).ok()).is_some_and(|(_, l, _)| Some(l.kind) == want);
    let done = match game.quest {
        1 => game.crumbs_found >= 6,
        q => {
            // In "A New Home" the cheese only counts once the earlier steps are done.
            let may_deliver = q != 0 || home.step == Step::ReturnHome;
            let mut delivered = false;
            if may_deliver
                && let Some(e) = carrying.0
                && let Ok((_, mut l, mut tf)) = loot.get_mut(e)
                && Some(l.kind) == want
                && me.xz().distance(NEST) < NEST_RANGE
            {
                l.delivered = true;
                tf.translation = Vec3::new(NEST.x + 0.25, 0.0, NEST.y + 0.1 - 0.1 * q as f32); // the pile of loot in the nest
                tf.rotation = Quat::IDENTITY;
                commands.entity(e).remove::<Carryable>();
                delivered = true;
            }
            if delivered {
                carrying.0 = None;
            }
            if q == 0 {
                let observed = Observed {
                    milo: me,
                    in_house: room_at(me.xz()) != Room::Outside,
                    food_picked,
                    carrying_cheese: carrying_want,
                    cheese_home: delivered,
                    chase_started,
                };
                home.update(observed, time.delta_secs())
            } else {
                delivered
            }
        }
    };
    if done {
        let q = game.quest;
        let got = if q == 0 { home.stars() } else { stars(game.mission_chases, game.mission_time, PAR[q]) };
        game.score += 500 + 100 * game.lives + 250 * got;
        let record = saved.record(q, got);
        progress::save(&saved);
        let stars_line = format!("Stele: {}{}", star_text(got), if record { "   (record nou!)" } else { "" });
        game.mission_time = 0.0;
        game.mission_chases = 0;
        game.quest += 1;
        if game.quest >= QUESTS.len() {
            game.won = true;
            let (t, s) = (game.time, game.score);
            game.show(
                format!("AI REUȘIT!\nCasa e a ta.\nTimp {:.0} s   Scor {}\n{stars_line}\n\nEnter – meniul principal", t, s),
                1e9,
            );
        } else {
            let next = QUESTS[game.quest];
            if game.quest == 1 {
                game.show(format!("{}{}\n\nUrmătoarea: {}", home.summary(), if record { "   (record nou!)" } else { "" }, next.title), 7.0);
            } else {
                game.show(format!("Misiune reușită!\n{stars_line}\nUrmătoarea: {}", next.title), 4.0);
            }
        }
    }
}

fn on_caught(
    mut events: MessageReader<Caught>,
    mut game: ResMut<Game>,
    mouse: Single<(&mut Milo, &mut Transform), Without<Loot>>,
    mut loot: Query<(&Loot, &mut Transform), Without<Milo>>,
    mut owner: Single<&mut Owner>,
    mut rig: ResMut<CameraRig>,
    mut carrying: ResMut<Carrying>,
) {
    if events.read().count() == 0 {
        return;
    }
    let (mut m, mut tf) = mouse.into_inner();
    // The loot goes back where it was; the mouse wakes up in the garden.
    if let Some(e) = carrying.0.take()
        && let Ok((l, mut ltf)) = loot.get_mut(e)
    {
        ltf.translation = l.home;
    }
    tf.translation = Vec3::new(GARDEN_START.x, 0.0, GARDEN_START.y);
    m.vel_y = 0.0;
    m.vel = Vec3::ZERO;
    rig.snap();
    m.invulnerable = 2.5;
    owner.awareness = 0.0;
    owner.enter_returning();
    game.lives = game.lives.saturating_sub(1);
    if game.lives == 0 {
        game.lives = LIVES;
        game.score = game.score.saturating_sub(300);
        game.show("Ți-ai pierdut toate viețile!\n−300 de puncte, vieți refăcute", 3.0);
    } else if game.banner.is_none() {
        game.show("PAC! Te-a prins!", 2.0);
    }
}

fn hud(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    mut game: ResMut<Game>,
    home: Res<NewHome>,
    mouse: Single<(&Milo, &Transform)>,
    mut texts: ParamSet<(
        Single<&mut Text, With<StatusText>>,
        Single<(&mut Text, &mut Node), With<BannerText>>,
        Single<&mut Text, With<HelpText>>,
    )>,
) {
    if let Some((_, left)) = &mut game.banner {
        *left -= time.delta_secs();
        if *left <= 0.0 {
            game.banner = None;
        }
    }
    let (m, mtf) = *mouse;
    let q = game.quest.min(QUESTS.len() - 1);
    let quest = QUESTS[q];
    let mut s = format!(
        "Misiunea {}/{}: {}\n{}\n",
        q + 1,
        QUESTS.len(),
        quest.title,
        quest.hint
    );
    if q == 0 && !game.won {
        s += &format!("\n{}\n", home.objectives());
    }
    if q == 1 {
        s += &format!("Firimituri: {}/6\n", game.crumbs_found.min(6));
    }
    s += &format!(
        "\nVieți: {}/{LIVES}   Scor: {}   Timp: {:.0} s\n",
        game.lives, game.score, game.time
    );
    s += &format!("Ești în: {}", room_at(mtf.translation.xz()).name());

    if m.noisy {
        s += "\n(faci zgomot)";
    }
    texts.p0().0 = s;
    {
        let mut b = texts.p1();
        let (text, node) = &mut *b;
        match &game.banner {
            Some((t, _)) => {
                text.0 = t.clone();
                node.display = Display::Flex;
            }
            None => node.display = Display::None,
        }
    }
    if keys.just_pressed(KeyCode::F1) {
        let mut help = texts.p2();
        help.0 = if help.0 == HELP_SHORT { HELP.into() } else { HELP_SHORT.into() };
    }
}

#[derive(Component)]
struct NestGlow;

/// Milo's nest just inside the mouse hole: a ring of straw with bits of paper and thread, and a soft ring of
/// light on the floor that shows it is the safe spot (brighter when the mission wants Milo to come home).
fn spawn_nest(mut commands: Commands, mut meshes: ResMut<Assets<Mesh>>, mut materials: ResMut<Assets<StandardMaterial>>) {
    let straw = materials.add(StandardMaterial { base_color: Color::srgb(0.86, 0.72, 0.42), perceptual_roughness: 0.95, ..default() });
    let straw_dark = materials.add(StandardMaterial { base_color: Color::srgb(0.66, 0.52, 0.3), perceptual_roughness: 0.95, ..default() });
    let paper = materials.add(StandardMaterial { base_color: Color::srgb(0.93, 0.92, 0.86), perceptual_roughness: 0.9, ..default() });
    let thread = materials.add(StandardMaterial { base_color: Color::srgb(0.8, 0.25, 0.3), perceptual_roughness: 0.8, ..default() });
    let centre = Vec3::new(NEST.x, 0.0, NEST.y);
    let stalk = meshes.add(Capsule3d::new(0.006, 0.09));
    // Two layers of straw stalks laid around a ring, each tilted a bit differently.
    for layer in 0..2 {
        let n = 22;
        for i in 0..n {
            let a = i as f32 / n as f32 * std::f32::consts::TAU + layer as f32 * 0.13;
            let r = 0.12 + 0.015 * ((i * 7 % 5) as f32 - 2.0) / 2.0;
            let p = centre + Vec3::new(a.cos() * r, 0.012 + layer as f32 * 0.016, a.sin() * r * 0.9);
            let rot = Quat::from_rotation_y(-a + 0.4 * (i % 3) as f32) * Quat::from_rotation_x(std::f32::consts::FRAC_PI_2 + 0.15 * layer as f32);
            let m = if (i + layer) % 3 == 0 { straw_dark.clone() } else { straw.clone() };
            commands.spawn((Mesh3d(stalk.clone()), MeshMaterial3d(m), Transform::from_translation(p).with_rotation(rot)));
        }
    }
    // A soft bed in the middle and a few torn paper bits and a red thread.
    commands.spawn((
        Mesh3d(meshes.add(Sphere::new(1.0))),
        MeshMaterial3d(straw.clone()),
        Transform::from_translation(centre + Vec3::Y * 0.004).with_scale(Vec3::new(0.11, 0.012, 0.1)),
    ));
    let bit = meshes.add(Cuboid::new(0.04, 0.002, 0.03));
    for (dx, dz, a) in [(-0.05, 0.03, 0.4), (0.04, -0.04, 1.3), (0.02, 0.05, 2.2), (-0.03, -0.05, 0.9)] {
        commands.spawn((
            Mesh3d(bit.clone()),
            MeshMaterial3d(paper.clone()),
            Transform::from_translation(centre + Vec3::new(dx, 0.018, dz)).with_rotation(Quat::from_rotation_y(a)),
        ));
    }
    commands.spawn((
        Mesh3d(meshes.add(Torus::new(0.05, 0.054))),
        MeshMaterial3d(thread),
        Transform::from_translation(centre + Vec3::new(0.03, 0.022, 0.0)).with_scale(Vec3::new(1.0, 0.5, 0.7)),
    ));
    let glow = materials.add(StandardMaterial {
        base_color: Color::srgba(0.5, 1.0, 0.6, 0.35),
        emissive: LinearRgba::rgb(0.2, 0.8, 0.3),
        alpha_mode: AlphaMode::Blend,
        unlit: true,
        ..default()
    });
    commands.spawn((
        NestGlow,
        Mesh3d(meshes.add(Annulus::new(0.2, 0.23))),
        MeshMaterial3d(glow),
        Transform::from_translation(centre + Vec3::Y * 0.003).with_rotation(Quat::from_rotation_x(-std::f32::consts::FRAC_PI_2)),
        bevy::light::NotShadowCaster,
    ));
}

fn glow_nest(
    time: Res<Time>,
    game: Res<Game>,
    home: Res<NewHome>,
    glow: Single<&MeshMaterial3d<StandardMaterial>, With<NestGlow>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let calling = game.quest == 0 && home.step == Step::ReturnHome || game.quest >= 2 && !game.won;
    let k = if calling { 1.6 + 1.2 * (time.elapsed_secs() * 4.0).sin() } else { 0.5 };
    if let Some(mut m) = materials.get_mut(&glow.0) {
        m.emissive = LinearRgba::rgb(0.2 * k, 0.8 * k, 0.3 * k);
    }
}
