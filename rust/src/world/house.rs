//! The house layout and its collision. Three rooms (kitchen, bedroom, living room) and a garden, at human
//! scale in metres, so the 12 cm mouse sees giant furniture.
//!
//! `Level` holds two things built together: collision boxes (`boxes`, axis-aligned) and the visual parts
//! (`parts`) that `objects.rs` turns into meshes. Every solid part is also a collider, so what you see is
//! what you bump into. Decor parts (food, handles, burners...) have no collision.

use bevy::prelude::*;

use super::materials::Mat;

pub const WALL_HEIGHT: f32 = 2.6;
pub const WALL_T: f32 = 0.2;
pub const DOOR_HEIGHT: f32 = 2.1;
/// The mouse hole in the south wall: centre x and size.
pub const HOLE_X: f32 = 3.0;
pub const HOLE_W: f32 = 0.34;
pub const HOLE_H: f32 = 0.26;
/// Where loot must be brought (just inside the hole) and where a caught mouse starts again (garden).
pub const NEST: Vec2 = Vec2::new(HOLE_X, 5.55);
pub const GARDEN_START: Vec2 = Vec2::new(HOLE_X, 8.5);

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Aabb {
    pub min: Vec3,
    pub max: Vec3,
}

impl Aabb {
    pub fn new(min: Vec3, max: Vec3) -> Self {
        Self { min, max }
    }
    /// Box standing on height `y0`: centre (x, z), size (sx, sz), top at `y1`.
    pub fn block(x: f32, z: f32, sx: f32, sz: f32, y0: f32, y1: f32) -> Self {
        Self::new(Vec3::new(x - sx * 0.5, y0, z - sz * 0.5), Vec3::new(x + sx * 0.5, y1, z + sz * 0.5))
    }
    pub fn overlaps(&self, o: &Aabb) -> bool {
        self.min.x < o.max.x && self.max.x > o.min.x && self.min.y < o.max.y && self.max.y > o.min.y && self.min.z < o.max.z && self.max.z > o.min.z
    }
    pub fn contains_xz(&self, p: Vec2) -> bool {
        p.x > self.min.x && p.x < self.max.x && p.y > self.min.z && p.y < self.max.z
    }
    pub fn contains(&self, p: Vec3) -> bool {
        self.contains_xz(p.xz()) && p.y > self.min.y && p.y < self.max.y
    }
    pub fn center(&self) -> Vec3 {
        (self.min + self.max) * 0.5
    }
    pub fn size(&self) -> Vec3 {
        self.max - self.min
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Room {
    Outside,
    Kitchen,
    Bedroom,
    Living,
}

impl Room {
    pub fn name(self) -> &'static str {
        match self {
            Room::Outside => "grădină",
            Room::Kitchen => "bucătărie",
            Room::Bedroom => "dormitor",
            Room::Living => "sufragerie",
        }
    }
}

pub fn room_at(p: Vec2) -> Room {
    if p.x.abs() > 8.0 || p.y.abs() > 6.0 {
        Room::Outside
    } else if p.x > 0.0 {
        Room::Living
    } else if p.y < 0.0 {
        Room::Kitchen
    } else {
        Room::Bedroom
    }
}

/// The doorway between two rooms, as two points: one on each side (from `a`'s side to `b`'s side).
pub fn doorway(a: Room, b: Room) -> Option<(Vec2, Vec2)> {
    use Room::*;
    let (pa, pb) = match (a, b) {
        (Kitchen, Living) => (Vec2::new(-0.6, -3.0), Vec2::new(0.6, -3.0)),
        (Bedroom, Living) => (Vec2::new(-0.6, 3.0), Vec2::new(0.6, 3.0)),
        (Kitchen, Bedroom) => (Vec2::new(-4.0, -0.6), Vec2::new(-4.0, 0.6)),
        (Living, Kitchen) | (Living, Bedroom) | (Bedroom, Kitchen) => {
            let (q, p) = doorway(b, a)?;
            (p, q)
        }
        _ => return None,
    };
    Some((pa, pb))
}

/// Shapes a visual part can have. Boxes may also be solid; the round ones are decor only.
#[derive(Clone, Copy, Debug)]
pub enum Shape {
    Box,
    /// Upright cylinder filling the box (x/z size = diameter).
    Cylinder,
    /// Ellipsoid filling the box.
    Ball,
}

#[derive(Clone, Copy, Debug)]
pub struct Part {
    pub aabb: Aabb,
    pub shape: Shape,
    pub mat: Mat,
    /// A named model to load instead (`assets/models/<name>.glb`) if the file exists. Only the first part of
    /// an object carries it; the others are then skipped (see `objects.rs`).
    pub model: Option<&'static str>,
    pub group: u16,
    /// Turn of the object's model around Y (its front faces +Z at 0).
    pub yaw: f32,
}

/// The kind of hiding spot (stealth uses this; the owner can't see into any of them).
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum HideKind {
    UnderFurniture,
    Cabinet,
    Box,
    Behind,
    UnderBed,
    /// Milo's own nest just inside the mouse hole: the safe spot.
    Nest,
}

/// Something hanging that Milo can climb: a tablecloth, a towel, a cable, a bed sheet. `area` is the thin
/// hanging thing; `normal` (an axis in x, z) points from it to where Milo hangs. At the top he climbs over
/// onto the surface it hangs from.
#[derive(Clone, Copy, Debug)]
pub struct Climb {
    pub name: &'static str,
    pub area: Aabb,
    pub normal: Vec2,
}

impl Climb {
    /// Along-the-surface direction.
    pub fn tangent(&self) -> Vec2 {
        Vec2::new(-self.normal.y, self.normal.x)
    }
    /// The plane of the outer face, as a distance along the normal.
    pub fn face(&self) -> f32 {
        let c = self.area.center().xz();
        let half = self.area.size().xz() * 0.5;
        c.dot(self.normal) + (half * self.normal.abs()).element_sum()
    }
    /// Where a body of `radius` hangs on it at `p` (keeps height and position along the surface).
    pub fn hang(&self, p: Vec3, radius: f32) -> Vec3 {
        let xz = p.xz();
        let off = self.face() + radius + 0.005 - xz.dot(self.normal);
        let t = self.tangent();
        let c = self.area.center().xz();
        let half = (self.area.size().xz() * 0.5 * t.abs()).element_sum();
        let along = (xz - c).dot(t).clamp(-half, half) - (xz - c).dot(t);
        let q = xz + self.normal * off + t * along;
        Vec3::new(q.x, p.y, q.y)
    }
}

#[derive(Clone, Copy, Debug)]
pub struct HideSpot {
    pub area: Aabb,
    pub kind: HideKind,
}

/// All collision boxes and visual parts. Walls are kept apart too, so sight lines can check them.
#[derive(Resource, Default)]
pub struct Level {
    pub boxes: Vec<Aabb>,
    pub walls: Vec<Aabb>,
    pub parts: Vec<Part>,
    pub hides: Vec<HideSpot>,
    pub climbs: Vec<Climb>,
    group: u16,
    model: Option<&'static str>,
    yaw: f32,
}

impl Level {
    /// Start a new object (one GLB can replace all its parts).
    fn object(&mut self, model: &'static str) {
        self.object_facing(model, 0.0);
    }

    /// Start an object whose model is turned by `yaw` (0: front faces +Z, the room side of the north wall).
    fn object_facing(&mut self, model: &'static str, yaw: f32) {
        self.group += 1;
        self.model = Some(model);
        self.yaw = yaw;
    }

    /// End the current object: what follows is loose decoration that no model replaces.
    fn plain(&mut self) {
        self.group += 1;
        self.model = None;
        self.yaw = 0.0;
    }

    fn push(&mut self, aabb: Aabb, shape: Shape, mat: Mat) {
        let model = self.model.take();
        self.parts.push(Part { aabb, shape, mat, model, group: self.group, yaw: self.yaw });
    }

    fn solid(&mut self, b: Aabb, mat: Mat) {
        self.boxes.push(b);
        if mat == Mat::Wall {
            self.walls.push(b);
        }
        self.push(b, Shape::Box, mat);
    }

    fn decor(&mut self, b: Aabb, shape: Shape, mat: Mat) {
        self.push(b, shape, mat);
    }

    fn table(&mut self, x: f32, z: f32, sx: f32, sz: f32, top: f32, mat: Mat) {
        self.solid(Aabb::block(x, z, sx, sz, top - 0.04, top), mat);
        let leg = 0.06;
        for (dx, dz) in [(-1.0, -1.0), (1.0, -1.0), (-1.0, 1.0), (1.0, 1.0)] {
            self.solid(Aabb::block(x + dx * (sx * 0.5 - leg), z + dz * (sz * 0.5 - leg), leg, leg, 0.0, top - 0.04), mat);
        }
        self.hides.push(HideSpot { area: Aabb::block(x, z, sx - 0.1, sz - 0.1, 0.0, top - 0.04), kind: HideKind::UnderFurniture });
    }

    /// A chair with legs (the mouse runs under it), seat and back. `back` is the side (+1/-1 on z) of the back.
    fn chair(&mut self, x: f32, z: f32, back: f32, mat: Mat) {
        self.object_facing("chair", if back > 0.0 { std::f32::consts::PI } else { 0.0 });
        let s = 0.44;
        self.solid(Aabb::block(x, z, s, s, 0.43, 0.47), mat);
        for (dx, dz) in [(-1.0, -1.0), (1.0, -1.0), (-1.0, 1.0), (1.0, 1.0)] {
            self.solid(Aabb::block(x + dx * (s * 0.5 - 0.03), z + dz * (s * 0.5 - 0.03), 0.04, 0.04, 0.0, 0.43), mat);
        }
        self.solid(Aabb::block(x, z + back * (s * 0.5 - 0.02), s, 0.04, 0.47, 0.95), mat);
        self.hides.push(HideSpot { area: Aabb::block(x, z, s - 0.08, s - 0.08, 0.0, 0.43), kind: HideKind::UnderFurniture });
    }

    /// A wall along X (at z) or Z (at x) from `a` to `b`, with gaps `(from, to)` that are doorways.
    fn wall_x(&mut self, z: f32, a: f32, b: f32, gaps: &[(f32, f32)]) {
        let mut start = a;
        for &(g0, g1) in gaps.iter().chain(std::iter::once(&(b, b))) {
            if g0 > start {
                self.solid(Aabb::new(Vec3::new(start, 0.0, z - WALL_T * 0.5), Vec3::new(g0, WALL_HEIGHT, z + WALL_T * 0.5)), Mat::Wall);
            }
            start = g1;
        }
    }
    fn wall_z(&mut self, x: f32, a: f32, b: f32, gaps: &[(f32, f32)]) {
        let mut start = a;
        for &(g0, g1) in gaps.iter().chain(std::iter::once(&(b, b))) {
            if g0 > start {
                self.solid(Aabb::new(Vec3::new(x - WALL_T * 0.5, 0.0, start), Vec3::new(x + WALL_T * 0.5, WALL_HEIGHT, g0)), Mat::Wall);
            }
            start = g1;
        }
    }

    pub fn build() -> Self {
        let mut l = Level::default();
        // Outer walls; the south one has the mouse hole (a gap with wall above it).
        l.wall_x(-6.0, -8.1, 8.1, &[]);
        l.wall_x(6.0, -8.1, 8.1, &[(HOLE_X - HOLE_W * 0.5, HOLE_X + HOLE_W * 0.5)]);
        l.solid(
            Aabb::new(Vec3::new(HOLE_X - HOLE_W * 0.5, HOLE_H, 6.0 - WALL_T * 0.5), Vec3::new(HOLE_X + HOLE_W * 0.5, WALL_HEIGHT, 6.0 + WALL_T * 0.5)),
            Mat::Wall,
        );
        l.wall_z(-8.0, -6.0, 6.0, &[]);
        l.wall_z(8.0, -6.0, 6.0, &[]);
        // Milo's nest of straw and paper just inside the hole (drawn by the missions); hiding there is safe.
        l.hides.push(HideSpot { area: Aabb::block(NEST.x, NEST.y, 0.5, 0.42, 0.0, 0.3), kind: HideKind::Nest });
        // Inner walls with doorways (2.1 m high, wall above them).
        l.wall_z(0.0, -6.0, 6.0, &[(-3.6, -2.4), (2.4, 3.6)]);
        l.wall_x(0.0, -8.0, 0.0, &[(-4.6, -3.4)]);
        for (z0, z1) in [(-3.6, -2.4), (2.4, 3.6)] {
            l.solid(Aabb::new(Vec3::new(-WALL_T * 0.5, DOOR_HEIGHT, z0), Vec3::new(WALL_T * 0.5, WALL_HEIGHT, z1)), Mat::Wall);
        }
        l.solid(Aabb::new(Vec3::new(-4.6, DOOR_HEIGHT, -WALL_T * 0.5), Vec3::new(-3.4, WALL_HEIGHT, WALL_T * 0.5)), Mat::Wall);

        l.kitchen();
        l.living_room();
        l.bedroom();
        l.climbables();
        l.dress();
        l
    }

    /// Decoration that makes the rooms look lived in (no collision unless noted): skirting boards, door
    /// frames, windows with curtains, paintings, a kitchen clock and splashback, wall sockets, potted plants.
    fn dress(&mut self) {
        self.plain();
        // Skirting boards along both faces of every full-height wall (inside faces only for outer walls).
        let walls: Vec<Aabb> = self.walls.iter().copied().filter(|w| w.min.y < 0.01 && w.max.y > 2.0).collect();
        for w in walls {
            let along_x = w.size().x > w.size().z;
            let (h, t) = (0.07, 0.012);
            for side in [-1.0f32, 1.0] {
                let b = if along_x {
                    let z = if side < 0.0 { w.min.z - t } else { w.max.z };
                    Aabb::new(Vec3::new(w.min.x, 0.0, z), Vec3::new(w.max.x, h, z + t))
                } else {
                    let x = if side < 0.0 { w.min.x - t } else { w.max.x };
                    Aabb::new(Vec3::new(x, 0.0, w.min.z), Vec3::new(x + t, h, w.max.z))
                };
                // Skip the outside of the house.
                let c = b.center();
                if c.x.abs() > 8.0 || c.z.abs() > 6.0 {
                    continue;
                }
                self.decor(b, Shape::Box, Mat::Enamel);
            }
        }
        // Door frames: two posts and a head on both faces of each doorway.
        for (along_x, at, a, b) in [(false, 0.0, -3.6, -2.4), (false, 0.0, 2.4, 3.6), (true, 0.0, -4.6, -3.4)] {
            let (w, d) = (0.06, WALL_T + 0.03);
            let mk = |p0: f32, p1: f32, y0: f32, y1: f32| {
                if along_x { Aabb::new(Vec3::new(p0, y0, at - d * 0.5), Vec3::new(p1, y1, at + d * 0.5)) } else { Aabb::new(Vec3::new(at - d * 0.5, y0, p0), Vec3::new(at + d * 0.5, y1, p1)) }
            };
            self.decor(mk(a - w, a, 0.0, DOOR_HEIGHT + w), Shape::Box, Mat::Enamel);
            self.decor(mk(b, b + w, 0.0, DOOR_HEIGHT + w), Shape::Box, Mat::Enamel);
            self.decor(mk(a - w, b + w, DOOR_HEIGHT, DOOR_HEIGHT + w), Shape::Box, Mat::Enamel);
        }
        // Windows on the west (kitchen, bedroom) and east (living room) walls: pane, frame, sill, curtains.
        for (x, dir, z0, z1) in [(-7.9f32, 1.0f32, -4.2f32, -2.2f32), (-7.9, 1.0, 0.7, 1.9), (7.9, -1.0, -3.6, -1.6)] {
            let face = |off: f32, depth: f32| if dir > 0.0 { (x + off, x + off + depth) } else { (x - off - depth, x - off) };
            if !(x < 0.0 && z0 < -4.0) {
                let (a, b) = face(0.0, 0.015);
                self.decor(Aabb::new(Vec3::new(a, 1.0, z0), Vec3::new(b, 2.0, z1)), Shape::Box, Mat::Sky);
            }
            let (a, b) = face(0.0, 0.05);
            let fw = 0.05;
            self.decor(Aabb::new(Vec3::new(a, 2.0, z0 - fw), Vec3::new(b, 2.0 + fw, z1 + fw)), Shape::Box, Mat::Enamel);
            self.decor(Aabb::new(Vec3::new(a, 1.0 - fw, z0 - fw), Vec3::new(b, 1.0, z1 + fw)), Shape::Box, Mat::Enamel);
            self.decor(Aabb::new(Vec3::new(a, 1.0, z0 - fw), Vec3::new(b, 2.0, z0)), Shape::Box, Mat::Enamel);
            self.decor(Aabb::new(Vec3::new(a, 1.0, z1), Vec3::new(b, 2.0, z1 + fw)), Shape::Box, Mat::Enamel);
            let mid = (z0 + z1) * 0.5;
            self.decor(Aabb::new(Vec3::new(a, 1.0, mid - 0.02), Vec3::new(b, 2.0, mid + 0.02)), Shape::Box, Mat::Enamel);
            self.decor(Aabb::new(Vec3::new(a, 1.48, z0), Vec3::new(b, 1.52, z1)), Shape::Box, Mat::Enamel);
            // Sill.
            let (a, b) = face(0.0, 0.16);
            self.decor(Aabb::new(Vec3::new(a, 0.93, z0 - 0.12), Vec3::new(b, 0.96, z1 + 0.12)), Shape::Box, Mat::Wood);
            // Curtain rod and two curtains gathered at the sides.
            let (a, b) = face(0.1, 0.02);
            self.decor(Aabb::new(Vec3::new(a, 2.2, z0 - 0.45), Vec3::new(b, 2.22, z1 + 0.45)), Shape::Cylinder, Mat::Steel);
            let (a, b) = face(0.07, 0.07);
            self.decor(Aabb::new(Vec3::new(a, 0.85, z0 - 0.42), Vec3::new(b, 2.2, z0 - 0.08)), Shape::Box, Mat::Curtain);
            self.decor(Aabb::new(Vec3::new(a, 0.85, z1 + 0.08), Vec3::new(b, 2.2, z1 + 0.42)), Shape::Box, Mat::Curtain);
        }
        // Paintings with dark frames.
        let paint = |l: &mut Self, at: Vec3, w: f32, h: f32, normal: Vec2, mat: Mat| {
            let t = Vec2::new(-normal.y, normal.x).abs();
            let n = normal;
            let half = Vec3::new(t.x * w * 0.5, h * 0.5, t.y * w * 0.5);
            let off = |d: f32| Vec3::new(n.x * d, 0.0, n.y * d);
            let frame_min = at - half - Vec3::new(t.x, 0.0, t.y) * 0.04 - Vec3::Y * 0.04 + off(0.0).min(off(0.03));
            let frame_max = at + half + Vec3::new(t.x, 0.0, t.y) * 0.04 + Vec3::Y * 0.04 + off(0.0).max(off(0.03));
            l.decor(Aabb::new(frame_min, frame_max), Shape::Box, Mat::DarkWood);
            l.decor(Aabb::new(at - half + off(0.031).min(off(0.036)), at + half + off(0.031).max(off(0.036))), Shape::Box, mat);
        };
        paint(self, Vec3::new(5.0, 1.55, -5.9), 1.0, 0.6, Vec2::Y, Mat::PaintingSea); // over the sofa
        paint(self, Vec3::new(5.6, 1.5, 5.9), 0.6, 0.75, Vec2::NEG_Y, Mat::PaintingFlowers); // by the dining table
        paint(self, Vec3::new(-4.0, 1.4, 5.9), 0.55, 0.42, Vec2::NEG_Y, Mat::PaintingHills); // over the toy box
        paint(self, Vec3::new(-0.1, 1.6, -1.2), 0.45, 0.35, Vec2::NEG_X, Mat::PaintingHills); // kitchen, by the door
        // Kitchen: tiled splashback between worktop and wall cabinets, and a clock over the door to the hall.
        self.decor(Aabb::new(Vec3::new(-7.9, 0.9, -5.9), Vec3::new(-1.6, 1.45, -5.885)), Shape::Box, Mat::Backsplash);
        self.object_facing("wall_clock", -std::f32::consts::FRAC_PI_2); // faces -X, into the kitchen
        self.decor(Aabb::new(Vec3::new(-0.13, 1.85, -0.7), Vec3::new(-0.1, 2.15, -0.4)), Shape::Ball, Mat::DarkWood);
        self.decor(Aabb::new(Vec3::new(-0.14, 1.87, -0.68), Vec3::new(-0.12, 2.13, -0.42)), Shape::Ball, Mat::Ceramic);
        self.decor(Aabb::new(Vec3::new(-0.15, 2.0, -0.556), Vec3::new(-0.145, 2.1, -0.544)), Shape::Box, Mat::DarkSteel);
        self.decor(Aabb::new(Vec3::new(-0.15, 1.995, -0.55), Vec3::new(-0.145, 2.005, -0.47)), Shape::Box, Mat::DarkSteel);
        self.plain();
        // Wall sockets at mouse height.
        for (x, z, nx) in [(-0.1f32, -4.5f32, -1.0f32), (7.9, 1.8, -1.0), (-7.9, 4.6, 1.0), (0.1, 4.5, 1.0), (0.1, -4.8, 1.0)] {
            let (a, b) = if nx < 0.0 { (x - 0.012, x) } else { (x, x + 0.012) };
            self.decor(Aabb::new(Vec3::new(a, 0.28, z - 0.04), Vec3::new(b, 0.36, z + 0.04)), Shape::Box, Mat::Enamel);
        }
        for (z, nz) in [(-5.9f32, 1.0f32), (5.9, -1.0)] {
            for x in [6.6f32, -5.5] {
                let (a, b) = if nz > 0.0 { (z, z + 0.012) } else { (z - 0.012, z) };
                self.decor(Aabb::new(Vec3::new(x - 0.04, 0.28, a), Vec3::new(x + 0.04, 0.36, b)), Shape::Box, Mat::Enamel);
            }
        }
        // Potted plants: a solid pot (Milo can jump onto its rim) and leafy tufts.
        for (x, z, size, model) in [(7.55f32, -5.55f32, 1.0f32, "plant_a"), (0.45, 5.55, 0.8, "plant_b"), (-0.5, 5.6, 0.7, "plant_c"), (-7.75, -4.7, 0.35, "plant_small")] {
            self.object(model);
            let r = 0.17 * size.max(0.6);
            let y0 = if size < 0.5 { 0.96 } else { 0.0 };
            let h = 0.32 * size.max(0.5);
            let pot = Aabb::block(x, z, r * 2.0, r * 2.0, y0, y0 + h);
            if y0 == 0.0 {
                self.boxes.push(pot);
            }
            self.decor(pot, Shape::Cylinder, Mat::Terracotta);
            self.decor(Aabb::block(x, z, r * 1.8, r * 1.8, y0 + h - 0.01, y0 + h + 0.01), Shape::Cylinder, Mat::Cardboard);
            for k in 0..7 {
                let a = k as f32 * 2.4;
                let (dx, dz) = (a.cos() * r * 0.8, a.sin() * r * 0.8);
                let top = y0 + h + size * (0.35 + 0.08 * (k % 3) as f32);
                let w = r * (1.1 + 0.2 * (k % 2) as f32);
                self.decor(Aabb::block(x + dx * (k % 4) as f32 * 0.4, z + dz * (k % 4) as f32 * 0.4, w, w, top - size * 0.45, top), Shape::Ball, Mat::Leaf);
            }
        }
        self.plain();
    }

    /// Things hanging down that Milo can climb (a second way up besides jumping from chair to table etc.).
    fn climbables(&mut self) {
        let add = |l: &mut Self, name: &'static str, area: Aabb, normal: Vec2, mat: Mat| {
            l.climbs.push(Climb { name, area, normal });
            l.decor(area, Shape::Box, mat);
        };
        // Kitchen: the tablecloth hangs over the front edge of the table (the side toward the living room door).
        add(self, "fața de masă", Aabb::new(Vec3::new(-3.95, 0.12, -2.555), Vec3::new(-3.3, 0.785, -2.545)), Vec2::Y, Mat::Tablecloth);
        // A tea towel over the worktop edge by the hob: jump to grab it, climb onto the worktop.
        add(self, "prosopul", Aabb::new(Vec3::new(-2.75, 0.4, -5.27), Vec3::new(-2.52, 0.905, -5.26)), Vec2::Y, Mat::Towel);
        // Living room: the TV cable down the side of the TV stand.
        add(self, "cablul televizorului", Aabb::new(Vec3::new(7.49, 0.0, -0.05), Vec3::new(7.5, 0.555, -0.02)), Vec2::NEG_X, Mat::Cable);
        // Bedroom: the sheet hanging down the side of the bed, and a phone cable down the front of the bookshelf.
        add(self, "cearșaful", Aabb::new(Vec3::new(-6.4, 0.06, 2.6), Vec3::new(-6.39, 0.5, 3.9)), Vec2::X, Mat::Sheet);
        add(self, "cablul încărcătorului", Aabb::new(Vec3::new(-1.62, 0.05, 5.49), Vec3::new(-1.6, 1.455, 5.5)), Vec2::NEG_Y, Mat::Cable);
    }

    /// The climbable thing Milo (feet at `p`, `height` tall) is right in front of, if any.
    pub fn climb_near(&self, p: Vec3, radius: f32, height: f32) -> Option<usize> {
        self.climbs.iter().position(|c| {
            let d = p.xz().dot(c.normal) - c.face();
            let t = c.tangent();
            let along = (p.xz() - c.area.center().xz()).dot(t).abs();
            let half = (c.area.size().xz() * 0.5 * t.abs()).element_sum();
            d > -0.02 && d < radius + 0.05 && along <= half + 0.02 && p.y < c.area.max.y - 0.03 && p.y + height + 0.05 > c.area.min.y
        })
    }

    /// The detailed kitchen: run of base cabinets with a stone worktop, sink and hob along the north wall,
    /// wall cabinets, a fridge, a table with four chairs and food on it, a bin, a rug.
    fn kitchen(&mut self) {
        let wall = -5.9; // inside face of the north wall
        // Base cabinets x -7.9 .. -1.6, 0.6 deep, with a toe-kick, door fronts and handles.
        self.object("kitchen_counter");
        let (x0, x1) = (-7.9, -1.6);
        let depth = 0.6;
        let zc = wall + depth * 0.5;
        self.solid(Aabb::new(Vec3::new(x0, 0.1, wall), Vec3::new(x1, 0.86, wall + depth)), Mat::CabinetPaint);
        self.solid(Aabb::new(Vec3::new(x0, 0.0, wall), Vec3::new(x1, 0.1, wall + depth - 0.06)), Mat::DarkWood); // toe-kick
        self.solid(Aabb::new(Vec3::new(x0, 0.86, wall), Vec3::new(x1, 0.9, wall + depth + 0.03)), Mat::Stone); // worktop
        let doors = 10;
        let w = (x1 - x0) / doors as f32;
        for i in 0..doors {
            let cx = x0 + w * (i as f32 + 0.5);
            if i == 2 {
                continue; // this one is open: a cabinet to hide in (below)
            }
            self.decor(Aabb::block(cx, wall + depth + 0.008, w - 0.02, 0.016, 0.13, 0.82), Shape::Box, Mat::CabinetPaint);
            self.decor(Aabb::block(cx + w * 0.32, wall + depth + 0.025, 0.02, 0.02, 0.62, 0.78), Shape::Box, Mat::Steel);
        }
        // The open cabinet: carve a hollow by replacing the solid run around it.
        let (h0, h1) = (x0 + w * 2.0 + 0.02, x0 + w * 3.0 - 0.02);
        self.carve_cabinet(h0, h1, wall, depth);
        // The door stands ajar (a short panel sticking out, so people can still walk past).
        self.solid(Aabb::new(Vec3::new(h1 - 0.016, 0.13, wall + depth), Vec3::new(h1, 0.82, wall + depth + 0.22)), Mat::CabinetPaint);

        // Sink and hob on the worktop.
        self.decor(Aabb::block(-6.2, zc, 0.7, 0.42, 0.88, 0.905), Shape::Box, Mat::Steel);
        self.decor(Aabb::block(-6.2, zc, 0.6, 0.34, 0.89, 0.91), Shape::Box, Mat::DarkSteel);
        self.decor(Aabb::block(-6.2, wall + 0.08, 0.04, 0.04, 0.9, 1.2), Shape::Cylinder, Mat::Steel);
        self.decor(Aabb::block(-6.2, wall + 0.17, 0.035, 0.2, 1.17, 1.2), Shape::Box, Mat::Steel);
        self.decor(Aabb::block(-3.4, zc, 0.62, 0.52, 0.9, 0.91), Shape::Box, Mat::Glass);
        for (dx, dz) in [(-0.15, -0.12), (0.15, -0.12), (-0.15, 0.12), (0.15, 0.12)] {
            self.decor(Aabb::block(-3.4 + dx, zc + dz, 0.18, 0.18, 0.91, 0.913), Shape::Cylinder, Mat::DarkSteel);
        }
        // Things on the worktop: fruit bowl, bread board with a loaf, a jug, a pot on the hob (each its own model).
        self.prop("fruit_bowl", 0.0, Aabb::block(-4.8, zc + 0.05, 0.3, 0.3, 0.9, 0.98), Shape::Ball, Mat::Ceramic);
        self.plain();
        for (dx, dz, m) in [(-0.06, 0.0, Mat::Apple), (0.06, 0.03, Mat::Apple), (0.0, -0.06, Mat::Orange)] {
            self.decor(Aabb::block(-4.8 + dx, zc + 0.05 + dz, 0.08, 0.08, 0.95, 1.03), Shape::Ball, m);
        }
        self.prop("cutting_board", 0.0, Aabb::block(-2.3, zc + 0.05, 0.4, 0.25, 0.9, 0.92), Shape::Box, Mat::Wood);
        self.prop("loaf", 0.0, Aabb::block(-2.3, zc + 0.05, 0.28, 0.13, 0.92, 1.0), Shape::Ball, Mat::Bread);
        self.prop("jug", 0.0, Aabb::block(-7.4, wall + 0.12, 0.12, 0.12, 0.9, 1.08), Shape::Cylinder, Mat::Glass);
        self.prop("hob_pot", 0.0, Aabb::block(-3.25, zc - 0.1, 0.26, 0.26, 0.913, 1.12), Shape::Cylinder, Mat::DarkSteel);
        self.plain();

        // Wall cabinets.
        self.object("wall_cabinets");
        self.solid(Aabb::new(Vec3::new(-7.9, 1.45, wall), Vec3::new(-4.0, 2.15, wall + 0.35)), Mat::CabinetPaint);
        self.solid(Aabb::new(Vec3::new(-2.9, 1.45, wall), Vec3::new(-1.6, 2.15, wall + 0.35)), Mat::CabinetPaint);
        for i in 0..6 {
            let cx = -7.9 + 0.65 * (i as f32 + 0.5);
            self.decor(Aabb::block(cx + 0.2, wall + 0.36, 0.02, 0.02, 1.5, 1.66), Shape::Box, Mat::Steel);
        }
        // Range hood over the hob.
        self.decor(Aabb::new(Vec3::new(-3.75, 1.55, wall), Vec3::new(-3.05, 1.75, wall + 0.45)), Shape::Box, Mat::Steel);

        // Fridge in the corner by the door, a gap behind it to slip into.
        self.object("fridge");
        self.solid(Aabb::new(Vec3::new(-1.45, 0.04, -5.85), Vec3::new(-0.65, 1.9, -5.15)), Mat::Enamel);
        self.solid(Aabb::new(Vec3::new(-1.43, 0.0, -5.83), Vec3::new(-0.67, 0.04, -5.17)), Mat::DarkSteel); // feet plinth
        self.decor(Aabb::block(-0.75, -5.13, 0.03, 0.03, 0.95, 1.6), Shape::Box, Mat::Steel);
        self.decor(Aabb::block(-1.05, -5.145, 0.78, 0.01, 1.2, 1.215), Shape::Box, Mat::DarkSteel); // door split
        self.hides.push(HideSpot { area: Aabb::new(Vec3::new(-1.6, 0.0, -5.85), Vec3::new(-1.45, 0.6, -5.3)), kind: HideKind::Behind });

        // Table on a rug, four chairs, food.
        self.object("rug");
        self.decor(Aabb::block(-4.0, -3.0, 2.8, 2.0, 0.0, 0.006), Shape::Box, Mat::Rug);
        self.object("kitchen_table");
        self.table(-4.0, -3.0, 1.6, 0.9, 0.78, Mat::Wood);
        self.chair(-4.4, -2.1, 1.0, Mat::DarkWood);
        self.chair(-3.6, -3.9, -1.0, Mat::DarkWood);
        self.chair(-5.2, -3.0, 1.0, Mat::DarkWood);
        self.chair(-2.8, -3.1, -1.0, Mat::DarkWood);
        // Plates, a mug, bread, an apple (the cheese is a pickup, see missions). Each its own model.
        for (x, z) in [(-4.4, -2.75), (-3.6, -3.25)] {
            self.object("plate");
            self.decor(Aabb::block(x, z, 0.26, 0.26, 0.78, 0.795), Shape::Cylinder, Mat::Ceramic);
        }
        self.plain();
        self.decor(Aabb::block(-3.4, -2.75, 0.09, 0.09, 0.78, 0.88), Shape::Cylinder, Mat::Mug);
        self.object("bread");
        self.decor(Aabb::block(-4.65, -3.2, 0.3, 0.14, 0.78, 0.88), Shape::Ball, Mat::Bread);
        self.object("apple");
        self.decor(Aabb::block(-3.6, -3.25, 0.08, 0.08, 0.795, 0.875), Shape::Ball, Mat::Apple);

        // Pedal bin in the corner by the fridge: the mouse can hide in the gap between them.
        self.object("bin");
        self.solid(Aabb::block(-0.3, -5.6, 0.32, 0.32, 0.0, 0.55), Mat::Steel);
        self.hides.push(HideSpot { area: Aabb::new(Vec3::new(-0.65, 0.0, -5.85), Vec3::new(-0.46, 0.3, -5.4)), kind: HideKind::Behind });
        // A cardboard box (inside: a hiding place, entered through a torn side).
        self.object("cardboard_box");
        self.open_box(-7.4, -1.0, 0.5, 0.4, 0.35);
        self.plain();
        // Window on the west wall: frame + bright pane (the sun shines in through it).
        self.decor(Aabb::new(Vec3::new(-7.9, 1.0, -4.2), Vec3::new(-7.885, 2.0, -2.2)), Shape::Box, Mat::Sky);
        self.decor(Aabb::new(Vec3::new(-7.9, 0.96, -4.25), Vec3::new(-7.86, 1.0, -2.15)), Shape::Box, Mat::Enamel);
    }

    /// Replace the solid cabinet run between `h0` and `h1` with a hollow box (floor, back, top, sides).
    fn carve_cabinet(&mut self, h0: f32, h1: f32, wall: f32, depth: f32) {
        // Split the big carcass collider (index of the first counter box) into left/right parts.
        if let Some(i) = self.boxes.iter().position(|b| b.min.y == 0.1 && b.max.y == 0.86 && b.min.z == wall) {
            let b = self.boxes.remove(i);
            let left = Aabb::new(b.min, Vec3::new(h0, b.max.y, b.max.z));
            let right = Aabb::new(Vec3::new(h1, b.min.y, b.min.z), b.max);
            self.boxes.push(left);
            self.boxes.push(right);
            // The visual part too.
            if let Some(p) = self.parts.iter().position(|p| p.aabb == b) {
                let part = self.parts.remove(p);
                self.parts.push(Part { aabb: left, ..part });
                self.parts.push(Part { aabb: right, model: None, ..part });
            }
        }
        let shelf = 0.45;
        self.solid(Aabb::new(Vec3::new(h0, 0.1, wall), Vec3::new(h1, 0.13, wall + depth)), Mat::Interior);
        self.solid(Aabb::new(Vec3::new(h0, shelf, wall), Vec3::new(h1, shelf + 0.02, wall + depth - 0.05)), Mat::Interior);
        self.decor(Aabb::new(Vec3::new(h0, 0.13, wall), Vec3::new(h1, 0.86, wall + 0.01)), Shape::Box, Mat::Interior);
        self.hides.push(HideSpot { area: Aabb::new(Vec3::new(h0, 0.1, wall), Vec3::new(h1, 0.86, wall + depth - 0.02)), kind: HideKind::Cabinet });
        // Pots inside.
        self.decor(Aabb::block((h0 + h1) * 0.5, wall + 0.2, 0.22, 0.22, shelf + 0.02, shelf + 0.16), Shape::Cylinder, Mat::DarkSteel);
    }

    /// A cardboard box with one side missing (facing +x): the mouse can get in and hide.
    fn open_box(&mut self, x: f32, z: f32, sx: f32, sz: f32, h: f32) {
        let t = 0.01;
        let (x0, x1, z0, z1) = (x - sx * 0.5, x + sx * 0.5, z - sz * 0.5, z + sz * 0.5);
        self.solid(Aabb::new(Vec3::new(x0, 0.0, z0), Vec3::new(x0 + t, h, z1)), Mat::Cardboard);
        self.solid(Aabb::new(Vec3::new(x0, 0.0, z0), Vec3::new(x1, h, z0 + t)), Mat::Cardboard);
        self.solid(Aabb::new(Vec3::new(x0, 0.0, z1 - t), Vec3::new(x1, h, z1)), Mat::Cardboard);
        self.solid(Aabb::new(Vec3::new(x0, h - t, z0), Vec3::new(x1, h, z1)), Mat::Cardboard);
        // The front: a flap hanging down to 0.15 m, so only a mouse fits under it.
        self.solid(Aabb::new(Vec3::new(x1 - t, 0.15, z0), Vec3::new(x1, h, z1)), Mat::Cardboard);
        self.hides.push(HideSpot { area: Aabb::new(Vec3::new(x0 + t, 0.0, z0 + t), Vec3::new(x1 - t, h - t, z1 - t)), kind: HideKind::Box });
    }

    fn living_room(&mut self) {
        self.object("sofa");
        self.solid(Aabb::block(5.0, -5.25, 2.4, 0.9, 0.08, 0.45), Mat::Fabric);
        self.solid(Aabb::block(5.0, -5.6, 2.4, 0.2, 0.45, 0.95), Mat::Fabric);
        for (dx, dz) in [(-1.1, -0.35), (1.1, -0.35), (-1.1, 0.35), (1.1, 0.35)] {
            self.solid(Aabb::block(5.0 + dx, -5.25 + dz, 0.06, 0.06, 0.0, 0.08), Mat::DarkWood);
        }
        self.hides.push(HideSpot { area: Aabb::block(5.0, -5.25, 2.2, 0.75, 0.0, 0.08), kind: HideKind::UnderFurniture });
        self.object("armchair");
        self.solid(Aabb::block(1.6, -5.2, 0.9, 0.9, 0.0, 0.45), Mat::Fabric);
        self.object("coffee_table");
        self.table(4.6, -3.2, 1.2, 0.7, 0.42, Mat::DarkWood);
        self.object_facing("tv_stand", -std::f32::consts::FRAC_PI_2);
        self.solid(Aabb::block(7.7, 0.5, 0.4, 1.8, 0.0, 0.55), Mat::DarkWood);
        self.object_facing("tv", -std::f32::consts::FRAC_PI_2);
        self.decor(Aabb::block(7.75, 0.5, 0.08, 1.4, 0.55, 1.35), Shape::Box, Mat::Screen);
        self.object("dining_table");
        self.table(5.5, 3.5, 1.4, 0.9, 0.74, Mat::Wood);
        // Small things on the furniture (looks only, Milo walks through them).
        self.prop("chess", 0.0, Aabb::block(4.4, -3.2, 0.34, 0.34, 0.42, 0.5), Shape::Box, Mat::DarkWood);
        self.prop("pillows", 0.0, Aabb::block(4.35, -5.42, 0.85, 0.3, 0.45, 0.85), Shape::Ball, Mat::Pillow);
        self.prop("tea_set", 0.0, Aabb::block(5.4, 3.45, 0.5, 0.28, 0.74, 0.9), Shape::Cylinder, Mat::Ceramic);
        self.prop("vase", 0.0, Aabb::block(6.0, 3.75, 0.13, 0.13, 0.74, 1.0), Shape::Cylinder, Mat::Ceramic);
        self.plain();
    }

    /// A small decoration with its own model (and a simple shape when the model is missing).
    fn prop(&mut self, model: &'static str, yaw: f32, b: Aabb, shape: Shape, mat: Mat) {
        self.object_facing(model, yaw);
        self.decor(b, shape, mat);
    }

    fn bedroom(&mut self) {
        // Bed on legs: the mouse can get under it.
        self.object_facing("bed", std::f32::consts::PI);
        self.solid(Aabb::block(-7.2, 3.3, 1.6, 2.2, 0.15, 0.5), Mat::Bed);
        for (dx, dz) in [(-0.75, -1.05), (0.75, -1.05), (-0.75, 1.05), (0.75, 1.05)] {
            self.solid(Aabb::block(-7.2 + dx, 3.3 + dz, 0.08, 0.08, 0.0, 0.15), Mat::DarkWood);
        }
        self.decor(Aabb::block(-7.2, 4.15, 1.1, 0.4, 0.5, 0.62), Shape::Ball, Mat::Pillow);
        self.hides.push(HideSpot { area: Aabb::block(-7.2, 3.3, 1.45, 2.05, 0.0, 0.15), kind: HideKind::UnderBed });
        self.object_facing("nightstand", std::f32::consts::PI);
        self.solid(Aabb::block(-6.1, 4.8, 0.5, 0.45, 0.0, 0.6), Mat::DarkWood);
        self.object_facing("toy_box", std::f32::consts::PI);
        self.solid(Aabb::block(-4.0, 5.45, 0.55, 0.5, 0.0, 0.5), Mat::Fabric);
        self.object_facing("dresser", std::f32::consts::PI);
        self.solid(Aabb::block(-3.0, 5.6, 1.2, 0.6, 0.0, 1.0), Mat::Wood);
        self.object_facing("bookshelf", std::f32::consts::PI);
        self.solid(Aabb::block(-1.85, 5.7, 0.8, 0.4, 0.0, 1.45), Mat::DarkWood);
        let back = std::f32::consts::PI;
        self.prop("alarm_clock", back, Aabb::block(-6.2, 4.85, 0.11, 0.07, 0.6, 0.73), Shape::Cylinder, Mat::Steel);
        self.prop("books", back, Aabb::block(-3.3, 5.75, 0.5, 0.17, 1.0, 1.24), Shape::Box, Mat::Wood);
        self.prop("desk_lamp", back, Aabb::block(-3.45, 5.5, 0.18, 0.3, 1.0, 1.45), Shape::Cylinder, Mat::Steel);
        self.plain();
    }

    /// Highest box top under `p` (x, z) that is at or below `y + step` (the floor is 0).
    pub fn ground_under(&self, p: Vec2, radius: f32, y: f32, step: f32) -> f32 {
        self.boxes
            .iter()
            .filter(|b| b.max.y <= y + step && p.x + radius > b.min.x && p.x - radius < b.max.x && p.y + radius > b.min.z && p.y - radius < b.max.z)
            .map(|b| b.max.y)
            .fold(0.0, f32::max)
    }

    /// The hiding spot the point is in, if any.
    pub fn hide_at(&self, p: Vec3) -> Option<HideKind> {
        self.hides.iter().find(|h| h.area.contains(p + Vec3::Y * 0.02)).map(|h| h.kind)
    }

    /// Whether a straight sight line between two points passes through a wall.
    #[cfg(test)]
    pub fn wall_between(&self, a: Vec3, b: Vec3) -> bool {
        self.blocked_between(a, b, &self.walls)
    }

    /// How many walls a straight line between two points crosses (sound is muffled by each).
    pub fn walls_crossed(&self, a: Vec3, b: Vec3) -> usize {
        let steps = (a.distance(b) / 0.05).ceil().max(1.0) as usize;
        let mut crossed = 0;
        let mut inside: Option<usize> = None;
        for i in 1..steps {
            let p = a.lerp(b, i as f32 / steps as f32);
            let now = self.walls.iter().position(|w| w.contains(p));
            if now.is_some() && now != inside {
                crossed += 1;
            }
            inside = now;
        }
        crossed
    }

    /// Whether anything solid (walls or furniture) is between two points.
    pub fn solid_between(&self, a: Vec3, b: Vec3) -> bool {
        self.blocked_between(a, b, &self.boxes)
    }

    fn blocked_between(&self, a: Vec3, b: Vec3, set: &[Aabb]) -> bool {
        let steps = (a.distance(b) / 0.08).ceil().max(1.0) as usize;
        (1..steps).any(|i| {
            let p = a.lerp(b, i as f32 / steps as f32);
            set.iter().any(|w| w.contains(p))
        })
    }

    pub fn inside_any(&self, p: Vec3) -> bool {
        self.boxes.iter().any(|b| b.contains(p))
    }
}

/// Move a body (feet at `pos`, footprint `radius`, `height`) by `delta` against the boxes, axis by axis, in
/// small sub-steps so fast moves never tunnel through thin parts. Steps up ledges lower than `step`.
/// Returns whether a horizontal move was blocked.
pub fn move_body(level: &Level, pos: &mut Vec3, delta: Vec3, radius: f32, height: f32, step: f32) -> bool {
    let len = delta.xz().length();
    let n = (len / (radius * 0.5).max(0.01)).ceil().max(1.0) as usize;
    let part = delta / n as f32;
    let mut blocked = false;
    for _ in 0..n {
        blocked |= move_once(level, pos, part, radius, height, step);
    }
    blocked
}

fn move_once(level: &Level, pos: &mut Vec3, delta: Vec3, radius: f32, height: f32, step: f32) -> bool {
    let mut blocked = false;
    for axis in [0usize, 2] {
        if delta[axis] == 0.0 {
            continue;
        }
        let mut next = *pos;
        next[axis] += delta[axis];
        let body = Aabb::new(Vec3::new(next.x - radius, next.y + 0.001, next.z - radius), Vec3::new(next.x + radius, next.y + height, next.z + radius));
        let mut ok = true;
        let mut climb = next.y;
        for b in &level.boxes {
            if body.overlaps(b) {
                if b.max.y - pos.y <= step && b.max.y > climb {
                    climb = b.max.y; // small ledge: step onto it
                } else {
                    ok = false;
                    break;
                }
            }
        }
        // Stepping up must leave head room.
        if ok && climb > next.y {
            let raised = Aabb::new(Vec3::new(next.x - radius, climb + 0.001, next.z - radius), Vec3::new(next.x + radius, climb + height, next.z + radius));
            ok = !level.boxes.iter().any(|b| raised.overlaps(b));
        }
        if ok {
            next.y = climb;
            *pos = next;
        } else {
            blocked = true;
        }
    }
    blocked
}

#[cfg(test)]
mod tests {
    use super::*;

    fn walk(level: &Level, mut pos: Vec3, dir: Vec3, steps: usize, radius: f32, height: f32) -> Vec3 {
        for _ in 0..steps {
            move_body(level, &mut pos, dir * 0.05, radius, height, 0.05);
        }
        pos
    }

    #[test]
    fn rooms_and_doors() {
        assert_eq!(room_at(Vec2::new(-4.0, -3.0)), Room::Kitchen);
        assert_eq!(room_at(Vec2::new(-4.0, 3.0)), Room::Bedroom);
        assert_eq!(room_at(Vec2::new(4.0, 0.0)), Room::Living);
        assert_eq!(room_at(GARDEN_START), Room::Outside);
        assert_eq!(room_at(NEST), Room::Living);
        let (a, b) = doorway(Room::Living, Room::Kitchen).unwrap();
        assert_eq!(room_at(a), Room::Living);
        assert_eq!(room_at(b), Room::Kitchen);
    }

    #[test]
    fn mouse_fits_through_the_hole_but_walls_block() {
        let level = Level::build();
        let north = Vec3::new(0.0, 0.0, -1.0);
        assert!(walk(&level, Vec3::new(HOLE_X, 0.0, 6.4), north, 20, 0.08, 0.12).z < 5.7);
        assert!(walk(&level, Vec3::new(HOLE_X + 1.0, 0.0, 6.4), north, 20, 0.08, 0.12).z > 6.0);
        assert!(walk(&level, Vec3::new(HOLE_X, 0.0, 6.6), north, 20, 0.3, 1.8).z > 6.0, "owner fits through the hole");
    }

    #[test]
    fn no_tunnelling_through_thin_parts() {
        let level = Level::build();
        // One huge step toward the cardboard box wall (1 cm thick) must not pass through it.
        let mut pos = Vec3::new(-7.4, 0.0, -1.6);
        move_body(&level, &mut pos, Vec3::new(0.0, 0.0, 2.0), 0.08, 0.12, 0.05);
        assert!(pos.z < -1.2, "went through the box wall: {pos}");
    }

    /// Prints each model-replaceable object's box and turn, for the model baker (tools/bake_models.py).
    #[test]
    #[ignore]
    fn dump_model_boxes() {
        let level = Level::build();
        let mut seen = std::collections::HashSet::new();
        for p in &level.parts {
            let Some(name) = p.model else { continue };
            if !seen.insert(name) {
                continue;
            }
            let mut b = p.aabb;
            for q in level.parts.iter().filter(|q| q.group == p.group) {
                b = Aabb::new(b.min.min(q.aabb.min), b.max.max(q.aabb.max));
            }
            let s = b.size();
            println!("BOX {name} {:.3} {:.3} {:.3} {:.4}", s.x, s.y, s.z, p.yaw);
        }
    }

    #[test]
    fn climbables_hang_free_and_lead_onto_a_surface() {
        let level = Level::build();
        for c in &level.climbs {
            let mid = c.area.center();
            let p = c.hang(Vec3::new(mid.x, c.area.min.y.max(0.0), mid.z), 0.07);
            assert!(!level.inside_any(p + Vec3::Y * 0.06), "{}: hanging spot is inside something", c.name);
            assert_eq!(level.climb_near(p, 0.07, 0.12), level.climbs.iter().position(|o| o.name == c.name));
            // Over the top: a surface at the height the thing hangs from.
            let over = p.xz() - c.normal * 0.18;
            let g = level.ground_under(over, 0.05, c.area.max.y + 0.05, 0.001);
            assert!((g - c.area.max.y).abs() < 0.06, "{}: nothing to climb onto (ground {g})", c.name);
        }
    }

    #[test]
    fn hiding_spots() {
        let level = Level::build();
        assert_eq!(level.hide_at(Vec3::new(-4.0, 0.0, -3.0)), Some(HideKind::UnderFurniture));
        assert_eq!(level.hide_at(Vec3::new(-7.2, 0.0, 3.3)), Some(HideKind::UnderBed));
        assert_eq!(level.hide_at(Vec3::new(-7.4, 0.0, -1.0)), Some(HideKind::Box));
        assert_eq!(level.hide_at(Vec3::new(NEST.x, 0.0, NEST.y)), Some(HideKind::Nest));
        assert_eq!(level.hide_at(Vec3::new(2.0, 0.0, 0.0)), None);
        assert!(level.wall_between(Vec3::new(-4.0, 1.0, -1.0), Vec3::new(4.0, 1.0, -1.0)));
        assert!(!level.wall_between(Vec3::new(2.0, 1.0, 0.0), Vec3::new(5.0, 1.0, 2.0)));
    }

    #[test]
    fn mouse_can_get_into_the_box_and_cabinet() {
        let level = Level::build();
        // Box entrance faces +x: walk in from the east under the flap.
        let p = walk(&level, Vec3::new(-6.8, 0.0, -1.0), Vec3::new(-1.0, 0.0, 0.0), 10, 0.06, 0.1);
        assert_eq!(level.hide_at(p), Some(HideKind::Box), "stopped at {p}");
        // The owner can't: the flap is in the way.
        let p = walk(&level, Vec3::new(-6.5, 0.0, -1.0), Vec3::new(-1.0, 0.0, 0.0), 10, 0.3, 1.8);
        assert!(p.x > -6.95);
    }
}
