//! Turns the level's parts into meshes. Every object can be replaced by a real model: if
//! `assets/models/<name>.glb` exists, it is loaded instead of the built-in shapes of that object (the
//! colliders stay the same). A model's origin must be at the bottom centre of the object, front facing +Z
//! for things along the north wall, in metres. Missing or broken model files fall back to the shapes.

use bevy::asset::RenderAssetUsages;
use bevy::light::NotShadowCaster;
use bevy::mesh::{Indices, PrimitiveTopology};
use bevy::prelude::*;
use std::collections::HashSet;
use std::path::Path;

use super::house::{Aabb, Level, Shape};
use super::materials::{Mat, Materials};

/// Marks everything spawned for the house, so a level can be rebuilt.
#[derive(Component)]
pub struct HousePart;

/// A box mesh centred on the origin whose UVs are world metres (offset by `at`), or 0..1 per face.
pub fn box_mesh(size: Vec3, at: Vec3, world_uv: bool) -> Mesh {
    let h = size * 0.5;
    let mut pos = Vec::with_capacity(24);
    let mut nor = Vec::with_capacity(24);
    let mut uv = Vec::with_capacity(24);
    let mut idx = Vec::with_capacity(36);
    // (normal, u axis, v axis) for each face.
    let faces = [
        (Vec3::X, Vec3::NEG_Z, Vec3::NEG_Y),
        (Vec3::NEG_X, Vec3::Z, Vec3::NEG_Y),
        (Vec3::Y, Vec3::X, Vec3::Z),
        (Vec3::NEG_Y, Vec3::X, Vec3::NEG_Z),
        (Vec3::Z, Vec3::X, Vec3::NEG_Y),
        (Vec3::NEG_Z, Vec3::NEG_X, Vec3::NEG_Y),
    ];
    for (n, u, v) in faces {
        let base = pos.len() as u32;
        for (su, sv) in [(-1.0, -1.0), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0)] {
            let p = n * h + u * h * su + v * h * sv;
            pos.push(p.to_array());
            nor.push(n.to_array());
            if world_uv {
                let w = p + at;
                uv.push([w.dot(u), w.dot(v)]);
            } else {
                uv.push([(su + 1.0) * 0.5, (sv + 1.0) * 0.5]);
            }
        }
        // Counter-clockwise seen from outside: u × v = -n for these axes, so wind 0-2-1, 0-3-2 as needed.
        if u.cross(v).dot(n) > 0.0 {
            idx.extend_from_slice(&[base, base + 1, base + 2, base, base + 2, base + 3]);
        } else {
            idx.extend_from_slice(&[base, base + 2, base + 1, base, base + 3, base + 2]);
        }
    }
    Mesh::new(PrimitiveTopology::TriangleList, RenderAssetUsages::default())
        .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, pos)
        .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, nor)
        .with_inserted_attribute(Mesh::ATTRIBUTE_UV_0, uv)
        .with_inserted_indices(Indices::U32(idx))
}

/// A box with rounded edges and corners of radius `r` (clamped to fit), same UV rules as `box_mesh`.
/// Each face is a grid whose outer rows bend around the edges, so neighbouring faces meet seamlessly.
pub fn rounded_box_mesh(size: Vec3, at: Vec3, r: f32, world_uv: bool) -> Mesh {
    let h = size * 0.5;
    let r = r.min(size.min_element() * 0.3);
    if r < 0.001 {
        return box_mesh(size, at, world_uv);
    }
    let inner = h - Vec3::splat(r);
    // Sample positions along one axis of half-size `e`: the flat middle plus `K` rows through each rounding.
    const K: usize = 3;
    let samples = |e: f32| -> Vec<f32> {
        let mut v = Vec::with_capacity(2 * K + 2);
        for i in 0..=K {
            v.push(-e + r * (1.0 - (std::f32::consts::FRAC_PI_2 * i as f32 / K as f32).cos()));
        }
        for i in (0..=K).rev() {
            v.push(e - r * (1.0 - (std::f32::consts::FRAC_PI_2 * i as f32 / K as f32).cos()));
        }
        v
    };
    let faces = [
        (Vec3::X, Vec3::NEG_Z, Vec3::NEG_Y),
        (Vec3::NEG_X, Vec3::Z, Vec3::NEG_Y),
        (Vec3::Y, Vec3::X, Vec3::Z),
        (Vec3::NEG_Y, Vec3::X, Vec3::NEG_Z),
        (Vec3::Z, Vec3::X, Vec3::NEG_Y),
        (Vec3::NEG_Z, Vec3::NEG_X, Vec3::NEG_Y),
    ];
    let (mut pos, mut nor, mut uv, mut idx) = (Vec::new(), Vec::new(), Vec::new(), Vec::<u32>::new());
    for (n, u, v) in faces {
        let (eu, ev, en) = ((h * u).abs().max_element(), (h * v).abs().max_element(), (h * n).abs().max_element());
        let (su, sv) = (samples(eu), samples(ev));
        let base = pos.len() as u32;
        let cols = su.len() as u32;
        for b in &sv {
            for a in &su {
                // The point on the sharp box, pulled onto the rounded surface around the inner box.
                let q = n * en + u * *a + v * *b;
                let c = q.clamp(-inner, inner);
                let d = (q - c).normalize_or(n);
                let p = c + d * r;
                pos.push(p.to_array());
                nor.push(d.to_array());
                if world_uv {
                    let w = p + at;
                    uv.push([w.dot(u), w.dot(v)]);
                } else {
                    uv.push([(*a / eu + 1.0) * 0.5, (*b / ev + 1.0) * 0.5]);
                }
            }
        }
        let ccw = u.cross(v).dot(n) > 0.0;
        for j in 0..(sv.len() as u32 - 1) {
            for i in 0..(cols - 1) {
                let (a, b, c, d) = (base + j * cols + i, base + j * cols + i + 1, base + (j + 1) * cols + i + 1, base + (j + 1) * cols + i);
                if ccw {
                    idx.extend_from_slice(&[a, b, c, a, c, d]);
                } else {
                    idx.extend_from_slice(&[a, c, b, a, d, c]);
                }
            }
        }
    }
    Mesh::new(PrimitiveTopology::TriangleList, RenderAssetUsages::default())
        .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, pos)
        .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, nor)
        .with_inserted_attribute(Mesh::ATTRIBUTE_UV_0, uv)
        .with_inserted_indices(Indices::U32(idx))
}

/// How round a part's edges are, by material (walls and floors stay sharp; furniture is softened).
fn bevel(mat: Mat) -> f32 {
    match mat {
        Mat::Wall | Mat::Sky | Mat::Rug | Mat::Backsplash | Mat::PaintingHills | Mat::PaintingSea | Mat::PaintingFlowers => 0.0,
        Mat::Curtain | Mat::Leaf => 0.02,
        Mat::Fabric | Mat::Bed | Mat::Pillow | Mat::Sheet | Mat::Towel | Mat::Tablecloth => 0.04,
        Mat::Stone | Mat::Steel | Mat::DarkSteel | Mat::Enamel | Mat::Glass => 0.008,
        _ => 0.014,
    }
}

/// Path of the optional model for an object, if the file is there.
pub fn model_file(asset_root: &Path, name: &str) -> Option<String> {
    let rel = format!("models/{name}.glb");
    asset_root.join(&rel).is_file().then_some(rel)
}

/// Bottom-centre of a set of boxes.
fn foot_of(parts: impl Iterator<Item = Aabb>) -> Option<Vec3> {
    let mut acc: Option<Aabb> = None;
    for b in parts {
        acc = Some(match acc {
            None => b,
            Some(a) => Aabb::new(a.min.min(b.min), a.max.max(b.max)),
        });
    }
    acc.map(|a| Vec3::new(a.center().x, a.min.y, a.center().z))
}

pub fn spawn_parts(
    commands: &mut Commands,
    level: &Level,
    mats: &Materials,
    meshes: &mut Assets<Mesh>,
    assets: &AssetServer,
    asset_root: &Path,
) {
    let cylinder = meshes.add(Cylinder::new(0.5, 1.0).mesh().resolution(32));
    let ball = meshes.add(Sphere::new(0.5).mesh().uv(24, 16));
    // Objects that have a model file: spawn the model once, skip their built-in parts.
    let mut replaced = HashSet::new();
    for part in &level.parts {
        let Some(name) = part.model else { continue };
        let Some(file) = model_file(asset_root, name) else { continue };
        let group = part.group;
        let Some(foot) = foot_of(level.parts.iter().filter(|p| p.group == group).map(|p| p.aabb)) else { continue };
        info!("model {file} replaces the built-in {name}");
        replaced.insert(group);
        commands.spawn((
            HousePart,
            WorldAssetRoot(assets.load(GltfAssetLabel::Scene(0).from_asset(file))),
            Transform::from_translation(foot).with_rotation(Quat::from_rotation_y(part.yaw)),
        ));
    }
    for part in &level.parts {
        if replaced.contains(&part.group) {
            continue;
        }
        let size = part.aabb.size();
        let center = part.aabb.center();
        let (mesh, scale) = match part.shape {
            Shape::Box => (meshes.add(rounded_box_mesh(size, center, bevel(part.mat), !part.mat.face_uv())), Vec3::ONE),
            Shape::Cylinder => (cylinder.clone(), size),
            Shape::Ball => (ball.clone(), size),
        };
        let mut e = commands.spawn((
            HousePart,
            Mesh3d(mesh.clone()),
            MeshMaterial3d(mats.get(part.mat)),
            Transform::from_translation(center).with_scale(scale),
        ));
        // Cartoon outline: an inverted copy a little larger, drawn black behind the part.
        if let Some(ink) = &mats.outline
            && size.max_element() > 0.05
            && !matches!(part.mat, Mat::Sky | Mat::Glass | Mat::Screen)
        {
            // The ink is a fixed thickness in metres (a few mm to 1.2 cm), so tall walls don't get heavy black edges.
            let d = (size.min_element() * 0.12).clamp(0.004, 0.012);
            let grow = (size + Vec3::splat(2.0 * d)) / size;
            e.with_child((Mesh3d(mesh), MeshMaterial3d(ink.clone()), Transform::from_scale(grow), NotShadowCaster));
        }
        // Tiny decor (handles, burners, the window pane) needn't cast shadows.
        if size.x.min(size.y).min(size.z) < 0.03 && size.max_element() < 0.3 || part.mat == Mat::Sky {
            e.insert(NotShadowCaster);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn box_mesh_faces_point_outwards() {
        let mesh = box_mesh(Vec3::new(2.0, 1.0, 0.5), Vec3::ZERO, true);
        let Some(bevy::mesh::VertexAttributeValues::Float32x3(pos)) = mesh.attribute(Mesh::ATTRIBUTE_POSITION) else {
            panic!("no positions");
        };
        let Some(Indices::U32(idx)) = mesh.indices() else { panic!("no indices") };
        assert_eq!(idx.len(), 36);
        for t in idx.chunks(3) {
            let [a, b, c] = [0, 1, 2].map(|i| Vec3::from(pos[t[i] as usize]));
            let normal = (b - a).cross(c - a);
            let centre = (a + b + c) / 3.0;
            assert!(normal.dot(centre) > 0.0, "triangle faces inwards");
        }
    }

    #[test]
    fn rounded_box_stays_inside_its_box_and_normals_point_out() {
        let size = Vec3::new(0.8, 0.4, 0.3);
        let m = rounded_box_mesh(size, Vec3::ZERO, 0.05, true);
        let Some(bevy::mesh::VertexAttributeValues::Float32x3(pos)) = m.attribute(Mesh::ATTRIBUTE_POSITION) else { panic!() };
        let Some(bevy::mesh::VertexAttributeValues::Float32x3(nor)) = m.attribute(Mesh::ATTRIBUTE_NORMAL) else { panic!() };
        let h = size * 0.5 + Vec3::splat(1e-4);
        for (p, n) in pos.iter().zip(nor) {
            let (p, n) = (Vec3::from_array(*p), Vec3::from_array(*n));
            assert!(p.abs().cmple(h).all(), "{p} outside");
            assert!(p.dot(n) > 0.0 && (n.length() - 1.0).abs() < 1e-3);
        }
        // Face centres are still on the box faces; corners are cut.
        assert!(pos.iter().any(|p| (p[0] - 0.4).abs() < 1e-5));
        assert!(!pos.iter().any(|p| (p[0].abs() - 0.4).abs() < 1e-5 && (p[1].abs() - 0.2).abs() < 1e-5));
    }
}
