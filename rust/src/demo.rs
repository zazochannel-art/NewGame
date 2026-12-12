//! Scripted shots for checking the game without playing it: `LI_SHOT=out.png LI_SCENE=garden cargo run`
//! sets up a scene, waits for the frame to settle, saves a screenshot and quits.
//! Scenes: `garden` (start, facing the hole), `kitchen` (on the table by the cheese, owner chasing),
//! `kitchen_wide` (the whole kitchen), `milo` (close-up of Milo), `living` (wide view of the living room),
//! `run` (holds W from the garden: walks through the hole). `LI_QUALITY` picks the graphics preset.

use bevy::prelude::*;
use bevy::render::view::screenshot::{Screenshot, save_to_disk};

use crate::ai::{Mood, Owner};
use crate::camera::CameraRig;
use crate::player::{Milo, PlayerSystems};

pub struct DemoPlugin;

#[derive(Resource)]
struct Shot {
    path: String,
    scene: String,
    frame: u32,
}

impl Plugin for DemoPlugin {
    fn build(&self, app: &mut App) {
        if let Ok(path) = std::env::var("LI_SHOT") {
            let scene = std::env::var("LI_SCENE").unwrap_or_else(|_| "garden".into());
            app.insert_resource(Shot {
                path,
                scene,
                frame: 0,
            })
            .add_systems(Update, run_shot.before(PlayerSystems));
        }
    }
}

fn run_shot(
    mut commands: Commands,
    mut shot: ResMut<Shot>,
    mut cam: ResMut<CameraRig>,
    mut keys: ResMut<ButtonInput<KeyCode>>,
    mut mouse: Single<&mut Transform, (With<Milo>, Without<Owner>)>,
    mut owner: Single<(&mut Owner, &mut Transform), Without<Milo>>,
    mut exit: MessageWriter<AppExit>,
) {
    shot.frame += 1;
    if shot.frame == 2 {
        match shot.scene.as_str() {
            "kitchen" => {
                mouse.translation = Vec3::new(-3.8, 0.78, -2.9);
                let (o, tf) = &mut *owner;
                tf.translation = Vec3::new(-6.5, 0.0, -1.0);
                o.mood = Mood::Chase;
                o.alert = 1.0;
                o.last_seen = Vec2::new(-3.8, -2.9);
                *cam = CameraRig::new(0.9, 0.35, 2.2);
            }
            "kitchen_wide" => {
                mouse.translation = Vec3::new(-2.0, 0.0, -2.0);
                *cam = CameraRig::new(0.85, 0.5, 1.6);
            }
            "milo" => {
                mouse.translation = Vec3::new(-2.6, 0.0, -1.5);
                *cam = CameraRig::new(2.5, 0.25, 0.32);
            }
            "living" => {
                mouse.translation = Vec3::new(3.0, 0.0, 4.6);
                *cam = CameraRig::new(0.2, 0.75, 7.0);
            }
            "run" => {
                *cam = CameraRig::new(0.0, 0.4, 1.6);
            }
            _ => {
                *cam = CameraRig::new(0.25, 0.3, 2.0);
            }
        }
    }
    if shot.scene == "run" && shot.frame > 2 {
        keys.press(KeyCode::KeyW);
        if shot.frame.is_multiple_of(30) {
            println!("frame {} mouse at {:.2}", shot.frame, mouse.translation);
        }
    }
    let at = match shot.scene.as_str() {
        "run" => 240,
        "kitchen" => 25,
        _ => 90,
    };
    if shot.frame == at {
        commands
            .spawn(Screenshot::primary_window())
            .observe(save_to_disk(shot.path.clone()));
    }
    if shot.frame == at + 30 {
        exit.write(AppExit::Success);
    }
}
