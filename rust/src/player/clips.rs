//! Skeletal animation for a ready-made Milo model (`assets/models/milo.glb`) that carries animation
//! clips. Clips are found by name (anything containing Idle, Walk, Run, Jump), so any rigged mouse with
//! such clips works. The clip follows the movement state and its speed follows Milo's speed; the
//! procedural animation still turns, leans and squashes the model as a whole.

use std::time::Duration;

use bevy::gltf::Gltf;
use bevy::prelude::*;

use super::model::MiloRig;
use super::movement::{RUN, WALK};
use super::Milo;

/// The loaded milo.glb (set by `model::build` when the file exists).
#[derive(Resource)]
pub struct MiloGltf(pub Handle<Gltf>);

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Clip {
    Idle,
    Walk,
    Run,
    Jump,
}

impl Clip {
    const ALL: [Clip; 4] = [Clip::Idle, Clip::Walk, Clip::Run, Clip::Jump];
    fn key(self) -> &'static str {
        match self {
            Clip::Idle => "idle",
            Clip::Walk => "walk",
            Clip::Run => "run",
            Clip::Jump => "jump",
        }
    }
}

/// The graph built from the model's clips; a slot is `None` if the model has no such clip.
#[derive(Resource)]
struct MiloClips {
    graph: Handle<AnimationGraph>,
    nodes: [Option<AnimationNodeIndex>; 4],
}

impl MiloClips {
    fn node(&self, c: Clip) -> Option<AnimationNodeIndex> {
        // Fall back: run -> walk, walk -> idle, jump -> idle.
        let i = |c: Clip| self.nodes[Clip::ALL.iter().position(|x| *x == c).unwrap_or(0)];
        match c {
            Clip::Run => i(Clip::Run).or(i(Clip::Walk)),
            Clip::Walk => i(Clip::Walk).or(i(Clip::Run)),
            other => i(other),
        }
        .or(i(Clip::Idle))
    }
}

/// Which clip a movement state shows, and how fast it plays.
pub fn pick(grounded: bool, climbing: bool, speed: f32) -> (Clip, f32) {
    if climbing {
        return (Clip::Walk, (speed / 0.3).clamp(0.3, 1.5));
    }
    if !grounded {
        return (Clip::Jump, 1.0);
    }
    if speed < 0.05 {
        (Clip::Idle, 1.0)
    } else if speed < (WALK + RUN) * 0.5 {
        (Clip::Walk, (speed / WALK).clamp(0.4, 2.0))
    } else {
        (Clip::Run, (speed / RUN).clamp(0.6, 2.0))
    }
}

pub(super) fn plugin(app: &mut App) {
    app.add_systems(Update, (build_graph, attach, drive).chain());
}

fn build_graph(mut commands: Commands, src: Option<Res<MiloGltf>>, have: Option<Res<MiloClips>>, gltfs: Res<Assets<Gltf>>, mut graphs: ResMut<Assets<AnimationGraph>>) {
    let (Some(src), None) = (src, have) else { return };
    let Some(gltf) = gltfs.get(&src.0) else { return };
    let mut clips = Vec::new();
    let mut slots = [None; 4];
    for (k, clip) in Clip::ALL.iter().enumerate() {
        // Prefer a clip named exactly so ("Armature|Run"), then any name containing it ("Run_Fast").
        let exact = |name: &str| name.rsplit('|').next().unwrap_or(name).eq_ignore_ascii_case(clip.key());
        let found = gltf
            .named_animations
            .iter()
            .find(|(name, _)| exact(name))
            .or_else(|| gltf.named_animations.iter().find(|(name, _)| name.to_lowercase().contains(clip.key())));
        if let Some((name, handle)) = found {
            info!("milo.glb clip {name} -> {clip:?}");
            slots[k] = Some(clips.len());
            clips.push(handle.clone());
        }
    }
    if clips.is_empty() {
        commands.remove_resource::<MiloGltf>();
        return;
    }
    let (graph, idx) = AnimationGraph::from_clips(clips);
    let nodes = slots.map(|s| s.map(|i| idx[i]));
    commands.insert_resource(MiloClips { graph: graphs.add(graph), nodes });
}

/// Give the model's animation player (somewhere under the rig) the graph, starting idle.
fn attach(
    mut commands: Commands,
    clips: Option<Res<MiloClips>>,
    mut players: Query<(Entity, &mut AnimationPlayer), Without<AnimationGraphHandle>>,
    parents: Query<&ChildOf>,
    rigs: Query<(), With<MiloRig>>,
) {
    let Some(clips) = clips else { return };
    for (e, mut player) in &mut players {
        if !parents.iter_ancestors(e).any(|a| rigs.contains(a)) {
            continue;
        }
        let mut transitions = AnimationTransitions::new();
        if let Some(n) = clips.node(Clip::Idle) {
            transitions.play(&mut player, n, Duration::ZERO).repeat();
        }
        commands.entity(e).insert((AnimationGraphHandle(clips.graph.clone()), transitions));
    }
}

fn drive(
    clips: Option<Res<MiloClips>>,
    milo: Single<(&Milo, &Transform)>,
    mut players: Query<(&mut AnimationPlayer, &mut AnimationTransitions)>,
    mut current: Local<Option<Clip>>,
    mut last_y: Local<f32>,
    time: Res<Time>,
) {
    let Some(clips) = clips else { return };
    let (m, tf) = milo.into_inner();
    let dt = time.delta_secs().max(1e-4);
    let speed = if m.climbing.is_some() { (tf.translation.y - *last_y).abs() / dt } else { m.speed() };
    *last_y = tf.translation.y;
    let (clip, rate) = pick(m.grounded, m.climbing.is_some(), speed);
    for (mut player, mut transitions) in &mut players {
        let Some(node) = clips.node(clip) else { continue };
        if *current != Some(clip) || !player.is_playing_animation(node) {
            let a = transitions.play(&mut player, node, Duration::from_millis(150));
            if clip != Clip::Jump {
                a.repeat();
            }
        }
        if let Some(a) = player.animation_mut(node) {
            a.set_speed(rate);
        }
    }
    *current = Some(clip);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn clip_follows_movement() {
        assert_eq!(pick(true, false, 0.0).0, Clip::Idle);
        assert_eq!(pick(true, false, WALK).0, Clip::Walk);
        assert_eq!(pick(true, false, RUN).0, Clip::Run);
        assert_eq!(pick(false, false, RUN).0, Clip::Jump);
        assert_eq!(pick(false, true, 0.2).0, Clip::Walk);
    }
}
