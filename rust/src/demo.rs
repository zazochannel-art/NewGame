//! Scripted shots for checking the game without playing it: `LI_SHOT=out.png LI_SCENE=garden cargo run`
//! sets up a scene, waits for the frame to settle, saves a screenshot and quits.
//! Scenes: `garden` (start, facing the hole), `kitchen` (on the table by the cheese, owner chasing),
//! `kitchen_wide` (the whole kitchen), `milo` (close-up of Milo), `living` (wide view of the living room),
//! `run` (holds W from the garden: walks through the hole), `home` (mission "A New Home" under way, objectives
//! on screen), `owner` (low view of the homeowner), `climb` (climbing the tablecloth), `menu` (main menu), `home_done` (Milo carries the cheese into the nest and the mission ends: result banner). `LI_QUALITY` picks the graphics preset.

use bevy::prelude::*;
use bevy::render::view::screenshot::{Screenshot, save_to_disk};

use crate::ai::Owner;
use crate::camera::CameraRig;
use crate::interaction::Carrying;
use crate::missions::{Loot, NewHome, new_home::Step};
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
            .add_systems(Update, run_shot.before(PlayerSystems).before(crate::stealth::hiding::hide_keys));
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
    mut home: ResMut<NewHome>,
    mut carrying: ResMut<Carrying>,
    loot: Query<(Entity, &Loot)>,
) {
    shot.frame += 1;
    if shot.frame == 2 {
        match shot.scene.as_str() {
            "kitchen" => {
                mouse.translation = Vec3::new(-3.8, 0.78, -2.9);
                let (o, tf) = &mut *owner;
                tf.translation = Vec3::new(-6.5, 0.0, -1.0);
                o.alarm(Vec2::new(-3.8, -2.9));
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
            "hide" => {
                // Under the kitchen table; Q hides; the owner nearby heard something.
                // Hidden under the kitchen table; the owner, nearby, heard something.
                mouse.translation = Vec3::new(-4.0, 0.0, -3.0);
                let (o, tf) = &mut *owner;
                tf.translation = Vec3::new(-6.6, 0.0, -1.2);
                o.yaw = 2.5; // facing away
                *cam = CameraRig::new(1.2, 0.3, 1.2);
            }
            "items" => {
                // Next to a crumb under the kitchen table: E picks it up, Tab opens the inventory.
                mouse.translation = Vec3::new(-4.1, 0.0, -3.12);
                *cam = CameraRig::new(0.5, 0.3, 0.6);
            }
            "carry" => {
                // On the kitchen table by the cheese: E takes it in the mouth, then walk.
                mouse.translation = Vec3::new(-4.2, 0.78, -2.98);
                *cam = CameraRig::new(2.6, 0.35, 0.7);
            }
            "home" => {
                // In the kitchen, by the open cabinet: one place explored, one food found.
                mouse.translation = Vec3::new(-5.6, 0.0, -4.6);
                home.step = Step::Explore;
                home.explored[0] = true;
                home.food = 1;
                home.time = 74.0;
                let (o, tf) = &mut *owner;
                tf.translation = Vec3::new(-5.8, 0.0, 3.0); // reading in the bedroom, out of sight
                o.yaw = 0.0;
                *cam = CameraRig::new(0.7, 0.4, 1.4);
            }
            "home_done" => {
                // Everything done but the last step: Milo walks into the nest with the cheese in his mouth.
                mouse.translation = Vec3::new(3.0, 0.0, 4.9);
                *home = NewHome { step: Step::ReturnHome, explored: [true; 3], food: 4, chases: 1, time: 141.0 };
                carrying.0 = loot.iter().find(|(_, l)| l.kind == crate::missions::Kind::Cheese).map(|(e, _)| e);
                *cam = CameraRig::new(3.3, 0.45, 1.3);
            }
            "owner" => {
                // Low view of the owner from the kitchen floor; he is walking toward the fridge.
                mouse.translation = Vec3::new(-0.7, 0.0, -1.6);
                owner.1.translation = Vec3::new(-1.7, 0.0, -3.4);
                *cam = CameraRig::new(0.5, 0.12, 1.0);
            }
            "climb" => {
                // In front of the tablecloth; W climbs it.
                mouse.translation = Vec3::new(-3.6, 0.0, -2.25);
                *cam = CameraRig::new(0.45, 0.15, 0.6);
            }
            "menu" | "menu_play" => {
                commands.insert_resource(crate::ui::MainMenu(true));
                commands.insert_resource(crate::ui::Paused(true));
                *cam = CameraRig::new(0.25, 0.3, 2.0);
            }
            // Furniture views (for checking models): the sofa wall, the TV wall, the bedroom.
            "sofa" => {
                mouse.translation = Vec3::new(4.6, 0.0, -1.2);
                *cam = CameraRig::new(0.0, 0.35, 2.2);
            }
            "tv" => {
                mouse.translation = Vec3::new(4.8, 0.0, 0.6);
                *cam = CameraRig::new(-1.57, 0.35, 2.2);
            }
            "bedroom" => {
                mouse.translation = Vec3::new(-3.2, 0.0, 2.2);
                *cam = CameraRig::new(1.75, 0.4, 2.2);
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
    let tap = |keys: &mut ButtonInput<KeyCode>, k: KeyCode, at: u32, frame: u32| {
        if frame == at {
            keys.press(k);
        } else if frame == at + 1 {
            keys.release(k);
        }
    };
    match shot.scene.as_str() {
        "hide" => {
            tap(&mut keys, KeyCode::KeyQ, 3, shot.frame);
            if shot.frame == 6 {
                owner.0.alert_to(Vec2::new(-3.6, -2.6));
            }
        }
        "items" => {
            tap(&mut keys, KeyCode::KeyE, 10, shot.frame);
            tap(&mut keys, KeyCode::Tab, 14, shot.frame);
        }
        "carry" => {
            tap(&mut keys, KeyCode::KeyE, 10, shot.frame);
            if (20..40).contains(&shot.frame) {
                keys.press(KeyCode::KeyD);
            } else if shot.frame == 40 {
                keys.release(KeyCode::KeyD);
            }
        }
        "menu_play" => tap(&mut keys, KeyCode::Enter, 30, shot.frame),
        "climb" => {
            if shot.frame >= 3 {
                keys.press(KeyCode::KeyW);
            }
        }
        "home_done" => {
            if (4..40).contains(&shot.frame) {
                keys.press(KeyCode::KeyW);
            } else if shot.frame == 40 {
                keys.release(KeyCode::KeyW);
            }
        }
        _ => {}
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
        "home_done" => 22,
        "climb" => 24,
        "items" | "carry" | "hide" => 70,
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
