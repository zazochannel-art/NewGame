//! The people in the house. For now one homeowner (`family.rs`): routine, perception (`perception.rs`),
//! getting around (`navigation.rs`) and the eight-state reaction to Milo.

mod body;
mod family;
pub mod navigation;
pub mod perception;

pub use family::{Owner, OwnerState};

use bevy::prelude::*;

use crate::interaction::InteractionSystems;
use crate::ui::Paused;

pub struct OwnerPlugin;

impl Plugin for OwnerPlugin {
    fn build(&self, app: &mut App) {
        family::plugin(app);
        app.configure_sets(Update, OwnerSystems.after(InteractionSystems).run_if(|p: Res<Paused>| !p.0));
    }
}

/// The owner's systems (after Milo and interaction, before missions).
#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct OwnerSystems;
