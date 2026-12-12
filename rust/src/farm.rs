//! Fields, crops and the grain market. Ported from `ALIFarmField` and the farm parts of `ALIGameState`:
//! each field is a grid of 2 m patches that go Grass -> Plowed (plough) -> Sown (seeder) -> Sprout -> Growing
//! -> Ripe (time) -> Stubble (harvester gives grain) -> Plowed again. Ripe wheat left too long withers and
//! then gives only 40 % of the grain.

use bevy::asset::RenderAssetUsages;
use bevy::mesh::{Indices, PrimitiveTopology};
use bevy::prelude::*;

use crate::noise::rand01;
use crate::valley::{self, CELL, Rect2, Terrain};

pub const GROWTH_SECONDS: f32 = 480.0;
pub const RIPE_HOLD_SECONDS: f32 = 720.0;
pub const YIELD_PER_CELL: u32 = 25;
pub const WITHERED_YIELD_FRACTION: f32 = 0.4;
pub const SEED_COST: i64 = 3;
pub const GRAIN_PRICE_PER_KG: f32 = 0.5;
/// Real seconds per in-game hour (a day is 24 minutes).
pub const SECONDS_PER_HOUR: f64 = 60.0;

#[derive(Clone, Copy, PartialEq, Eq, Debug, Hash)]
pub enum CellState {
    Grass,
    Plowed,
    Sown,
    Sprout,
    Growing,
    Ripe,
    Stubble,
    Withered,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub enum Tool {
    #[default]
    Plough,
    Seeder,
    Harvester,
}

impl Tool {
    pub fn next(self) -> Self {
        match self {
            Tool::Plough => Tool::Seeder,
            Tool::Seeder => Tool::Harvester,
            Tool::Harvester => Tool::Plough,
        }
    }
    pub fn name(self) -> &'static str {
        match self {
            Tool::Plough => "Plug",
            Tool::Seeder => "Semănătoare",
            Tool::Harvester => "Combină (recoltare)",
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct Cell {
    pub state: CellState,
    /// 0..1 from sowing to ripe, then on past 1 while ripe (withers at `WITHER_AT`).
    pub progress: f32,
}

const SPROUT_AT: f32 = 0.12;
const GROWING_AT: f32 = 0.45;
const WITHER_AT: f32 = 1.0 + RIPE_HOLD_SECONDS / GROWTH_SECONDS;

/// What a tool did to a cell.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Worked {
    Changed,
    Harvested(u32),
}

impl Cell {
    pub const fn new() -> Self {
        Self {
            state: CellState::Grass,
            progress: 0.0,
        }
    }

    pub fn would_work(&self, tool: Tool) -> bool {
        use CellState::*;
        match tool {
            Tool::Plough => matches!(self.state, Grass | Stubble | Withered),
            Tool::Seeder => self.state == Plowed,
            Tool::Harvester => matches!(self.state, Ripe | Withered),
        }
    }

    pub fn apply(&mut self, tool: Tool) -> Option<Worked> {
        if !self.would_work(tool) {
            return None;
        }
        let before = self.state;
        self.progress = 0.0;
        Some(match tool {
            Tool::Plough => {
                self.state = CellState::Plowed;
                Worked::Changed
            }
            Tool::Seeder => {
                self.state = CellState::Sown;
                Worked::Changed
            }
            Tool::Harvester => {
                self.state = CellState::Stubble;
                let kg = if before == CellState::Withered {
                    ((YIELD_PER_CELL as f32 * WITHERED_YIELD_FRACTION).round() as u32).max(1)
                } else {
                    YIELD_PER_CELL
                };
                Worked::Harvested(kg)
            }
        })
    }

    /// Advance growth by `seconds`. Returns whether the visible state changed.
    pub fn grow(&mut self, seconds: f32) -> bool {
        use CellState::*;
        if !matches!(self.state, Sown | Sprout | Growing | Ripe) {
            return false;
        }
        self.progress += seconds / GROWTH_SECONDS;
        let next = match self.progress {
            p if p >= WITHER_AT => Withered,
            p if p >= 1.0 => Ripe,
            p if p >= GROWING_AT => Growing,
            p if p >= SPROUT_AT => Sprout,
            _ => Sown,
        };
        let changed = next != self.state;
        self.state = next;
        changed
    }
}

pub struct Field {
    pub rect: Rect2,
    pub height: f32,
    pub cells_x: usize,
    pub cells_z: usize,
    pub cells: Vec<Cell>,
}

impl Field {
    pub fn new(rect: Rect2, height: f32) -> Self {
        let size = rect.max - rect.min;
        let cells_x = (size.x / CELL).round() as usize;
        let cells_z = (size.y / CELL).round() as usize;
        Self {
            rect,
            height,
            cells_x,
            cells_z,
            cells: vec![Cell::new(); cells_x * cells_z],
        }
    }

    pub fn cell_index(&self, p: Vec2) -> Option<usize> {
        if !self.rect.contains(p) {
            return None;
        }
        let local = (p - self.rect.min) / CELL;
        let (ix, iz) = (local.x as usize, local.y as usize);
        (ix < self.cells_x && iz < self.cells_z).then_some(iz * self.cells_x + ix)
    }

    pub fn cell_center(&self, index: usize) -> Vec2 {
        let (ix, iz) = (index % self.cells_x, index / self.cells_x);
        self.rect.min + Vec2::new(ix as f32 + 0.5, iz as f32 + 0.5) * CELL
    }

    pub fn count(&self, state: CellState) -> usize {
        self.cells.iter().filter(|c| c.state == state).count()
    }
}

#[derive(Clone, Copy, Default, Debug)]
pub struct WorkStats {
    pub plowed: u32,
    pub sown: u32,
    pub harvested_kg: u32,
}

#[derive(Resource)]
pub struct Farm {
    pub fields: Vec<Field>,
    /// Running totals of work done (missions and combos count from these).
    pub stats: WorkStats,
    /// Cells whose look must be rebuilt: (field, cell).
    pub dirty: Vec<(usize, usize)>,
    pub growth_timer: f32,
}

impl Farm {
    pub fn new(terrain: &Terrain) -> Self {
        let fields = valley::field_rects()
            .into_iter()
            .map(|r| Field::new(r, terrain.height_at(r.center())))
            .collect();
        Self {
            fields,
            stats: WorkStats::default(),
            dirty: Vec::new(),
            growth_timer: 0.0,
        }
    }

    pub fn field_at(&self, p: Vec2) -> Option<usize> {
        self.fields.iter().position(|f| f.rect.contains(p))
    }

    pub fn would_work(&self, p: Vec2, tool: Tool) -> bool {
        self.field_at(p)
            .and_then(|fi| {
                self.fields[fi]
                    .cell_index(p)
                    .map(|ci| self.fields[fi].cells[ci].would_work(tool))
            })
            .unwrap_or(false)
    }

    pub fn apply_at(&mut self, p: Vec2, tool: Tool) -> Option<Worked> {
        let fi = self.field_at(p)?;
        let ci = self.fields[fi].cell_index(p)?;
        let worked = self.fields[fi].cells[ci].apply(tool)?;
        self.dirty.push((fi, ci));
        match worked {
            Worked::Harvested(kg) => self.stats.harvested_kg += kg,
            Worked::Changed if tool == Tool::Plough => self.stats.plowed += 1,
            Worked::Changed => self.stats.sown += 1,
        }
        Some(worked)
    }

    /// Mission setup: put a whole field into one state.
    pub fn set_field(&mut self, field: usize, state: CellState, progress: f32) {
        for (ci, cell) in self.fields[field].cells.iter_mut().enumerate() {
            *cell = Cell { state, progress };
            self.dirty.push((field, ci));
        }
    }

    pub fn grow_all(&mut self, seconds: f32) {
        for (fi, field) in self.fields.iter_mut().enumerate() {
            for (ci, cell) in field.cells.iter_mut().enumerate() {
                if cell.grow(seconds) {
                    self.dirty.push((fi, ci));
                }
            }
        }
    }

    /// Demo helper: the whole field becomes ripe wheat.
    pub fn ripen_all_cells(&mut self, field: usize) {
        for (ci, cell) in self.fields[field].cells.iter_mut().enumerate() {
            *cell = Cell {
                state: CellState::Ripe,
                progress: 1.0,
            };
            self.dirty.push((field, ci));
        }
    }

    /// Debug (UE console `LIRipenFields`): every sown or growing cell becomes ripe now.
    pub fn ripen_all(&mut self) {
        for (fi, field) in self.fields.iter_mut().enumerate() {
            for (ci, cell) in field.cells.iter_mut().enumerate() {
                if matches!(
                    cell.state,
                    CellState::Sown | CellState::Sprout | CellState::Growing
                ) {
                    cell.progress = 1.0;
                    cell.state = CellState::Ripe;
                    self.dirty.push((fi, ci));
                }
            }
        }
    }
}

/// Money, the silo and the clock (the farm half of `ALIGameState`).
#[derive(Resource)]
pub struct Economy {
    /// Can dip below zero: seed is given on credit when the farm is broke.
    pub coins: i64,
    pub silo_kg: u32,
    /// All grain ever unloaded into the silo (delivery missions count from it).
    pub delivered_kg: u32,
    pub total_hours: f64,
}

impl Default for Economy {
    fn default() -> Self {
        Self {
            coins: 150,
            silo_kg: 0,
            delivered_kg: 0,
            total_hours: 7.0,
        }
    }
}

impl Economy {
    pub fn day(&self) -> i32 {
        1 + (self.total_hours / 24.0).floor() as i32
    }
    pub fn hour_of_day(&self) -> f32 {
        (self.total_hours % 24.0) as f32
    }
    pub fn grain_value(&self, kg: u32) -> i64 {
        (kg as f32 * GRAIN_PRICE_PER_KG * market_multiplier(self.day())).floor() as i64
    }
    pub fn sell_silo(&mut self) -> i64 {
        let earned = self.grain_value(self.silo_kg);
        self.coins = self.coins.max(0) + earned;
        self.silo_kg = 0;
        earned
    }
    pub fn trend(&self) -> &'static str {
        let today = market_multiplier(self.day());
        let tomorrow = market_multiplier(self.day() + 1);
        if tomorrow > today * 1.05 {
            "crește mâine"
        } else if tomorrow < today * 0.95 {
            "scade mâine"
        } else {
            "stabil mâine"
        }
    }
}

/// A slow swell over a few days plus a daily wobble: some days are clearly worth waiting for.
pub fn market_multiplier(day: i32) -> f32 {
    let swell = (day as f32 * 0.9 + 0.6).sin() * 0.2;
    let wobble = (rand01(day as i64 * 7919 + 1237) * 2.0 - 1.0) * 0.14;
    (1.0 + swell + wobble).clamp(0.65, 1.4)
}

// ---------------------------------------------------------------------------------------------
// Bevy side: growth timer and the look of every patch.
// ---------------------------------------------------------------------------------------------

pub struct FarmPlugin;

impl Plugin for FarmPlugin {
    fn build(&self, app: &mut App) {
        app.init_resource::<Economy>()
            .add_systems(Startup, spawn_fields)
            .add_systems(Update, (tick_clock_and_growth, refresh_cells).chain());
    }
}

#[derive(Resource)]
struct FarmLook {
    soil: [Handle<StandardMaterial>; 3],  // plowed, sown, stubble
    plant: [Handle<StandardMaterial>; 4], // green, golden, stubble, withered
    entities: Vec<Vec<(Entity, Entity)>>, // per field, per cell: (soil tile, plants)
}

fn spawn_fields(
    mut commands: Commands,
    terrain: Res<Terrain>,
    mut meshes: ResMut<Assets<Mesh>>,
    mut materials: ResMut<Assets<StandardMaterial>>,
) {
    let farm = Farm::new(&terrain);
    let tile = meshes.add(Plane3d::default().mesh().size(CELL, CELL));
    let plants = meshes.add(wheat_patch_mesh());
    let mat = |materials: &mut Assets<StandardMaterial>, r: f32, g: f32, b: f32, rough: f32| {
        materials.add(StandardMaterial {
            base_color: Color::srgb(r, g, b),
            perceptual_roughness: rough,
            ..default()
        })
    };
    let soil = [
        mat(&mut materials, 0.30, 0.21, 0.13, 0.95),
        mat(&mut materials, 0.26, 0.18, 0.11, 0.95),
        mat(&mut materials, 0.55, 0.47, 0.30, 0.95),
    ];
    let plant = [
        mat(&mut materials, 0.30, 0.62, 0.16, 0.7),
        mat(&mut materials, 0.90, 0.74, 0.30, 0.6),
        mat(&mut materials, 0.78, 0.68, 0.42, 0.8),
        mat(&mut materials, 0.48, 0.42, 0.33, 0.9),
    ];

    let mut entities = Vec::new();
    for field in &farm.fields {
        let mut row = Vec::new();
        for ci in 0..field.cells.len() {
            let c = field.cell_center(ci);
            let tile_e = commands
                .spawn((
                    Mesh3d(tile.clone()),
                    MeshMaterial3d(soil[0].clone()),
                    Transform::from_xyz(c.x, field.height + 0.03, c.y),
                    Visibility::Hidden,
                ))
                .id();
            // A little turn per patch so the rows of stalks do not look stamped.
            let turn = Quat::from_rotation_y((ci % 4) as f32 * std::f32::consts::FRAC_PI_2);
            let plant_e = commands
                .spawn((
                    Mesh3d(plants.clone()),
                    MeshMaterial3d(plant[0].clone()),
                    Transform::from_xyz(c.x, field.height, c.y).with_rotation(turn),
                    Visibility::Hidden,
                ))
                .id();
            row.push((tile_e, plant_e));
        }
        entities.push(row);
    }
    commands.insert_resource(FarmLook {
        soil,
        plant,
        entities,
    });
    commands.insert_resource(farm);
}

fn tick_clock_and_growth(
    time: Res<Time>,
    mut farm: ResMut<Farm>,
    mut economy: ResMut<Economy>,
    keys: Res<ButtonInput<KeyCode>>,
) {
    // F8 runs time 20x faster (a debug helper, like the UE console commands).
    let speed = if keys.pressed(KeyCode::F8) { 20.0 } else { 1.0 };
    let dt = time.delta_secs() * speed;
    economy.total_hours += dt as f64 / SECONDS_PER_HOUR;
    if keys.just_pressed(KeyCode::F9) {
        farm.ripen_all();
    }
    // Growth runs on a 1 s step like the UE timer.
    farm.growth_timer += dt;
    if farm.growth_timer >= 1.0 {
        let step = farm.growth_timer;
        farm.growth_timer = 0.0;
        farm.grow_all(step);
    }
}

fn refresh_cells(
    mut farm: ResMut<Farm>,
    look: Res<FarmLook>,
    mut query: Query<(
        &mut Transform,
        &mut Visibility,
        &mut MeshMaterial3d<StandardMaterial>,
    )>,
) {
    if farm.dirty.is_empty() {
        return;
    }
    let dirty = std::mem::take(&mut farm.dirty);
    for (fi, ci) in dirty {
        let state = farm.fields[fi].cells[ci].state;
        let (tile_e, plant_e) = look.entities[fi][ci];
        use CellState::*;
        let soil = match state {
            Grass => None,
            Plowed => Some(0),
            Sown | Sprout | Growing | Ripe | Withered => Some(1),
            Stubble => Some(2),
        };
        if let Ok((_, mut vis, mut mat)) = query.get_mut(tile_e) {
            *vis = if soil.is_some() {
                Visibility::Visible
            } else {
                Visibility::Hidden
            };
            if let Some(i) = soil {
                mat.0 = look.soil[i].clone();
            }
        }
        // (height scale, material, lean) of the stalks.
        let plant = match state {
            Sprout => Some((0.22, 0, 0.0)),
            Growing => Some((0.75, 0, 0.0)),
            Ripe => Some((1.0, 1, 0.0)),
            Stubble => Some((0.14, 2, 0.0)),
            Withered => Some((0.7, 3, 0.35)),
            _ => None,
        };
        if let Ok((mut tf, mut vis, mut mat)) = query.get_mut(plant_e) {
            *vis = if plant.is_some() {
                Visibility::Visible
            } else {
                Visibility::Hidden
            };
            if let Some((scale, m, lean)) = plant {
                mat.0 = look.plant[m].clone();
                tf.scale = Vec3::new(1.0, scale, 1.0);
                let yaw = (ci % 4) as f32 * std::f32::consts::FRAC_PI_2;
                tf.rotation = Quat::from_rotation_y(yaw) * Quat::from_rotation_x(lean);
            }
        }
    }
}

/// One 2 m patch of wheat: 49 thin stalks with a fatter ear on top, 1.05 m tall at full scale.
fn wheat_patch_mesh() -> Mesh {
    let mut positions: Vec<[f32; 3]> = Vec::new();
    let mut normals: Vec<[f32; 3]> = Vec::new();
    let mut indices: Vec<u32> = Vec::new();
    let mut add_box = |center: Vec3, half: Vec3| {
        let faces = [
            (Vec3::X, Vec3::Y, Vec3::Z),
            (-Vec3::X, Vec3::Y, -Vec3::Z),
            (Vec3::Z, Vec3::Y, -Vec3::X),
            (-Vec3::Z, Vec3::Y, Vec3::X),
            (Vec3::Y, Vec3::Z, Vec3::X),
        ];
        for (n, up, right) in faces {
            let base = positions.len() as u32;
            let c = center + n * half;
            let u = up * half;
            let r = right * half;
            for corner in [c - r - u, c + r - u, c + r + u, c - r + u] {
                positions.push(corner.to_array());
                normals.push(n.to_array());
            }
            // Wind so the face points along n (counter-clockwise seen from outside).
            if n.dot(r.cross(u)) > 0.0 {
                indices.extend_from_slice(&[base, base + 1, base + 2, base, base + 2, base + 3]);
            } else {
                indices.extend_from_slice(&[base, base + 2, base + 1, base, base + 3, base + 2]);
            }
        }
    };
    let n = 7;
    for iz in 0..n {
        for ix in 0..n {
            let seed = (iz * n + ix) as i64;
            let jitter = Vec2::new(rand01(seed * 3 + 1) - 0.5, rand01(seed * 3 + 2) - 0.5) * 0.18;
            let p = (Vec2::new(ix as f32 + 0.5, iz as f32 + 0.5) / n as f32 - 0.5) * CELL * 0.94
                + jitter;
            let h = 0.85 + rand01(seed * 3 + 3) * 0.2;
            add_box(
                Vec3::new(p.x, h * 0.5, p.y),
                Vec3::new(0.025, h * 0.5, 0.025),
            );
            add_box(Vec3::new(p.x, h + 0.05, p.y), Vec3::new(0.05, 0.1, 0.05));
        }
    }
    Mesh::new(
        PrimitiveTopology::TriangleList,
        RenderAssetUsages::default(),
    )
    .with_inserted_attribute(Mesh::ATTRIBUTE_POSITION, positions)
    .with_inserted_attribute(Mesh::ATTRIBUTE_NORMAL, normals)
    .with_inserted_indices(Indices::U32(indices))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn full_crop_cycle() {
        let mut c = Cell::new();
        assert_eq!(c.apply(Tool::Seeder), None, "cannot sow grass");
        assert_eq!(c.apply(Tool::Plough), Some(Worked::Changed));
        assert_eq!(c.apply(Tool::Seeder), Some(Worked::Changed));
        assert_eq!(c.apply(Tool::Harvester), None, "nothing to harvest yet");
        c.grow(GROWTH_SECONDS * 0.2);
        assert_eq!(c.state, CellState::Sprout);
        c.grow(GROWTH_SECONDS * 0.5);
        assert_eq!(c.state, CellState::Growing);
        c.grow(GROWTH_SECONDS * 0.3);
        assert_eq!(c.state, CellState::Ripe);
        assert_eq!(
            c.apply(Tool::Harvester),
            Some(Worked::Harvested(YIELD_PER_CELL))
        );
        assert_eq!(c.state, CellState::Stubble);
        assert_eq!(c.apply(Tool::Plough), Some(Worked::Changed));
    }

    #[test]
    fn ripe_wheat_withers() {
        let mut c = Cell {
            state: CellState::Sown,
            progress: 0.0,
        };
        c.grow(GROWTH_SECONDS + RIPE_HOLD_SECONDS + 1.0);
        assert_eq!(c.state, CellState::Withered);
        assert_eq!(c.apply(Tool::Harvester), Some(Worked::Harvested(10)));
    }

    #[test]
    fn market_and_selling() {
        for day in 1..200 {
            assert!((0.65..=1.4).contains(&market_multiplier(day)));
        }
        let mut e = Economy {
            coins: -5,
            silo_kg: 1000,
            delivered_kg: 0,
            total_hours: 0.0,
        };
        let value = e.grain_value(1000);
        assert_eq!(e.sell_silo(), value);
        assert_eq!(
            e.coins, value,
            "debt is forgiven on a sale, like the UE version"
        );
        assert_eq!(e.silo_kg, 0);
    }

    #[test]
    fn four_fields_of_100_cells() {
        let farm = Farm::new(&Terrain::generate());
        assert_eq!(farm.fields.len(), 4);
        assert!(farm.fields.iter().all(|f| f.cells.len() == 100));
        let f = &farm.fields[0];
        assert_eq!(f.cell_index(f.cell_center(37)), Some(37));
    }
}
