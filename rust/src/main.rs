//! Șoricelul: a little mouse sneaks into a house on missions while the owner tries to catch it.
//! (The executable keeps the old `lost_island` name so the desktop shortcut keeps working.)

// Bevy systems take many parameters and long query types by design.
#![allow(clippy::too_many_arguments, clippy::type_complexity)]

mod demo;
mod game;
mod house;
mod owner;
mod player;

use bevy::light::CascadeShadowConfigBuilder;
use bevy::prelude::*;

fn main() {
    App::new()
        .add_plugins(DefaultPlugins.set(WindowPlugin {
            primary_window: Some(Window {
                title: "Șoricelul – misiuni în casa stăpânului".into(),
                resolution: (1600, 900).into(),
                ..default()
            }),
            ..default()
        }))
        .insert_resource(ClearColor(Color::srgb(0.55, 0.75, 0.95)))
        .insert_resource(house::Level::build())
        .add_plugins((
            player::MousePlugin,
            owner::OwnerPlugin,
            game::GamePlugin,
            demo::DemoPlugin,
        ))
        .add_systems(Startup, setup_world)
        .run();
}

fn setup_world(
    mut commands: Commands,
    level: Res<house::Level>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    level.spawn(&mut commands, &mut meshes, &mut materials);
    commands.spawn((
        DirectionalLight {
            illuminance: 9_000.0,
            shadow_maps_enabled: true,
            ..default()
        },
        Transform::from_xyz(6.0, 14.0, 9.0).looking_at(Vec3::ZERO, Vec3::Y),
        CascadeShadowConfigBuilder {
            first_cascade_far_bound: 4.0,
            maximum_distance: 40.0,
            ..default()
        }
        .build(),
    ));
    commands.insert_resource(GlobalAmbientLight {
        color: Color::srgb(1.0, 0.95, 0.88),
        brightness: 700.0,
        ..default()
    });
}
