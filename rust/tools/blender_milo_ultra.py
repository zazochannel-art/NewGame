"""Make Quaternius' Rat look richer for Milo: weld + smooth + subdivide (weights kept), UVs, and baked
fur textures (colour with a cream belly, fur streaks, normal map from fine fur bumps)."""
import bpy, bmesh, sys
SRC, OUT, RES = sys.argv[-3], sys.argv[-2], int(sys.argv[-1])
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=SRC)
for o in list(bpy.data.objects):
    if o.name == 'Icosphere':
        bpy.data.objects.remove(o)
o = bpy.data.objects['Rat']; me = o.data
# Weld the flat-shaded triangles, smooth.
bm = bmesh.new(); bm.from_mesh(me)
bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-4)
bm.to_mesh(me); bm.free()
for p in me.polygons: p.use_smooth = True
# Subdivide with the armature off, then put it back (vertex weights are interpolated).
arm = [m for m in o.modifiers if m.type == 'ARMATURE'][0]
arm_obj = arm.object
o.modifiers.remove(arm)
bpy.context.view_layer.objects.active = o
o.select_set(True)
sub = o.modifiers.new('sub', 'SUBSURF'); sub.levels = 1; sub.render_levels = 1
bpy.ops.object.modifier_apply(modifier='sub')
m2 = o.modifiers.new('Armature', 'ARMATURE'); m2.object = arm_obj
print('verts', len(me.vertices), 'faces', len(me.polygons))
# UVs.
bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
bpy.ops.uv.smart_project(angle_limit=1.15, island_margin=0.01)
bpy.ops.object.mode_set(mode='OBJECT')

# Source materials for baking (procedural), then final materials that use the baked images.
col_img = bpy.data.images.new('milo_color', RES, RES); nor_img = bpy.data.images.new('milo_normal', RES, RES)
nor_img.colorspace_settings.name = 'Non-Color'
def node_tree(mat):
    mat.use_nodes = True; nt = mat.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    return nt, nt.nodes, nt.links
def fur_source(mat, pink):
    nt, N, L = node_tree(mat)
    out = N.new('ShaderNodeOutputMaterial'); bsdf = N.new('ShaderNodeBsdfPrincipled')
    L.new(bsdf.outputs[0], out.inputs[0])
    geo = N.new('ShaderNodeNewGeometry'); tc = N.new('ShaderNodeTexCoord')
    # Fine fur: stretched noise along the body (object space), plus a softer large-scale noise.
    mp = N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (90, 90, 400) if not pink else (40, 40, 40)
    L.new(tc.outputs['Object'], mp.inputs[0])
    fine = N.new('ShaderNodeTexNoise'); fine.inputs['Scale'].default_value = 4.0; fine.inputs['Detail'].default_value = 8
    L.new(mp.outputs[0], fine.inputs[0])
    big = N.new('ShaderNodeTexNoise'); big.inputs['Scale'].default_value = 3.0
    L.new(tc.outputs['Object'], big.inputs[0])
    if pink:
        a, b = (0.86, 0.52, 0.50, 1), (0.95, 0.66, 0.62, 1)
        ramp = N.new('ShaderNodeValToRGB'); ramp.color_ramp.elements[0].color = a; ramp.color_ramp.elements[1].color = b
        L.new(big.outputs['Fac'], ramp.inputs[0]); L.new(ramp.outputs[0], bsdf.inputs['Base Color'])
        bump_strength = 0.08
    else:
        # Fur: brown-grey with darker back and tips, cream belly (normal pointing down).
        ramp = N.new('ShaderNodeValToRGB'); e = ramp.color_ramp.elements
        e[0].position = 0.3; e[0].color = (0.07, 0.055, 0.05, 1); e[1].position = 0.72; e[1].color = (0.46, 0.37, 0.30, 1)
        L.new(fine.outputs['Fac'], ramp.inputs[0])
        sep = N.new('ShaderNodeSeparateXYZ'); L.new(geo.outputs['Normal'], sep.inputs[0])
        belly = N.new('ShaderNodeMapRange'); belly.inputs['From Min'].default_value = -0.15; belly.inputs['From Max'].default_value = -0.65
        L.new(sep.outputs['Z'], belly.inputs['Value'])
        mix = N.new('ShaderNodeMix'); mix.data_type = 'RGBA'
        L.new(belly.outputs[0], mix.inputs['Factor']); L.new(ramp.outputs[0], mix.inputs['A'])
        mix.inputs['B'].default_value = (0.78, 0.70, 0.60, 1)
        L.new(mix.outputs['Result'], bsdf.inputs['Base Color'])
        bump_strength = 0.9
    bump = N.new('ShaderNodeBump'); bump.inputs['Strength'].default_value = bump_strength; bump.inputs['Distance'].default_value = 0.02
    L.new(fine.outputs['Fac'], bump.inputs['Height']); L.new(bump.outputs[0], bsdf.inputs['Normal'])
    for img in (col_img, nor_img):
        t = N.new('ShaderNodeTexImage'); t.image = img; t.name = img.name
    return mat
grey = me.materials[0]; pink = me.materials[1]
fur_source(grey, False); fur_source(pink, True)

scene = bpy.context.scene; scene.render.engine = 'CYCLES'; scene.cycles.samples = 8; scene.cycles.device = 'CPU'
scene.render.bake.margin = 8
def bake(kind, img):
    for mat in (grey, pink):
        n = mat.node_tree.nodes[img.name]; mat.node_tree.nodes.active = n
    if kind == 'DIFFUSE':
        scene.render.bake.use_pass_direct = False; scene.render.bake.use_pass_indirect = False; scene.render.bake.use_pass_color = True
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.object.bake(type=kind)
bake('DIFFUSE', col_img); bake('NORMAL', nor_img)

# Final materials: baked colour + normal map; fur rough, pink skin a bit glossy.
for mat, rough in ((grey, 0.8), (pink, 0.45)):
    nt, N, L = node_tree(mat)
    out = N.new('ShaderNodeOutputMaterial'); bsdf = N.new('ShaderNodeBsdfPrincipled'); L.new(bsdf.outputs[0], out.inputs[0])
    tc = N.new('ShaderNodeTexImage'); tc.image = col_img; L.new(tc.outputs['Color'], bsdf.inputs['Base Color'])
    tn = N.new('ShaderNodeTexImage'); tn.image = nor_img
    nm = N.new('ShaderNodeNormalMap'); L.new(tn.outputs['Color'], nm.inputs['Color']); L.new(nm.outputs[0], bsdf.inputs['Normal'])
    bsdf.inputs['Roughness'].default_value = rough
    if mat is grey:
        bsdf.inputs['Sheen Weight'].default_value = 0.4
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', export_animations=True, export_skins=True, export_image_format='JPEG', export_jpeg_quality=90, export_yup=True)
print('exported', OUT)
