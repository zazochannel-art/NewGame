//! The house and garden: three rooms (kitchen, bedroom, living room), furniture to climb, a mouse hole in the
//! south wall, and the collision boxes everything moves against. Units are metres at human scale, so the
//! mouse (12 cm) sees giant chairs and tables.

use bevy::prelude::*;

pub const WALL_HEIGHT: f32 = 2.6;
pub const WALL_T: f32 = 0.2;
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
        Self::new(
            Vec3::new(x - sx * 0.5, y0, z - sz * 0.5),
            Vec3::new(x + sx * 0.5, y1, z + sz * 0.5),
        )
    }
    pub fn overlaps(&self, o: &Aabb) -> bool {
        self.min.x < o.max.x
            && self.max.x > o.min.x
            && self.min.y < o.max.y
            && self.max.y > o.min.y
            && self.min.z < o.max.z
            && self.max.z > o.min.z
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

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Look {
    Wall,
    Wood,
    DarkWood,
    Fabric,
    Bed,
    Metal,
    White,
}

/// All collision boxes. Walls are marked so sight lines can check them.
#[derive(Resource, Default)]
pub struct Level {
    pub boxes: Vec<Aabb>,
    pub walls: Vec<Aabb>,
    looks: Vec<Look>,
}

impl Level {
    fn add(&mut self, b: Aabb, look: Look) {
        self.boxes.push(b);
        self.looks.push(look);
        if look == Look::Wall {
            self.walls.push(b);
        }
    }

    fn table(&mut self, x: f32, z: f32, sx: f32, sz: f32, top: f32, look: Look) {
        self.add(Aabb::block(x, z, sx, sz, top - 0.05, top), look);
        let leg = 0.06;
        for (dx, dz) in [(-1.0, -1.0), (1.0, -1.0), (-1.0, 1.0), (1.0, 1.0)] {
            self.add(
                Aabb::block(
                    x + dx * (sx * 0.5 - leg),
                    z + dz * (sz * 0.5 - leg),
                    leg,
                    leg,
                    0.0,
                    top - 0.05,
                ),
                look,
            );
        }
    }

    /// A wall along X (at z) or Z (at x) from `a` to `b`, with gaps `(from, to)` that are doorways.
    fn wall_x(&mut self, z: f32, a: f32, b: f32, gaps: &[(f32, f32)]) {
        let mut start = a;
        for &(g0, g1) in gaps.iter().chain(std::iter::once(&(b, b))) {
            if g0 > start {
                self.add(
                    Aabb::new(
                        Vec3::new(start, 0.0, z - WALL_T * 0.5),
                        Vec3::new(g0, WALL_HEIGHT, z + WALL_T * 0.5),
                    ),
                    Look::Wall,
                );
            }
            start = g1;
        }
    }
    fn wall_z(&mut self, x: f32, a: f32, b: f32, gaps: &[(f32, f32)]) {
        let mut start = a;
        for &(g0, g1) in gaps.iter().chain(std::iter::once(&(b, b))) {
            if g0 > start {
                self.add(
                    Aabb::new(
                        Vec3::new(x - WALL_T * 0.5, 0.0, start),
                        Vec3::new(x + WALL_T * 0.5, WALL_HEIGHT, g0),
                    ),
                    Look::Wall,
                );
            }
            start = g1;
        }
    }

    pub fn build() -> Self {
        let mut l = Level::default();
        // Outer walls; the south one has the mouse hole (a gap with wall above it).
        l.wall_x(-6.0, -8.1, 8.1, &[]);
        l.wall_x(
            6.0,
            -8.1,
            8.1,
            &[(HOLE_X - HOLE_W * 0.5, HOLE_X + HOLE_W * 0.5)],
        );
        l.add(
            Aabb::new(
                Vec3::new(HOLE_X - HOLE_W * 0.5, HOLE_H, 6.0 - WALL_T * 0.5),
                Vec3::new(HOLE_X + HOLE_W * 0.5, WALL_HEIGHT, 6.0 + WALL_T * 0.5),
            ),
            Look::Wall,
        );
        l.wall_z(-8.0, -6.0, 6.0, &[]);
        l.wall_z(8.0, -6.0, 6.0, &[]);
        // Inner walls with doorways.
        l.wall_z(0.0, -6.0, 6.0, &[(-3.6, -2.4), (2.4, 3.6)]);
        l.wall_x(0.0, -8.0, 0.0, &[(-4.6, -3.4)]);

        // Kitchen: table + chair (the way up to the cheese), counter + stool, fridge.
        l.table(-4.0, -3.0, 1.6, 0.9, 0.78, Look::Wood);
        l.add(
            Aabb::block(-4.0, -2.05, 0.45, 0.45, 0.0, 0.47),
            Look::DarkWood,
        ); // chair seat (solid, simple)
        l.add(
            Aabb::block(-4.0, -1.85, 0.45, 0.06, 0.47, 0.98),
            Look::DarkWood,
        ); // chair back
        l.add(Aabb::block(-5.0, -5.7, 6.0, 0.6, 0.0, 0.9), Look::White); // counter
        l.add(
            Aabb::block(-4.0, -4.9, 0.35, 0.35, 0.0, 0.55),
            Look::DarkWood,
        ); // stool
        l.add(Aabb::block(-1.0, -5.6, 0.8, 0.7, 0.0, 1.9), Look::Metal); // fridge

        // Living room: sofa, armchair, coffee table (hiding spot, the key), TV stand.
        l.add(Aabb::block(5.0, -5.25, 2.4, 0.9, 0.0, 0.45), Look::Fabric);
        l.add(Aabb::block(5.0, -5.6, 2.4, 0.2, 0.45, 0.95), Look::Fabric);
        l.add(Aabb::block(1.6, -5.2, 0.9, 0.9, 0.0, 0.45), Look::Fabric);
        l.table(4.6, -3.2, 1.2, 0.7, 0.42, Look::DarkWood);
        l.add(Aabb::block(7.7, 0.5, 0.4, 1.8, 0.0, 0.55), Look::DarkWood);
        l.table(5.5, 3.5, 1.4, 0.9, 0.74, Look::Wood); // a second table, another place to hide

        // Bedroom: bed, toy box -> dresser -> bookshelf (the cookie on top), nightstand.
        l.add(Aabb::block(-7.2, 3.3, 1.6, 2.2, 0.0, 0.5), Look::Bed);
        l.add(Aabb::block(-6.1, 4.8, 0.5, 0.45, 0.0, 0.6), Look::DarkWood);
        l.add(Aabb::block(-4.0, 5.45, 0.55, 0.5, 0.0, 0.5), Look::Fabric); // toy box
        l.add(Aabb::block(-3.0, 5.6, 1.2, 0.6, 0.0, 1.0), Look::Wood); // dresser
        l.add(Aabb::block(-1.85, 5.7, 0.8, 0.4, 0.0, 1.45), Look::DarkWood); // bookshelf
        l
    }

    /// Spawn meshes for every box plus floors and the garden.
    pub fn spawn(
        &self,
        commands: &mut Commands,
        meshes: &mut Assets<Mesh>,
        materials: &mut Assets<StandardMaterial>,
    ) {
        let mut mat = |c: Color, rough: f32, metal: f32| {
            materials.add(StandardMaterial {
                base_color: c,
                perceptual_roughness: rough,
                metallic: metal,
                ..default()
            })
        };
        let wall = mat(Color::srgb(0.93, 0.88, 0.78), 0.9, 0.0);
        let wood = mat(Color::srgb(0.66, 0.46, 0.28), 0.6, 0.0);
        let dark = mat(Color::srgb(0.40, 0.26, 0.16), 0.6, 0.0);
        let fabric = mat(Color::srgb(0.30, 0.45, 0.62), 0.95, 0.0);
        let bed = mat(Color::srgb(0.85, 0.40, 0.45), 0.95, 0.0);
        let metal = mat(Color::srgb(0.86, 0.88, 0.90), 0.3, 0.5);
        let white = mat(Color::srgb(0.95, 0.95, 0.93), 0.5, 0.0);
        let cube = meshes.add(Cuboid::new(1.0, 1.0, 1.0));
        for (b, look) in self.boxes.iter().zip(&self.looks) {
            let m = match look {
                Look::Wall => &wall,
                Look::Wood => &wood,
                Look::DarkWood => &dark,
                Look::Fabric => &fabric,
                Look::Bed => &bed,
                Look::Metal => &metal,
                Look::White => &white,
            };
            commands.spawn((
                Mesh3d(cube.clone()),
                MeshMaterial3d(m.clone()),
                Transform::from_translation(b.center()).with_scale(b.size()),
            ));
        }
        let floors = [
            (
                Vec2::new(-4.0, -3.0),
                Vec2::new(8.0, 6.0),
                Color::srgb(0.82, 0.84, 0.86),
            ), // kitchen tiles
            (
                Vec2::new(-4.0, 3.0),
                Vec2::new(8.0, 6.0),
                Color::srgb(0.55, 0.42, 0.55),
            ), // bedroom carpet
            (
                Vec2::new(4.0, 0.0),
                Vec2::new(8.0, 12.0),
                Color::srgb(0.62, 0.44, 0.27),
            ), // living room boards
        ];
        for (c, size, color) in floors {
            commands.spawn((
                Mesh3d(meshes.add(Plane3d::default().mesh().size(size.x, size.y))),
                MeshMaterial3d(mat(color, 0.8, 0.0)),
                Transform::from_xyz(c.x, 0.002, c.y),
            ));
        }
        commands.spawn((
            Mesh3d(meshes.add(Plane3d::default().mesh().size(80.0, 80.0))),
            MeshMaterial3d(mat(Color::srgb(0.35, 0.58, 0.25), 0.95, 0.0)),
            Transform::from_xyz(0.0, 0.0, 0.0),
        ));
        // Garden: bushes along the house, flowers, and stepping stones leading to the hole.
        let bush = meshes.add(Sphere::new(1.0).mesh().ico(2).unwrap());
        let leaf = mat(Color::srgb(0.20, 0.45, 0.18), 0.9, 0.0);
        let stem = meshes.add(Cylinder::new(0.012, 1.0));
        let stem_mat = mat(Color::srgb(0.25, 0.55, 0.2), 0.9, 0.0);
        let petals = [
            mat(Color::srgb(0.95, 0.3, 0.35), 0.7, 0.0),
            mat(Color::srgb(1.0, 0.85, 0.2), 0.7, 0.0),
            mat(Color::srgb(0.6, 0.45, 0.95), 0.7, 0.0),
        ];
        let blossom = meshes.add(Sphere::new(0.07).mesh().ico(1).unwrap());
        let stone = meshes.add(Cylinder::new(0.2, 0.03));
        let stone_mat = mat(Color::srgb(0.6, 0.6, 0.58), 0.9, 0.0);
        for i in 0..14 {
            let x = -7.5 + i as f32 * 1.15;
            if (x - HOLE_X).abs() < 1.0 {
                continue;
            }
            let r = 0.35 + (i % 3) as f32 * 0.12;
            commands.spawn((
                Mesh3d(bush.clone()),
                MeshMaterial3d(leaf.clone()),
                Transform::from_xyz(x, r * 0.6, 6.55).with_scale(Vec3::new(r, r * 0.8, r)),
            ));
        }
        for i in 0..40 {
            let x = -9.0 + (i % 10) as f32 * 2.1 + ((i * 7) % 5) as f32 * 0.17;
            let z = 7.2 + (i / 10) as f32 * 1.3 + ((i * 3) % 4) as f32 * 0.2;
            if (x - HOLE_X).abs() < 0.7 {
                continue;
            }
            let h = 0.3 + ((i * 5) % 4) as f32 * 0.08;
            commands.spawn((
                Mesh3d(stem.clone()),
                MeshMaterial3d(stem_mat.clone()),
                Transform::from_xyz(x, h * 0.5, z).with_scale(Vec3::new(1.0, h, 1.0)),
            ));
            commands.spawn((
                Mesh3d(blossom.clone()),
                MeshMaterial3d(petals[i % 3].clone()),
                Transform::from_xyz(x, h, z),
            ));
        }
        for i in 0..6 {
            commands.spawn((
                Mesh3d(stone.clone()),
                MeshMaterial3d(stone_mat.clone()),
                Transform::from_xyz(
                    HOLE_X + (i % 2) as f32 * 0.15 - 0.07,
                    0.015,
                    6.6 + i as f32 * 0.5,
                ),
            ));
        }
        // A dark patch behind the mouse hole so it reads as a hole.
        commands.spawn((
            Mesh3d(meshes.add(Cuboid::new(HOLE_W, HOLE_H, 0.01))),
            MeshMaterial3d(mat(Color::srgb(0.05, 0.04, 0.03), 1.0, 0.0)),
            Transform::from_xyz(HOLE_X, HOLE_H * 0.5, 6.0 + WALL_T * 0.5 + 0.005),
        ));
    }

    /// Highest box top under `p` (x, z) that is at or below `y + step` (the floor is 0).
    pub fn ground_under(&self, p: Vec2, radius: f32, y: f32, step: f32) -> f32 {
        let foot = Aabb::new(
            Vec3::new(p.x - radius, -1.0, p.y - radius),
            Vec3::new(p.x + radius, y + step, p.y + radius),
        );
        self.boxes
            .iter()
            .filter(|b| {
                b.max.y <= y + step
                    && foot.min.x < b.max.x
                    && foot.max.x > b.min.x
                    && foot.min.z < b.max.z
                    && foot.max.z > b.min.z
            })
            .map(|b| b.max.y)
            .fold(0.0, f32::max)
    }

    /// Whether something low is over the mouse (under a table or chair): the owner cannot see it there.
    pub fn covered(&self, p: Vec3) -> bool {
        self.boxes.iter().any(|b| {
            b.min.y > p.y + 0.1 && b.min.y < 1.2 && b.contains_xz(p.xz()) && b.max.y - b.min.y < 0.2
        })
    }

    /// Whether a straight sight line between two points passes through a wall.
    pub fn wall_between(&self, a: Vec3, b: Vec3) -> bool {
        let steps = (a.distance(b) / 0.1).ceil() as usize;
        (1..steps).any(|i| {
            let p = a.lerp(b, i as f32 / steps as f32);
            self.walls.iter().any(|w| w.contains(p))
        })
    }

    pub fn inside_any(&self, p: Vec3) -> bool {
        self.boxes.iter().any(|b| b.contains(p))
    }
}

/// Move a body (feet at `pos`, footprint `radius`, `height`) by `delta` against the boxes, axis by axis.
/// Steps up ledges lower than `step`; boxes whose bottom is above `max_reach` are ignored (the owner walks
/// under nothing, the mouse under tables). Returns whether a horizontal move was blocked.
pub fn move_body(
    level: &Level,
    pos: &mut Vec3,
    delta: Vec3,
    radius: f32,
    height: f32,
    step: f32,
) -> bool {
    let mut blocked = false;
    for axis in [0usize, 2] {
        let mut next = *pos;
        next[axis] += delta[axis];
        let body = Aabb::new(
            Vec3::new(next.x - radius, next.y + 0.001, next.z - radius),
            Vec3::new(next.x + radius, next.y + height, next.z + radius),
        );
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
        // Walk north from the garden through the hole.
        let mut pos = Vec3::new(HOLE_X, 0.0, 6.4);
        for _ in 0..20 {
            move_body(
                &level,
                &mut pos,
                Vec3::new(0.0, 0.0, -0.05),
                0.1,
                0.14,
                0.05,
            );
        }
        assert!(pos.z < 5.7, "mouse stuck at {pos}");
        // A metre to the side there is only wall.
        let mut pos = Vec3::new(HOLE_X + 1.0, 0.0, 6.4);
        for _ in 0..20 {
            move_body(
                &level,
                &mut pos,
                Vec3::new(0.0, 0.0, -0.05),
                0.1,
                0.14,
                0.05,
            );
        }
        assert!(pos.z > 6.0);
        // The owner is too big for the hole.
        let mut pos = Vec3::new(HOLE_X, 0.0, 6.6);
        for _ in 0..20 {
            move_body(
                &level,
                &mut pos,
                Vec3::new(0.0, 0.0, -0.05),
                0.35,
                1.8,
                0.05,
            );
        }
        assert!(pos.z > 6.0);
    }

    #[test]
    fn under_the_table_is_covered() {
        let level = Level::build();
        assert!(level.covered(Vec3::new(-4.0, 0.0, -3.0)));
        assert!(!level.covered(Vec3::new(2.0, 0.0, 0.0)));
        assert!(level.wall_between(Vec3::new(-4.0, 1.0, -1.0), Vec3::new(4.0, 1.0, -1.0)));
        assert!(!level.wall_between(Vec3::new(2.0, 1.0, 0.0), Vec3::new(5.0, 1.0, 2.0)));
    }
}
