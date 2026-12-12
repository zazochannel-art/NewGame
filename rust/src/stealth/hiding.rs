//! Hiding: in a hiding spot (under furniture or the bed, in the open cabinet or the cardboard box, behind
//! the fridge or the bin) Q makes Milo curl up and keep still: nobody can see him there. Any movement key,
//! Space or Q again comes out. Hiding while the owner is watching doesn't work: he saw where Milo went.

use bevy::prelude::*;

use crate::player::Milo;
use crate::ui::Toast;
use crate::world::house::{HideKind, Level};

pub fn hide_name(kind: HideKind) -> &'static str {
    match kind {
        HideKind::UnderFurniture => "sub mobilă",
        HideKind::Cabinet => "în dulap",
        HideKind::Box => "în cutie",
        HideKind::Behind => "în spatele unui obiect",
        HideKind::UnderBed => "sub pat",
        HideKind::Nest => "în cuib",
    }
}

pub fn hide_keys(keys: Res<ButtonInput<KeyCode>>, level: Res<Level>, mut toast: ResMut<Toast>, milo: Single<(&mut Milo, &Transform)>) {
    let (mut m, tf) = milo.into_inner();
    if m.hidden.is_some() {
        let leave = [KeyCode::KeyQ, KeyCode::KeyW, KeyCode::KeyA, KeyCode::KeyS, KeyCode::KeyD, KeyCode::Space];
        if keys.any_just_pressed(leave) {
            m.hidden = None;
            m.crouching = true; // comes out low, stands up when there is room
        }
        return;
    }
    if keys.just_pressed(KeyCode::KeyQ) {
        match level.hide_at(tf.translation) {
            Some(kind) if m.grounded => {
                m.hidden = Some(kind);
                m.vel = Vec3::ZERO;
                toast.show(format!("Te-ai ascuns {}. Q sau o tastă de mers ca să ieși.", hide_name(kind)));
            }
            _ => toast.show("Aici nu te poți ascunde. Caută sub mese, sub pat, în cutie, în dulap..."),
        }
    }
}
