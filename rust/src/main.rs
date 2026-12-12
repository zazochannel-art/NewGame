//! LOST ISLAND, farm valley: the Rust + Bevy port of the UE5 game (see README.md for what is ported).

// Bevy systems take many parameters and long query types by design.
#![allow(clippy::too_many_arguments, clippy::type_complexity)]

mod demo;
mod farm;
mod hud;
mod missions;
mod noise;
mod player;
mod scenery;
mod tractor;
mod valley;

use bevy::prelude::*;
use bevy::window::PresentMode;

fn main() {
    App::new()
        .add_plugins(DefaultPlugins.set(WindowPlugin {
            primary_window: Some(Window {
                title: "LOST ISLAND – Valea fermei (Rust)".into(),
                resolution: (1600, 900).into(),
                present_mode: PresentMode::AutoVsync,
                ..default()
            }),
            ..default()
        }))
        // The terrain is needed by every Startup system, so it is built before the app starts.
        .insert_resource(valley::Terrain::generate())
        .add_plugins((
            scenery::SceneryPlugin,
            farm::FarmPlugin,
            tractor::TractorPlugin,
            player::PlayerPlugin,
            hud::HudPlugin,
            missions::MissionsPlugin,
            demo::DemoPlugin,
        ))
        .run();
}
