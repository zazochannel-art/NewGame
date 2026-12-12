//! Missions, loot, traps, lives and the on-screen text.
//!
//! The mouse starts in the garden. Missions in order: get into the house through the mouse hole, steal the
//! cheese from the kitchen table, collect the crumbs in the living room, fetch the cookie from the top of the
//! bedroom bookshelf, and finally steal the owner's key. Loot must be carried back to the nest (just inside
//! the hole). Caught by the owner or snapped by a trap: lose a life, drop the loot, start again in the
//! garden. Three lives; losing them all restarts the current mission.

use bevy::prelude::*;

use crate::house::{GARDEN_START, NEST, Room, room_at};
use crate::owner::{Mood, Owner};
use crate::player::{Mouse, MouseSystems};

pub const LIVES: u32 = 3;
const PICKUP_RANGE: f32 = 0.3;
const NEST_RANGE: f32 = 0.45;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Cheese,
    Crumb,
    Cookie,
    Key,
}

#[derive(Clone, Copy, Debug)]
pub struct Quest {
    pub title: &'static str,
    pub hint: &'static str,
}

pub const QUESTS: [Quest; 5] = [
    Quest {
        title: "Intră în casă",
        hint: "Găsește gaura de șoarece din peretele casei și intră",
    },
    Quest {
        title: "Cașcavalul",
        hint: "Urcă pe scaun, apoi pe masa din bucătărie. Ia cașcavalul (E) și du-l în cuib",
    },
    Quest {
        title: "Firimiturile",
        hint: "Strânge cele 6 firimituri din sufragerie",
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
    pub carrying: Option<Entity>,
    pub won: bool,
    pub swats: u32,
    banner: Option<(String, f32)>,
}

impl Default for Game {
    fn default() -> Self {
        Self {
            quest: 0,
            lives: LIVES,
            score: 0,
            time: 0.0,
            carrying: None,
            won: false,
            swats: 0,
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
}

#[derive(Component)]
pub struct Trap {
    cooldown: f32,
}

#[derive(Component)]
struct StatusText;
#[derive(Component)]
struct BannerText;
#[derive(Component)]
struct HelpText;

const HELP: &str = "W A S D: fugi   Shift: sprint (face zgomot!)   Spațiu: sari\n\
E: ia / lasă   Click: prinde mouse-ul   Esc: eliberează   Rotița: zoom   F1: ascunde\n\
Ascunde-te sub mese și scaune. Lumina de deasupra stăpânului: galben = bănuiește, roșu = te fugărește";

pub struct GamePlugin;

impl Plugin for GamePlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Game>()
            .add_message::<Caught>()
            .add_systems(Startup, (spawn_loot, spawn_hud))
            .add_systems(
                Update,
                (pick_and_drop, traps, progress, on_caught, carry, hud)
                    .chain()
                    .after(MouseSystems),
            );
    }
}

fn spawn_loot(
    mut commands: Commands,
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
    let cheese = (
        meshes.add(Cuboid::new(0.16, 0.08, 0.12)),
        mat(Color::srgb(1.0, 0.82, 0.2), 0.3),
    );
    let crumb = (
        meshes.add(Sphere::new(0.035).mesh().ico(1).unwrap()),
        mat(Color::srgb(0.85, 0.6, 0.3), 0.4),
    );
    let cookie = (
        meshes.add(Cylinder::new(0.08, 0.03)),
        mat(Color::srgb(0.7, 0.45, 0.2), 0.3),
    );
    let key = (
        meshes.add(Cuboid::new(0.18, 0.02, 0.05)),
        mat(Color::srgb(0.95, 0.8, 0.3), 0.6),
    );
    let mut spawn =
        |kind: Kind, home: Vec3, (mesh, mat): &(Handle<Mesh>, Handle<StandardMaterial>)| {
            commands.spawn((
                Loot {
                    kind,
                    home,
                    delivered: false,
                },
                Mesh3d(mesh.clone()),
                MeshMaterial3d(mat.clone()),
                Transform::from_translation(home),
            ));
        };
    spawn(Kind::Cheese, Vec3::new(-4.2, 0.82, -3.1), &cheese);
    for p in [
        Vec3::new(2.0, 0.04, -1.0),
        Vec3::new(5.8, 0.49, -5.1), // on the sofa
        Vec3::new(6.5, 0.04, 1.5),
        Vec3::new(1.6, 0.49, -5.2), // on the armchair
        Vec3::new(3.2, 0.04, 2.6),
        Vec3::new(7.0, 0.59, 0.5), // on the TV stand
    ] {
        spawn(Kind::Crumb, p, &crumb);
    }
    spawn(Kind::Cookie, Vec3::new(-1.85, 1.47, 5.7), &cookie);
    spawn(Kind::Key, Vec3::new(4.8, 0.43, -3.1), &key);

    // Mouse traps: a wooden board with a steel bar. Jump over them!
    let board = meshes.add(Cuboid::new(0.12, 0.015, 0.22));
    let bar = meshes.add(Cuboid::new(0.11, 0.012, 0.012));
    let wood = materials.add(Color::srgb(0.8, 0.65, 0.4));
    let steel = materials.add(StandardMaterial {
        base_color: Color::srgb(0.7, 0.7, 0.75),
        metallic: 0.9,
        perceptual_roughness: 0.3,
        ..default()
    });
    for p in [
        Vec2::new(-2.4, -1.4),
        Vec2::new(2.2, 0.6),
        Vec2::new(-4.0, 0.9),
        Vec2::new(5.4, -2.0),
    ] {
        commands.spawn((
            Trap { cooldown: 0.0 },
            Mesh3d(board.clone()),
            MeshMaterial3d(wood.clone()),
            Transform::from_xyz(p.x, 0.008, p.y),
            children![(
                Mesh3d(bar.clone()),
                MeshMaterial3d(steel.clone()),
                Transform::from_xyz(0.0, 0.012, -0.05)
            )],
        ));
    }
}

fn spawn_hud(mut commands: Commands, mut fonts: ResMut<Assets<Font>>) {
    let fira = fonts.add(Font::from_bytes(
        include_bytes!("../assets/fonts/FiraSans-Medium.ttf").to_vec(),
    ));
    let font = |size: f32| TextFont {
        font: fira.clone().into(),
        font_size: FontSize::Px(size),
        ..default()
    };
    let panel = BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.5));
    commands.spawn((
        StatusText,
        Text::new(""),
        font(20.0),
        TextColor(Color::WHITE),
        Node {
            position_type: PositionType::Absolute,
            top: px(12),
            left: px(12),
            padding: UiRect::all(px(10)),
            max_width: px(560),
            ..default()
        },
        panel,
    ));
    commands.spawn((
        HelpText,
        Text::new(HELP),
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
        1 => Some(Kind::Cheese),
        2 => Some(Kind::Crumb),
        3 => Some(Kind::Cookie),
        4 => Some(Kind::Key),
        _ => None,
    }
}

fn pick_and_drop(
    keys: Res<ButtonInput<KeyCode>>,
    mut game: ResMut<Game>,
    mouse: Single<&Transform, With<Mouse>>,
    mut loot: Query<(Entity, &mut Loot, &mut Transform), Without<Mouse>>,
) {
    let me = mouse.translation;
    // Crumbs are eaten on touch, during their mission.
    if quest_item(game.quest) == Some(Kind::Crumb) {
        for (_, mut l, mut tf) in &mut loot {
            if l.kind == Kind::Crumb
                && !l.delivered
                && tf.translation.distance(me + Vec3::Y * 0.04) < PICKUP_RANGE
            {
                l.delivered = true;
                tf.translation.y = -5.0;
                game.score += 50;
            }
        }
    }
    if !keys.just_pressed(KeyCode::KeyE) {
        return;
    }
    if let Some(carried) = game.carrying.take() {
        if let Ok((_, _, mut tf)) = loot.get_mut(carried) {
            tf.translation = me + Vec3::Y * 0.04; // dropped where the mouse stands
        }
        return;
    }
    let best = loot
        .iter()
        .filter(|(_, l, tf)| {
            l.kind != Kind::Crumb
                && !l.delivered
                && tf.translation.distance(me + Vec3::Y * 0.05) < PICKUP_RANGE + 0.1
        })
        .map(|(e, _, _)| e)
        .next();
    game.carrying = best;
}

fn carry(
    game: Res<Game>,
    time: Res<Time>,
    mouse: Single<&Transform, (With<Mouse>, Without<Loot>)>,
    mut loot: Query<&mut Transform, With<Loot>>,
) {
    if let Some(e) = game.carrying
        && let Ok(mut tf) = loot.get_mut(e)
    {
        let bob = (time.elapsed_secs() * 10.0).sin() * 0.01;
        tf.translation = mouse.translation + mouse.rotation * Vec3::new(0.0, 0.17 + bob, -0.02);
        tf.rotation = mouse.rotation;
    }
}

fn traps(
    time: Res<Time>,
    mut caught: MessageWriter<Caught>,
    mouse: Single<(&Mouse, &Transform)>,
    mut traps: Query<(&mut Trap, &Transform, &Children)>,
    mut bars: Query<&mut Transform, (Without<Trap>, Without<Mouse>)>,
    mut game: ResMut<Game>,
) {
    let (m, mtf) = *mouse;
    for (mut trap, tf, children) in &mut traps {
        trap.cooldown = (trap.cooldown - time.delta_secs()).max(0.0);
        let snapped = trap.cooldown > 2.0;
        if let Some(bar) = children.first()
            && let Ok(mut b) = bars.get_mut(*bar)
        {
            b.translation.z = if snapped { 0.07 } else { -0.05 };
            b.translation.y = if snapped { 0.02 } else { 0.012 };
        }
        if trap.cooldown <= 0.0
            && m.invulnerable <= 0.0
            && m.grounded
            && mtf.translation.y < 0.05
            && mtf.translation.xz().distance(tf.translation.xz()) < 0.12
        {
            trap.cooldown = 4.0;
            caught.write(Caught);
            game.show("CLAC! O capcană!", 2.0);
        }
    }
}

fn progress(
    time: Res<Time>,
    mut game: ResMut<Game>,
    mouse: Single<&Transform, With<Mouse>>,
    mut loot: Query<(Entity, &mut Loot, &mut Transform), Without<Mouse>>,
) {
    if game.won {
        return;
    }
    game.time += time.delta_secs();
    let me = mouse.translation;
    let done = match game.quest {
        0 => room_at(me.xz()) != Room::Outside,
        2 => loot
            .iter()
            .filter(|(_, l, _)| l.kind == Kind::Crumb)
            .all(|(_, l, _)| l.delivered),
        q => {
            let want = quest_item(q);
            let mut delivered = false;
            if let Some(e) = game.carrying
                && let Ok((_, mut l, mut tf)) = loot.get_mut(e)
                && Some(l.kind) == want
                && me.xz().distance(NEST) < NEST_RANGE
            {
                l.delivered = true;
                tf.translation = Vec3::new(NEST.x + 0.25, 0.04, NEST.y + 0.1 - 0.1 * q as f32); // the pile of loot in the nest
                delivered = true;
            }
            if delivered {
                game.carrying = None;
            }
            delivered
        }
    };
    if done {
        game.score += 500 + 100 * game.lives;
        game.quest += 1;
        if game.quest >= QUESTS.len() {
            game.won = true;
            let (t, s) = (game.time, game.score);
            game.show(
                format!("AI REUȘIT!\nCasa e a ta.\nTimp {:.0} s   Scor {}", t, s),
                1e9,
            );
        } else {
            let next = QUESTS[game.quest];
            game.show(format!("Misiune reușită!\nUrmătoarea: {}", next.title), 3.0);
        }
    }
}

fn on_caught(
    mut events: MessageReader<Caught>,
    mut game: ResMut<Game>,
    mouse: Single<(&mut Mouse, &mut Transform), Without<Loot>>,
    mut loot: Query<(&Loot, &mut Transform), Without<Mouse>>,
    mut owner: Single<&mut Owner>,
) {
    if events.read().count() == 0 {
        return;
    }
    let (mut m, mut tf) = mouse.into_inner();
    // The loot goes back where it was; the mouse wakes up in the garden.
    if let Some(e) = game.carrying.take()
        && let Ok((l, mut ltf)) = loot.get_mut(e)
    {
        ltf.translation = l.home;
    }
    tf.translation = Vec3::new(GARDEN_START.x, 0.0, GARDEN_START.y);
    m.vel_y = 0.0;
    m.invulnerable = 2.5;
    owner.mood = Mood::Patrol;
    owner.alert = 0.0;
    game.lives = game.lives.saturating_sub(1);
    if game.lives == 0 {
        game.lives = LIVES;
        game.score = game.score.saturating_sub(300);
        game.show("Ți-ai pierdut toate viețile!\nÎncepi misiunea din nou", 3.0);
    } else if game.banner.is_none() {
        game.show("PAC! Te-a prins!", 2.0);
    }
}

fn hud(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    mut game: ResMut<Game>,
    mouse: Single<(&Mouse, &Transform)>,
    owner: Single<&Owner>,
    loot: Query<&Loot>,
    mut texts: ParamSet<(
        Single<&mut Text, With<StatusText>>,
        Single<(&mut Text, &mut Node), With<BannerText>>,
        Single<&mut Node, With<HelpText>>,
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
    if q == 2 {
        let eaten = loot
            .iter()
            .filter(|l| l.kind == Kind::Crumb && l.delivered)
            .count();
        s += &format!("Firimituri: {eaten}/6\n");
    }
    s += &format!(
        "\nVieți: {}/{LIVES}   Scor: {}   Timp: {:.0} s\n",
        game.lives, game.score, game.time
    );
    s += &format!("Ești în: {}", room_at(mtf.translation.xz()).name());
    if game.carrying.is_some() {
        s += "   (cari ceva: E ca să lași jos)";
    }
    s += match owner.mood {
        Mood::Chase => "\nSTĂPÂNUL TE FUGĂREȘTE! Fugi și ascunde-te!",
        Mood::Search => "\nStăpânul te caută...",
        Mood::Suspicious => "\nStăpânul a auzit ceva...",
        Mood::Patrol if owner.sees_mouse => "\nTe vede! Ascunde-te!",
        Mood::Patrol => "",
    };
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
        help.display = if help.display == Display::None {
            Display::Flex
        } else {
            Display::None
        };
    }
}
