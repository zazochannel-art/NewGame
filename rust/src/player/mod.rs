//! Milo the mouse: state, spawning and the plugin. Movement is in `movement.rs`, the model in `model.rs`,
//! the procedural animation in `animation.rs`.

mod animation;
mod clips;
mod model;
pub mod movement;

use bevy::prelude::*;

use crate::ui::Paused;
use crate::world::house::{GARDEN_START, HideKind};

/// Footprint radius and standing/crouched height, in metres (a mouse is about 12 cm long).
pub const RADIUS: f32 = 0.07;
pub const HEIGHT: f32 = 0.12;
pub const CROUCH_HEIGHT: f32 = 0.075;

#[derive(Component, Debug)]
pub struct Milo {
    /// Horizontal velocity (m/s) and vertical speed.
    pub vel: Vec3,
    pub vel_y: f32,
    pub grounded: bool,
    pub crouching: bool,
    pub sprinting: bool,
    /// Sprinting on the ground: the owner hears it from a few metres away.
    pub noisy: bool,
    /// 0..1 how much noise Milo makes right now (crouch 0, walk 0.2, run 0.4, sprint 1, hard landing 1).
    pub noise: f32,
    /// Facing (radians around Y; 0 = looking along -Z).
    pub yaw: f32,
    /// Seconds since leaving the ground (for coyote time) and since jump was pressed (jump buffer).
    pub air_time: f32,
    pub jump_buffer: f32,
    /// Jump still held after take-off (releasing early cuts the jump short).
    pub jump_held: bool,
    /// 0..1 squash after a landing, decays.
    pub landing: f32,
    /// Seconds left of the blink after being caught (cannot be caught again meanwhile).
    pub invulnerable: f32,
    /// Speed multiplier from carrying something heavy and from hunger (set by `survival`).
    pub speed_scale: f32,
    pub can_sprint: bool,
    /// Hiding in a hiding spot (Q): can't move, can't be seen.
    pub hidden: Option<HideKind>,
    /// Climbing this climbable (index into `Level::climbs`).
    pub climbing: Option<usize>,
    /// 0..1 grip strength for climbing: drains while hanging, refills on the ground. At 0 Milo slips off.
    pub grip: f32,
}

impl Default for Milo {
    fn default() -> Self {
        Self {
            vel: Vec3::ZERO,
            vel_y: 0.0,
            grounded: true,
            crouching: false,
            sprinting: false,
            noisy: false,
            noise: 0.0,
            yaw: 0.0,
            air_time: 0.0,
            jump_buffer: f32::INFINITY,
            jump_held: false,
            landing: 0.0,
            invulnerable: 0.0,
            speed_scale: 1.0,
            can_sprint: true,
            hidden: None,
            climbing: None,
            grip: 1.0,
        }
    }
}

impl Milo {
    pub fn height(&self) -> f32 {
        if self.crouching { CROUCH_HEIGHT } else { HEIGHT }
    }
    /// Horizontal speed.
    pub fn speed(&self) -> f32 {
        self.vel.length()
    }
}

/// Player movement runs in this set; the camera reads input before it, AI and missions after it.
#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct PlayerSystems;

pub struct PlayerPlugin;

impl Plugin for PlayerPlugin {
    fn build(&self, app: &mut App) {
        app.add_plugins(clips::plugin);
        app.add_systems(Startup, spawn).add_systems(
            Update,
            (movement::control, animation::animate).chain().in_set(PlayerSystems).run_if(|p: Res<Paused>| !p.0),
        );
    }
}

fn spawn(mut commands: Commands, mut meshes: ResMut<Assets<Mesh>>, mut materials: ResMut<Assets<StandardMaterial>>) {
    let milo = commands
        .spawn((Milo::default(), Transform::from_xyz(GARDEN_START.x, 0.0, GARDEN_START.y), Visibility::Visible))
        .id();
    model::build(&mut commands, milo, &mut meshes, &mut materials);
}
