# Draws LOST ISLAND's own HUD icons (white shapes on transparent, tinted in the HUD) and saves them as PNG:
# health (heart), food (apple), water (drop), stamina (lightning bolt), air (bubbles).
#   D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_icons.py
# Output: Tools/Blender/Export/Icons/T_LI_Icon_*.png; import with Tools/Blender/import_art.py (-> /Game/Art/UI).
import os

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "Export", "Icons")
SIZE = 128
SS = 4  # supersampling per axis, for smooth edges

n = SIZE * SS
c = (np.arange(n) + 0.5) / n * 2.0 - 1.0  # -1..1, y up
X, Y = np.meshgrid(c, -c)


def circle(cx, cy, r):
    return (X - cx) ** 2 + (Y - cy) ** 2 <= r * r


def ring(cx, cy, r, w):
    d = np.hypot(X - cx, Y - cy)
    return (d <= r) & (d >= r - w)


def polygon(points):
    """Even-odd fill of a closed polygon given in -1..1 coordinates."""
    inside = np.zeros_like(X, dtype=bool)
    pts = list(points)
    for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
        crosses = (y0 > Y) != (y1 > Y)
        with np.errstate(divide="ignore", invalid="ignore"):
            xi = x0 + (Y - y0) * (x1 - x0) / (y1 - y0)
        inside ^= crosses & (X < xi)
    return inside


def heart():
    x, y = X / 0.86, (Y + 0.08) / 0.86
    return (x * x + y * y - 1.0) ** 3 - x * x * y ** 3 <= 0.0


def apple():
    body = circle(-0.27, -0.12, 0.6) | circle(0.27, -0.12, 0.6) | circle(0.0, -0.4, 0.5)
    notch = circle(0.0, 0.55, 0.16)
    stem = polygon([(-0.05, 0.42), (0.05, 0.42), (0.14, 0.86), (0.04, 0.88)])
    leaf = ((X - 0.36) * 0.8 + (Y - 0.66) * 0.6) ** 2 / 0.09 + (-(X - 0.36) * 0.6 + (Y - 0.66) * 0.8) ** 2 / 0.018 <= 1.0
    bite = circle(0.86, -0.05, 0.3)
    return ((body & ~notch) | stem | leaf) & ~bite


def drop():
    return circle(0.0, -0.3, 0.58) | polygon([(0.0, 0.92), (-0.5, -0.02), (0.5, -0.02)])


def bolt():
    return polygon([(0.18, 0.95), (-0.52, -0.08), (-0.04, -0.08), (-0.22, -0.95), (0.55, 0.15), (0.06, 0.15), (0.34, 0.95)])


def bubbles():
    return ring(-0.25, -0.3, 0.5, 0.16) | ring(0.42, 0.18, 0.32, 0.12) | ring(-0.05, 0.68, 0.22, 0.1) | circle(-0.42, -0.12, 0.1)


def save(name, mask):
    a = mask.astype(np.float32).reshape(SIZE, SS, SIZE, SS).mean(axis=(1, 3))
    rgba = np.stack([np.ones_like(a), np.ones_like(a), np.ones_like(a), a], axis=-1)
    img = bpy.data.images.new(name, SIZE, SIZE, alpha=True)
    img.pixels.foreach_set(rgba[::-1].astype(np.float32).ravel())  # Blender rows go bottom-up
    path = os.path.join(OUT, name + ".png")
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()
    print("LIIcons %s" % path)


os.makedirs(OUT, exist_ok=True)
for name, shape in (("Health", heart), ("Food", apple), ("Water", drop), ("Stamina", bolt), ("Air", bubbles)):
    save("T_LI_Icon_" + name, shape())
print("LIIcons DONE")
