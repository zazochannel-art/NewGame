//! MOUSE: Life in the House. Milo, a small mouse, explores a big family house, sneaks past the people who
//! live there and completes missions. (The executable keeps the old `lost_island` name so the desktop
//! shortcut keeps working.)
//!
//! Modules: `world` (house, collision, materials, objects, lights), `player` (Milo: movement, model,
//! animation), `camera`, `ai` (the homeowner), `missions`, `settings` (graphics quality, controls), `ui`
//! (font, pause menu, prompts), `items`, `interaction` (E: pick up / carry), `inventory` (Tab),
//! `survival` (hunger), `demo` (scripted screenshots for testing).

// Bevy systems take many parameters and long query types by design.
#![allow(clippy::too_many_arguments, clippy::type_complexity)]

mod ai;
mod audio;
mod camera;
mod demo;
mod interaction;
mod inventory;
mod items;
mod missions;
mod player;
mod settings;
mod stealth;
mod survival;
mod ui;
mod world;

use bevy::prelude::*;

fn main() {
    let root = world::AssetRoot::find();
    App::new()
        .add_plugins(
            DefaultPlugins
                .set(WindowPlugin {
                    primary_window: Some(Window {
                        title: "MOUSE: Life in the House – Milo".into(),
                        resolution: (1600, 900).into(),
                        ..default()
                    }),
                    ..default()
                })
                .set(AssetPlugin { file_path: root.0.to_string_lossy().into_owned(), ..default() }),
        )
        .insert_resource(root)
        .insert_resource(ClearColor(Color::srgb(0.55, 0.75, 0.95)))
        .add_plugins((
            settings::SettingsPlugin,
            ui::UiPlugin,
            world::WorldPlugin,
            items::ItemsPlugin,
            interaction::InteractionPlugin,
            inventory::InventoryPlugin,
            survival::SurvivalPlugin,
            stealth::StealthPlugin,
            player::PlayerPlugin,
            camera::CameraPlugin,
            ai::OwnerPlugin,
            missions::GamePlugin,
            audio::SoundPlugin,
            demo::DemoPlugin,
        ))
        .run();
}
