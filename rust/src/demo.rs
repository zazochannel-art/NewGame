//! Scripted shots for checking the game without playing it: `LI_SHOT=out.png LI_SCENE=field cargo run`
//! sets up a scene, waits for the frame to settle, saves a screenshot and quits.
//! Scenes: `yard` (start), `field` (every crop stage), `drive` (tractor drives off),
//! `harvest` (holds W with the harvester down over a ripe field and logs the grain bin),
//! `gates` (arcade mission 1: drives east along the main road through the first gates, logs the score).

use bevy::prelude::*;
use bevy::render::view::screenshot::{Screenshot, save_to_disk};

use crate::farm::{CellState, Farm, Tool};
use crate::player::{CameraRig, Driving};
use crate::tractor::Tractor;
use crate::valley::Terrain;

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
            let scene = std::env::var("LI_SCENE").unwrap_or_else(|_| "yard".into());
            app.insert_resource(Shot {
                path,
                scene,
                frame: 0,
            })
            .add_systems(Update, run_shot);
        }
    }
}

fn run_shot(
    mut commands: Commands,
    mut shot: ResMut<Shot>,
    mut farm: ResMut<Farm>,
    mut driving: ResMut<Driving>,
    mut rig: ResMut<CameraRig>,
    terrain: Res<Terrain>,
    mut tractor: Single<(&mut Tractor, &mut Transform)>,
    mut keys: ResMut<ButtonInput<KeyCode>>,
    mut exit: MessageWriter<AppExit>,
    arcade: Res<crate::missions::Arcade>,
    mut gates_shot: Local<Option<u32>>,
) {
    shot.frame += 1;
    if shot.frame == 2 {
        match shot.scene.as_str() {
            "gates" => {
                // In the tractor on the main road, facing east toward the gates.
                let (t, tf) = &mut *tractor;
                t.yaw = -std::f32::consts::FRAC_PI_2;
                let p = Vec2::new(4.0, 0.0);
                tf.translation = Vec3::new(p.x, terrain.height_at(p), p.y);
                tf.rotation = Quat::from_rotation_y(t.yaw);
                driving.0 = true;
                *rig = CameraRig {
                    yaw: 1.9,
                    pitch: 0.3,
                    distance: 12.0,
                };
            }
            "field" => {
                // Field 1: rows in every stage, tractor with the harvester at its edge.
                let f = &mut farm.fields[0];
                let n = f.cells.len();
                for i in 0..n {
                    let row = i / f.cells_x;
                    let (state, progress) = match row {
                        0..=2 => (CellState::Ripe, 1.0),
                        3 => (CellState::Stubble, 0.0),
                        4 => (CellState::Growing, 0.7),
                        5 => (CellState::Sprout, 0.3),
                        6 => (CellState::Sown, 0.0),
                        7 => (CellState::Plowed, 0.0),
                        8 => (CellState::Withered, 3.0),
                        _ => (CellState::Grass, 0.0),
                    };
                    f.cells[i].state = state;
                    f.cells[i].progress = progress;
                }
                farm.dirty.extend((0..n).map(|i| (0, i)));
                let rect = farm.fields[0].rect;
                let (t, tf) = &mut *tractor;
                t.tool = Tool::Harvester;
                t.lowered = true;
                t.yaw = std::f32::consts::PI; // facing +Z, down the field
                let p = Vec2::new(rect.center().x, rect.min.y - 3.0);
                tf.translation = Vec3::new(p.x, terrain.height_at(p), p.y);
                tf.rotation = Quat::from_rotation_y(t.yaw);
                driving.0 = true;
                *rig = CameraRig {
                    yaw: 2.4,
                    pitch: 0.42,
                    distance: 14.0,
                };
            }
            "harvest" => {
                // Ripe field 1, harvester lowered at its south edge, W held down (see below).
                farm.ripen_all_cells(0);
                let rect = farm.fields[0].rect;
                let (t, tf) = &mut *tractor;
                t.tool = Tool::Harvester;
                t.lowered = true;
                t.yaw = 0.0; // facing -Z: the hitch (+Z) trails over the field
                let p = Vec2::new(rect.center().x, rect.max.y - 1.0);
                tf.translation = Vec3::new(p.x, terrain.height_at(p), p.y);
                tf.rotation = Quat::IDENTITY;
                driving.0 = true;
                *rig = CameraRig {
                    yaw: 0.6,
                    pitch: 0.5,
                    distance: 16.0,
                };
            }
            "drive" => {
                driving.0 = true;
                *rig = CameraRig {
                    yaw: 1.2,
                    pitch: 0.3,
                    distance: 11.0,
                };
                tractor.0.speed = 8.0;
            }
            _ => {
                *rig = CameraRig {
                    yaw: -2.2,
                    pitch: 0.32,
                    distance: 13.0,
                };
            }
        }
    }
    if shot.scene == "harvest" {
        keys.press(KeyCode::KeyW);
        if shot.frame.is_multiple_of(60) {
            let (t, tf) = &*tractor;
            println!(
                "frame {} pos {:.1},{:.1} speed {:.2} bin {} kg, field1 ripe {}",
                shot.frame,
                tf.translation.x,
                tf.translation.z,
                t.speed,
                t.bin_kg,
                farm.fields[0].count(CellState::Ripe)
            );
        }
    }
    let mut shot_frame = if shot.scene == "harvest" { 400 } else { 120 };
    if shot.scene == "gates" {
        // Drive once the mission clock runs; the shot is taken 6.5 s into it.
        if arcade.running_for > 6.5 && gates_shot.is_none() {
            *gates_shot = Some(shot.frame);
        }
        shot_frame = gates_shot.unwrap_or(u32::MAX - 100);
        if arcade.phase == crate::missions::Phase::Running {
            keys.press(KeyCode::KeyW);
            if shot.frame.is_multiple_of(30) {
                let (t, tf) = &*tractor;
                println!(
                    "frame {} x {:.1} speed {:.1} gates {} / {} score {} combo x{} time left {:.1}",
                    shot.frame,
                    tf.translation.x,
                    t.speed,
                    arcade.progress,
                    arcade.goal,
                    arcade.score,
                    arcade.combo.multiplier(),
                    arcade.time_left
                );
            }
        }
        if shot.frame > 3000 {
            exit.write(AppExit::Success);
        }
    }
    if shot.frame == shot_frame {
        commands
            .spawn(Screenshot::primary_window())
            .observe(save_to_disk(shot.path.clone()));
    }
    if shot.frame == shot_frame + 30 {
        exit.write(AppExit::Success);
    }
}
