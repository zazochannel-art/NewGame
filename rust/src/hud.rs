//! On-screen text: money, silo and market (top left), tractor gauges, the E prompt, short messages and
//! the controls help (F1). Ported from `ALIHUD` (Romanian texts; the other UE languages are not ported yet).

use bevy::prelude::*;

use crate::farm::{CellState, Economy, Farm};
use crate::player::{Driving, Prompt, Toast};
use crate::tractor::{BIN_CAPACITY_KG, FUEL_CAPACITY, Tractor};

#[derive(Component)]
struct StatusText;
#[derive(Component)]
struct PromptText;
#[derive(Component)]
struct ToastText;
#[derive(Component)]
struct HelpText;

const HELP: &str = "LOST ISLAND – Valea fermei (Rust)\n\
Click: prinde mouse-ul   Esc: eliberează\n\
W A S D: mers / condus   Shift: alergi   Spațiu: sari / frână de mână\n\
E: urcă/coboară, descarcă și vinde la siloz, alimentează la pompă\n\
T: schimbă unealta (plug, semănătoare, combină)   Q: coboară/ridică unealta\n\
Shift în tractor: TURBO (cu unealta ridicată)   Rotița: zoom\n\
F2: arcade (misiuni) pornit / oprit   Enter: joc nou după „Joc terminat”\n\
F1: ascunde ajutorul   F8 (ținut): timp x20   F9: coace tot grâul";

/// The game's UI font (Fira Sans, with the Romanian letters), shared with the arcade panels.
#[derive(Resource, Clone)]
pub struct UiFont(pub Handle<Font>);

impl UiFont {
    pub fn at(&self, size: f32) -> TextFont {
        TextFont {
            font: self.0.clone().into(),
            font_size: FontSize::Px(size),
            ..default()
        }
    }
}

/// Startup set that creates the font; UI built by other plugins runs after it.
#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct HudSetup;

pub struct HudPlugin;

impl Plugin for HudPlugin {
    fn build(&self, app: &mut App) {
        app.add_systems(Startup, spawn_hud.in_set(HudSetup))
            .add_systems(Update, update_hud);
    }
}

fn panel() -> (Node, BackgroundColor) {
    (
        Node {
            padding: UiRect::all(px(8)),
            ..default()
        },
        BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.45)),
    )
}

fn spawn_hud(mut commands: Commands, mut fonts: ResMut<Assets<Font>>) {
    // Fira Sans (OFL) is built into the game: Bevy's default font has no ă, â, î, ș, ț.
    let fira = fonts.add(Font::from_bytes(
        include_bytes!("../assets/fonts/FiraSans-Medium.ttf").to_vec(),
    ));
    let ui_font = UiFont(fira);
    commands.insert_resource(ui_font.clone());
    let font = |size: f32| ui_font.at(size);
    commands.spawn((
        StatusText,
        Text::new(""),
        font(18.0),
        TextColor(Color::WHITE),
        Node {
            position_type: PositionType::Absolute,
            top: px(12),
            left: px(12),
            padding: UiRect::all(px(8)),
            ..default()
        },
        BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.45)),
    ));
    commands.spawn((
        HelpText,
        Text::new(HELP),
        font(15.0),
        TextColor(Color::srgb(0.95, 0.95, 0.85)),
        Node {
            position_type: PositionType::Absolute,
            top: px(12),
            right: px(12),
            padding: UiRect::all(px(8)),
            ..default()
        },
        BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.45)),
    ));
    // Bottom centre: the E prompt; middle: messages.
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            bottom: px(40),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            PromptText,
            Text::new(""),
            font(22.0),
            TextColor(Color::srgb(1.0, 0.95, 0.6)),
            panel(),
        ));
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            width: percent(100),
            top: percent(30),
            justify_content: JustifyContent::Center,
            ..default()
        })
        .with_child((
            ToastText,
            Text::new(""),
            font(24.0),
            TextColor(Color::WHITE),
            panel(),
        ));
}

fn update_hud(
    time: Res<Time>,
    keys: Res<ButtonInput<KeyCode>>,
    economy: Res<Economy>,
    farm: Res<Farm>,
    driving: Res<Driving>,
    prompt: Res<Prompt>,
    mut toast: ResMut<Toast>,
    tractor: Single<&Tractor>,
    mut texts: ParamSet<(
        Single<&mut Text, With<StatusText>>,
        Single<(&mut Text, &mut Node), (With<PromptText>, Without<ToastText>)>,
        Single<(&mut Text, &mut Node), (With<ToastText>, Without<PromptText>)>,
        Single<&mut Node, (With<HelpText>, Without<PromptText>, Without<ToastText>)>,
    )>,
) {
    let hour = economy.hour_of_day();
    let mut s = format!(
        "Ziua {}  {:02}:{:02}\nMonede: {}\nSiloz: {} kg   Grâu: {} / 100 kg ({})\n",
        economy.day(),
        hour as u32,
        ((hour.fract()) * 60.0) as u32,
        economy.coins,
        economy.silo_kg,
        economy.grain_value(100),
        economy.trend(),
    );
    if driving.0 {
        s += &format!(
            "\nTractor: {:.0} km/h{}\nUnealtă: {} ({})\nBuncăr: {} / {} kg\nMotorină: {:.0} / {:.0} L{}\n",
            tractor.speed.abs() * 3.6,
            if tractor.turbo { "  TURBO!" } else { "" },
            tractor.tool.name(),
            if tractor.lowered {
                "coborâtă"
            } else {
                "ridicată"
            },
            tractor.bin_kg,
            BIN_CAPACITY_KG,
            tractor.fuel,
            FUEL_CAPACITY,
            if tractor.fuel <= 0.0 {
                "  – REZERVOR GOL (mergi încet la pompă)"
            } else {
                ""
            },
        );
    }
    // How far the work on each field has got.
    for (i, f) in farm.fields.iter().enumerate() {
        let ripe = f.count(CellState::Ripe);
        let growing =
            f.count(CellState::Sown) + f.count(CellState::Sprout) + f.count(CellState::Growing);
        let plowed = f.count(CellState::Plowed);
        let withered = f.count(CellState::Withered);
        s += &format!(
            "\nCâmp {}: arat {plowed}, crește {growing}, copt {ripe}",
            i + 1
        );
        if withered > 0 {
            s += &format!(", uscat {withered}");
        }
    }
    texts.p0().0 = s;

    {
        let mut p = texts.p1();
        let (text, node) = &mut *p;
        text.0 = prompt.0.clone().unwrap_or_default();
        node.display = if prompt.0.is_some() {
            Display::Flex
        } else {
            Display::None
        };
    }

    toast.seconds_left -= time.delta_secs();
    {
        let mut p = texts.p2();
        let (text, node) = &mut *p;
        text.0 = toast.text.clone();
        node.display = if toast.seconds_left > 0.0 {
            Display::Flex
        } else {
            Display::None
        };
    }

    if keys.just_pressed(KeyCode::F1) {
        let mut help = texts.p3();
        help.display = if help.display == Display::None {
            Display::Flex
        } else {
            Display::None
        };
    }
}
