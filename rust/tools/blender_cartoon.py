"""Make a model cartoon: flat, bright colours and a black ink outline. Runs in Blender (`pip install bpy`).

Usage: python3 tools/blender_cartoon.py <manifest.tsv> <out dir>
The manifest has one `name<TAB>source path` line per model (tools/cartoon_manifest.sh writes it from the
baker's MAP). Each output is <out dir>/<name>.glb.

Per mesh: every material becomes a flat colour (the average of its colour map, a little more saturated),
matte. The ink is a second copy of the mesh, pushed out along the normals by a few millimetres with its
faces turned inward, in black: with single-sided drawing, only its rim shows around the original.
"""
import colorsys
import os
import sys

import bpy
import numpy as np


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def mean_colour(mat):
    """The material's colour: its base colour, or the mean of its colour map."""
    if not mat.use_nodes:
        return tuple(mat.diffuse_color[:3])
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf is None:
        return (0.8, 0.8, 0.8)
    link = bsdf.inputs["Base Color"].links
    if link and link[0].from_node.type == "TEX_IMAGE" and link[0].from_node.image is not None:
        img = link[0].from_node.image
        px = np.empty(img.size[0] * img.size[1] * 4, dtype=np.float32)
        img.pixels.foreach_get(px)
        rgb = px.reshape(-1, 4)[:, :3].mean(axis=0)
        return tuple(float(c) for c in rgb)
    return tuple(bsdf.inputs["Base Color"].default_value[:3])


def flat_material(name, rgb):
    h, s, v = colorsys.rgb_to_hsv(*[min(1.0, max(0.0, c)) for c in rgb])
    r, g, b = colorsys.hsv_to_rgb(h, min(1.0, s * 1.25), min(1.0, v * 1.05))
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (r, g, b, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.8
    bsdf.inputs["Specular IOR Level"].default_value = 0.25
    return m


def ink_material():
    m = bpy.data.materials.new("ink")
    m.use_backface_culling = True  # single-sided: only the rim of the inward copy shows
    m.use_nodes = True
    m.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.0, 0.0, 0.0, 1.0)
    m.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 1.0
    return m


def ink_copy(obj):
    """A copy of obj pushed out by a few millimetres, faces turned inward, in black."""
    size = max(obj.dimensions)
    ink = min(0.012, max(0.004, min(obj.dimensions) * 0.12)) if min(obj.dimensions) > 0 else 0.004
    dup = obj.copy()
    dup.data = obj.data.copy()
    dup.name = obj.name + "_ink"
    bpy.context.collection.objects.link(dup)
    me = dup.data
    me.update()
    for v in me.vertices:
        v.co += v.normal * ink
    # Turn the faces inward: a single-sided copy then shows only its far rim, behind the part.
    bpy.ops.object.select_all(action="DESELECT")
    dup.select_set(True)
    bpy.context.view_layer.objects.active = dup
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.flip_normals()
    bpy.ops.object.mode_set(mode="OBJECT")
    dup.data.materials.clear()
    dup.data.materials.append(ink_material())
    return dup, size


def convert(src, out):
    clear_scene()
    bpy.ops.import_scene.gltf(filepath=src)
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    for o in meshes:
        for slot in o.material_slots:
            if slot.material is None:
                continue
            slot.material = flat_material(slot.material.name + "_flat", mean_colour(slot.material))
    for o in meshes:
        if o.type != "MESH" or len(o.data.polygons) == 0:
            continue
        dup, size = ink_copy(o)
        if size < 0.05:  # tiny parts are not inked
            bpy.data.objects.remove(dup, do_unlink=True)
            continue
        # The copy follows the same armature, if any, so skinned figures keep their outline.
        for mod in o.modifiers:
            if mod.type == "ARMATURE":
                m = dup.modifiers.new("arm", "ARMATURE")
                m.object = mod.object
        if o.parent is not None and o.parent.type == "ARMATURE":
            dup.parent = o.parent
            dup.matrix_parent_inverse = o.matrix_parent_inverse.copy()
    bpy.ops.export_scene.gltf(filepath=out, export_format="GLB", export_apply=False, export_skins=True, export_animations=True)


if __name__ == "__main__":
    manifest, outdir = sys.argv[-2], sys.argv[-1]
    os.makedirs(outdir, exist_ok=True)
    for line in open(manifest):
        name, src = line.rstrip("\n").split("\t")
        convert(src, os.path.join(outdir, name + ".glb"))
        print("CARTOON", name)
