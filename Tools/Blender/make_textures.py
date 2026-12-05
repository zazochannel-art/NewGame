# Paints LOST ISLAND's own tileable ground textures in Blender (numpy, fixed seed) and saves them as PNG:
# grass, forest floor, rock and sand (colour + normal map each), a large-scale variation map and a water normal map.
# They feed the textured terrain material (LIMaterials.cpp) and the sea; every texture wraps seamlessly.
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_textures.py
# Output: Tools/Blender/Export/Textures/T_LI_*.png; import with Tools/Blender/import_art.py.
import os

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "Export", "Textures")
SIZE = 1024
rng = np.random.default_rng(4242)


def periodic(cells, size=SIZE):
    """Smooth value noise in 0..1 that wraps at the image edges (`cells` grid cells across)."""
    grid = rng.random((cells, cells))
    x = np.arange(size) * cells / size
    i0 = np.floor(x).astype(int)
    i1 = (i0 + 1) % cells
    f = x - i0
    f = f * f * (3 - 2 * f)
    fx, fy = f[None, :], f[:, None]
    top = grid[np.ix_(i0, i0)] * (1 - fx) + grid[np.ix_(i0, i1)] * fx
    bottom = grid[np.ix_(i1, i0)] * (1 - fx) + grid[np.ix_(i1, i1)] * fx
    return top * (1 - fy) + bottom * fy


def fbm(cells, octaves=5, persistence=0.5):
    total, amp, norm = np.zeros((SIZE, SIZE)), 1.0, 0.0
    for o in range(octaves):
        c = cells * 2 ** o
        if c > SIZE // 2:
            break
        total += periodic(c) * amp
        norm += amp
        amp *= persistence
    return total / norm


def ridged(cells, octaves=5):
    return 1.0 - np.abs(fbm(cells, octaves) * 2 - 1)


def stretch(v, lo, hi):
    return np.clip((v - lo) / (hi - lo), 0, 1)


def mix(a, b, t):
    t = t[..., None]
    return np.asarray(a) * (1 - t) + np.asarray(b) * t


def normal_map(height, strength):
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * strength
    n = np.stack([-dx, dy, np.ones_like(height)], axis=-1)  # green flipped for Unreal (DirectX)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n * 0.5 + 0.5


def save(name, rgb, color=True):
    img = bpy.data.images.new(name, SIZE, SIZE, alpha=False)
    img.colorspace_settings.name = "sRGB" if color else "Non-Color"
    rgba = np.concatenate([np.clip(rgb, 0, 1), np.ones((SIZE, SIZE, 1))], axis=-1)
    img.pixels.foreach_set(rgba[::-1].astype(np.float32).ravel())  # Blender rows go bottom-up
    path = os.path.join(OUT, name + ".png")
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()
    print("LITextures %s" % path)


def grass():
    clumps = fbm(16, 5)
    blades = periodic(256) * 0.6 + periodic(128) * 0.4
    dry = stretch(fbm(6, 4), 0.55, 0.8)
    flecks = stretch(periodic(200), 0.82, 0.95)
    base = mix((0.30, 0.54, 0.15), (0.46, 0.70, 0.22), clumps * 0.85 + blades * 0.15)  # cartoon: soft, bright, little fine noise
    base = mix(base, (0.62, 0.66, 0.26), dry * 0.35)
    base = mix(base, (0.66, 0.80, 0.32), flecks * 0.3)
    base *= (0.93 + 0.1 * blades)[..., None]
    save("T_LI_Grass_D", base)
    save("T_LI_Grass_N", normal_map(clumps * 0.6 + blades * 0.8, 2.5), color=False)


def forest_floor():
    soil = fbm(12, 5)
    leaves = stretch(periodic(90) * 0.6 + periodic(45) * 0.4, 0.55, 0.75)
    moss = stretch(fbm(8, 4), 0.58, 0.72)
    twigs = stretch(ridged(40, 2), 0.93, 0.99)
    base = mix((0.50, 0.40, 0.26), (0.62, 0.50, 0.32), soil)  # warm, light cartoon earth
    base = mix(base, (0.70, 0.52, 0.26), leaves * 0.5)
    base = mix(base, (0.40, 0.58, 0.22), moss * 0.85)
    base = mix(base, (0.38, 0.28, 0.18), twigs * 0.5)
    save("T_LI_ForestFloor_D", base)
    save("T_LI_ForestFloor_N", normal_map(soil * 0.5 + leaves * 0.6 - twigs * 0.4, 2.5), color=False)


def rock():
    large = fbm(5, 6)
    cracks = stretch(ridged(10, 4), 0.9, 0.985)
    grain = periodic(256) * 0.5 + periodic(128) * 0.5
    lichen = stretch(fbm(14, 3), 0.68, 0.78)
    base = mix((0.52, 0.51, 0.49), (0.74, 0.72, 0.68), large * 0.85 + grain * 0.15)
    base = mix(base, (0.42, 0.41, 0.40), cracks * 0.35)
    base = mix(base, (0.56, 0.58, 0.40), lichen * 0.35)
    save("T_LI_Rock_D", base)
    save("T_LI_Rock_N", normal_map(large * 2.0 - cracks * 0.8 + grain * 0.3, 4.0), color=False)


def sand():
    y = np.arange(SIZE)[:, None] / SIZE
    warp = fbm(4, 3)
    ripples = 0.5 + 0.5 * np.sin((y * 24 + warp * 2.0) * 2 * np.pi)  # 24 ripples per tile: wraps
    grain = periodic(512) * 0.6 + periodic(256) * 0.4
    patches = fbm(6, 4)
    shells = stretch(periodic(160), 0.9, 0.97)
    base = mix((0.74, 0.66, 0.50), (0.88, 0.81, 0.65), patches * 0.6 + ripples * 0.25 + grain * 0.15)
    base = mix(base, (0.96, 0.93, 0.86), shells * 0.6)
    save("T_LI_Sand_D", base)
    save("T_LI_Sand_N", normal_map(ripples * 0.5 + grain * 0.4, 2.0), color=False)


def macro():
    v = fbm(3, 5)
    save("T_LI_Macro", np.repeat(stretch(v, 0.2, 0.8)[..., None], 3, axis=-1), color=False)


def water():
    swell = fbm(6, 3)
    chop = fbm(20, 3)
    save("T_LI_Water_N", normal_map(swell * 1.0 + chop * 0.35, 10.0), color=False)


def detail():
    """Fine all-purpose surface bumps for models (painted wood, plaster, metal, cloth, fur)."""
    bumps = fbm(16, 5) + periodic(128) * 0.35 + periodic(256) * 0.25
    save("T_LI_Detail_N", normal_map(bumps, 3.0), color=False)


def grain():
    """Wood grain: fine fibres running along the image V axis, wavy and uneven."""
    x = np.arange(SIZE)[None, :] / SIZE
    warp = fbm(4, 3)
    rings = 0.5 + 0.5 * np.sin(2 * np.pi * (24 * x + 2.5 * warp))
    fibres = np.repeat(periodic(256)[:1, :], SIZE, axis=0) * 0.5 + periodic(64) * 0.15
    save("T_LI_Grain_N", normal_map(rings * 0.6 + fibres, 2.5), color=False)


os.makedirs(OUT, exist_ok=True)
for paint in (grass, forest_floor, rock, sand, macro, water, detail, grain):
    paint()
print("LITextures DONE")
