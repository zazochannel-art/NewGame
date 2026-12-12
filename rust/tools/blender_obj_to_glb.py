"""Convert an ambientCG (CC0) scanned model (.obj + _Color/_NormalGL jpgs) to a GLB the baker can read.

Usage: python3 tools/blender_obj_to_glb.py <model.obj> <out.glb>   (needs `pip install bpy`)
Use the 1K-JPG folder: these are small props. Dense scans are decimated to MAX_FACES.
The .mtl of ambientCG files names only the colour map, so the normal map is wired up here.
"""
import sys
from pathlib import Path

import bpy

src, out = Path(sys.argv[-2]), sys.argv[-1]
MAX_FACES = 12000
MAX_PX = 512  # a hand-sized prop
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.wm.obj_import(filepath=str(src))
base = str(src)[: -len(".obj")]
for obj in bpy.context.scene.objects:
    if obj.type != "MESH":
        continue
    for p in obj.data.polygons:
        p.use_smooth = True
    faces = len(obj.data.polygons)
    if faces > MAX_FACES:  # scans are dense; a small prop needs far fewer faces (the normal map keeps the detail)
        d = obj.modifiers.new("decimate", "DECIMATE")
        d.ratio = MAX_FACES / faces
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.modifier_apply(modifier=d.name)
    print("FACES", faces, "->", len(obj.data.polygons))
    for m in obj.data.materials:
        nt = m.node_tree
        bsdf = nt.nodes["Principled BSDF"]
        colour = Path(base + "_Color.jpg")
        if colour.exists() and not bsdf.inputs["Base Color"].is_linked:
            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.image = bpy.data.images.load(str(colour))
            nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
        normal = Path(base + "_NormalGL.jpg")
        if normal.exists():
            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.image = bpy.data.images.load(str(normal))
            tex.image.colorspace_settings.name = "Non-Color"
            nm = nt.nodes.new("ShaderNodeNormalMap")
            nt.links.new(tex.outputs["Color"], nm.inputs["Color"])
            nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
        bsdf.inputs["Roughness"].default_value = 0.8
for img in bpy.data.images:
    if img.size[0] > MAX_PX:
        img.scale(MAX_PX, MAX_PX * img.size[1] // img.size[0])
bpy.ops.export_scene.gltf(filepath=out, export_format="GLB", export_image_format="JPEG")
print("WROTE", out)
