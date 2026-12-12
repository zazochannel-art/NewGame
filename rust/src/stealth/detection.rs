//! How visible Milo is, and the on-screen detection indicator (what the owner is doing and how aware he is).

use bevy::prelude::*;

use crate::ai::{Owner, OwnerState};
use crate::player::Milo;
use crate::player::movement::SPRINT;
use crate::ui::UiFont;
use crate::world::house::HideKind;

/// 0..~1.3: how easy Milo is to spot. Hidden (Q) = 0; in a hiding spot without hiding = partly covered;
/// crouching and keeping still help, sprinting makes him stand out.
pub fn visibility(m: &Milo, cover: Option<HideKind>) -> f32 {
    if m.hidden.is_some() {
        return 0.0;
    }
    let mut v = 1.0;
    if cover.is_some() {
        v *= 0.3;
    }
    if m.crouching {
        v *= 0.55;
    }
    let speed = m.speed();
    if speed < 0.05 {
        v *= 0.6;
    } else if speed > SPRINT * 0.8 {
        v *= 1.3;
    }
    v
}

#[derive(Component)]
pub struct AwarenessBar;
#[derive(Component)]
pub struct AwarenessText;

pub fn spawn_indicator(mut commands: Commands, font: Res<UiFont>) {
    commands
        .spawn(Node {
            position_type: PositionType::Absolute,
            top: px(12),
            width: percent(100),
            flex_direction: FlexDirection::Column,
            align_items: AlignItems::Center,
            row_gap: px(4),
            ..default()
        })
        .with_children(|p| {
            p.spawn((
                AwarenessText,
                Text::new(""),
                font.text(17.0),
                TextColor(Color::WHITE),
                Node { padding: UiRect::axes(px(10), px(3)), ..default() },
                BackgroundColor(Color::srgba(0.0, 0.0, 0.0, 0.5)),
            ));
            p.spawn((Node { width: px(260), height: px(8), ..default() }, BackgroundColor(Color::srgba(1.0, 1.0, 1.0, 0.15))))
                .with_child((AwarenessBar, Node { width: percent(0), height: percent(100), ..default() }, BackgroundColor(Color::srgb(1.0, 0.9, 0.3))));
        });
}

pub fn show_indicator(
    owner: Single<&Owner>,
    milo: Single<&Milo>,
    mut bar: Single<(&mut Node, &mut BackgroundColor), With<AwarenessBar>>,
    mut text: Single<(&mut Text, &mut TextColor), With<AwarenessText>>,
) {
    let o = *owner;
    let (node, bg) = &mut *bar;
    node.width = percent(o.awareness * 100.0);
    let color = match o.state {
        OwnerState::Chasing => Color::srgb(1.0, 0.2, 0.15),
        OwnerState::Searching | OwnerState::Investigating => Color::srgb(1.0, 0.55, 0.1),
        OwnerState::Suspicious => Color::srgb(1.0, 0.9, 0.3),
        _ => Color::srgb(0.6, 0.9, 0.6),
    };
    bg.0 = color;
    let (t, c) = &mut *text;
    let mut s = format!("Stăpânul: {}", o.state.describe(o));
    if o.sees_mouse {
        s += "  ·  TE VEDE";
    }
    if let Some(kind) = milo.hidden {
        s += &format!("  ·  ascuns {}", crate::stealth::hiding::hide_name(kind));
    }
    t.0 = s;
    c.0 = color;
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hiding_and_sneaking_lower_visibility() {
        let mut m = Milo { vel: Vec3::new(2.2, 0.0, 0.0), ..default() };
        let running = visibility(&m, None);
        m.crouching = true;
        let sneaking = visibility(&m, None);
        assert!(sneaking < running * 0.6);
        assert!(visibility(&m, Some(HideKind::UnderFurniture)) < sneaking * 0.5);
        m.hidden = Some(HideKind::Box);
        assert_eq!(visibility(&m, Some(HideKind::Box)), 0.0);
        let sprinting = Milo { vel: Vec3::new(3.6, 0.0, 0.0), ..default() };
        assert!(visibility(&sprinting, None) > running);
    }
}
