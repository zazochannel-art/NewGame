//! The farm valley: a ring of mountains around a rolling floor with a farmyard in the middle, a dirt
//! road (a loop plus a main road through the yard) and four flat fields.
//! Ported from `ALIIslandGenerator`'s valley mode (UE centimetres became metres here; UE's Y axis is Bevy's Z).

use bevy::asset::RenderAssetUsages;
use bevy::mesh::{Indices, PrimitiveTopology};
use bevy::prelude::*;

use crate::noise::{fbm, smoothstep};

/// Grid cells per side (UE `GridResolution`).
pub const GRID: usize = 192;
/// Size of one terrain cell in metres (UE `CellSize` = 200 cm). Field cells use the same size.
pub const CELL: f32 = 2.0;
pub const HALF_EXTENT: f32 = GRID as f32 * CELL * 0.5;
/// Radius of the land (UE `GetIslandRadius` = half extent * 0.9).
pub const RADIUS: f32 = HALF_EXTENT * 0.9;

pub const FLOOR_HEIGHT: f32 = 6.5;
pub const ROLLING_HEIGHT: f32 = 2.2;
pub const RIM_START: f32 = 0.62;
pub const YARD_HALF: f32 = 22.0;
pub const ROAD_HALF: f32 = 3.2;
pub const RING_ROAD: f32 = 0.52;
pub const FIELD_SIZE: f32 = 20.0;
pub const FIELD_OFFSET: f32 = 40.0;
pub const SEABED: f32 = -10.0;
pub const HILL_HEIGHT: f32 = 55.0;
pub const DETAIL_HEIGHT: f32 = 1.5;
pub const WATER_LEVEL: f32 = 0.0;

const HILL_FREQ: f32 = 2.2;
const HILL_CONTRAST: f32 = 0.8;
const DETAIL_FREQ: f32 = 9.0;
const COAST_FREQ: f32 = 1.7;
const COAST_STRENGTH: f32 = 0.16;
const HILL_OFFSET: Vec2 = Vec2::new(3.7, -1.9);
const DETAIL_OFFSET: Vec2 = Vec2::new(-7.3, 5.1);
const COAST_OFFSET: Vec2 = Vec2::new(11.2, 2.4);

/// An axis-aligned rectangle on the ground (x, z).
#[derive(Clone, Copy, Debug)]
pub struct Rect2 {
    pub min: Vec2,
    pub max: Vec2,
}

impl Rect2 {
    pub fn center(&self) -> Vec2 {
        (self.min + self.max) * 0.5
    }
    pub fn contains(&self, p: Vec2) -> bool {
        p.x >= self.min.x && p.x < self.max.x && p.y >= self.min.y && p.y < self.max.y
    }
    /// Distance outside the rectangle (0 inside), Chebyshev style like the UE code.
    fn outside_distance(&self, p: Vec2) -> f32 {
        let dx = (self.min.x - p.x).max(0.0).max(p.x - self.max.x);
        let dy = (self.min.y - p.y).max(0.0).max(p.y - self.max.y);
        dx.max(dy)
    }
}

/// The four fields, one in each quarter around the yard.
pub fn field_rects() -> [Rect2; 4] {
    let half = Vec2::splat(FIELD_SIZE * 0.5);
    [
        Vec2::new(1.0, 1.0),
        Vec2::new(-1.0, 1.0),
        Vec2::new(-1.0, -1.0),
        Vec2::new(1.0, -1.0),
    ]
    .map(|sign| {
        let c = sign * FIELD_OFFSET;
        Rect2 {
            min: c - half,
            max: c + half,
        }
    })
}

pub fn floor_at(p: Vec2) -> f32 {
    let n = p / RADIUS;
    FLOOR_HEIGHT + fbm(n * 1.3 + DETAIL_OFFSET * 0.5, 2) * ROLLING_HEIGHT
}

/// A point on the middle of the loop road at `angle` (atan2 of z, x).
pub fn ring_road_point(angle: f32) -> Vec2 {
    Vec2::new(angle.cos(), angle.sin()) * ring_road_radius(angle)
}

/// The z of the middle of the main road at `x` (straight through the yard, an S-bend outside it).
pub fn main_road_z(x: f32) -> f32 {
    9.0 * (x / 52.0).sin() * smoothstep(YARD_HALF, YARD_HALF * 2.0, x.abs())
}

fn ring_road_radius(angle: f32) -> f32 {
    RADIUS
        * RING_ROAD
        * (1.0
            + 0.07 * (3.0 * angle + HILL_OFFSET.x).sin()
            + 0.04 * (5.0 * angle + HILL_OFFSET.y).sin())
}

/// 1 on the dirt road, fading to 0 a few metres off it.
pub fn road_weight(p: Vec2) -> f32 {
    let angle = p.y.atan2(p.x);
    let ring_distance = (p.length() - ring_road_radius(angle)).abs();
    // The main road along X through the yard with a gentle S-bend, ending on the loop on both sides.
    let main_end = ring_road_radius(if p.x >= 0.0 {
        0.0
    } else {
        std::f32::consts::PI
    });
    let main_distance = if p.x.abs() < main_end {
        (p.y - main_road_z(p.x)).abs()
    } else {
        f32::MAX
    };
    1.0 - smoothstep(ROAD_HALF, ROAD_HALF + 2.6, ring_distance.min(main_distance))
}

pub fn yard_weight(p: Vec2) -> f32 {
    1.0 - smoothstep(YARD_HALF, YARD_HALF + 9.0, p.x.abs().max(p.y.abs()))
}

pub fn field_weight(p: Vec2) -> f32 {
    field_rects()
        .iter()
        .map(|r| 1.0 - smoothstep(0.0, 6.0, r.outside_distance(p)))
        .fold(0.0, f32::max)
}

/// 0 on the valley floor, 1 up in the mountains.
pub fn rim_weight(p: Vec2) -> f32 {
    let n = p / RADIUS;
    let d = n.length() + fbm(n * COAST_FREQ + COAST_OFFSET, 3) * COAST_STRENGTH * 0.5;
    smoothstep(RIM_START, 0.88, d)
}

/// The analytic terrain height (the mesh samples this on its grid).
pub fn analytic_height(p: Vec2) -> f32 {
    let n = p / RADIUS;
    let d = n.length() + fbm(n * COAST_FREQ + COAST_OFFSET, 3) * COAST_STRENGTH * 0.5;
    let land_mask = 1.0 - smoothstep(0.9, 1.02, d);
    let rim = smoothstep(RIM_START, 0.88, d);
    let hill = (fbm(n * HILL_FREQ + HILL_OFFSET, 4) * HILL_CONTRAST + 0.5).clamp(0.0, 1.0);
    let detail = fbm(n * DETAIL_FREQ + DETAIL_OFFSET, 3);

    let floor = floor_at(p);
    let mountains = (0.35 + 0.65 * hill) * HILL_HEIGHT * 0.8 * rim;
    let mut land = floor + mountains + detail * DETAIL_HEIGHT * (0.25 + 0.75 * rim);
    // Roads follow the smooth floor; the yard is one flat level; each field is flat at its centre's height.
    land = land + (floor - land) * road_weight(p) * (1.0 - rim);
    land = land + (floor_at(Vec2::ZERO) - land) * yard_weight(p);
    for r in field_rects() {
        let w = 1.0 - smoothstep(0.0, 6.0, r.outside_distance(p));
        if w > 0.0 {
            land = land + (floor_at(r.center()) - land) * w;
        }
    }
    SEABED + (land - SEABED) * land_mask
}

/// The sampled height grid. Gameplay heights come from here, so wheels and feet sit exactly on the mesh.
#[derive(Resource)]
pub struct Terrain {
    heights: Vec<f32>,
}

impl Terrain {
    pub fn generate() -> Self {
        let n = GRID + 1;
        let mut heights = Vec::with_capacity(n * n);
        for iz in 0..n {
            for ix in 0..n {
                heights.push(analytic_height(Self::grid_point(ix, iz)));
            }
        }
        Self { heights }
    }

    fn grid_point(ix: usize, iz: usize) -> Vec2 {
        Vec2::new(
            ix as f32 * CELL - HALF_EXTENT,
            iz as f32 * CELL - HALF_EXTENT,
        )
    }

    fn h(&self, ix: usize, iz: usize) -> f32 {
        self.heights[iz * (GRID + 1) + ix]
    }

    /// Height on the triangle mesh at (x, z), matching the mesh's triangulation.
    pub fn height_at(&self, p: Vec2) -> f32 {
        let gx = ((p.x + HALF_EXTENT) / CELL).clamp(0.0, GRID as f32 - 0.0001);
        let gz = ((p.y + HALF_EXTENT) / CELL).clamp(0.0, GRID as f32 - 0.0001);
        let (ix, iz) = (gx.floor() as usize, gz.floor() as usize);
        let (fx, fz) = (gx - ix as f32, gz - iz as f32);
        let h00 = self.h(ix, iz);
        let h10 = self.h(ix + 1, iz);
        let h01 = self.h(ix, iz + 1);
        let h11 = self.h(ix + 1, iz + 1);
        if fx + fz <= 1.0 {
            h00 + (h10 - h00) * fx + (h01 - h00) * fz
        } else {
            h11 + (h01 - h11) * (1.0 - fx) + (h10 - h11) * (1.0 - fz)
        }
    }

    pub fn normal_at(&self, p: Vec2) -> Vec3 {
        let e = CELL * 0.5;
        let dx = self.height_at(p + Vec2::X * e) - self.height_at(p - Vec2::X * e);
        let dz = self.height_at(p + Vec2::Y * e) - self.height_at(p - Vec2::Y * e);
        Vec3::new(-dx, 2.0 * e, -dz).normalize()
    }

    /// Tyre grip and rolling drag of the ground (UE `GetGroundTraction`, simplified).
    pub fn traction_at(&self, p: Vec2) -> (f32, f32) {
        let firm = (road_weight(p) + yard_weight(p)).clamp(0.0, 1.0);
        let field = field_weight(p);
        let slope = 1.0 - self.normal_at(p).y;
        let grip = (1.0 - field * 0.1 - slope * 0.8).max(0.4);
        let grip = grip + (grip.max(1.05) - grip) * firm;
        let drag = (field * 0.04 + 0.01) * (1.0 - firm * 0.8);
        (grip, drag)
    }

    pub fn build_mesh(&self) -> Mesh {
        let n = GRID + 1;
        let mut positions = Vec::with_capacity(n * n);
        let mut normals = Vec::with_capacity(n * n);
        let mut colors = Vec::with_capacity(n * n);
        for iz in 0..n {
            for ix in 0..n {
                let p = Self::grid_point(ix, iz);
                let y = self.h(ix, iz);
                let normal = self.normal_at(p);
                positions.push([p.x, y, p.y]);
                normals.push(normal.to_array());
                colors.push(ground_color(p, y, normal.y).to_f32_array());
            }
        }
        let mut indices = Vec::with_capacity(GRID * GRID * 6);
        for iz in 0..GRID {
            for ix in 0..GRID {
                let i00 = (iz * n + ix) as u32;
                let i10 = i00 + 1;
                let i01 = i00 + n as u32;
                let i11 = i01 + 1;
                // Same diagonal (p10-p01) as `height_at`; counter-clockwise seen from above.
                indices.extend_from_slice(&[i00, i01, i10, i11, i10, i01]);
            }
        }
        Mesh::new(
            PrimitiveTopology::TriangleList,
            RenderAssetUsages::default(),
        )
        .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, positions)
        .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, normals)
        .with_inserted_attribute(Mesh::ATTRIBUTE_COLOR, colors)
        .with_inserted_indices(Indices::U32(indices))
    }
}

fn mix(a: LinearRgba, b: LinearRgba, t: f32) -> LinearRgba {
    let t = t.clamp(0.0, 1.0);
    LinearRgba::rgb(
        a.red + (b.red - a.red) * t,
        a.green + (b.green - a.green) * t,
        a.blue + (b.blue - a.blue) * t,
    )
}

fn ground_color(p: Vec2, height: f32, normal_y: f32) -> LinearRgba {
    let grass_a = LinearRgba::from(Color::srgb(0.36, 0.55, 0.20));
    let grass_b = LinearRgba::from(Color::srgb(0.48, 0.62, 0.24));
    let forest = LinearRgba::from(Color::srgb(0.26, 0.40, 0.17));
    let rock = LinearRgba::from(Color::srgb(0.47, 0.45, 0.42));
    let snow = LinearRgba::from(Color::srgb(0.92, 0.94, 0.97));
    let sand = LinearRgba::from(Color::srgb(0.78, 0.71, 0.52));
    let road = LinearRgba::from(Color::srgb(0.52, 0.42, 0.30));
    let yard = LinearRgba::from(Color::srgb(0.60, 0.56, 0.48));
    let soil = LinearRgba::from(Color::srgb(0.40, 0.31, 0.21));

    let variation = fbm(p * 0.07, 3) * 0.5 + 0.5;
    let mut c = mix(grass_a, grass_b, variation);
    c = mix(c, forest, rim_weight(p) * 1.4);
    c = mix(c, rock, smoothstep(0.86, 0.72, normal_y));
    c = mix(
        c,
        snow,
        smoothstep(34.0, 40.0, height) * smoothstep(0.7, 0.85, normal_y),
    );
    c = mix(c, sand, smoothstep(2.0, 0.5, height));
    c = mix(c, road, road_weight(p) * (1.0 - rim_weight(p)));
    c = mix(c, yard, yard_weight(p));
    c = mix(c, soil, field_weight(p) * 0.6);
    c
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn fields_and_yard_are_flat() {
        let t = Terrain::generate();
        for r in field_rects() {
            let h = t.height_at(r.center());
            for corner in [r.min + 0.5, r.max - 0.5] {
                assert!((t.height_at(corner) - h).abs() < 0.01, "field not flat");
            }
        }
        assert!((t.height_at(Vec2::new(15.0, -15.0)) - t.height_at(Vec2::ZERO)).abs() < 0.01);
    }

    #[test]
    fn mountains_around_the_valley() {
        let t = Terrain::generate();
        let rim = (0..16)
            .map(|i| {
                let a = i as f32 / 16.0 * std::f32::consts::TAU;
                t.height_at(Vec2::new(a.cos(), a.sin()) * RADIUS * 0.8)
            })
            .sum::<f32>()
            / 16.0;
        assert!(rim > FLOOR_HEIGHT + 10.0, "rim only {rim}");
        assert!(t.height_at(Vec2::splat(HALF_EXTENT - 1.0)) < WATER_LEVEL);
    }
}
