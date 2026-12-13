//! PBR materials for the house. Surfaces with texture (floor tiles, wood, plaster, fabric, carpet, stone,
//! cardboard, grass) get procedurally generated, tiling textures made at start-up, so the game needs no
//! image files; when artists add real textures they can replace these handles.
//!
//! Box meshes get UVs in world metres (see `objects.rs`), so `uv_transform` scales here are repeats per
//! metre: a texture looks the same size on a 6 m counter and on a 4 cm chair leg.

use bevy::asset::RenderAssetUsages;
use bevy::image::{ImageAddressMode, ImageSampler, ImageSamplerDescriptor};
use bevy::math::Affine2;
use bevy::prelude::*;
use bevy::render::render_resource::{Extent3d, TextureDimension, TextureFormat};
use std::collections::HashMap;

/// Every material used by the level.
#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
pub enum Mat {
    Wall,
    Wood,
    DarkWood,
    CabinetPaint,
    Stone,
    Steel,
    DarkSteel,
    Enamel,
    Glass,
    Ceramic,
    Mug,
    Fabric,
    Rug,
    Bed,
    Pillow,
    Interior,
    Cardboard,
    Screen,
    Sky,
    Apple,
    Orange,
    Bread,
    Tablecloth,
    Towel,
    Cable,
    Sheet,
    Curtain,
    Leaf,
    Terracotta,
    Backsplash,
    /// Paintings: 0..1 UVs on each face (one picture per face).
    PaintingHills,
    PaintingSea,
    PaintingFlowers,
}

impl Mat {
    /// Materials whose picture is laid once per face (0..1 UVs) rather than tiled in metres.
    pub fn face_uv(self) -> bool {
        matches!(self, Mat::Rug | Mat::PaintingHills | Mat::PaintingSea | Mat::PaintingFlowers)
    }
}

#[derive(Resource)]
pub struct Materials {
    map: HashMap<Mat, Handle<StandardMaterial>>,
    pub tiles: Handle<StandardMaterial>,
    pub boards: Handle<StandardMaterial>,
    pub carpet: Handle<StandardMaterial>,
    pub grass: Handle<StandardMaterial>,
    /// Cartoon look only: the black ink of the outline (an inverted copy of each part, drawn behind it).
    pub outline: Option<Handle<StandardMaterial>>,
}

/// The cartoon look: flat, bright colours with soft matte shading and black outlines (see `Materials::outline`).
/// Floors and walls are plain colour too, so the rooms read as toy-like sets.
pub fn build_cartoon(materials: &mut Assets<StandardMaterial>) -> Materials {
    let flat = |materials: &mut Assets<StandardMaterial>, c: (f32, f32, f32), rough: f32| {
        materials.add(StandardMaterial { base_color: Color::srgb(c.0, c.1, c.2), perceptual_roughness: rough, reflectance: 0.25, ..default() })
    };
    let mut map = HashMap::new();
    let table: &[(Mat, (f32, f32, f32), f32)] = &[
        (Mat::Wall, (0.99, 0.94, 0.82), 0.9),
        (Mat::Wood, (0.90, 0.62, 0.36), 0.6),
        (Mat::DarkWood, (0.56, 0.34, 0.20), 0.6),
        (Mat::CabinetPaint, (0.52, 0.84, 0.62), 0.6),
        (Mat::Stone, (0.50, 0.50, 0.56), 0.7),
        (Mat::Steel, (0.82, 0.85, 0.90), 0.4),
        (Mat::DarkSteel, (0.26, 0.28, 0.33), 0.5),
        (Mat::Enamel, (0.98, 0.98, 0.96), 0.4),
        (Mat::Glass, (0.62, 0.86, 0.98), 0.2),
        (Mat::Ceramic, (0.99, 0.99, 1.0), 0.3),
        (Mat::Mug, (0.30, 0.62, 0.98), 0.3),
        (Mat::Fabric, (0.36, 0.62, 0.98), 0.9),
        (Mat::Rug, (0.98, 0.52, 0.38), 0.95),
        (Mat::Bed, (0.98, 0.56, 0.66), 0.9),
        (Mat::Pillow, (1.00, 0.96, 0.86), 0.9),
        (Mat::Interior, (0.94, 0.90, 0.80), 0.85),
        (Mat::Cardboard, (0.84, 0.63, 0.38), 0.85),
        (Mat::Screen, (0.10, 0.12, 0.16), 0.2),
        (Mat::Apple, (0.98, 0.22, 0.20), 0.4),
        (Mat::Orange, (1.00, 0.62, 0.16), 0.5),
        (Mat::Bread, (0.92, 0.66, 0.34), 0.85),
        (Mat::Tablecloth, (0.98, 0.32, 0.32), 0.95),
        (Mat::Towel, (0.42, 0.78, 0.98), 0.95),
        (Mat::Cable, (0.12, 0.12, 0.14), 0.5),
        (Mat::Sheet, (0.96, 0.98, 1.00), 0.9),
        (Mat::Curtain, (1.00, 0.86, 0.52), 0.9),
        (Mat::Leaf, (0.38, 0.80, 0.32), 0.7),
        (Mat::Terracotta, (0.92, 0.52, 0.32), 0.8),
        (Mat::Backsplash, (0.62, 0.92, 0.96), 0.3),
        (Mat::PaintingHills, (0.56, 0.84, 0.52), 0.7),
        (Mat::PaintingSea, (0.42, 0.72, 0.98), 0.7),
        (Mat::PaintingFlowers, (0.98, 0.62, 0.74), 0.7),
    ];
    for &(m, c, r) in table {
        map.insert(m, flat(materials, c, r));
    }
    map.insert(
        Mat::Sky,
        materials.add(StandardMaterial { base_color: Color::srgb(0.75, 0.88, 1.0), emissive: LinearRgba::rgb(2.5, 3.0, 3.6), unlit: true, ..default() }),
    );
    let outline = materials.add(StandardMaterial {
        base_color: Color::BLACK,
        unlit: true,
        cull_mode: Some(bevy::render::render_resource::Face::Front),
        ..default()
    });
    Materials {
        map,
        tiles: flat(materials, (0.86, 0.90, 0.94), 0.5),
        boards: flat(materials, (0.84, 0.58, 0.36), 0.6),
        carpet: flat(materials, (0.74, 0.58, 0.92), 0.95),
        grass: flat(materials, (0.50, 0.82, 0.38), 0.9),
        outline: Some(outline),
    }
}

impl Materials {
    pub fn get(&self, m: Mat) -> Handle<StandardMaterial> {
        self.map.get(&m).cloned().unwrap_or_default()
    }
}

/// Small deterministic hash noise for the generated textures.
fn hash(x: i32, y: i32, seed: u32) -> f32 {
    let mut h = (x as u32).wrapping_mul(0x8da6_b343) ^ (y as u32).wrapping_mul(0xd816_3841) ^ seed.wrapping_mul(0xcb1a_b31f);
    h = (h ^ (h >> 13)).wrapping_mul(0x5bd1_e995);
    h ^= h >> 15;
    (h & 0xffff) as f32 / 65535.0
}

fn value_noise(x: f32, y: f32, seed: u32, period: i32) -> f32 {
    let (x0, y0) = (x.floor() as i32, y.floor() as i32);
    let (fx, fy) = (x - x0 as f32, y - y0 as f32);
    let (sx, sy) = (fx * fx * (3.0 - 2.0 * fx), fy * fy * (3.0 - 2.0 * fy));
    let w = |i: i32| i.rem_euclid(period);
    let a = hash(w(x0), w(y0), seed);
    let b = hash(w(x0 + 1), w(y0), seed);
    let c = hash(w(x0), w(y0 + 1), seed);
    let d = hash(w(x0 + 1), w(y0 + 1), seed);
    let top = a + (b - a) * sx;
    let bottom = c + (d - c) * sx;
    top + (bottom - top) * sy
}

/// Tileable fractal noise in 0..1 at texture coordinate (u, v) in 0..1.
fn fbm(u: f32, v: f32, base: i32, seed: u32) -> f32 {
    let (mut sum, mut amp, mut norm, mut period) = (0.0, 1.0, 0.0, base);
    for o in 0..4 {
        sum += value_noise(u * period as f32, v * period as f32, seed + o, period) * amp;
        norm += amp;
        amp *= 0.5;
        period *= 2;
    }
    sum / norm
}

fn make_image(size: u32, f: impl Fn(f32, f32) -> [f32; 3]) -> Image {
    let mut data = Vec::with_capacity((size * size * 4) as usize);
    for y in 0..size {
        for x in 0..size {
            let c = f(x as f32 / size as f32, y as f32 / size as f32);
            for ch in c {
                data.push((ch.clamp(0.0, 1.0) * 255.0) as u8);
            }
            data.push(255);
        }
    }
    let mut image = Image::new(
        Extent3d { width: size, height: size, depth_or_array_layers: 1 },
        TextureDimension::D2,
        data,
        TextureFormat::Rgba8UnormSrgb,
        RenderAssetUsages::default(),
    );
    image.sampler = ImageSampler::Descriptor(ImageSamplerDescriptor {
        address_mode_u: ImageAddressMode::Repeat,
        address_mode_v: ImageAddressMode::Repeat,
        anisotropy_clamp: 1,
        ..ImageSamplerDescriptor::linear()
    });
    image
}

fn lerp3(a: [f32; 3], b: [f32; 3], t: f32) -> [f32; 3] {
    [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t]
}

/// Square ceramic tiles with grout (one tile per texture repeat).
fn tile_texture() -> Image {
    make_image(256, |u, v| {
        let grout = u < 0.02 || u > 0.98 || v < 0.02 || v > 0.98;
        if grout {
            return [0.55, 0.55, 0.53];
        }
        let n = fbm(u, v, 4, 11) * 0.06 + fbm(u, v, 16, 12) * 0.03;
        [0.86 - n, 0.86 - n, 0.84 - n]
    })
}

/// Floor boards: planks of varying tone with grain lines and seams (several planks per repeat).
fn boards_texture() -> Image {
    make_image(512, |u, v| {
        let planks = 4.0;
        let row = (v * planks).floor();
        let offset = hash(row as i32, 0, 3) * 0.7;
        let along = (u + offset).fract();
        let seam = (v * planks).fract() < 0.03 || along < 0.006;
        let tone = 0.85 + hash(row as i32, (along * 2.0) as i32, 5) * 0.25;
        let grain = (fbm(u * 0.25, v, 8, 7) * 40.0 + v * planks * 9.0).sin() * 0.5 + 0.5;
        let base = lerp3([0.50, 0.33, 0.19], [0.62, 0.43, 0.26], grain * 0.6 + fbm(u, v, 8, 9) * 0.4);
        let c = [base[0] * tone, base[1] * tone, base[2] * tone];
        if seam { [c[0] * 0.45, c[1] * 0.45, c[2] * 0.45] } else { c }
    })
}

/// Wood grain for furniture.
fn wood_texture(light: bool) -> Image {
    make_image(256, move |u, v| {
        let grain = (fbm(u, v * 0.3, 4, 21) * 30.0 + u * 14.0).sin() * 0.5 + 0.5;
        let (a, b) = if light { ([0.55, 0.37, 0.21], [0.70, 0.50, 0.31]) } else { ([0.25, 0.15, 0.08], [0.36, 0.23, 0.13]) };
        lerp3(a, b, grain * 0.7 + fbm(u, v, 8, 22) * 0.3)
    })
}

fn noise_texture(base: [f32; 3], amount: f32, scale: i32, seed: u32) -> Image {
    make_image(256, move |u, v| {
        let n = (fbm(u, v, scale, seed) - 0.5) * amount;
        [base[0] + n, base[1] + n, base[2] + n]
    })
}

/// Woven fabric: fine crossing threads.
fn fabric_texture(base: [f32; 3]) -> Image {
    make_image(256, move |u, v| {
        let warp = ((u * 128.0 * std::f32::consts::TAU).sin() * 0.5 + 0.5) * 0.08;
        let weft = ((v * 128.0 * std::f32::consts::TAU).sin() * 0.5 + 0.5) * 0.08;
        let n = fbm(u, v, 8, 31) * 0.08;
        let k = 1.0 - warp - weft + n;
        [base[0] * k, base[1] * k, base[2] * k]
    })
}

/// Rug: a woven border pattern.
fn rug_texture() -> Image {
    make_image(256, |u, v| {
        let edge = u.min(1.0 - u).min(v.min(1.0 - v));
        let stripe = (edge * 40.0).floor() as i32 % 3;
        let base = if edge < 0.12 {
            [[0.55, 0.15, 0.12], [0.85, 0.7, 0.4], [0.2, 0.25, 0.4]][stripe as usize]
        } else {
            let d = ((u - 0.5).abs() + (v - 0.5).abs()) * 12.0;
            if (d as i32) % 2 == 0 { [0.62, 0.2, 0.16] } else { [0.72, 0.55, 0.32] }
        };
        let n = fbm(u, v, 32, 41) * 0.12;
        [base[0] - n, base[1] - n, base[2] - n]
    })
}

/// A little landscape: sky, sun, two rows of hills, a path.
fn painting_hills() -> Image {
    make_image(256, |u, v| {
        let sky = lerp3([0.55, 0.75, 0.95], [0.95, 0.85, 0.65], v);
        let sun = ((u - 0.72).powi(2) + (v - 0.28).powi(2)).sqrt() < 0.08;
        let far = v > 0.55 + 0.06 * (u * 9.0).sin();
        let near = v > 0.7 + 0.08 * (u * 5.0 + 1.0).cos();
        let path = near && (u - 0.5 - (1.0 - v) * 0.6).abs() < 0.04 + (v - 0.7) * 0.2;
        let n = fbm(u, v, 16, 51) * 0.1;
        let c = if path {
            [0.8, 0.7, 0.5]
        } else if near {
            [0.25 + n, 0.5 + n, 0.2]
        } else if far {
            [0.35 + n, 0.55 + n, 0.45]
        } else if sun {
            [1.0, 0.95, 0.7]
        } else {
            sky
        };
        frame(u, v, c)
    })
}

/// The sea at dusk with a sailing boat.
fn painting_sea() -> Image {
    make_image(256, |u, v| {
        let horizon = 0.55;
        let mut c = if v < horizon { lerp3([0.25, 0.3, 0.6], [0.95, 0.55, 0.35], v / horizon) } else { lerp3([0.15, 0.3, 0.45], [0.05, 0.15, 0.3], (v - horizon) / (1.0 - horizon)) };
        if v > horizon {
            let wave = ((u * 40.0 + v * 90.0).sin() * 0.5 + 0.5) * 0.08;
            c = [c[0] + wave, c[1] + wave, c[2] + wave];
        }
        let hull = v > 0.5 && v < 0.56 && (u - 0.35).abs() < 0.08 - (v - 0.5) * 0.6;
        let sail = v > 0.3 && v < 0.5 && u > 0.35 && u < 0.35 + (v - 0.3) * 0.5;
        if hull {
            c = [0.25, 0.15, 0.1];
        } else if sail {
            c = [0.95, 0.92, 0.85];
        }
        frame(u, v, c)
    })
}

/// Flowers in a vase.
fn painting_flowers() -> Image {
    make_image(256, |u, v| {
        let mut c = lerp3([0.85, 0.8, 0.65], [0.7, 0.62, 0.5], v);
        let vase = v > 0.6 && (u - 0.5).abs() < 0.1 + (v - 0.6) * 0.2;
        if vase {
            c = [0.3, 0.45, 0.65];
        }
        for (i, (x, y)) in [(0.4, 0.3), (0.5, 0.22), (0.6, 0.32), (0.45, 0.42), (0.57, 0.45)].iter().enumerate() {
            let d = ((u - x).powi(2) + (v - y).powi(2)).sqrt();
            if d < 0.07 {
                c = [[0.9, 0.3, 0.3], [0.95, 0.8, 0.2], [0.85, 0.45, 0.7], [0.95, 0.6, 0.25], [0.9, 0.9, 0.9]][i];
                if d < 0.025 {
                    c = [0.5, 0.35, 0.1];
                }
            } else if v > *y && v < 0.62 && (u - x - (v - y) * (0.5 - x)).abs() < 0.006 {
                c = [0.2, 0.45, 0.2];
            }
        }
        frame(u, v, c)
    })
}

/// A white mat around a painting.
fn frame(u: f32, v: f32, c: [f32; 3]) -> [f32; 3] {
    if u < 0.06 || u > 0.94 || v < 0.06 || v > 0.94 { [0.93, 0.91, 0.86] } else { c }
}

pub fn build(images: &mut Assets<Image>, materials: &mut Assets<StandardMaterial>, assets: &AssetServer) -> Materials {
    let mut tex = |img: Image| images.add(img);
    let plaster = tex(noise_texture([0.92, 0.88, 0.80], 0.05, 16, 1));
    let wood_light = tex(wood_texture(true));
    let wood_dark = tex(wood_texture(false));
    let stone = tex(noise_texture([0.30, 0.30, 0.32], 0.18, 32, 2));
    let fabric = tex(fabric_texture([0.33, 0.46, 0.60]));
    let bed = tex(fabric_texture([0.82, 0.42, 0.45]));
    let cardboard = tex(noise_texture([0.66, 0.50, 0.32], 0.1, 32, 3));
    let rug = tex(rug_texture());
    let tiles_img = tex(tile_texture());
    let boards_img = tex(boards_texture());
    let grass_img = tex(noise_texture([0.30, 0.52, 0.22], 0.2, 32, 5));
    let curtain = tex(fabric_texture([0.86, 0.78, 0.62]));
    let leaf = tex(noise_texture([0.2, 0.45, 0.18], 0.15, 16, 6));
    let tiles_small = tiles_img.clone();
    let hills = tex(painting_hills());
    let sea = tex(painting_sea());
    let flowers = tex(painting_flowers());

    let mut add = |color: Color, texture: Option<Handle<Image>>, rough: f32, metal: f32, scale: f32| {
        materials.add(StandardMaterial {
            base_color: color,
            base_color_texture: texture,
            perceptual_roughness: rough,
            metallic: metal,
            uv_transform: Affine2::from_scale(Vec2::splat(scale)),
            ..default()
        })
    };
    let white = Color::WHITE;
    let mut map = HashMap::new();
    map.insert(Mat::Wall, add(white, Some(plaster), 0.92, 0.0, 0.6));
    map.insert(Mat::Wood, add(white, Some(wood_light), 0.55, 0.0, 1.6));
    map.insert(Mat::DarkWood, add(white, Some(wood_dark), 0.5, 0.0, 1.6));
    map.insert(Mat::CabinetPaint, add(Color::srgb(0.62, 0.70, 0.64), None, 0.45, 0.0, 1.0));
    map.insert(Mat::Stone, add(white, Some(stone), 0.25, 0.0, 1.2));
    map.insert(Mat::Steel, add(Color::srgb(0.80, 0.81, 0.83), None, 0.28, 1.0, 1.0));
    map.insert(Mat::DarkSteel, add(Color::srgb(0.18, 0.18, 0.19), None, 0.35, 0.9, 1.0));
    map.insert(Mat::Enamel, add(Color::srgb(0.94, 0.94, 0.92), None, 0.2, 0.0, 1.0));
    map.insert(
        Mat::Glass,
        materials.add(StandardMaterial {
            base_color: Color::srgba(0.08, 0.08, 0.09, 1.0),
            perceptual_roughness: 0.05,
            reflectance: 0.8,
            ..default()
        }),
    );
    let mut add2 = |color: Color, rough: f32| materials.add(StandardMaterial { base_color: color, perceptual_roughness: rough, ..default() });
    map.insert(Mat::Ceramic, add2(Color::srgb(0.95, 0.95, 0.93), 0.12));
    map.insert(Mat::Mug, add2(Color::srgb(0.20, 0.45, 0.70), 0.15));
    map.insert(Mat::Pillow, add2(Color::srgb(0.96, 0.94, 0.90), 0.9));
    map.insert(Mat::Interior, add2(Color::srgb(0.85, 0.83, 0.78), 0.8));
    map.insert(Mat::Screen, add2(Color::srgb(0.02, 0.02, 0.03), 0.08));
    map.insert(Mat::Apple, add2(Color::srgb(0.75, 0.08, 0.06), 0.35));
    map.insert(Mat::Orange, add2(Color::srgb(0.95, 0.5, 0.08), 0.5));
    map.insert(Mat::Bread, add2(Color::srgb(0.78, 0.52, 0.25), 0.85));
    map.insert(Mat::Tablecloth, add2(Color::srgb(0.8, 0.22, 0.2), 0.95));
    map.insert(Mat::Towel, add2(Color::srgb(0.35, 0.6, 0.78), 0.98));
    map.insert(Mat::Cable, add2(Color::srgb(0.06, 0.06, 0.07), 0.45));
    map.insert(Mat::Sheet, add2(Color::srgb(0.88, 0.9, 0.96), 0.9));
    map.insert(
        Mat::Sky,
        materials.add(StandardMaterial {
            base_color: Color::srgb(0.75, 0.88, 1.0),
            emissive: LinearRgba::rgb(2.5, 3.0, 3.6),
            unlit: true,
            ..default()
        }),
    );
    let mut add3 = |texture: Handle<Image>, rough: f32, scale: f32| {
        materials.add(StandardMaterial {
            base_color_texture: Some(texture),
            perceptual_roughness: rough,
            uv_transform: Affine2::from_scale(Vec2::splat(scale)),
            ..default()
        })
    };
    map.insert(Mat::Fabric, add3(fabric, 0.95, 4.0));
    map.insert(Mat::Bed, add3(bed, 0.95, 3.0));
    map.insert(Mat::Cardboard, add3(cardboard, 0.9, 2.0));
    map.insert(Mat::Rug, add3(rug, 0.98, 1.0)); // the rug mesh gets 0..1 UVs (one pattern per rug)
    map.insert(Mat::Curtain, add3(curtain, 0.95, 3.0));
    map.insert(Mat::Leaf, add3(leaf, 0.7, 3.0));
    for (m, t) in [(Mat::PaintingHills, hills), (Mat::PaintingSea, sea), (Mat::PaintingFlowers, flowers)] {
        map.insert(m, add3(t, 0.6, 1.0));
    }


    map.insert(Mat::Backsplash, materials.add(StandardMaterial { base_color_texture: Some(tiles_small), base_color: Color::srgb(0.85, 0.93, 0.95), perceptual_roughness: 0.15, uv_transform: Affine2::from_scale(Vec2::splat(1.0 / 0.15)), ..default() }));
    map.insert(Mat::Terracotta, materials.add(StandardMaterial { base_color: Color::srgb(0.72, 0.38, 0.22), perceptual_roughness: 0.85, ..default() }));
    Materials {
        map,
        tiles: materials.add(StandardMaterial { base_color_texture: Some(tiles_img), perceptual_roughness: 0.3, uv_transform: Affine2::from_scale(Vec2::splat(1.0 / 0.4)), ..default() }),
        boards: materials.add(StandardMaterial { base_color_texture: Some(boards_img), perceptual_roughness: 0.5, uv_transform: Affine2::from_scale(Vec2::splat(1.0 / 1.2)), ..default() }),
        // Bedroom carpet: a real CC0 fabric scan (ambientCG Fabric034, assets/textures), one tile per metre.
        outline: None,
        carpet: materials.add(StandardMaterial {
            base_color_texture: Some(assets.load("textures/carpet_color.jpg")),
            normal_map_texture: Some(assets.load("textures/carpet_normal.jpg")),
            base_color: Color::srgb(0.92, 0.9, 0.87),
            perceptual_roughness: 0.95,
            uv_transform: Affine2::from_scale(Vec2::splat(1.0)),
            ..default()
        }),
        grass: materials.add(StandardMaterial { base_color_texture: Some(grass_img), perceptual_roughness: 0.95, uv_transform: Affine2::from_scale(Vec2::splat(0.5)), ..default() }),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn textures_tile_seamlessly() {
        // The fractal noise wraps: the left edge matches the right edge.
        for i in 0..16 {
            let v = i as f32 / 16.0;
            assert!((fbm(0.0, v, 4, 1) - fbm(1.0, v, 4, 1)).abs() < 1e-4);
        }
        let img = tile_texture();
        assert_eq!(img.data.as_ref().map(|d| d.len()), Some(256 * 256 * 4));
    }
}
