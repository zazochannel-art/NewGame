//! Milo's inventory: 8 slots, each a stack of one kind of item. Tab opens the panel; while it is open,
//! 1-8 pick a slot, F eats the selected food, X drops one in front of Milo.

use bevy::prelude::*;

use crate::items::{Category, ItemAssets, ItemKind, spawn_pickup};
use crate::player::{Milo, PlayerSystems};
use crate::survival::Satiety;
use crate::ui::{Paused, Toast, UiFont};
use crate::world::house::Level;

pub const SLOTS: usize = 8;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Stack {
    pub item: ItemKind,
    pub count: u32,
}

#[derive(Resource, Default, Debug)]
pub struct Inventory {
    pub slots: [Option<Stack>; SLOTS],
    pub selected: usize,
    pub open: bool,
}

impl Inventory {
    /// Add items, filling existing stacks first, then empty slots. Returns how many did not fit.
    pub fn add(&mut self, item: ItemKind, mut count: u32) -> u32 {
        for s in self.slots.iter_mut().flatten() {
            if s.item == item && s.count < item.stack() {
                let n = count.min(item.stack() - s.count);
                s.count += n;
                count -= n;
            }
        }
        for slot in self.slots.iter_mut() {
            if count == 0 {
                break;
            }
            if slot.is_none() {
                let n = count.min(item.stack());
                *slot = Some(Stack { item, count: n });
                count -= n;
            }
        }
        count
    }

    /// Take one item out of a slot.
    pub fn take_one(&mut self, slot: usize) -> Option<ItemKind> {
        let s = self.slots.get_mut(slot)?;
        let stack = s.as_mut()?;
        let item = stack.item;
        stack.count -= 1;
        if stack.count == 0 {
            *s = None;
        }
        Some(item)
    }

    #[cfg(test)]
    pub fn count(&self, item: ItemKind) -> u32 {
        self.slots.iter().flatten().filter(|s| s.item == item).map(|s| s.count).sum()
    }

    pub fn total_of(&self, category: Category) -> u32 {
        self.slots.iter().flatten().filter(|s| s.item.category() == category).map(|s| s.count).sum()
    }
}

#[derive(Component)]
struct InventoryPanel;
#[derive(Component)]
struct SlotNode(usize);
#[derive(Component)]
struct SlotText(usize);
#[derive(Component)]
struct DetailText;

pub struct InventoryPlugin;

impl Plugin for InventoryPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Inventory>()
            .add_systems(Startup, spawn_panel)
            .add_systems(Update, (keys.after(PlayerSystems).run_if(|p: Res<Paused>| !p.0), show).chain());
    }
}

fn spawn_panel(mut commands: Commands, font: Res<UiFont>) {
    commands
        .spawn((
            InventoryPanel,
            Node {
                position_type: PositionType::Absolute,
                bottom: px(200),
                width: percent(100),
                flex_direction: FlexDirection::Column,
                align_items: AlignItems::Center,
                row_gap: px(8),
                ..default()
            },
            Visibility::Hidden,
        ))
        .with_children(|p| {
            p.spawn(Node { column_gap: px(8), ..default() }).with_children(|row| {
                for i in 0..SLOTS {
                    row.spawn((
                        SlotNode(i),
                        Node {
                            width: px(96),
                            height: px(78),
                            padding: UiRect::all(px(6)),
                            border: UiRect::all(px(2)),
                            flex_direction: FlexDirection::Column,
                            ..default()
                        },
                        BackgroundColor(Color::srgba(0.05, 0.05, 0.08, 0.8)),
                        BorderColor::all(Color::srgba(1.0, 1.0, 1.0, 0.2)),
                    ))
                    .with_child((SlotText(i), Text::new(""), font.text(14.0), TextColor(Color::WHITE)));
                }
            });
            p.spawn((
                DetailText,
                Text::new(""),
                font.text(16.0),
                TextColor(Color::srgb(0.95, 0.95, 0.85)),
                TextLayout::justify(Justify::Center),
                Node { padding: UiRect::all(px(6)), ..default() },
                BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.55)),
            ));
        });
}

fn keys(
    mut commands: Commands,
    keys: Res<ButtonInput<KeyCode>>,
    mut inv: ResMut<Inventory>,
    mut satiety: ResMut<Satiety>,
    mut toast: ResMut<Toast>,
    assets: Res<ItemAssets>,
    level: Res<Level>,
    milo: Single<&Transform, With<Milo>>,
) {
    if keys.just_pressed(KeyCode::Tab) {
        inv.open = !inv.open;
    }
    if !inv.open {
        return;
    }
    let digits = [
        KeyCode::Digit1,
        KeyCode::Digit2,
        KeyCode::Digit3,
        KeyCode::Digit4,
        KeyCode::Digit5,
        KeyCode::Digit6,
        KeyCode::Digit7,
        KeyCode::Digit8,
    ];
    for (i, k) in digits.iter().enumerate() {
        if keys.just_pressed(*k) {
            inv.selected = i;
        }
    }
    let slot = inv.selected;
    if keys.just_pressed(KeyCode::KeyF) {
        match inv.slots[slot] {
            Some(s) if s.item.nutrition() > 0.0 => {
                if satiety.value >= 99.5 {
                    toast.show("Milo e sătul.");
                } else if let Some(item) = inv.take_one(slot) {
                    satiety.eat(item.nutrition());
                    toast.show(format!("Ai mâncat: {} (+{:.0})", item.name(), item.nutrition()));
                }
            }
            Some(s) => toast.show(format!("{} nu se mănâncă.", s.item.name())),
            None => {}
        }
    }
    if keys.just_pressed(KeyCode::KeyX)
        && let Some(item) = inv.take_one(slot)
    {
        let p = milo.translation + milo.rotation * Vec3::new(0.0, 0.0, -0.1);
        let y = level.ground_under(p.xz(), 0.01, milo.translation.y + 0.01, 0.001);
        spawn_pickup(&mut commands, &assets, item, 1, Vec3::new(p.x, y, p.z));
        toast.show(format!("Ai lăsat jos: {}", item.name()));
    }
}

fn show(
    inv: Res<Inventory>,
    mut panel: Single<&mut Visibility, With<InventoryPanel>>,
    mut slots: Query<(&SlotNode, &mut BorderColor, &mut BackgroundColor)>,
    mut texts: Query<(&SlotText, &mut Text, &mut TextColor), Without<DetailText>>,
    mut detail: Single<&mut Text, With<DetailText>>,
) {
    **panel = if inv.open { Visibility::Visible } else { Visibility::Hidden };
    if !inv.open || !inv.is_changed() {
        return;
    }
    for (slot, mut border, mut bg) in &mut slots {
        let sel = slot.0 == inv.selected;
        *border = BorderColor::all(if sel { Color::srgb(1.0, 0.9, 0.5) } else { Color::srgba(1.0, 1.0, 1.0, 0.2) });
        bg.0 = if sel { Color::srgba(0.2, 0.18, 0.1, 0.9) } else { Color::srgba(0.05, 0.05, 0.08, 0.8) };
    }
    for (slot, mut text, mut color) in &mut texts {
        match inv.slots[slot.0] {
            Some(s) => {
                text.0 = format!("{}\n{}\nx{}", slot.0 + 1, s.item.name(), s.count);
                color.0 = s.item.category().color();
            }
            None => {
                text.0 = format!("{}\n—", slot.0 + 1);
                color.0 = Color::srgba(1.0, 1.0, 1.0, 0.4);
            }
        }
    }
    detail.0 = match inv.slots[inv.selected] {
        Some(s) if s.item.nutrition() > 0.0 => {
            format!("{} ({}) · sățiu +{:.0}    F – mănâncă   X – lasă jos   1-8 – alege   Tab – închide", s.item.name(), s.item.category().name(), s.item.nutrition())
        }
        Some(s) => format!("{} ({}) · pentru construit mai târziu    X – lasă jos   1-8 – alege   Tab – închide", s.item.name(), s.item.category().name()),
        None => format!(
            "Slot gol    Mâncare: {}  Lemn: {}  Textile: {}  Obiecte: {}    Tab – închide",
            inv.total_of(Category::Food),
            inv.total_of(Category::Wood),
            inv.total_of(Category::Fabric),
            inv.total_of(Category::Household)
        ),
    };
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stacks_fill_then_overflow() {
        let mut inv = Inventory::default();
        assert_eq!(inv.add(ItemKind::Crumb, 25), 0);
        assert_eq!(inv.slots[0], Some(Stack { item: ItemKind::Crumb, count: 20 }));
        assert_eq!(inv.slots[1], Some(Stack { item: ItemKind::Crumb, count: 5 }));
        assert_eq!(inv.add(ItemKind::Crumb, 3), 0);
        assert_eq!(inv.slots[1].map(|s| s.count), Some(8), "tops up the existing stack");
        assert_eq!(inv.count(ItemKind::Crumb), 28);
        // Fill the rest with buttons; then nothing more fits.
        assert_eq!(inv.add(ItemKind::Button, 60), 0);
        assert_eq!(inv.add(ItemKind::Seed, 4), 4);
        assert_eq!(inv.total_of(Category::Household), 60);
    }

    #[test]
    fn taking_empties_slots() {
        let mut inv = Inventory::default();
        inv.add(ItemKind::Raisin, 2);
        assert_eq!(inv.take_one(0), Some(ItemKind::Raisin));
        assert_eq!(inv.take_one(0), Some(ItemKind::Raisin));
        assert_eq!(inv.take_one(0), None);
        assert!(inv.slots[0].is_none());
        assert_eq!(inv.take_one(99), None);
    }
}
