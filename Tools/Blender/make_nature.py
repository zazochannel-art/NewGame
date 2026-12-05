# Builds LOST ISLAND's own low-poly nature pack in Blender (trees, rocks, bushes, grass) and exports it as one .glb.
# Everything is generated from code with a fixed seed, so the models are original and the same on every run.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_nature.py -- [--preview]
# Output: Tools/Blender/Export/li_nature.glb (+ li_nature_preview.png with --preview).
# Then import into Unreal with Tools/Blender/import_nature.py.
# Units are metres (glTF); Unreal scales them to centimetres. Every model stands on its origin.
import math
import os
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "Export")
SEED = 7341


def linear(r, g, b):
    """sRGB 0..1 -> linear (glTF base colours are linear)."""
    return tuple(c ** 2.2 for c in (r, g, b))


def make_material(name, srgb, roughness=0.9, two_sided=False):
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    if hasattr(mat, "use_nodes") and not mat.use_nodes:
        mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*linear(*srgb), 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    mat.diffuse_color = (*linear(*srgb), 1.0)  # workbench preview
    mat.use_backface_culling = not two_sided  # glTF doubleSided = not culling
    return mat


M = {
    "bark": make_material("M_LI_Bark", (0.36, 0.25, 0.17)),
    "bark_pale": make_material("M_LI_BarkPale", (0.84, 0.82, 0.76)),
    "bark_mark": make_material("M_LI_BarkMark", (0.20, 0.19, 0.18)),
    "leaf": make_material("M_LI_Leaf", (0.27, 0.50, 0.20)),
    "leaf_sun": make_material("M_LI_LeafSun", (0.42, 0.64, 0.25)),
    "leaf_yellow": make_material("M_LI_LeafYellow", (0.58, 0.68, 0.24)),
    "pine": make_material("M_LI_Pine", (0.15, 0.36, 0.25)),
    "pine_sun": make_material("M_LI_PineSun", (0.24, 0.46, 0.30)),
    "rock": make_material("M_LI_Rock", (0.50, 0.49, 0.46)),
    "rock_dark": make_material("M_LI_RockDark", (0.38, 0.37, 0.36)),
    "moss": make_material("M_LI_Moss", (0.36, 0.48, 0.22)),
    "bush": make_material("M_LI_Bush", (0.23, 0.44, 0.19)),
    "bush_sun": make_material("M_LI_BushSun", (0.36, 0.56, 0.23)),
    "grass": make_material("M_LI_Grass", (0.33, 0.55, 0.20)),
    "grass_tip": make_material("M_LI_GrassTip", (0.52, 0.67, 0.27)),
}


class Model:
    """One bmesh with a material slot per colour; primitives are placed with a 4x4 matrix."""

    def __init__(self, name, rng):
        self.name = name
        self.rng = rng
        self.bm = bmesh.new()
        self.mats = []
        self.solid = True  # closed shapes: merge seams and make normals consistent

    def slot(self, mat):
        if mat not in self.mats:
            self.mats.append(mat)
        return self.mats.index(mat)

    def _finish(self, verts, mat, jitter=0.0, top=None, top_z=0.7):
        if jitter > 0.0:
            center = sum((v.co for v in verts), Vector()) / len(verts)
            for v in verts:
                v.co = center + (v.co - center) * (1.0 + self.rng.uniform(-jitter, jitter))
        faces = {f for v in verts for f in v.link_faces}
        base, up = self.slot(mat), self.slot(top) if top else None
        for f in faces:
            f.normal_update()
            f.material_index = up if (up is not None and f.normal.z > top_z) else base
        return faces

    def cone(self, matrix, segments, r1, r2, depth, mat, jitter=0.0, top=None, top_z=0.7):
        # bmesh cones are centred on the origin; shift so they stand on it (0..depth along +Z).
        res = bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segments,
                                    radius1=r1, radius2=max(r2, 0.0), depth=depth,
                                    matrix=matrix @ Matrix.Translation((0, 0, depth / 2)))
        return self._finish(res["verts"], mat, jitter, top, top_z)

    def blob(self, matrix, mat, jitter=0.15, subdiv=1, top=None, top_z=0.7):
        res = bmesh.ops.create_icosphere(self.bm, subdivisions=subdiv, radius=1.0, matrix=matrix)
        return self._finish(res["verts"], mat, jitter, top, top_z)

    def tri_strip(self, points, mat):
        """A flat blade, built double-sided (front and back faces on separate vertices) so it needs no two-sided
        material. Points alternate left/right going up; the last point is the tip."""
        self.solid = False
        for back in (False, True):
            verts = [self.bm.verts.new(p) for p in points]
            for i in range(len(verts) - 2):
                tri = [verts[i], verts[i + 1], verts[i + 2]]
                if (i % 2 == 1) != back:  # strip triangles alternate winding; the back copy is reversed
                    tri.reverse()
                self.bm.faces.new(tri)
            self._finish(verts, mat)

    def build(self):
        if self.solid:
            bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.0005)
            bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mesh = bpy.data.meshes.new(self.name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        for poly in mesh.polygons:
            poly.use_smooth = False  # faceted low-poly look
        for mat in self.mats:
            mesh.materials.append(mat)
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj


def T(x=0.0, y=0.0, z=0.0):
    return Matrix.Translation((x, y, z))


def S(x, y=None, z=None):
    y = x if y is None else y
    z = x if z is None else z
    return Matrix.Diagonal((x, y, z, 1.0))


def R(yaw=0.0, pitch=0.0):
    return Matrix.Rotation(math.radians(yaw), 4, "Z") @ Matrix.Rotation(math.radians(pitch), 4, "Y")


# ---------------------------------------------------------------- trees (~6-8 m)

def tree_round(name, rng):
    m = Model(name, rng)
    m.cone(T(), 7, 0.26, 0.14, 3.4, M["bark"], jitter=0.08)
    for yaw in (20, 150, 260):  # two short branches into the crown
        m.cone(T(0, 0, 2.3) @ R(yaw, 40), 5, 0.09, 0.05, 1.3, M["bark"])
    crown = [(0, 0, 4.7, 1.7), (0.9, 0.3, 4.1, 1.2), (-0.8, 0.6, 4.2, 1.25), (0.2, -0.9, 4.0, 1.15), (0, 0.1, 5.7, 1.1)]
    for x, y, z, r in crown:
        r *= rng.uniform(0.9, 1.1)
        m.blob(T(x, y, z) @ S(r, r, r * 0.85), M["leaf"], 0.12, 2, top=M["leaf_sun"], top_z=0.55)
    return m.build()


def tree_pine(name, rng):
    m = Model(name, rng)
    m.cone(T(), 6, 0.22, 0.10, 2.0, M["bark"], jitter=0.06)
    z, radius = 1.3, 2.0
    for tier in range(5):
        m.cone(T(0, 0, z) @ R(rng.uniform(0, 60)), 8, radius, 0.0 if tier == 4 else radius * 0.25, 1.9,
               M["pine"], jitter=0.1, top=M["pine_sun"], top_z=0.75)
        z += 1.25
        radius *= 0.78
    return m.build()


def tree_birch(name, rng):
    m = Model(name, rng)
    m.cone(T(), 6, 0.17, 0.08, 5.6, M["bark_pale"], jitter=0.05)
    for z in (0.7, 1.6, 2.4, 3.3, 4.1):  # dark bark marks
        m.cone(T(0, 0, z) @ R(rng.uniform(0, 360)), 6, 0.165 - z * 0.012, 0.16 - z * 0.012, 0.08, M["bark_mark"])
    for x, y, z, r in [(0, 0, 5.3, 1.1), (0.5, 0.3, 4.4, 0.9), (-0.45, -0.3, 4.6, 0.85), (0, 0, 6.3, 0.75)]:
        m.blob(T(x, y, z) @ S(r * 0.85, r * 0.85, r * 1.35), M["leaf_yellow"], 0.12, 2, top=M["leaf_sun"], top_z=0.6)
    return m.build()


# ---------------------------------------------------------------- rocks (~1.7 m wide, fitted in game)

def rock(name, rng, scale, moss):
    m = Model(name, rng)
    faces = m.blob(T(0, 0, scale[2] * 0.55) @ R(rng.uniform(0, 360)) @ S(*scale), M["rock"], 0.2, 2,
                   top=M["moss"] if moss else M["rock"], top_z=0.8)
    verts = {v for f in faces for v in f.verts}
    floor = scale[2] * 0.2  # flatten the underside so it sits on the ground
    for v in verts:
        v.co.z = max(v.co.z, floor) - floor
    # a smaller second stone leaning on it
    m.blob(T(scale[0] * 0.8, scale[1] * 0.3, scale[2] * 0.25) @ S(scale[0] * 0.38, scale[1] * 0.35, scale[2] * 0.32),
           M["rock_dark"], 0.18, 1)
    return m.build()


# ---------------------------------------------------------------- bushes (~1.3 m wide)

def bush(name, rng, lumps):
    m = Model(name, rng)
    for i in range(lumps):
        angle = i / lumps * math.tau + rng.uniform(-0.3, 0.3)
        dist = 0.0 if i == 0 else rng.uniform(0.3, 0.45)
        r = rng.uniform(0.38, 0.5) if i == 0 else rng.uniform(0.28, 0.4)
        m.blob(T(math.cos(angle) * dist, math.sin(angle) * dist, r * 0.8) @ S(r, r, r * 0.9),
               M["bush"], 0.14, 2, top=M["bush_sun"], top_z=0.5)
    return m.build()


# ---------------------------------------------------------------- grass clump (~0.4 m)

def grass(name, rng, blades):
    m = Model(name, rng)
    for i in range(blades):
        yaw = rng.uniform(0, math.tau)
        base = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.0, 0.09)
        lean = Vector((math.cos(yaw), math.sin(yaw), 0)) * rng.uniform(0.05, 0.16)
        side = Vector((-math.sin(yaw + 1.2), math.cos(yaw + 1.2), 0))
        height = rng.uniform(0.25, 0.45)
        width = rng.uniform(0.018, 0.028)
        lower = [base - side * width, base + side * width,
                 base + lean * 0.35 + Vector((0, 0, height * 0.5)) - side * width * 0.7,
                 base + lean * 0.35 + Vector((0, 0, height * 0.5)) + side * width * 0.7]
        m.tri_strip(lower, M["grass"])
        tip = [lower[2], lower[3], base + lean + Vector((0, 0, height))]
        m.tri_strip(tip, M["grass_tip"])
    return m.build()


def build_all():
    rng = random.Random(SEED)
    return [
        tree_round("Tree_Round", rng),
        tree_round("Tree_RoundB", rng),
        tree_pine("Tree_Pine", rng),
        tree_birch("Tree_Birch", rng),
        rock("Rock_Boulder", rng, (1.0, 0.8, 0.62), moss=True),
        rock("Rock_Flat", rng, (1.0, 0.9, 0.42), moss=False),
        rock("Rock_Tall", rng, (0.8, 0.7, 0.85), moss=True),
        bush("Bush_Round", rng, 6),
        bush("Bush_Wide", rng, 8),
        grass("Grass_Clump", rng, 11),
    ]


def render_preview(objects, path):
    scene = bpy.context.scene
    x = 0.0
    placed = []
    for obj in objects:
        width = max(obj.dimensions.x, obj.dimensions.y)
        scale = 4.0 if obj.name.startswith("Grass") else 1.0
        obj.scale = (scale,) * 3
        obj.location.x = x + width * scale / 2
        placed.append(obj)
        x += width * scale + 0.8
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = x + 1.0
    cam = bpy.data.objects.new("Cam", cam_data)
    scene.collection.objects.link(cam)
    scene.render.resolution_y = int(2400 * 9.5 / cam_data.ortho_scale)
    cam.location = (x / 2, -30.0, 5.3)
    cam.rotation_euler = (math.radians(88), 0, 0)
    scene.camera = cam
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.show_shadows = True
    scene.render.resolution_x = 2400
    scene.render.film_transparent = False
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    for obj in placed:  # back to the origin for export
        obj.location = (0, 0, 0)
        obj.scale = (1, 1, 1)
    bpy.data.objects.remove(cam)


def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj)
    os.makedirs(OUT, exist_ok=True)
    objects = build_all()
    for obj in objects:
        print("LINature %s tris=%d size=%.2fx%.2fx%.2f m" % (
            obj.name, sum(len(p.vertices) - 2 for p in obj.data.polygons), *obj.dimensions))
    if "--preview" in args:
        render_preview(objects, os.path.join(OUT, "li_nature_preview.png"))
    glb = os.path.join(OUT, "li_nature.glb")
    bpy.ops.export_scene.gltf(filepath=glb, export_format="GLB", use_selection=False, export_apply=True)
    print("LINature DONE %s" % glb)


main()
