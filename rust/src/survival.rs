//! Hunger: Milo's satiety (0-100) runs down slowly; food from the inventory fills it. Hungry Milo can't
//! sprint and, starving, moves slower. Carrying something heavy in the mouth also slows him down.
//! (Both speed effects are worked out here into `Milo::speed_scale` / `Milo::can_sprint`.)

use bevy::prelude::*;

use crate::interaction::{Carryable, Carrying};
use crate::player::{Milo, PlayerSystems};
use crate::ui::{Paused, Toast, UiFont};

/// Satiety lost per second (full to empty in about six minutes).
pub const HUNGER_RATE: f32 = 100.0 / 360.0;
/// Below this Milo is hungry: no sprint.
pub const HUNGRY: f32 = 25.0;

#[derive(Resource, Debug)]
pub struct Satiety {
    pub value: f32,
    warned: bool,
}

impl Default for Satiety {
    fn default() -> Self {
        Self { value: 80.0, warned: false }
    }
}

impl Satiety {
    pub fn eat(&mut self, nutrition: f32) {
        self.value = (self.value + nutrition).min(100.0);
    }
    pub fn tick(&mut self, dt: f32) {
        self.value = (self.value - HUNGER_RATE * dt).max(0.0);
    }
    pub fn hungry(&self) -> bool {
        self.value < HUNGRY
    }
    /// Movement speed factor from hunger alone.
    pub fn speed_factor(&self) -> f32 {
        if self.value <= 0.0 { 0.75 } else { 1.0 }
    }
}

#[derive(Component)]
struct SatietyBar;
#[derive(Component)]
struct SatietyLabel;

pub struct SurvivalPlugin;

impl Plugin for SurvivalPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Satiety>()
            .add_systems(Startup, spawn_bar)
            .add_systems(Update, (hunger.before(PlayerSystems).run_if(|p: Res<Paused>| !p.0), show_bar));
    }
}

fn hunger(
    time: Res<Time>,
    mut satiety: ResMut<Satiety>,
    mut toast: ResMut<Toast>,
    carrying: Res<Carrying>,
    loads: Query<&Carryable>,
    mut milo: Single<&mut Milo>,
) {
    satiety.tick(time.delta_secs());
    if satiety.hungry() && !satiety.warned {
        satiety.warned = true;
        toast.show("Lui Milo i-e foame! Mănâncă ceva din inventar (Tab, apoi F).");
    } else if !satiety.hungry() {
        satiety.warned = false;
    }
    let load = carrying.0.and_then(|e| loads.get(e).ok()).map_or(0.0, |c| c.weight);
    milo.speed_scale = satiety.speed_factor() * (1.0 - load);
    milo.can_sprint = !satiety.hungry() && load < 0.3;
}

fn spawn_bar(mut commands: Commands, font: Res<UiFont>) {
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            top: px(12),
            right: px(12),
            width: px(220),
            flex_direction: FlexDirection::Column,
            row_gap: px(4),
            padding: UiRect::all(px(8)),
            ..default()
        })
        .insert(BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.5)))
        .with_children(|p| {
            p.spawn((SatietyLabel, Text::new("Sățietate"), font.text(15.0), TextColor(Color::WHITE)));
            p.spawn((Node { width: percent(100), height: px(10), ..default() }, BackgroundColor(Color::srgba(1.0, 1.0, 1.0, 0.15))))
                .with_child((SatietyBar, Node { width: percent(80), height: percent(100), ..default() }, BackgroundColor(Color::srgb(0.95, 0.7, 0.25))));
        });
}

fn show_bar(satiety: Res<Satiety>, mut bar: Single<(&mut Node, &mut BackgroundColor), With<SatietyBar>>, mut label: Single<&mut Text, With<SatietyLabel>>) {
    let (node, bg) = &mut *bar;
    node.width = percent(satiety.value);
    bg.0 = if satiety.hungry() { Color::srgb(0.9, 0.25, 0.2) } else { Color::srgb(0.95, 0.7, 0.25) };
    label.0 = format!("Sățietate {:.0}%{}", satiety.value, if satiety.hungry() { " – îi e foame!" } else { "" });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hunger_runs_down_and_food_fills_up() {
        let mut s = Satiety::default();
        s.tick(60.0);
        assert!((s.value - (80.0 - HUNGER_RATE * 60.0)).abs() < 1e-3);
        s.eat(500.0);
        assert_eq!(s.value, 100.0);
        s.tick(10_000.0);
        assert_eq!(s.value, 0.0);
        assert!(s.hungry() && s.speed_factor() < 1.0);
    }
}
