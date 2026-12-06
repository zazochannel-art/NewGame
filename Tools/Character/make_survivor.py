# Builds LOST ISLAND's survivor: a skinned character on the animated mannequin's own skeleton (SK_Mannequin), so the
# existing animations (idle, walk, run, jump, gather, swim, death...) bend it smoothly at every joint.
#
# The mannequin's body (Tools/Character/Export/mannequin.fbx, written by export_mannequin.py) gives the anatomy and the
# skin weights. Its panel grooves are smoothed away, and on top of it this script sculpts, with a fixed seed:
#   - a face: brow ridge, eye sockets with eyeballs and lids, nose, cheekbones, full lips, chin, eyebrows;
#   - stylised hair from fused clumps, swept back into a ponytail, with two loose strands at the temples;
#   - clothes as layers that stand off the skin with hems: a loose shirt with rolled sleeves, collar, placket,
#     buttons and chest pockets; cargo trousers with thigh pockets and folds; a belt with a buckle; laced boots with
#     a thick sole; a canvas backpack with shoulder straps and a bedroll;
#   - ambient occlusion baked in (armpits, collar, folds, between the fingers).
# Everything is one mesh with one material: the vertex colour carries the albedo (RGB) and the surface kind (A:
# skin, cloth, leather, hair, metal, eye), which sets roughness, metal and fine normal detail in Unreal.
# Output: Export/survivor.fbx -> import_survivor.py -> /Game/Art/Character/SKM_Survivor.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Character\make_survivor.py -- [--preview]
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector, bvhtree, kdtree, noise

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "Export", "mannequin.fbx")
OUT = os.path.join(HERE, "Export", "survivor.fbx")
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []

# Surface kinds (vertex colour alpha = kind / 5): the Unreal material looks roughness, metal and detail up from it.
SKIN, CLOTH, LEATHER, HAIR, METAL, EYE = range(6)
# Linear albedo and kind of each paint.
PAINT = {
    "skin": ((0.62, 0.37, 0.25), SKIN), "lips": ((0.42, 0.16, 0.13), SKIN), "blush": ((0.62, 0.30, 0.22), SKIN),
    "brow": ((0.05, 0.03, 0.018), HAIR), "hair": ((0.075, 0.042, 0.022), HAIR), "lash": ((0.02, 0.012, 0.008), HAIR),
    "eye_white": ((0.72, 0.69, 0.64), EYE), "iris": ((0.07, 0.10, 0.05), EYE), "pupil": ((0.005, 0.005, 0.005), EYE),
    "shirt": ((0.075, 0.15, 0.17), CLOTH), "button": ((0.40, 0.34, 0.24), LEATHER),
    "trousers": ((0.16, 0.13, 0.085), CLOTH), "belt": ((0.055, 0.03, 0.017), LEATHER), "buckle": ((0.50, 0.47, 0.42), METAL),
    "boots": ((0.12, 0.065, 0.032), LEATHER), "sole": ((0.018, 0.016, 0.014), LEATHER), "laces": ((0.30, 0.24, 0.15), CLOTH),
    "pack": ((0.095, 0.10, 0.055), CLOTH), "strap": ((0.045, 0.045, 0.03), CLOTH), "roll": ((0.20, 0.055, 0.035), CLOTH),
    "tie": ((0.02, 0.02, 0.02), CLOTH),
}

EYE_X, EYE_Z, BROW_Z, NOSE_Z, MOUTH_Z, CHIN_Z = 3.25, 169.0, 171.5, 165.0, 161.5, 158.6
HEAD_C = Vector((0.0, -1.6, 168.0))


def smooth(e0, e1, x):
    t = min(1.0, max(0.0, (x - e0) / (e1 - e0)))
    return t * t * (3 - 2 * t)


def gauss(d2, s):
    return math.exp(-d2 / (2 * s * s))


def step(d, w=0.3):
    """Soft inside/outside of a cut: 0 outside (d < 0), 1 inside, over w cm."""
    return smooth(-w, w, d)


# ---------------------------------------------------------------------------------------------- import

def load_mannequin():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=SRC, automatic_bone_orientation=False, ignore_leaf_bones=False)
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    body = next(o for o in bpy.data.objects if o.type == "MESH")
    wrapper = arm.parent
    for obj in (arm, body):  # drop the file's scene node (scale 0.01); work in the skeleton's centimetres
        mw = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = mw
    body.parent = arm
    body.matrix_parent_inverse = arm.matrix_world.inverted()
    if wrapper:
        bpy.data.objects.remove(wrapper)
    arm.name = "root"  # the armature node becomes the skeleton's root bone in Unreal
    body.name = "SKM_Survivor"
    return arm, body


def bone_point(arm, name, tail=False):
    b = arm.data.bones[name]
    return (b.tail_local if tail else b.head_local).copy()


def region_of(name):
    for prefix, region in (("head", "head"), ("neck", "neck"), ("hand", "hand"), ("thumb", "hand"), ("index", "hand"),
                           ("middle", "hand"), ("ring", "hand"), ("pinky", "hand"), ("lowerarm", "lowerarm"),
                           ("upperarm", "upperarm"), ("clavicle", "torso"), ("spine", "torso"), ("pelvis", "pelvis"),
                           ("thigh", "thigh"), ("calf", "calf"), ("foot", "foot"), ("ball", "foot")):
        if name.startswith(prefix):
            return region
    return "torso"


# ---------------------------------------------------------------------------------------------- sculpting fields

def fold(p, origin, axis, wavelength, warp):
    """Ridges across a limb (loose cloth folds): 0..1, sharp crests, wobbly."""
    t = (p - origin).dot(axis)
    return max(0.0, math.sin(t / wavelength * 2 * math.pi + warp * noise.noise(p / 6.0))) ** 3


def face_sculpt(p, n):
    """Displacement (cm along the normal) that turns the mannequin's blank head into a face."""
    x, y, z = p
    front = -n.y
    if front < 0.1 or y > -3.5:
        return 0.0
    w = smooth(0.1, 0.55, front)
    ax = abs(x)
    d = 0.0
    d -= 0.85 * gauss((ax - EYE_X) ** 2 * 0.8 + ((z - EYE_Z) * 1.3) ** 2, 1.25)          # eye sockets
    d += 0.40 * gauss((z - BROW_Z) ** 2 * 2.0, 0.8) * smooth(6.8, 3.4, ax)                 # brow ridge
    d += 0.30 * gauss(ax ** 2 + (z - BROW_Z - 0.4) ** 2, 1.4)                              # between the brows
    if NOSE_Z - 1.0 < z < EYE_Z + 0.6:                                                     # nose ridge
        t = smooth(EYE_Z + 0.6, NOSE_Z, z)
        d += (0.25 + 1.05 * t ** 1.6) * gauss(x * x, 0.5 + 0.55 * t)
    d += 1.05 * gauss(x * x * 0.8 + (z - NOSE_Z) ** 2 * 1.4, 0.62)                         # tip
    d += 0.45 * gauss((ax - 1.2) ** 2 + (z - NOSE_Z + 0.35) ** 2 * 1.2, 0.5)               # wings
    d -= 0.30 * gauss((ax - 1.05) ** 2 * 2 + (z - NOSE_Z + 0.85) ** 2 * 3, 0.4)            # nostrils
    d -= 0.22 * gauss(x * x * 5 + (z - NOSE_Z + 1.75) ** 2, 0.45)                          # philtrum
    d += 0.40 * gauss((ax - 4.5) ** 2 + (z - EYE_Z + 2.4) ** 2, 1.5)                       # cheekbones
    d -= 0.20 * gauss((ax - 4.4) ** 2 + (z - MOUTH_Z - 0.4) ** 2, 1.2)                     # under the cheekbones
    lips = smooth(2.9, 1.3, ax)
    d += 0.35 * gauss((z - MOUTH_Z - 0.5) ** 2, 0.40) * lips                               # upper lip
    d += 0.45 * gauss((z - MOUTH_Z + 0.58) ** 2, 0.46) * lips                              # lower lip
    d -= 0.45 * gauss((z - MOUTH_Z) ** 2, 0.14) * smooth(3.0, 2.1, ax)                     # mouth line
    d -= 0.25 * gauss(ax ** 2 * 0.3 + (z - MOUTH_Z + 1.65) ** 2, 0.45)                     # dip under the lip
    d += 0.70 * gauss(x * x * 0.3 + (z - CHIN_Z) ** 2, 1.0)                                # chin
    return d * w


def face_paint(p, n):
    """Lips, brows and a little warmth on the cheeks: (paint name, amount) or None."""
    x, y, z = p
    if -n.y < 0.25 or y > -5.0:
        return None
    ax = abs(x)
    lip = step(2.15 - ax - 1.5 * abs(z - MOUTH_Z) ** 1.5, 0.2) * step(1.05 - abs(z - MOUTH_Z), 0.15)
    if lip > 0.01:
        return "lips", lip
    arch = BROW_Z + 0.35 + 0.55 * math.sin(min(1.0, max(0.0, (ax - 1.3) / 4.6)) * math.pi * 0.85)
    brow = step(0.42 - 0.06 * max(0.0, ax - 4.4) - abs(z - arch), 0.12) * step(ax - 1.3, 0.3) * step(6.2 - ax, 0.4)
    if brow > 0.01:
        return "brow", brow
    blush = gauss((ax - 4.4) ** 2 + (z - EYE_Z + 2.8) ** 2, 1.4) * 0.5
    return ("blush", blush) if blush > 0.02 else None


# ---------------------------------------------------------------------------------------------- the body

def set_paint(colors, i, name, amount=1.0):
    rgb, kind = PAINT[name]
    old = colors[i]
    if amount >= 0.999 or old is None:
        colors[i] = (Vector(rgb), kind)
    else:
        colors[i] = (old[0].lerp(Vector(rgb), amount), kind if amount > 0.5 else old[1])


def neckline_z(x, y):
    return 149.0 - (6.5 * max(0.0, 1.0 - abs(x) / 6.0) if y < -2.0 else 0.0)  # open collar: a V at the front


def sculpt_body(arm, body):
    groups = [g.name for g in body.vertex_groups]
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.01)  # the export splits UV seams; weld them
    bm.verts.ensure_lookup_table()
    deform = bm.verts.layers.deform.active
    region = []
    for v in bm.verts:
        w = v[deform]
        g = max(w.items(), key=lambda kv: kv[1])[0] if w else 0
        region.append(region_of(groups[g]))

    # Smooth away the mannequin's panel grooves (not on the hands and the face).
    bm.normal_update()
    soft = [v for v in bm.verts if region[v.index] not in ("hand", "head") or (region[v.index] == "head" and not (abs(v.co.x) < 4.5 and v.co.y < -8.0))]
    for _ in range(8):
        bmesh.ops.smooth_laplacian_vert(bm, verts=soft, lambda_factor=0.6, lambda_border=0.0, use_x=True, use_y=True,
                                        use_z=True, preserve_volume=True)
    for _ in range(24):
        bmesh.ops.smooth_vert(bm, verts=soft, factor=0.5, use_axis_x=True, use_axis_y=True, use_axis_z=True)
    bm.normal_update()

    elbow = {s: bone_point(arm, "lowerarm_" + s) for s in "lr"}
    shoulder = {s: bone_point(arm, "upperarm_" + s) for s in "lr"}
    hand = {s: bone_point(arm, "hand_" + s) for s in "lr"}
    knee = {s: bone_point(arm, "calf_" + s) for s in "lr"}
    hip = {s: bone_point(arm, "thigh_" + s) for s in "lr"}
    ankle = {s: bone_point(arm, "foot_" + s) for s in "lr"}

    colors = [None] * len(bm.verts)
    moves = []
    for v in bm.verts:
        p, n, r = v.co.copy(), v.normal.copy(), region[v.index]
        x, y, z = p
        s = "l" if x > 0 else "r"
        i = v.index
        set_paint(colors, i, "skin")
        off = 0.0
        if r == "head":
            off += face_sculpt(p, n)
            fp = face_paint(p, n)
            if fp:
                set_paint(colors, i, fp[0], fp[1])
                if fp[0] == "brow":
                    off += 0.14 * fp[1]
            moves.append((v, p + n * off))
            continue
        if r in ("neck", "hand"):
            moves.append((v, p))
            continue

        # Masks (0..1) of each layer at this point; outer layers win.
        m_trousers = m_shirt = m_belt = m_boots = m_strap = 0.0
        if r in ("torso", "pelvis"):
            m_shirt = step(z - 103.4) * step(neckline_z(x, y) - z)
            m_belt = step(z - 99.6) * step(103.6 - z)
            m_trousers = step(99.8 - z)
            centre = 10.4 + 0.03 * (z - 130.0)
            m_strap = (step(1.8 - abs(abs(x) - centre), 0.25) * step(z - 111.0) * step(abs(x) - 4.0)
                       * (1.0 if y < 0.0 else step(z - 125.0, 1.0)) * step(neckline_z(x, y) + 2.0 - z))
        elif r == "upperarm":
            m_shirt = 1.0
        elif r == "lowerarm":
            m_shirt = step(7.6 - (p - elbow[s]).length, 0.25)
        elif r == "thigh":
            m_trousers = 1.0
        elif r == "calf":
            m_trousers = 1.0
            m_boots = step(25.0 - z, 0.25)
        elif r == "foot":
            m_boots = 1.0

        if m_trousers > 0:
            t = 0.9
            if r in ("thigh", "calf"):
                axis = (ankle[s] - hip[s]).normalized()
                t += 0.45 * smooth(60.0, 30.0, z)                                                  # baggy lower legs
                t += 0.65 * fold(p, hip[s], axis, 2.9, 2.4) * gauss((p - knee[s]).length_squared, 6.5)
                t += 0.8 * fold(p, hip[s], axis, 2.3, 1.8) * smooth(37.0, 27.0, z)                 # bunched over the boots
                outer = x * (1 if s == "l" else -1) - abs(hip[s].x)
                pocket = step(outer - 2.5, 0.4) * step(5.8 - abs(y + 1.0), 0.3) * step(z - 60.0, 0.3) * step(76.5 - z, 0.3)
                t += pocket * (0.6 + 0.35 * step(z - 74.6, 0.15))                                   # cargo pocket + flap
                t -= 0.12 * step(0.25 - abs(outer + 0.6), 0.15) * (1 - pocket)                    # side seam
            else:
                t += 0.4 * fold(p, Vector((0, 0, 99)), Vector((0, 0, -1)), 2.4, 2.0) * smooth(84.0, 96.0, z)
            t += 0.12 * noise.noise(p / 3.5)
            off = max(off, t * m_trousers)
            set_paint(colors, i, "trousers", m_trousers)
        if m_shirt > 0:
            t = 1.0
            if r in ("upperarm", "lowerarm"):
                axis = (hand[s] - shoulder[s]).normalized()
                t += 0.6 * fold(p, shoulder[s], axis, 3.0, 2.2) * smooth(14.0, 4.0, (p - elbow[s]).length)
                if r == "lowerarm":
                    t += 1.0 * step(2.6 - (7.6 - (p - elbow[s]).length), 0.3)                        # rolled cuff
                t += 0.3 * gauss((p - shoulder[s]).length_squared, 3.0)
            else:
                t += 0.45 + 0.55 * smooth(128.0, 110.0, z)                                         # loose over the belly
                t += 0.5 * fold(p, Vector((0, 0, 104)), Vector((0, 0, 1)), 2.6, 2.5) * smooth(114.0, 105.0, z)
                t += 0.35 * max(0.0, noise.noise(Vector((x / 3.2, y / 3.2, z / 14.0)))) * smooth(132.0, 112.0, z)
                t += 1.1 * step(2.4 - (neckline_z(x, y) - z), 0.4)                                 # collar
                if y < -2.0 and z > 118.0:
                    t += 0.25 * step(1.0 - abs(x), 0.15)                                         # button placket
                for cx in (6.9, -6.9):                                                           # chest pockets
                    if y < 0.0:
                        pk = step(3.2 - abs(x - cx), 0.2) * step(z - 127.5, 0.2) * step(136.5 - z, 0.2)
                        t += pk * (0.35 + 0.3 * step(z - 134.6, 0.12))
            t += 0.12 * noise.noise(p / 4.0)
            off = max(off, t * m_shirt)
            set_paint(colors, i, "shirt", m_shirt)
        if m_belt > 0:
            off = max(off, (1.55 + 0.05 * noise.noise(p / 2.0)) * m_belt)
            set_paint(colors, i, "belt", m_belt)
        if m_strap > 0:
            off += 0.45 * m_strap
            set_paint(colors, i, "strap", m_strap)
        if m_boots > 0:
            t = 1.35 + 0.35 * smooth(10.0, 2.0, z)                                                # toe cap and heel
            t += 0.55 * step(1.6 - (25.0 - z), 0.3) * step(25.0 - z)                              # padded collar
            sole = step(2.9 - z, 0.2)
            t += 0.45 * sole                                                                     # welt
            off = max(off, t * m_boots)
            set_paint(colors, i, "boots", m_boots)
            if sole > 0:
                set_paint(colors, i, "sole", sole * m_boots)
        moves.append((v, p + n * off))
    for v, co in moves:
        v.co = co
    bm.normal_update()
    bm.to_mesh(body.data)
    bm.free()
    for poly in body.data.polygons:
        poly.use_smooth = True
    write_colors(body, colors)
    print("LISurvivor body: %d verts" % len(body.data.vertices))


def write_colors(obj, colors):
    me = obj.data
    attr = me.color_attributes.get("Col") or me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    data = []
    for c in colors:
        rgb, kind = c if c else (Vector(PAINT["skin"][0]), SKIN)
        data.extend((rgb[0], rgb[1], rgb[2], kind / 5.0))
    attr.data.foreach_set("color", data)


# ---------------------------------------------------------------------------------------------- extra pieces

def new_object(name, bm, arm, weights, paint):
    """Mesh object in the armature's space. weights: {bone: w} or p -> {bone: w}; paint: name or p -> name."""
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    obj.parent = arm
    for poly in me.polygons:
        poly.use_smooth = True
    finish_object(obj, weights, paint)
    return obj


def finish_object(obj, weights, paint):
    me = obj.data
    for v in me.vertices:
        w = weights(v.co) if callable(weights) else weights
        for bone, value in w.items():
            group = obj.vertex_groups.get(bone) or obj.vertex_groups.new(name=bone)
            group.add([v.index], value, "REPLACE")
    colors = []
    for v in me.vertices:
        nm = paint(v.co) if callable(paint) else paint
        colors.append((Vector(PAINT[nm][0]), PAINT[nm][1]))
    write_colors(obj, colors)


def add_sphere(bm, centre, radius, segments=16, rings=10, scale=(1, 1, 1), rot=None):
    m = Matrix.Translation(centre) @ (rot or Matrix.Identity(4)) @ Matrix.Diagonal((*scale, 1.0))
    return bmesh.ops.create_uvsphere(bm, u_segments=segments, v_segments=rings, radius=radius, matrix=m)["verts"]


def add_tube(bm, points, radii, sides=10, flat=1.0, ups=None):
    """A capped tube through points. flat < 1 squashes it along the local 'up' (a clump of hair, a strap)."""
    rings = []
    for i, (p, r) in enumerate(zip(points, radii)):
        a, b = points[max(0, i - 1)], points[min(len(points) - 1, i + 1)]
        t = (b - a).normalized()
        up = ups[i] if ups else Vector((0, 0, 1))
        side = t.cross(up)
        if side.length < 1e-4:
            side = t.cross(Vector((1, 0, 0)))
        side.normalize()
        nrm = side.cross(t).normalized()
        rings.append([bm.verts.new(p + side * math.cos(2 * math.pi * k / sides) * r
                                   + nrm * math.sin(2 * math.pi * k / sides) * r * flat) for k in range(sides)])
    for r0, r1 in zip(rings, rings[1:]):
        for k in range(sides):
            bm.faces.new((r0[k], r0[(k + 1) % sides], r1[(k + 1) % sides], r1[k]))
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[-1])
    return [v for ring in rings for v in ring]


def voxel_fuse(obj, voxel, smooth_iter=2, ratio=None):
    """Remesh into one smooth closed skin (clumps melt together), optionally decimated."""
    mod = obj.modifiers.new("remesh", "REMESH")
    mod.mode = "VOXEL"
    mod.voxel_size = voxel
    mod.adaptivity = 0.0
    sm = obj.modifiers.new("smooth", "SMOOTH")
    sm.iterations = smooth_iter
    sm.factor = 0.5
    if ratio:
        dec = obj.modifiers.new("decimate", "DECIMATE")
        dec.ratio = ratio
    deps = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(obj.evaluated_get(deps))
    obj.modifiers.clear()
    old = obj.data
    obj.data = me
    bpy.data.meshes.remove(old)
    for poly in me.polygons:
        poly.use_smooth = True


def head_bvh(body):
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < 150.0], context="VERTS")
    tree = bvhtree.BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def scalp_point(tree, direction, lift):
    """Where a ray from outside toward the head's centre meets the scalp, lifted off it by 'lift' cm, and the normal."""
    d = direction.normalized()
    hit, nrm, _, _ = tree.ray_cast(HEAD_C + d * 30.0, -d)
    if hit is None:
        return HEAD_C + d * 10.0, d
    return hit + nrm * lift, nrm


def hair(arm, body):
    """Clumps of hair swept from the hairline back to a tie at the back of the head, fused into one stylised mass,
    a ponytail of twisted clumps, a tie and two loose strands at the temples."""
    tree = head_bvh(body)
    anchor_dir = Vector((0.0, 1.0, -0.15)).normalized()
    anchor, _ = scalp_point(tree, anchor_dir, 1.6)
    bm = bmesh.new()

    def sweep(start_dir, lift0, width, count=12):
        pts, radii, ups = [], [], []
        sd = start_dir.normalized()
        for k in range(count):
            t = k / (count - 1)
            d = sd.slerp(anchor_dir, t) if sd.dot(anchor_dir) > -0.95 else (sd.lerp(anchor_dir, t) + Vector((0, 0, 0.6 * math.sin(math.pi * t))))
            lift = 0.25 + (lift0 - 0.25) * smooth(0.0, 0.25, t) + 0.9 * math.sin(math.pi * t) + 0.3 * noise.noise(d * 3.0)
            p, nrm = scalp_point(tree, d, lift)
            pts.append(p)
            radii.append(width * (0.4 + 0.6 * smooth(0.0, 0.3, t)) * (1.0 - 0.55 * t ** 2))
            ups.append(nrm)
        add_tube(bm, pts, radii, 10, flat=0.5, ups=ups)

    for k in range(17):                                    # hairline around the front
        a = math.radians(-82 + 164 * k / 16)
        el = 0.62 - 0.30 * abs(math.sin(a)) ** 1.5         # forehead high, temples lower
        d = Vector((math.sin(a) * math.cos(el), -math.cos(a) * math.cos(el), math.sin(el)))
        sweep(d, 0.9, 1.55 + 0.25 * math.cos(a))
    for side in (1, -1):                                   # sides, over the ears and behind them
        for k in range(6):
            a = math.radians(95 + 14 * k)
            d = Vector((side * math.sin(a), -math.cos(a), 0.05 - 0.06 * k))
            sweep(d, 0.8, 1.6)
    for k in range(16):                                    # crown and back
        a = math.radians(-70 + 140 * k / 15)
        for ring in (0.35, 0.65):
            d = Vector((math.sin(a) * ring, 0.1 - 0.45 * math.cos(a) * ring, 0.95))
            sweep(d, 1.3, 2.0)
    # a solid cap under the clumps so no scalp shows between them
    for i in range(900):
        u, w = (i * 0.618034) % 1.0, (i + 0.5) / 900
        d = Vector((math.cos(2 * math.pi * u) * math.sqrt(1 - (2 * w - 1) ** 2), math.sin(2 * math.pi * u) * math.sqrt(1 - (2 * w - 1) ** 2), 2 * w - 1))
        if d.z > 0.78 * max(0.0, -d.y) - 0.05 and d.z > -0.45:
            p, _ = scalp_point(tree, d, 0.1)
            add_sphere(bm, p, 1.25, 8, 6)
    for c in range(5):                                     # ponytail: five twisted clumps
        phase = 2 * math.pi * c / 5
        pts, radii = [], []
        for k in range(12):
            t = k / 11
            along = anchor + Vector((0.0, 1.2 + 3.2 * math.sin(t * 1.6), -t * 24.0))
            twist = phase + t * 2.4
            spread = 1.3 * (1 - t) + 0.3
            pts.append(along + Vector((math.cos(twist) * spread, math.sin(twist) * spread * 0.7, 0)))
            radii.append(1.6 * (1 - 0.75 * t ** 1.3) + 0.15)
        add_tube(bm, pts, radii, 8)
    obj = new_object("Hair", bm, arm, {"head": 1.0}, "hair")
    voxel_fuse(obj, 0.3, 2, 0.35)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.normal_update()
    for v in bm.verts:  # fine strand texture running back toward the tie
        rel = v.co - anchor
        v.co += v.normal * 0.16 * noise.noise(Vector((rel.x * 0.9, rel.y * 0.22, rel.z * 0.22)))
    add_tube(bm, [anchor + Vector((0, -0.3, 0.2)), anchor + Vector((0, 1.0, -0.5))], [1.9, 1.9], 14)  # tie
    bm.to_mesh(obj.data)
    bm.free()
    for poly in obj.data.polygons:
        poly.use_smooth = True
    obj.vertex_groups.clear()
    tie_c = anchor + Vector((0, 0.35, -0.15))
    finish_object(obj, {"head": 1.0},
                  lambda co: "tie" if abs((co - tie_c).length - 1.95) < 0.25 and abs(co.y - tie_c.y) < 0.75 else "hair")
    return obj


def eyes(arm, body):
    """Eyeballs (white, iris, pupil) in the sockets, with upper and lower lids and a dark lash line."""
    me = body.data
    bm = bmesh.new()
    marks = []
    r = 1.2
    for sx in (1, -1):
        best = min((v.co for v in me.vertices if abs(v.co.x - EYE_X * sx) < 0.45 and abs(v.co.z - EYE_Z) < 0.45
                    and v.co.y < -6.0), key=lambda c: c.y)
        c = Vector((EYE_X * sx, best.y + r - 0.42, EYE_Z))
        add_sphere(bm, c, r, 20, 14)
        look = Matrix.Rotation(math.radians(90), 4, "X")
        add_sphere(bm, c + Vector((0, -r + 0.14, 0)), 0.58, 16, 8, scale=(1, 1, 0.3), rot=look)
        add_sphere(bm, c + Vector((0, -r - 0.01, 0)), 0.26, 10, 6, scale=(1, 1, 0.25), rot=look)
        marks.append(c)
        for top in (1, -1):  # lids: caps of a slightly bigger sphere
            verts = add_sphere(bm, c, r + 0.14, 20, 14)
            cut = 0.42 if top > 0 else 0.62
            kill = [v for v in verts if (v.co.z - c.z) * top < cut * r or (v.co.y - c.y) > 0.35 * r]
            bmesh.ops.delete(bm, geom=kill, context="VERTS")

    def paint(co):
        c = min(marks, key=lambda m: (co - m).length)
        rel = co - c
        if rel.length > r + 0.07:  # lids, with the lash line along their edge
            edge = 0.42 * r if rel.z > 0 else -0.62 * r
            return "lash" if abs(rel.z - edge) < 0.22 and rel.y < -0.3 else "skin"
        if rel.y < -r + 0.06 and math.hypot(rel.x, rel.z) < 0.27:
            return "pupil"
        if rel.y < -0.85 and math.hypot(rel.x, rel.z) < 0.6:
            return "iris"
        return "eye_white"
    return new_object("Eyes", bm, arm, {"head": 1.0}, paint)


def fasteners(arm, body):
    """Shirt buttons, pocket buttons and the belt buckle."""
    me = body.data
    bm = bmesh.new()

    def front_point(x, z, tol=0.5):
        pts = [v.co for v in me.vertices if abs(v.co.x - x) < tol and abs(v.co.z - z) < 0.6 and v.co.y < -3]
        return min(pts, key=lambda c: c.y) if pts else None

    for z in (138.5, 132.0, 125.5, 119.0, 112.5, 106.5):
        p = front_point(0.0, z)
        if p:
            add_sphere(bm, p + Vector((0, -0.1, 0)), 0.42, 10, 6, scale=(1, 0.45, 1))
    for cx in (6.9, -6.9):
        p = front_point(cx, 135.4)
        if p:
            add_sphere(bm, p + Vector((0, -0.08, 0)), 0.34, 10, 6, scale=(1, 0.45, 1))
    p = front_point(0.0, 101.6, 0.6)
    res = bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Translation(p + Vector((0, -0.25, 0))) @ Matrix.Diagonal((4.6, 0.6, 3.5, 1)))
    bmesh.ops.bevel(bm, geom=list({e for v in res["verts"] for e in v.link_edges}), offset=0.3, segments=2, affect="EDGES")
    return new_object("Fasteners", bm, arm, nearest_weights(body),
                      lambda co: "buckle" if abs(co.z - 101.6) < 2.0 and abs(co.x) < 2.5 else "button")


def laces(arm, body):
    """Criss-cross laces up the front of each boot."""
    me = body.data
    bm = bmesh.new()
    for sx in (1, -1):
        cx = bone_point(arm, "foot_l" if sx > 0 else "foot_r").x
        for k in range(6):
            z = 9.0 + k * 2.5
            row = [v.co for v in me.vertices if abs(v.co.z - z) < 0.5 and abs(v.co.x - cx) < 3.5 and v.co.y < -3.0]
            if not row:
                continue
            front = min(row, key=lambda c: c.y)
            a = front + Vector((-1.3, -0.1, -0.55 if k % 2 else 0.55))
            b = front + Vector((1.3, -0.1, 0.55 if k % 2 else -0.55))
            add_tube(bm, [a, (a + b) / 2 + Vector((0, -0.25, 0)), b], [0.2, 0.22, 0.2], 6)
    return new_object("Laces", bm, arm, nearest_weights(body), "laces")


def backpack(arm, body):
    """Canvas pack on the upper back: rounded body, front pocket, top flap and a rolled bedroll."""
    me = body.data
    back_y = max(v.co.y for v in me.vertices if abs(v.co.x) < 6 and 118 < v.co.z < 140)
    y0 = back_y + 0.4
    bm = bmesh.new()
    for centre, size in (((0, y0 + 6.0, 126.5), (26.0, 11.0, 29.0)), ((0, y0 + 11.6, 120.5), (18.0, 4.0, 12.0)),
                         ((0, y0 + 6.4, 141.0), (24.5, 11.6, 3.2))):
        res = bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Translation(Vector(centre)) @ Matrix.Diagonal((*size, 1)))
        bmesh.ops.bevel(bm, geom=list({e for v in res["verts"] for e in v.link_edges}), offset=min(size) * 0.38,
                        segments=3, affect="EDGES")
    roll = [Vector((x, y0 + 6.0, 146.8)) for x in (-15.5, -14.6, 0.0, 14.6, 15.5)]
    add_tube(bm, roll, [2.6, 4.2, 4.4, 4.2, 2.6], 16, ups=[Vector((0, 1, 0))] * 5)
    for x in (-8.0, 8.0):
        add_tube(bm, [Vector((x, y0 + 6.0, 146.8)), Vector((x + 1.8, y0 + 6.0, 146.8))], [4.75, 4.75], 16,
                 ups=[Vector((0, 0, 1))] * 2)
    add_tube(bm, [Vector((0, y0 + 13.7, 127.5)), Vector((0, y0 + 13.9, 120.0))], [1.0, 1.0], 6, flat=0.3,
             ups=[Vector((0, 1, 0))] * 2)
    for v in bm.verts:
        v.co += Vector((0, 0.3, 0.1)) * noise.noise(v.co / 5.0)

    def paint(co):
        if co.z > 143.0 and abs(abs(co.x) - 8.9) < 1.0:
            return "strap"
        if co.z > 143.0:
            return "roll"
        if co.z > 139.4 or co.y > y0 + 13.4:
            return "strap"
        return "pack"
    return new_object("Backpack", bm, arm, {"spine_04": 0.55, "spine_05": 0.45}, paint)


def nearest_weights(body):
    me = body.data
    kd = kdtree.KDTree(len(me.vertices))
    for v in me.vertices:
        kd.insert(v.co, v.index)
    kd.balance()
    names = {g.index: g.name for g in body.vertex_groups}

    def lookup(co):
        _, idx, _ = kd.find(co)
        return {names[g.group]: g.weight for g in me.vertices[idx].groups if g.weight > 0.01}
    return lookup


# ---------------------------------------------------------------------------------------------- finish

def bake_ao(obj):
    """Ambient occlusion multiplied into the vertex colour (never darker than 0.4)."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 32
    scene.world = scene.world or bpy.data.worlds.new("World")
    scene.world.light_settings.distance = 0.06
    me = obj.data
    col = me.color_attributes["Col"]
    ao = me.color_attributes.new("AO", "FLOAT_COLOR", "POINT")
    me.color_attributes.active_color = ao
    for o in bpy.context.view_layer.objects:
        o.select_set(o == obj)
    bpy.context.view_layer.objects.active = obj
    try:
        bpy.ops.object.bake(type="AO", target="VERTEX_COLORS")
    except RuntimeError as exc:
        print("LISurvivor AO bake failed: %s" % exc)
        me.color_attributes.remove(ao)
        return
    n = len(me.vertices) * 4
    a, c = [0.0] * n, [0.0] * n
    ao.data.foreach_get("color", a)
    col.data.foreach_get("color", c)
    for i in range(0, n, 4):
        k = 0.4 + 0.6 * a[i] ** 0.85
        c[i] *= k
        c[i + 1] *= k
        c[i + 2] *= k
    col.data.foreach_set("color", c)
    me.color_attributes.remove(ao)
    me.color_attributes.active_color = me.color_attributes["Col"]
    print("LISurvivor AO baked")


def scale_rig(arm, body, s):
    """Scales the skeleton and the mesh by s (bones edited, no object scale, so no bone carries a scale)."""
    for o in bpy.context.view_layer.objects:
        o.select_set(o == arm)
    bpy.context.view_layer.objects.active = arm
    arm.matrix_world = Matrix.Identity(4)
    bpy.ops.object.mode_set(mode="EDIT")
    for b in arm.data.edit_bones:
        b.head *= s
        b.tail *= s
    bpy.ops.object.mode_set(mode="OBJECT")
    body.data.transform(Matrix.Scale(s, 4))
    body.matrix_parent_inverse = Matrix.Identity(4)
    body.matrix_world = Matrix.Identity(4)


def render_preview():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.color_type = "VERTEX"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.show_cavity = False
    scene.display.shading.show_shadows = False
    scene.view_settings.view_transform = "Standard"
    cam_data = bpy.data.cameras.new("cam")
    cam_data.type = "ORTHO"
    cam = bpy.data.objects.new("cam", cam_data)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    for name, loc, rot, scale, size in (("front", (0, -6, 0.92), 0, 2.0, (700, 1000)),
                                        ("back", (0, 6, 0.92), 180, 2.0, (700, 1000)),
                                        ("side", (6, 0, 0.92), 90, 2.0, (700, 1000)),
                                        ("face", (0, -6, 1.67), 0, 0.32, (800, 800)),
                                        ("face34", (3.4, -4.9, 1.67), 35, 0.34, (800, 800))):
        cam.location = loc
        cam.rotation_euler = (math.radians(90), 0, math.radians(rot))
        cam_data.ortho_scale = scale
        scene.render.resolution_x, scene.render.resolution_y = size
        scene.render.filepath = os.path.join(HERE, "Export", "survivor_%s.png" % name)
        bpy.ops.render.render(write_still=True)


def main():
    arm, body = load_mannequin()
    for attr in list(body.data.color_attributes):
        body.data.color_attributes.remove(attr)
    sculpt_body(arm, body)
    extras = [eyes(arm, body), hair(arm, body), fasteners(arm, body), laces(arm, body), backpack(arm, body)]
    uv_name = body.data.uv_layers[0].name
    for obj in extras:
        obj.data.uv_layers.new(name=uv_name)
        for o in bpy.context.view_layer.objects:
            o.select_set(o == obj)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.01)
        bpy.ops.object.mode_set(mode="OBJECT")
    mat = bpy.data.materials.new("M_Survivor")
    for obj in [body] + extras:
        obj.data.materials.clear()
        obj.data.materials.append(mat)
    for o in bpy.context.view_layer.objects:
        o.select_set(o in extras or o == body)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    mod = body.modifiers.get("Armature") or body.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    scale_rig(arm, body, 0.01)  # the AO bake and the preview camera work in metres
    bake_ao(body)
    print("LISurvivor %d verts, %d triangles" % (len(body.data.vertices), sum(len(p.vertices) - 2 for p in body.data.polygons)))
    if "--preview" in ARGS:
        render_preview()
    # Back to centimetres and an FBX file in centimetres: Unreal then reads the bind pose with unit bone scale, which
    # the mannequin's animation (leader pose) needs. A metre file makes Unreal scale every bone by 100.
    scale_rig(arm, body, 100.0)
    bpy.context.scene.unit_settings.scale_length = 0.01
    for o in bpy.context.view_layer.objects:
        o.select_set(o in (arm, body))
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(filepath=OUT, use_selection=True, object_types={"ARMATURE", "MESH"}, add_leaf_bones=False,
                             primary_bone_axis="Y", secondary_bone_axis="X", armature_nodetype="NULL", bake_anim=False,
                             use_armature_deform_only=False, mesh_smooth_type="FACE", colors_type="LINEAR",
                             apply_unit_scale=True, global_scale=1.0, apply_scale_options="FBX_SCALE_UNITS",
                             use_mesh_modifiers=False)
    print("LISurvivor DONE %s" % OUT)


main()
