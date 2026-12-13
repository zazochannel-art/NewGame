//! Interaction: the nearest thing in reach (preferring what Milo faces) gets a prompt; E acts on it.
//! Small things (`Pickup`) go into the inventory; big things (`Carryable`: cheese, cookie, key) are held in
//! the mouth and slow Milo down until he drops them with E. The focused thing gently pulses.

use bevy::prelude::*;

use crate::inventory::Inventory;
use crate::items::ItemKind;
use crate::player::{Milo, PlayerSystems};
use crate::stealth::noise::NoiseEvent;
use crate::ui::{Paused, Prompt, Toast};
use crate::world::house::Level;

/// Something small that goes into the inventory.
#[derive(Component, Clone, Copy, Debug)]
pub struct Pickup {
    pub item: ItemKind,
    pub count: u32,
}

/// Something big Milo carries in his mouth. `weight` 0..1 is how much it slows him.
#[derive(Component, Clone, Copy, Debug)]
pub struct Carryable {
    pub name: &'static str,
    pub weight: f32,
}

/// What Milo holds in his mouth.
#[derive(Resource, Default)]
pub struct Carrying(pub Option<Entity>);

/// The thing the prompt is about.
#[derive(Resource, Default)]
pub struct Focus(pub Option<Entity>);

/// Sent when a pickup went into the inventory (missions count quest crumbs with it).
#[derive(Message)]
pub struct PickedUp {
    pub entity: Entity,
    pub item: ItemKind,
}

/// Interaction runs after movement, before missions.
#[derive(SystemSet, Debug, Clone, PartialEq, Eq, Hash)]
pub struct InteractionSystems;

/// Reach: horizontal distance from Milo's centre, and how far below/above his feet.
pub const REACH: f32 = 0.22;
const BELOW: f32 = 0.06;
const ABOVE: f32 = 0.16;

pub struct InteractionPlugin;

impl Plugin for InteractionPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Carrying>()
            .init_resource::<Focus>()
            .add_message::<PickedUp>()
            .add_systems(
                Update,
                (focus, interact, carry, pulse)
                    .chain()
                    .in_set(InteractionSystems)
                    .after(PlayerSystems)
                    .run_if(|p: Res<Paused>| !p.0),
            );
    }
}

/// The best target: in reach, closest, with a bonus for being in front of Milo.
pub fn pick_focus(me: Vec3, yaw: f32, candidates: impl Iterator<Item = (Entity, Vec3)>) -> Option<Entity> {
    let forward = Vec2::new(-yaw.sin(), -yaw.cos());
    candidates
        .filter_map(|(e, p)| {
            let d = p.xz() - me.xz();
            let dist = d.length();
            let dy = p.y - me.y;
            (dist <= REACH && (-BELOW..=ABOVE).contains(&dy)).then(|| {
                let facing = if dist > 1e-4 { forward.dot(d / dist) } else { 1.0 };
                (e, dist - facing * 0.06)
            })
        })
        .min_by(|a, b| a.1.total_cmp(&b.1))
        .map(|(e, _)| e)
}

fn focus(
    carrying: Res<Carrying>,
    mut focus: ResMut<Focus>,
    mut prompt: ResMut<Prompt>,
    milo: Single<(&Milo, &Transform)>,
    pickups: Query<(Entity, &GlobalTransform, &Pickup)>,
    carryables: Query<(Entity, &GlobalTransform, &Carryable)>,
    level: Res<Level>,
) {
    let (m, tf) = *milo;
    if let Some(i) = m.climbing {
        focus.0 = None;
        let warn = if m.grip < 0.3 { "  OBOSEȘTI!" } else { "" };
        prompt.0 = Some(format!(
            "Te cațeri pe {}: W sus · S jos · Spațiu sari · C dai drumul   Prindere {:.0}%{warn}",
            level.climbs[i].name,
            m.grip * 100.0
        ));
        return;
    }
    if let Some(e) = carrying.0 {
        focus.0 = None;
        let name = carryables.get(e).map_or("", |(_, _, c)| c.name);
        prompt.0 = Some(format!("E – lasă jos {name}"));
        return;
    }
    let all = pickups.iter().map(|(e, g, _)| (e, g.translation())).chain(carryables.iter().map(|(e, g, _)| (e, g.translation())));
    focus.0 = pick_focus(tf.translation, m.yaw, all);
    prompt.0 = focus.0.and_then(|e| {
        if let Ok((_, _, p)) = pickups.get(e) {
            let n = if p.count > 1 { format!(" x{}", p.count) } else { String::new() };
            Some(format!("E – ia {}{n} ({})", p.item.name(), p.item.category().name()))
        } else {
            carryables.get(e).ok().map(|(_, _, c)| format!("E – cară {} (te încetinește)", c.name))
        }
    });
}

fn interact(
    mut commands: Commands,
    keys: Res<ButtonInput<KeyCode>>,
    level: Res<Level>,
    mut carrying: ResMut<Carrying>,
    focus: Res<Focus>,
    mut inventory: ResMut<Inventory>,
    mut toast: ResMut<Toast>,
    mut picked: MessageWriter<PickedUp>,
    mut noise: MessageWriter<NoiseEvent>,
    milo: Single<&Transform, With<Milo>>,
    pickups: Query<&Pickup>,
    mut carried_tf: Query<&mut Transform, (With<Carryable>, Without<Milo>)>,
) {
    if !keys.just_pressed(KeyCode::KeyE) {
        return;
    }
    let me = milo.translation;
    if let Some(e) = carrying.0.take() {
        // Put it down in front of Milo, on whatever surface is there.
        if let Ok(mut tf) = carried_tf.get_mut(e) {
            let p = me + milo.rotation * Vec3::new(0.0, 0.0, -0.12);
            let y = level.ground_under(p.xz(), 0.02, me.y + 0.02, 0.001);
            tf.translation = Vec3::new(p.x, y, p.z);
            // A dropped thing falling off a table makes a bang.
            noise.write(NoiseEvent { pos: tf.translation, radius: 1.0 + (me.y - y).max(0.0) * 4.0, impulse: true });
            tf.rotation = Quat::from_rotation_y(milo.rotation.to_euler(EulerRot::YXZ).0);
        }
        return;
    }
    let Some(e) = focus.0 else { return };
    if let Ok(p) = pickups.get(e) {
        let left = inventory.add(p.item, p.count);
        if left == p.count {
            toast.show("Inventarul e plin!");
            return;
        }
        if left > 0 {
            commands.entity(e).insert(Pickup { count: left, ..*p });
        } else {
            commands.entity(e).despawn();
        }
        toast.show(format!("+{} {}", p.count - left, p.item.name()));
        picked.write(PickedUp { entity: e, item: p.item });
    } else if carried_tf.contains(e) {
        carrying.0 = Some(e);
    }
}

fn carry(time: Res<Time>, carrying: Res<Carrying>, milo: Single<&Transform, With<Milo>>, mut items: Query<&mut Transform, (With<Carryable>, Without<Milo>)>) {
    if let Some(e) = carrying.0
        && let Ok(mut tf) = items.get_mut(e)
    {
        // Held in the mouth, just in front of the snout.
        let bob = (time.elapsed_secs() * 10.0).sin() * 0.004;
        tf.translation = milo.translation + milo.rotation * Vec3::new(0.0, 0.035 + bob, -0.15);
        tf.rotation = milo.rotation;
    }
}

/// The focused thing breathes in size so the player sees what the prompt means.
fn pulse(time: Res<Time>, focus: Res<Focus>, mut items: Query<(Entity, &mut Transform), Or<(With<Pickup>, With<Carryable>)>>) {
    let s = 1.0 + (time.elapsed_secs() * 6.0).sin().abs() * 0.25;
    for (e, mut tf) in &mut items {
        tf.scale = Vec3::splat(if focus.0 == Some(e) { s } else { 1.0 });
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn focus_prefers_close_things_in_front_and_in_reach() {
        let me = Vec3::new(0.0, 0.0, 0.0);
        let mut world = World::new();
        let [a, b, c, d] = [(); 4].map(|_| world.spawn_empty().id());
        // Facing -Z (yaw 0): `a` ahead and `b` behind at the same distance: pick `a`.
        let items = [(a, Vec3::new(0.0, 0.0, -0.15)), (b, Vec3::new(0.0, 0.0, 0.15))];
        assert_eq!(pick_focus(me, 0.0, items.into_iter()), Some(a));
        // Out of reach, or on a table above: nothing.
        let items = [(c, Vec3::new(0.5, 0.0, 0.0)), (d, Vec3::new(0.05, 0.78, 0.0))];
        assert_eq!(pick_focus(me, 0.0, items.into_iter()), None);
        // A much closer thing behind wins over a far one in front.
        let items = [(a, Vec3::new(0.0, 0.0, -0.2)), (b, Vec3::new(0.0, 0.0, 0.03))];
        assert_eq!(pick_focus(me, 0.0, items.into_iter()), Some(b));
    }
}
