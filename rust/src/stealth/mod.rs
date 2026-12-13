//! Stealth: noise Milo makes, how visible he is, and hiding (Q).

pub mod detection;
pub mod hiding;
pub mod noise;

use bevy::prelude::*;

use crate::player::PlayerSystems;
use crate::ui::Paused;

pub struct StealthPlugin;

impl Plugin for StealthPlugin {
    fn build(&self, app: &mut App) {
        app.add_message::<noise::NoiseEvent>()
            .add_systems(Startup, detection::spawn_indicator)
            .add_systems(Update, hiding::hide_keys.before(PlayerSystems).run_if(|p: Res<Paused>| !p.0))
            .add_systems(Update, noise::milo_noise.after(PlayerSystems).run_if(|p: Res<Paused>| !p.0))
            .add_systems(Update, detection::show_indicator);
    }
}
