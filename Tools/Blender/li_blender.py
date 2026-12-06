# Shared helpers for LOST ISLAND's Blender model scripts (make_nature.py, make_buildings.py).
# Models are built from code with bmesh: flat-shaded low-poly, one material per colour, metres, standing on the origin.
import colorsys
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "Export")

# Cartoon look: rounded corners, smooth curved surfaces, brighter colours, darker undersides instead of random facets.
SATURATION = 1.25
BEVEL_MAX = 0.12  # metres
SMOOTH_ANGLE = 40.0  # degrees: edges sharper than this stay crisp


def linear(r, g, b):
    """sRGB 0..1 -> linear (glTF base colours are linear), with the cartoon saturation boost."""
    h, s, v = colorsys.rgb_to_hsv(r, g, b)
    r, g, b = colorsys.hsv_to_rgb(h, min(1.0, s * SATURATION), min(1.0, v * 1.04))
    return tuple(c ** 2.2 for c in (r, g, b))


def make_material(name, srgb, roughness=0.9, metallic=0.0, two_sided=False):
    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    if hasattr(mat, "use_nodes") and not mat.use_nodes:
        mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*linear(*srgb), 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    mat.diffuse_color = (*linear(*srgb), 1.0)  # workbench preview
    mat.use_backface_culling = not two_sided  # glTF doubleSided = not culling
    return mat


def T(x=0.0, y=0.0, z=0.0):
    return Matrix.Translation((x, y, z))


def S(x, y=None, z=None):
    y = x if y is None else y
    z = x if z is None else z
    return Matrix.Diagonal((x, y, z, 1.0))


def R(yaw=0.0, pitch=0.0, roll=0.0):
    return (Matrix.Rotation(math.radians(yaw), 4, "Z") @ Matrix.Rotation(math.radians(pitch), 4, "Y")
            @ Matrix.Rotation(math.radians(roll), 4, "X"))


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

    def _finish(self, verts, mat, jitter=0.0, top=None, top_z=0.7, alt=None, alt_chance=0.35):
        jitter *= 0.35  # softer, rounder silhouettes
        if jitter > 0.0:
            center = sum((v.co for v in verts), Vector()) / len(verts)
            for v in verts:
                v.co = center + (v.co - center) * (1.0 + self.rng.uniform(-jitter, jitter))
        faces = {f for v in verts for f in v.link_faces}
        base, up = self.slot(mat), self.slot(top) if top else None
        other = self.slot(alt) if alt else None
        for f in sorted(faces, key=lambda face: face.index):  # stable order: same result every run
            f.normal_update()
            if up is not None and f.normal.z > top_z:
                f.material_index = up
            elif other is not None and f.normal.z < -0.15:
                f.material_index = other  # darker underside: two-tone cartoon shading
            else:
                f.material_index = base
        return faces

    def box(self, center, half, mat, rot=None):
        """Axis box with half extents `half`, centred on `center`, optionally rotated (a 4x4 matrix) about its centre."""
        matrix = T(*center) @ (rot if rot is not None else Matrix.Identity(4)) @ S(*(h * 2.0 for h in half))
        res = bmesh.ops.create_cube(self.bm, size=1.0, matrix=matrix)
        offset = min(min(half) * 0.3, BEVEL_MAX)
        if offset > 0.002:  # rounded corners
            edges = list({e for v in res["verts"] for e in v.link_edges})
            bev = bmesh.ops.bevel(self.bm, geom=edges, offset=offset, segments=3, profile=0.5, affect="EDGES",
                                  clamp_overlap=True)
            return self._finish([v for v in set(res["verts"]) | set(bev["verts"]) if v.is_valid], mat)
        return self._finish(res["verts"], mat)

    def cone(self, matrix, segments, r1, r2, depth, mat, jitter=0.0, top=None, top_z=0.7, alt=None):
        # bmesh cones are centred on the origin; shift so they stand on it (0..depth along +Z).
        segments = max(segments * 2, 12)  # round, not faceted
        res = bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segments,
                                    radius1=r1, radius2=max(r2, 0.0), depth=depth,
                                    matrix=matrix @ Matrix.Translation((0, 0, depth / 2)))
        return self._finish(res["verts"], mat, jitter, top, top_z, alt)

    def blob(self, matrix, mat, jitter=0.15, subdiv=1, top=None, top_z=0.7, alt=None):
        res = bmesh.ops.create_icosphere(self.bm, subdivisions=min(subdiv + 1, 3), radius=1.0, matrix=matrix)
        # one clean colour per blob: patches on a smooth sphere read as camouflage, not cartoon
        return self._finish(res["verts"], mat, jitter)

    def prism(self, profile, x0, x1, mat):
        """A convex YZ profile (list of (y, z), any winding) extruded along X from x0 to x1 (gables, roof caps)."""
        a = [self.bm.verts.new((x0, y, z)) for y, z in profile]
        b = [self.bm.verts.new((x1, y, z)) for y, z in profile]
        self.bm.faces.new(a)
        self.bm.faces.new(list(reversed(b)))
        n = len(profile)
        for i in range(n):
            j = (i + 1) % n
            self.bm.faces.new((a[i], a[j], b[j], b[i]))
        return self._finish(a + b, mat)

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
            poly.use_smooth = True  # smooth curved surfaces...
        mesh.set_sharp_from_angle(angle=math.radians(SMOOTH_ANGLE))  # ...with crisp hard edges
        for mat in self.mats:
            mesh.materials.append(mat)
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj


def render_preview(objects, path, upscale=None, view_yaw=0.0, grouped=False, base_z=1.0):
    """Line the models up along X and render one workbench image (upscale: name prefix -> scale for tiny models).
    grouped: objects sharing a name prefix before "_" (a body and its wheels) move together, keeping their layout.
    An object may carry a "preview_offset" (x, y, z) property: where it sits in its group (an animal leg at its hip)."""
    scene = bpy.context.scene
    upscale = upscale or {}
    originals = list(objects)
    x, top = 0.0, 0.0
    if grouped:
        groups = {}
        for obj in objects:
            groups.setdefault(obj.name.split("_")[0], []).append(obj)
        for members in groups.values():
            xs = [c[0] + o.get("preview_offset", (0, 0, 0))[0] for o in members
                  for c in (o.matrix_world @ v.co for v in o.data.vertices)]
            for o in members:
                o.rotation_euler = (0, 0, math.radians(view_yaw))
                off = Matrix.Rotation(math.radians(view_yaw), 4, "Z") @ Vector(o.get("preview_offset", (0, 0, 0)))
                o.location = (x - min(xs) + off.x, off.y, base_z + off.z)  # vehicles: chassis centre ~1 m up
                top = max(top, base_z + off.z + max((o.matrix_world @ v.co).z for v in o.data.vertices))
            x += max(xs) - min(xs) + 1.0
        objects = []
    for obj in objects:
        scale = next((s for prefix, s in upscale.items() if obj.name.startswith(prefix)), 1.0)
        width = max(obj.dimensions.x, obj.dimensions.y) * scale
        obj.scale = (scale,) * 3
        obj.rotation_euler = (0, 0, math.radians(view_yaw))
        obj.location.x = x + width / 2
        x += width + 0.8
        top = max(top, obj.dimensions.z * scale)
    cam_data = bpy.data.cameras.new("Cam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = x + 1.0
    cam = bpy.data.objects.new("Cam", cam_data)
    scene.collection.objects.link(cam)
    scene.render.resolution_x = 2400
    scene.render.resolution_y = max(300, int(2400 * (top + 1.5) / cam_data.ortho_scale))
    cam.location = (x / 2, -60.0, top / 2 + 0.2 + 60.0 * math.tan(math.radians(2)))
    cam.rotation_euler = (math.radians(88), 0, 0)
    scene.camera = cam
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "MATERIAL"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.show_shadows = True
    scene.render.film_transparent = False
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    for obj in originals:  # back to the origin for export
        obj.location = (0, 0, 0)
        obj.scale = (1, 1, 1)
        obj.rotation_euler = (0, 0, 0)
    bpy.data.objects.remove(cam)


def run(tag, file_stem, build_all, upscale=None, view_yaw=0.0, grouped=False, base_z=1.0, vertex_colors=False):
    """Clears the scene, builds the models, optionally renders a preview (--preview) and exports Export/<stem>.glb."""
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj)
    os.makedirs(OUT, exist_ok=True)
    objects = build_all()
    for obj in objects:
        print("%s %s tris=%d size=%.2fx%.2fx%.2f m" % (
            tag, obj.name, sum(len(p.vertices) - 2 for p in obj.data.polygons), *obj.dimensions))
    if "--preview" in args:
        render_preview(objects, os.path.join(OUT, file_stem + "_preview.png"), upscale, view_yaw, grouped, base_z)
    glb = os.path.join(OUT, file_stem + ".glb")
    bpy.ops.export_scene.gltf(filepath=glb, export_format="GLB", use_selection=False, export_apply=True,
                              export_vertex_color="ACTIVE" if vertex_colors else "MATERIAL")
    print("%s DONE %s" % (tag, glb))
