//! Scripted shots for checking the game without playing it: `LI_SHOT=out.png LI_SCENE=field cargo run`
//! sets up a scene, waits for the frame to settle, saves a screenshot and quits.
//! Scenes: `yard` (start), `field` (every crop stage), `drive` (tractor drives off),
//! `harvest` (holds W with the harvester down over a ripe field and logs the grain bin).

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
            .add_systems(Update, run_shot.before(crate::tractor::TractorSystems));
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
    mut missions: ResMut<crate::missions::Missions>,
    mut exit: MessageWriter<AppExit>,
) {
    shot.frame += 1;
    if shot.frame == 2 {
        match shot.scene.as_str() {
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
            m if m.starts_with("mission") => {
                // mission0 .. mission6: start that mission (M) and hold W.
                missions.next = m.trim_start_matches("mission").parse().unwrap_or(0);
                keys.press(KeyCode::KeyM);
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
    if shot.scene.starts_with("mission") && shot.frame > 2 {
        keys.release(KeyCode::KeyM);
        keys.press(KeyCode::KeyW);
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
    let shot_frame = if shot.scene == "harvest" { 400 } else { 120 };
    if shot.frame == shot_frame {
        commands
            .spawn(Screenshot::primary_window())
            .observe(save_to_disk(shot.path.clone()));
    }
    if shot.frame == shot_frame + 30 {
        exit.write(AppExit::Success);
    }
}
