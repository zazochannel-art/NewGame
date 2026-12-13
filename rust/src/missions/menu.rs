//! The main menu: shown at start (and from the pause menu or after the last mission with Enter). Lists the
//! missions with their best stars; locked ones are greyed out. ↑/↓ choose, Enter plays, X quits.
//! Starting a mission puts everything back: Milo in the garden, the loot where it belongs, fresh crumbs.

use bevy::prelude::*;

use super::progress::{PAR, Progress, star_text};
use super::{Carryable, Game, LIVES, Loot, NewHome, QUESTS, respawn_crumbs};
use crate::ai::Owner;
use crate::camera::CameraRig;
use crate::interaction::Carrying;
use crate::items::ItemAssets;
use crate::player::Milo;
use crate::ui::{MainMenu, Paused, UiFont};
use crate::world::house::GARDEN_START;

#[derive(Resource, Default)]
pub struct MenuChoice(pub usize);

#[derive(Component)]
struct MenuRoot;
#[derive(Component)]
struct MenuList;

pub(super) fn plugin(app: &mut App) {
    app.init_resource::<MenuChoice>()
        .insert_resource(super::progress::load())
        .add_systems(Startup, spawn)
        .add_systems(Update, (keys, show).chain());
}

fn spawn(mut commands: Commands, ui: Res<UiFont>, mut menu: ResMut<MainMenu>, mut paused: ResMut<Paused>, mut time: ResMut<Time<Virtual>>, progress: Res<Progress>, mut choice: ResMut<MenuChoice>) {
    // Scripted screenshots (demo.rs) go straight into the game.
    menu.0 = std::env::var("LI_SHOT").is_err();
    if menu.0 {
        paused.0 = true;
        time.pause();
    }
    choice.0 = progress.unlocked - 1;
    commands
        .spawn((
            MenuRoot,
            Node {
                width: percent(100),
                height: percent(100),
                flex_direction: FlexDirection::Column,
                justify_content: JustifyContent::Center,
                align_items: AlignItems::Center,
                row_gap: px(18),
                ..default()
            },
            BackgroundColor(Color::srgba(0.03, 0.025, 0.02, 0.93)),
            GlobalZIndex(20),
            Visibility::Hidden,
        ))
        .with_children(|p| {
            p.spawn((Text::new("MOUSE: Life in the House"), ui.text(58.0), TextColor(Color::srgb(1.0, 0.88, 0.55))));
            p.spawn((Text::new("Milo, un șoricel într-o casă mare"), ui.text(24.0), TextColor(Color::srgb(0.85, 0.82, 0.75))));
            p.spawn((MenuList, Text::new(""), ui.text(26.0), TextColor(Color::WHITE), TextLayout::justify(Justify::Left), Node { margin: UiRect::vertical(px(16)), ..default() }));
            p.spawn((
                Text::new("↑/↓ alege misiunea   Enter – joacă   X – ieșire\nStele: * terminată   * nedetectat (stăpânul nu te-a fugărit)   * sub timpul țintă"),
                ui.text(18.0),
                TextColor(Color::srgb(0.7, 0.7, 0.72)),
                TextLayout::justify(Justify::Center),
            ));
        });
}

#[allow(clippy::too_many_arguments)]
fn keys(
    mut commands: Commands,
    keys: Res<ButtonInput<KeyCode>>,
    mut menu: ResMut<MainMenu>,
    mut paused: ResMut<Paused>,
    mut time: ResMut<Time<Virtual>>,
    mut choice: ResMut<MenuChoice>,
    progress: Res<Progress>,
    mut game: ResMut<Game>,
    mut home: ResMut<NewHome>,
    mut carrying: ResMut<Carrying>,
    mut rig: ResMut<CameraRig>,
    items: Res<ItemAssets>,
    milo: Single<(&mut Milo, &mut Transform), (Without<Loot>, Without<Owner>)>,
    mut owner: Single<&mut Owner>,
    mut loot: Query<(Entity, &mut Loot, &mut Transform), (Without<Milo>, Without<Owner>)>,
    mut exit: MessageWriter<AppExit>,
) {
    let enter = keys.just_pressed(KeyCode::Enter) || keys.just_pressed(KeyCode::NumpadEnter);
    if !menu.0 {
        // From the pause menu, or after winning: Enter opens the main menu.
        if enter && (paused.0 || game.won) {
            menu.0 = true;
            paused.0 = true;
            time.pause();
        }
        return;
    }
    if keys.just_pressed(KeyCode::ArrowUp) {
        choice.0 = choice.0.saturating_sub(1);
    }
    if keys.just_pressed(KeyCode::ArrowDown) {
        choice.0 = (choice.0 + 1).min(progress.unlocked - 1);
    }
    if keys.just_pressed(KeyCode::KeyX) {
        exit.write(AppExit::Success);
    }
    if !enter {
        return;
    }
    let q = choice.0.min(progress.unlocked - 1);
    // Fresh start of mission q.
    let old_crumbs = std::mem::take(&mut game.crumbs);
    *game = Game { quest: q, lives: LIVES, crumbs: old_crumbs, ..default() };
    *home = NewHome::default();
    respawn_crumbs(&mut commands, &items, &mut game);
    carrying.0 = None;
    for (e, mut l, mut tf) in &mut loot {
        l.delivered = false;
        tf.translation = l.home;
        tf.rotation = Quat::IDENTITY;
        commands.entity(e).insert(Carryable { name: l.name, weight: l.weight });
    }
    let (mut m, mut tf) = milo.into_inner();
    *m = Milo { invulnerable: 1.0, ..default() };
    tf.translation = Vec3::new(GARDEN_START.x, 0.0, GARDEN_START.y);
    rig.snap();
    owner.awareness = 0.0;
    owner.enter_returning();
    game.show(format!("Misiunea {}: {}", q + 1, QUESTS[q].title), 3.0);
    menu.0 = false;
    paused.0 = false;
    time.unpause();
}

fn show(menu: Res<MainMenu>, choice: Res<MenuChoice>, progress: Res<Progress>, mut root: Single<&mut Visibility, With<MenuRoot>>, mut list: Single<(&mut Text, &mut TextColor), With<MenuList>>) {
    **root = if menu.0 { Visibility::Visible } else { Visibility::Hidden };
    if !menu.0 {
        return;
    }
    let mut s = String::new();
    for (i, q) in QUESTS.iter().enumerate() {
        let cursor = if i == choice.0 { ">" } else { "  " };
        if i < progress.unlocked {
            let stars = if progress.stars[i] > 0 { star_text(progress.stars[i]) } else { "nejucată".into() };
            s += &format!("{cursor} {}. {:<24} [{stars}]   timp țintă {:.0} s\n", i + 1, q.title, PAR[i]);
        } else {
            s += &format!("{cursor} {}. ???  (blocată: termină misiunea de dinainte)\n", i + 1);
        }
    }
    s += &format!("\nTotal stele: {}/{}", progress.total(), QUESTS.len() * 3);
    let (text, color) = &mut *list;
    if text.0 != s {
        text.0 = s;
    }
    color.0 = Color::WHITE;
}
