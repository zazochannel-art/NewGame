//! Shared UI: the font (Fira Sans, has Romanian letters) and the pause menu (Esc) with controls and settings.

use bevy::prelude::*;

use crate::settings::Settings;

/// The game is paused (menu open): player, owner and missions stop.
#[derive(Resource, Default)]
pub struct Paused(pub bool);

/// The main menu is open (see `missions/menu.rs`); the game is paused under it.
#[derive(Resource, Default)]
pub struct MainMenu(pub bool);

#[derive(Resource, Clone)]
pub struct UiFont(pub Handle<Font>);

/// The action prompt at the bottom centre ("E – ia Firimitură"), set each frame by interaction.
#[derive(Resource, Default)]
pub struct Prompt(pub Option<String>);

/// A short message under the prompt that fades after a few seconds.
#[derive(Resource, Default)]
pub struct Toast {
    text: String,
    left: f32,
}

impl Toast {
    pub fn show(&mut self, text: impl Into<String>) {
        self.text = text.into();
        self.left = 3.0;
    }
}

#[derive(Component)]
struct PromptText;
#[derive(Component)]
struct ToastText;

impl UiFont {
    pub fn text(&self, size: f32) -> TextFont {
        TextFont { font: self.0.clone().into(), font_size: FontSize::Px(size), ..default() }
    }
}

#[derive(Component)]
struct PauseMenu;
#[derive(Component)]
struct PauseSettingsText;

pub struct UiPlugin;

impl Plugin for UiPlugin {
    fn build(&self, app: &mut App) {
        let font = app
            .world_mut()
            .resource_mut::<Assets<Font>>()
            .add(Font::from_bytes(include_bytes!("../../assets/fonts/FiraSans-Medium.ttf").to_vec()));
        app.insert_resource(UiFont(font))
            .init_resource::<Paused>()
            .init_resource::<MainMenu>()
            .init_resource::<Prompt>()
            .init_resource::<Toast>()
            .add_systems(Startup, (spawn_menu, spawn_prompt))
            .add_systems(Update, (toggle, menu_keys, show_menu).chain())
            .add_systems(PostUpdate, show_prompt);
    }
}

fn spawn_menu(mut commands: Commands, font: Res<UiFont>) {
    commands
        .spawn((
            PauseMenu,
            Node {
                width: percent(100),
                height: percent(100),
                flex_direction: FlexDirection::Column,
                justify_content: JustifyContent::Center,
                align_items: AlignItems::Center,
                row_gap: px(14),
                ..default()
            },
            BackgroundColor(Color::srgba(0.02, 0.02, 0.04, 0.72)),
            Visibility::Hidden,
            GlobalZIndex(10),
        ))
        .with_children(|p| {
            p.spawn((Text::new("PAUZĂ"), font.text(46.0), TextColor(Color::srgb(1.0, 0.92, 0.7))));
            p.spawn((
                Text::new(
                    "WASD – mers   Mouse – privire   Space – săritură (ține apăsat = mai sus)\n\
                     Shift – sprint (zgomotos)   Ctrl – pas încet   C – ghemuit (silențios)\n\
                     E – ia / lasă   Rotița – zoom cameră   Click – prinde cursorul",
                ),
                font.text(19.0),
                TextColor(Color::srgb(0.9, 0.9, 0.92)),
                TextLayout::justify(Justify::Center),
            ));
            p.spawn((PauseSettingsText, Text::new(""), font.text(19.0), TextColor(Color::srgb(0.75, 0.9, 1.0)), TextLayout::justify(Justify::Center)));
            p.spawn((Text::new("Esc – înapoi în joc   Enter – meniul principal"), font.text(17.0), TextColor(Color::srgb(0.7, 0.7, 0.72))));
        });
}

fn spawn_prompt(mut commands: Commands, font: Res<UiFont>) {
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            bottom: px(118),
            width: percent(100),
            flex_direction: FlexDirection::Column,
            align_items: AlignItems::Center,
            row_gap: px(6),
            ..default()
        })
        .with_children(|p| {
            p.spawn((
                PromptText,
                Text::new(""),
                font.text(22.0),
                TextColor(Color::srgb(1.0, 0.95, 0.75)),
                TextShadow::default(),
                Node { padding: UiRect::axes(px(12), px(4)), ..default() },
                BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.45)),
                Visibility::Hidden,
            ));
            p.spawn((ToastText, Text::new(""), font.text(18.0), TextColor(Color::WHITE), TextShadow::default()));
        });
}

fn show_prompt(
    time: Res<Time<Real>>,
    prompt: Res<Prompt>,
    mut toast: ResMut<Toast>,
    mut ptext: Single<(&mut Text, &mut Visibility), (With<PromptText>, Without<ToastText>)>,
    mut ttext: Single<(&mut Text, &mut TextColor), With<ToastText>>,
) {
    let (text, vis) = &mut *ptext;
    match &prompt.0 {
        Some(p) => {
            if text.0 != *p {
                text.0 = p.clone();
            }
            **vis = Visibility::Inherited;
        }
        None => **vis = Visibility::Hidden,
    }
    toast.left = (toast.left - time.delta_secs()).max(0.0);
    let (text, color) = &mut *ttext;
    text.0 = if toast.left > 0.0 { toast.text.clone() } else { String::new() };
    color.0 = Color::srgba(1.0, 1.0, 1.0, toast.left.min(1.0));
}

fn toggle(keys: Res<ButtonInput<KeyCode>>, main: Res<MainMenu>, mut paused: ResMut<Paused>, mut time: ResMut<Time<Virtual>>) {
    if keys.just_pressed(KeyCode::Escape) && !main.0 {
        paused.0 = !paused.0;
        if paused.0 { time.pause() } else { time.unpause() }
    }
}

/// While paused: ←/→ sensitivity, ↑/↓ camera distance, I invert Y, -/+ volume, M music (F10 quality works anywhere).
fn menu_keys(keys: Res<ButtonInput<KeyCode>>, paused: Res<Paused>, main: Res<MainMenu>, mut settings: ResMut<Settings>) {
    if !paused.0 || main.0 {
        return;
    }
    let mut s = settings.clone();
    if keys.just_pressed(KeyCode::ArrowRight) {
        s.sensitivity = (s.sensitivity + 0.1).min(5.0);
    }
    if keys.just_pressed(KeyCode::ArrowLeft) {
        s.sensitivity = (s.sensitivity - 0.1).max(0.1);
    }
    if keys.just_pressed(KeyCode::ArrowUp) {
        s.camera_distance = (s.camera_distance + 0.2).min(6.0);
    }
    if keys.just_pressed(KeyCode::ArrowDown) {
        s.camera_distance = (s.camera_distance - 0.2).max(0.5);
    }
    if keys.just_pressed(KeyCode::KeyI) {
        s.invert_y = !s.invert_y;
    }
    if keys.just_pressed(KeyCode::Equal) || keys.just_pressed(KeyCode::NumpadAdd) {
        s.volume = ((s.volume * 10.0).round() + 1.0).min(10.0) / 10.0;
    }
    if keys.just_pressed(KeyCode::Minus) || keys.just_pressed(KeyCode::NumpadSubtract) {
        s.volume = ((s.volume * 10.0).round() - 1.0).max(0.0) / 10.0;
    }
    if keys.just_pressed(KeyCode::KeyM) {
        s.music = !s.music;
    }
    if s != *settings {
        *settings = s;
        crate::settings::save(&settings);
    }
}

fn show_menu(
    paused: Res<Paused>,
    main: Res<MainMenu>,
    settings: Res<Settings>,
    mut menu: Single<&mut Visibility, With<PauseMenu>>,
    mut text: Single<&mut Text, With<PauseSettingsText>>,
    mut rig: ResMut<crate::camera::CameraRig>,
) {
    **menu = if paused.0 && !main.0 { Visibility::Visible } else { Visibility::Hidden };
    if settings.is_changed() {
        rig.distance = settings.camera_distance;
    }
    text.0 = format!(
        "Grafică: {} (F10)   Sensibilitate: {:.1} (←/→)   Distanță cameră: {:.1} m (↑/↓)   Inversare Y: {} (I)\nVolum: {:.0}% (-/+)   Muzică: {} (M)",
        settings.quality.name(),
        settings.sensitivity,
        settings.camera_distance,
        if settings.invert_y { "da" } else { "nu" },
        settings.volume * 100.0,
        if settings.music { "da" } else { "nu" }
    );
}
