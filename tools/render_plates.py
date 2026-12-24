"""Handz's panel and instruments, rendered in Blender 5.x (Cycles).

    python tools/panel_paint.py
    blender -b -P tools/render_plates.py -- --all [--draft]
    blender -b -P tools/render_plates.py -- --page PLAY [--page SEATS ...] [--draft]
    blender -b -P tools/render_plates.py -- --drums [--one 7] [--draft]
    python tools/render_plates.py            cuts the renders of the instruments into one film strip (chassis/drums.png)

Writes tools/chassis/plate_<page>.png (draft_<page>.png with --draft), chassis/pointer.json (where a knob's cap sits
relative to its place on the panel) and, with --drums, build/drums/<n>.png: each of the twenty-five instruments seen from
above on nothing. The normal MPC build never runs Blender; the plates and the strip are checked in.

A warm clay satin panel with dark brown print, cheeks of stitched leather with a twisted rope, black knobs with bronze
collars, a small dark glass beside every knob. Positions come from panel_geom.py in screen pixels; the camera is
orthographic, tilted G.TILT degrees. All geometry is our own.
"""
import json
import math
import sys
from pathlib import Path

try:
    import bmesh
    import bpy
    from mathutils import Vector
except ImportError:                              # plain Python: only the cutting at the end
    bpy = None

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
RUN_ALL = "--all" in ARGS
PAGES_TO_RENDER = G.PAGES if RUN_ALL else [b for a, b in zip(ARGS, ARGS[1:]) if a == "--page"]
DRUM_DIR = TOOLS.parent / "build/drums"
OUT = TOOLS / "chassis"
T = math.radians(G.TILT)
ST, CT = math.sin(T), math.cos(T)
Z = G.PANEL_Z
KNOB_BODY, KNOB_TOP = (24, 23, 22), (38, 36, 34)         # what the materials are given; the light lifts them
EXPOSURE = 0.80                   # a pale panel needs this much light or it turns grey


def wx(px):
    return (px - G.W / 2.0) / G.PPU


def wy(py, z):
    return ((G.H / 2.0 - py) / G.PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def setup_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48 if DRAFT else 192
    scene.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(dev.type == backend for dev in prefs.devices):
                for dev in prefs.devices:
                    dev.use = dev.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.render.resolution_x, scene.render.resolution_y = G.W, G.H
    scene.render.resolution_percentage = 100
    scene.render.image_settings.color_mode = "RGB"
    scene.world = bpy.data.worlds.new("Warm studio")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.18, 0.17, 0.19, 1)
    scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.55
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = EXPOSURE
    return scene


def material(name, color, metal=0.0, rough=0.4, coat=0.0, spec=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.10
    if spec is not None:
        p.inputs["Specular IOR Level"].default_value = spec
    return m


def grain(m, scale, strength):
    nt = m.node_tree
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return m


def projected(m, picture, x0, y0, w, h, z, top_only=None, emit=0.0):
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (G.PPU / w, G.PPU * CT / h, 1)
    mp.inputs["Location"].default_value = ((G.W / 2.0 - x0) / w, 1.0 - (G.H / 2.0 - y0) / h + z * ST * G.PPU / h, 0)
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(OUT / picture))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
    out = tex.outputs["Color"]
    if top_only is not None:
        sep = nt.nodes.new("ShaderNodeSeparateXYZ")
        top = nt.nodes.new("ShaderNodeMapRange")
        top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value = (*top_only, 1)
        nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
        nt.links.new(sep.outputs["Z"], top.inputs["Value"])
        nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
        nt.links.new(out, mix.inputs["B"])
        out = mix.outputs["Result"]
    nt.links.new(out, bsdf.inputs["Base Color"])
    if emit:
        nt.links.new(out, bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = emit
    return m


# Reuse Mothz's walnut grain and finish on both sides of the panel.
def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        normal = o.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return o


def box(name, loc, dims, mat, bevel=0.03, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def slab(name, x0, y0, x1, y1, z1, h, mat, bevel=0.03, segments=4):
    ya, yb = wy(y0, z1), wy(y1, z1)
    return box(name, (wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0),
               ((x1 - x0) / G.PPU, ya - yb, h), mat, bevel, segments)


def lathe(scene, name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=200):
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def render_page(page_name, target=None):
    scene = setup_scene()
    PANEL = srgb(G.CREAM)
    black = material("Knob black", srgb(KNOB_BODY), 0.0, 0.44, 0.0, 0.30)
    captop = material("Knob cap", srgb(KNOB_TOP), 0.0, 0.50, 0.0, 0.25)
    collar = material("Bronze", srgb((168, 122, 72)), 1.0, 0.34)
    rim = material("Window rim", (0.012, 0.008, 0.006), 0.0, 0.30, 0.4)
    slot = material("Slot", (0.002, 0.002, 0.002), 0.0, 0.8)
    glass = material("Readout glass", (0.008, 0.006, 0.005), 0.0, 0.45, 0.0, 0.10)
    base = material("Chassis", (0.012, 0.008, 0.006), 0.0, 0.6)
    leather = grain(material("Leather", srgb((92, 52, 32)), 0.0, 0.58, 0.0, 0.18), 34.0, 0.30)
    rope = grain(material("Rope", srgb((204, 168, 118)), 0.0, 0.80, 0.0, 0.10), 120.0, 0.20)
    thread = material("Stitch", srgb((226, 196, 150)), 0.0, 0.75)

    R, KH = G.KNOB

    def knob(px, py):
        x, y = wx(px), wy(py, Z)
        h = KH
        lathe(scene, "Knob skirt", x, y, Z, [
            (0, 0.965 * R, 0), (0.03 * h, R, 0), (0.09 * h, R, 0),
            (0.13 * h, 0.95 * R, 0), (0.22 * h, 0.76 * R, 0), (0.24 * h, 0.70 * R, 0),
        ], black)
        lathe(scene, "Knob grip", x, y, Z, [
            (0.20 * h, 0.735 * R, 0), (0.25 * h, 0.735 * R, 1),
            (0.86 * h, 0.70 * R, 1), (0.90 * h, 0.695 * R, 0),
        ], black, flutes=28, depth=0.055, seg=336)
        lathe(scene, "Knob collar", x, y, Z, [
            (0.87 * h, 0.71 * R, 0), (0.95 * h, 0.71 * R, 0),
            (0.995 * h, 0.66 * R, 0), (1.0 * h, 0.60 * R, 0),
        ], collar)
        lathe(scene, "Knob cap", x, y, Z, [
            (0.99 * h, 0.61 * R, 0), (1.012 * h, 0.585 * R, 0),
            (1.008 * h, 0.40 * R, 0), (1.004 * h, 0.02 * R, 0),
        ], captop)

    def window(q):
        x0, y0, x1, y1 = q
        slab("Well", x0 - 2, y0 - 2, x1 + 2, y1 + 2, Z + 0.004, 0.02, slot, 0)
        slab("Glass", x0, y0, x1, y1, Z + 0.012, 0.02, glass, 0)
        w = 4
        for a in ((x0 - w, y0 - w, x1 + w, y0), (x0 - w, y1, x1 + w, y1 + w),
                  (x0 - w, y0 - w, x0, y1 + w), (x1, y0 - w, x1 + w, y1 + w)):
            slab("Rim", *a, Z + 0.045, 0.06, rim, 0.014, 3)

    def cheek(x0, x1, inner):
        """a strip of leather, a two-strand rope laid along it and a row of stitches by the panel"""
        top = Z + 0.26
        slab("Cheek", x0, -90, x1, G.H + 140, top, 0.8, leather, 0.07, 8)
        mid = (x0 + x1) / 2.0 if abs(x1 - x0) < 60 else (x1 - 20 if inner > 0 else x0 + 20)
        for strand in (0, 1):
            y = -40.0
            prev = None
            while y < G.H + 60:
                a = y / 26.0 * math.pi + strand * math.pi
                pt = (wx(mid + 6.0 * math.sin(a)), wy(y, top + 0.07), top + 0.07 + 0.045 * math.cos(a))
                if prev:
                    rod("Rope", prev, pt, 0.062, rope, 12)
                prev = pt
                y += 4.0
        sx = x1 - 6 if inner > 0 else x0 + 6
        y = 8.0
        while y < G.H:
            rod("Stitch", (wx(sx), wy(y, top + 0.012), top + 0.012), (wx(sx + 1.5 * inner), wy(y + 9, top + 0.012), top + 0.012), 0.016, thread, 8)
            y += 17.0

    slab("Chassis", -120, -120, G.W + 120, G.H + 160, 0.10, 0.4, base, 0)
    panel_m = grain(
        projected(material("Clay panel", PANEL, 0.0, 0.62, 0.0, 0.16),
                  G.plate(page_name, "print"), 0, 0, G.W, G.H, Z, top_only=PANEL),
        420.0, 0.025,
    )
    slab("Panel", G.CHEEK - 2, -60, G.W - G.CHEEK + 2, G.H + 90, Z, 0.30, panel_m, 0.02, 3)
    cheek(-60, G.CHEEK, 1)
    cheek(G.W - G.CHEEK, G.W + 60, -1)
    for _, cell, _ in G.cells(page_name):
        p = G.parts(cell)
        knob(*p["knob"])
        window(p["window"])
    lights()
    camera(scene, G.W / G.PPU)
    (OUT / "pointer.json").write_text(json.dumps(dict(
        dy=round(-KH * 1.008 * ST * G.PPU, 2),
        rx=round(R * G.CAP * G.PPU, 2),
        ry=round(R * G.CAP * CT * G.PPU, 2),
    ), indent=1) + "\n")
    scene.render.filepath = str(target or OUT / G.plate(page_name, "draft" if DRAFT else "plate"))
    bpy.ops.render.render(write_still=True)


def rod(name, a, b, r, mat, seg=20, caps=True):
    """a round rod between two points of the scene"""
    a, b = Vector(a), Vector(b)
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=(b - a).length, location=(a + b) / 2, vertices=seg)
    o = bpy.context.object
    o.rotation_euler = (b - a).to_track_quat("Z", "Y").to_euler()
    for f in o.data.polygons:
        f.use_smooth = len(f.vertices) == 4
    o.name = name
    o.data.materials.append(mat)
    return o


def area(name, loc, power, color, size, height, aim=(0, 0, 0.3)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    o = bpy.context.object
    o.name = name
    o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
    o.data.energy, o.data.color = power, color
    o.data.shape = "RECTANGLE"
    o.data.size, o.data.size_y = size, height


def lights():
    area("Key softbox", (-8, 6, 15), 760, (1.0, 0.96, 0.90), 9, 6)
    area("Front fill", (2, -12, 9), 300, (1.0, 0.98, 0.96), 14, 4)
    area("Right edge", (12, 2, 7), 230, (0.92, 0.95, 1.0), 4, 8)
    area("Back strip", (0, 10, 7), 220, (1.0, 0.94, 0.86), 13, 1.2)


def camera(scene, width):
    bpy.ops.object.camera_add(location=(0, -ST * 40, CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type = "ORTHO"
    cam.data.ortho_scale = width
    cam.data.clip_end = 500
    scene.camera = cam


# ---- the twenty-five instruments, seen from above -------------------------------------------------------------------
def ball(name, loc, r, mat, squash=(1, 1, 1)):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=32, radius=r, location=loc)
    o = bpy.context.object
    o.scale = squash
    for f in o.data.polygons:
        f.use_smooth = True
    o.name = name
    o.data.materials.append(mat)
    return o


def torus(name, loc, major, minor, mat, rot=(0, 0, 0), squash=1.0):
    bpy.ops.mesh.primitive_torus_add(major_radius=major, minor_radius=minor, major_segments=96, minor_segments=20, location=loc, rotation=rot)
    o = bpy.context.object
    o.scale = (1, 1, squash)
    for f in o.data.polygons:
        f.use_smooth = True
    o.name = name
    o.data.materials.append(mat)
    return o


def cyl(name, loc, r, h, mat, bevel=0.03, rot=(0, 0, 0), seg=96):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=h, location=loc, rotation=rot, vertices=seg)
    o = bpy.context.object
    return finish(o, name, mat, bevel, 3)


def wood_mat(name, col, rough=0.34):
    m = material(name, srgb(col), 0.0, rough, 0.35)
    nt = m.node_tree
    geo, mp = nt.nodes.new("ShaderNodeNewGeometry"), nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (7.0, 0.7, 7.0)
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value, noise.inputs["Detail"].default_value = 2.2, 4.0
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    e = ramp.color_ramp.elements
    e[0].position, e[0].color = 0.34, (*srgb([int(c * 0.66) for c in col]), 1)
    e[1].position, e[1].color = 0.72, (*srgb([min(255, int(c * 1.18)) for c in col]), 1)
    nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], noise.inputs["Vector"])
    nt.links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], nt.nodes["Principled BSDF"].inputs["Base Color"])
    return m


def draw_instrument(n):
    skin = grain(material("Skin", srgb((226, 204, 164)), 0.0, 0.62, 0.0, 0.2), 30.0, 0.06)
    skin_dark = grain(material("Goat", srgb((186, 154, 112)), 0.0, 0.66, 0.0, 0.18), 26.0, 0.10)
    white = grain(material("White head", srgb((232, 228, 216)), 0.0, 0.40, 0.2), 90.0, 0.03)
    chrome = material("Chrome", (0.62, 0.62, 0.64), 1.0, 0.22)
    steel = material("Steel", (0.45, 0.45, 0.46), 1.0, 0.38)
    brass = material("Brass", (0.80, 0.52, 0.18), 1.0, 0.28)
    blackm = material("Black iron", srgb((34, 32, 34)), 0.6, 0.42)
    hole = material("Hole", (0.003, 0.002, 0.002), 0.0, 0.9)
    syahi = material("Syahi", srgb((28, 24, 22)), 0.0, 0.48)
    cord = material("Cord", srgb((222, 196, 148)), 0.0, 0.8)
    red = material("Red", srgb((168, 44, 30)), 0.0, 0.4, 0.3)
    leather = grain(material("Strap", srgb((118, 70, 40)), 0.0, 0.6), 34.0, 0.3)

    def head(r, shell, top=0.30, rim=None, lugs=0, mat=skin, rim_t=0.055, wall=0.12):
        cyl("Shell", (0, 0, top - 0.35), r + wall, 0.62, shell, 0.09)
        cyl("Head", (0, 0, top - 0.02), r, 0.08, mat, 0.012)
        torus("Rim", (0, 0, top + 0.035), r + 0.012, rim_t, rim or chrome)
        for k in range(lugs):
            a = math.tau * (k + 0.5) / lugs
            c, s = math.cos(a), math.sin(a)
            q = r + wall
            rod("Tension rod", (q * c * 1.015, q * s * 1.015, top + 0.02), (q * c * 1.015, q * s * 1.015, top - 0.34), 0.032, chrome, 16)
            ball("Nut", (q * c * 1.015, q * s * 1.015, top + 0.05), 0.055, chrome, (1, 1, 0.7))

    def lacing(r0, r1, z0, z1, count, t=0.022):
        for k in range(count):
            a0, a1, a2 = (math.tau * (k + d) / count for d in (0, 0.5, 1))
            p0 = (r0 * math.cos(a0), r0 * math.sin(a0), z0)
            p1 = (r1 * math.cos(a1), r1 * math.sin(a1), z1)
            p2 = (r0 * math.cos(a2), r0 * math.sin(a2), z0)
            rod("Lace", p0, p1, t, cord, 10)
            rod("Lace", p1, p2, t, cord, 10)

    def jingle(a, r, z):
        c, s = math.cos(a), math.sin(a)
        for d, tilt in ((-0.02, 0.18), (0.035, -0.18)):
            o = cyl("Jingle", (r * c, r * s, z + d), 0.15, 0.014, brass, 0.004, (tilt * s, -tilt * c, 0), 40)
        ball("Pin", (r * c, r * s, z + 0.07), 0.03, steel)

    if n in (0, 1, 2):                      # quinto, conga, tumba
        r = (0.70, 0.80, 0.89)[n]
        col = ((196, 118, 52), (148, 62, 34), (98, 46, 28))[n]
        head(r, wood_mat("Staves", col), rim=chrome, lugs=(5, 6, 6)[n])
        for k in range(20):
            a = math.tau * k / 20
            rod("Stave joint", ((r + 0.121) * math.cos(a), (r + 0.121) * math.sin(a), 0.25), ((r + 0.121) * math.cos(a), (r + 0.121) * math.sin(a), -0.3), 0.008, hole, 6)
    elif n in (3, 4):                       # bongos
        r = (0.60, 0.76)[n - 3]
        head(r, wood_mat("Bongo wood", (((206, 140, 70)), (122, 62, 32))[n - 3]), lugs=4, rim=blackm, rim_t=0.065)
    elif n == 5:                            # djembe
        w = wood_mat("Djembe wood", (112, 60, 30))
        head(0.80, w, rim=cord, rim_t=0.075, mat=skin_dark, wall=0.07)
        torus("Second ring", (0, 0, 0.22), 0.93, 0.045, red)
        lacing(0.93, 1.05, 0.22, -0.02, 22)
    elif n == 6:                            # dunun
        head(0.86, wood_mat("Dunun wood", (96, 74, 52)), rim=cord, rim_t=0.07, mat=skin_dark, wall=0.07)
        torus("Collar", (0, 0, 0.25), 0.95, 0.05, material("Blue cloth", srgb((34, 54, 110)), 0.0, 0.7))
        lacing(0.96, 1.07, 0.25, -0.05, 14, 0.034)
    elif n == 7:                            # tabla, right hand
        w = wood_mat("Tabla wood", (138, 70, 36))
        head(0.66, w, rim=leather, rim_t=0.09, wall=0.14)
        torus("Braid", (0, 0, 0.33), 0.76, 0.045, skin_dark)
        cyl("Syahi", (0, 0, 0.325), 0.30, 0.016, syahi, 0.006)
        for k in range(16):
            a = math.tau * k / 16
            b = a + 0.16
            rod("Strap", (0.82 * math.cos(a), 0.82 * math.sin(a), 0.28), (1.02 * math.cos(b), 1.02 * math.sin(b), -0.15), 0.028, leather, 10)
        for k in range(8):
            a = math.tau * (k + 0.5) / 8
            cyl("Dowel", (0.96 * math.cos(a), 0.96 * math.sin(a), 0.0), 0.07, 0.24, wood_mat("Dowel", (188, 130, 70)), 0.02,
                (math.pi / 2, 0, a + math.pi / 2), 24)
    elif n == 8:                            # tabla, left hand: a metal bowl, the black spot off centre
        ball("Bowl", (0, 0, -0.22), 0.99, material("Nickel bowl", (0.52, 0.50, 0.46), 1.0, 0.30), (1, 1, 0.55))
        cyl("Head", (0, 0, 0.31), 0.78, 0.07, skin, 0.012)
        torus("Rim", (0, 0, 0.34), 0.80, 0.085, leather)
        torus("Braid", (0, 0, 0.37), 0.87, 0.035, skin_dark)
        cyl("Syahi", (0.12, 0.18, 0.352), 0.29, 0.014, syahi, 0.006)
    elif n == 9:                            # cajon, from the playing face
        body = wood_mat("Birch box", (156, 98, 52))
        front = wood_mat("Tapa", (206, 152, 92), 0.28)
        box("Box", (0, 0, -0.1), (1.56, 1.76, 0.7), body, 0.07)
        box("Tapa", (0, 0, 0.27), (1.48, 1.68, 0.08), front, 0.03)
        for sx in (-0.66, 0, 0.66):
            for sy in (-0.76, 0.76):
                ball("Screw", (sx, sy, 0.31), 0.035, steel, (1, 1, 0.5))
        for sy in (-0.36, 0.2):
            for sx in (-0.66, 0.66):
                ball("Screw", (sx, sy, 0.31), 0.035, steel, (1, 1, 0.5))
    elif n == 10:                           # udu
        clay = grain(material("Fired clay", srgb((122, 66, 44)), 0.0, 0.55, 0.15), 18.0, 0.12)
        ball("Belly", (0, -0.12, -0.05), 0.86, clay, (1, 1, 0.72))
        cyl("Neck", (0, 0.72, 0.10), 0.27, 0.56, clay, 0.05, (-math.pi / 2.35, 0, 0))
        torus("Lip", (0, 0.97, 0.19), 0.25, 0.085, clay, (-math.pi / 2.35, 0, 0))
        cyl("Mouth", (0, 1.0, 0.20), 0.19, 0.05, hole, 0, (-math.pi / 2.35, 0, 0))
        torus("Side lip", (0.18, -0.2, 0.55), 0.26, 0.05, clay)
        cyl("Side hole", (0.18, -0.2, 0.545), 0.245, 0.03, hole, 0)
        for r in (0.56, 0.62):
            torus("Line", (0.0, -0.12, 0.42), r, 0.012, material("Slip", srgb((224, 190, 140)), 0.0, 0.7))
    elif n == 11:                           # frame drum
        w = wood_mat("Hoop", (178, 112, 58))
        cyl("Hoop", (0, 0, 0.02), 1.04, 0.34, w, 0.05)
        cyl("Head", (0, 0, 0.17), 0.93, 0.08, skin, 0.012)
        torus("Lip", (0, 0, 0.215), 0.985, 0.035, w)
        for k in range(32):
            a = math.tau * k / 32
            ball("Tack", (0.985 * math.cos(a), 0.985 * math.sin(a), 0.25), 0.026, brass)
    elif n == 12:                           # pandeiro
        w = wood_mat("Pandeiro wood", (72, 40, 26))
        torus("Hoop", (0, 0, 0.05), 0.90, 0.13, w, squash=1.3)
        cyl("Head", (0, 0, 0.12), 0.78, 0.08, white, 0.012)
        torus("Rim", (0, 0, 0.19), 0.79, 0.035, chrome)
        for k in range(10):
            a = math.tau * (k + 0.5) / 10
            rod("Rod", (0.80 * math.cos(a), 0.80 * math.sin(a), 0.22), (0.98 * math.cos(a), 0.98 * math.sin(a), 0.22), 0.022, chrome, 10)
        for k in range(5):
            a = math.tau * k / 5 + 0.3
            jingle(a, 0.93, 0.22)
    elif n == 13:                           # darbuka
        alu = material("Cast aluminium", (0.55, 0.55, 0.56), 1.0, 0.36)
        cyl("Body", (0, 0, -0.1), 0.88, 0.55, alu, 0.20)
        cyl("Head", (0, 0, 0.19), 0.76, 0.07, white, 0.012)
        torus("Rim", (0, 0, 0.21), 0.82, 0.085, alu)
        for k in range(8):
            a = math.tau * (k + 0.5) / 8
            ball("Boss", (0.83 * math.cos(a), 0.83 * math.sin(a), 0.29), 0.05, blackm, (1, 1, 0.6))
        for k in range(48):
            a = math.tau * k / 48
            ball("Bead", (0.93 * math.cos(a), 0.93 * math.sin(a), 0.14), 0.035, brass)
    elif n == 14:                           # talking drum, lying down
        w = wood_mat("Hourglass", (130, 72, 38))
        for k in range(21):
            y = -0.66 + 1.32 * k / 20
            r = 0.24 + 0.34 * (y / 0.66) ** 2
            cyl("Waist", (0, y, 0.0), r, 0.08, w, 0.0, (math.pi / 2, 0, 0), 48)
        for sy in (-0.74, 0.74):
            cyl("Head end", (0, sy, 0.0), 0.62, 0.14, skin_dark, 0.04, (math.pi / 2, 0, 0))
            torus("Hoop", (0, sy * 0.93, 0.0), 0.63, 0.045, leather, (math.pi / 2, 0, 0))
        for k in range(13):
            a = math.pi * (k + 0.5) / 13
            rod("Cord", (0.64 * math.cos(a), -0.70, 0.64 * math.sin(a)), (0.64 * math.cos(a + 0.1), 0.70, 0.64 * math.sin(a + 0.1)), 0.016, cord, 8)
    elif n == 15:                           # shaker: a brushed tube
        d = Vector((0.78, 0.55, 0)).normalized()
        rod("Tube", tuple(-d * 0.78), tuple(d * 0.78), 0.34, material("Brushed", (0.55, 0.56, 0.58), 1.0, 0.42), 64)
        for t in (-0.80, 0.80):
            rod("Cap", tuple(d * (t - 0.07)), tuple(d * (t + 0.07)), 0.37, blackm, 64)
        for t in (-0.45, 0.45):
            rod("Band", tuple(d * (t - 0.05)), tuple(d * (t + 0.05)), 0.352, red, 64)
    elif n == 16:                           # maracas
        gourd = wood_mat("Gourd", (170, 98, 40), 0.25)
        for s, col in ((-1, (232, 200, 90)), (1, (232, 200, 90))):
            cx, cy = s * 0.46, 0.34
            rod("Handle", (cx, cy, 0.0), (-s * 0.08, -0.92, 0.0), 0.085, wood_mat("Handle", (120, 72, 40)), 24)
            ball("Ball", (cx, cy, 0.05), 0.43, gourd, (0.93, 1.1, 0.9))
            for r, c in ((0.415, red), (0.36, material("Green", srgb((56, 110, 60)), 0.0, 0.4, 0.3))):
                torus("Paint", (cx, cy, 0.05 + 0.39 * math.sqrt(1 - (r / 0.43) ** 2) + (0.0 if r > 0.4 else 0.01)), r * 0.86, 0.022, c)
    elif n == 17:                           # cabasa
        d = Vector((0.6, 0.62, 0)).normalized()
        side = Vector((-d.y, d.x, 0))
        o = Vector((0.20, 0.22, 0))
        rod("Drum", tuple(o - d * 0.34), tuple(o + d * 0.34), 0.56, chrome, 64)
        for t in range(-3, 4):
            for k in range(30):
                a = math.tau * (k + 0.5 * (t % 2)) / 30
                p = o + d * (t * 0.09) + side * (0.59 * math.cos(a)) + Vector((0, 0, 0.59 * math.sin(a)))
                ball("Bead", tuple(p), 0.040, steel)
        for t in (-0.38, 0.38):
            rod("Plate", tuple(o + d * (t - 0.04)), tuple(o + d * (t + 0.04)), 0.62, blackm, 64)
        rod("Handle", tuple(o - d * 0.4), tuple(o - d * 1.38), 0.13, wood_mat("Handle", (150, 94, 46)), 32)
    elif n == 18:                           # tambourine, open hoop
        w = wood_mat("Red hoop", (150, 48, 34), 0.25)
        torus("Hoop", (0, 0, 0.0), 0.84, 0.15, w, squash=1.1)
        for k in range(7):
            a = math.tau * (k + 0.5) / 8 - 1.0
            cyl("Slot", (0.84 * math.cos(a), 0.84 * math.sin(a), 0.13), 0.17, 0.08, hole, 0.01)
            jingle(a, 0.84, 0.19)
        torus("Grip", (0.84 * math.cos(math.tau * 7.5 / 8 - 1.0), 0.84 * math.sin(math.tau * 7.5 / 8 - 1.0), 0.12), 0.12, 0.035, brass)
    elif n == 19:                           # sleigh bells on a strap
        pts = [(1.0 * math.cos(a), 1.0 * math.sin(a) - 0.45, 0.0) for a in (math.pi * (0.16 + 0.68 * k / 24) for k in range(25))]
        for a, b in zip(pts, pts[1:]):
            rod("Strap", a, b, 0.14, leather, 20)
        for end in (pts[0], pts[-1]):
            ball("Loop", end, 0.16, leather)
        for k in range(1, 25, 3):
            x, y, z = pts[k]
            ball("Bell", (x, y, 0.22), 0.175, brass)
            box("Slit", (x, y, 0.392), (0.24, 0.04, 0.02), hole, 0.004)
            ball("Slit end", (x - 0.12, y, 0.385), 0.034, hole)
            ball("Slit end", (x + 0.12, y, 0.385), 0.034, hole)
    elif n == 20:                           # claves
        w = wood_mat("Rosewood", (128, 46, 26), 0.2)
        rod("Clave", (-0.86, -0.52, 0.0), (0.70, 0.60, 0.0), 0.15, w, 48)
        rod("Clave", (-0.60, 0.70, 0.30), (0.88, -0.50, 0.30), 0.15, w, 48)
        for p in ((-0.86, -0.52, 0.0), (0.70, 0.60, 0.0), (-0.60, 0.70, 0.30), (0.88, -0.50, 0.30)):
            ball("End", p, 0.15, w)
    elif n == 21:                           # cowbell, mouth downwards
        iron = grain(material("Bell iron", srgb((70, 66, 64)), 0.85, 0.40), 40.0, 0.08)
        me = bpy.data.meshes.new("bell")
        v = [(-0.34, 0.80, -0.14), (0.34, 0.80, -0.14), (0.66, -0.74, -0.34), (-0.66, -0.74, -0.34),
             (-0.30, 0.80, 0.16), (0.30, 0.80, 0.16), (0.60, -0.74, 0.34), (-0.60, -0.74, 0.34)]
        me.from_pydata(v, [], [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])
        o = bpy.data.objects.new("Bell", me)
        bpy.context.scene.collection.objects.link(o)
        finish(o, "Bell", iron, 0.07, 4)
        box("Mouth", (0, -0.765, 0.0), (1.08, 0.03, 0.46), hole, 0.01)
        box("Weld", (0, 0.03, 0.36), (0.035, 1.40, 0.025), steel, 0.01)
        torus("Eye", (0, 0.90, 0.0), 0.11, 0.045, iron)
    elif n == 22:                           # guiro and its stick
        g = wood_mat("Guiro gourd", (196, 134, 52), 0.3)
        d = Vector((0.92, 0.40, 0)).normalized()
        for k in range(41):
            t = -1 + 2 * k / 40
            r = 0.34 * (1 - 0.55 * abs(t) ** 2.6)
            ball("Gourd", tuple(d * (t * 0.86) + Vector((0, 0.16, 0))), r, g)
        for k in range(17):
            t = -0.52 + 1.04 * k / 16
            r = 0.34 * (1 - 0.55 * abs(t) ** 2.6)
            torus("Ridge", tuple(d * (t * 0.86) + Vector((0, 0.16, 0))), r + 0.004, 0.022, wood_mat("Ridge", (96, 56, 24)),
                  (math.pi / 2, 0, math.atan2(d.y, d.x) + math.pi / 2))
        rod("Stick", (-0.75, -0.80, 0.1), (0.35, -0.30, 0.5), 0.05, steel, 16)
        ball("Grip", (-0.75, -0.80, 0.1), 0.10, blackm)
    elif n == 23:                           # triangle and beater
        a, b, c = Vector((0, 0.94, 0)), Vector((-0.90, -0.62, 0)), Vector((0.90, -0.62, 0))
        for p, q in ((a, b), (b, c), (c, c.lerp(a, 0.80))):
            rod("Bar", tuple(p), tuple(q), 0.085, chrome, 32)
        for p in (a, b, c, c.lerp(a, 0.80)):
            ball("Bend", tuple(p), 0.085, chrome)
        rod("Loop", tuple(a), (0.0, 1.10, 0), 0.016, red, 8)
        rod("Beater", (0.12, -0.20, 0.2), (0.74, 0.62, 0.2), 0.048, steel, 16)
        rod("Grip", (0.74, 0.62, 0.2), (0.98, 0.94, 0.2), 0.072, blackm, 16)
    else:                                   # two hands
        flesh = material("Hand", srgb((182, 124, 86)), 0.0, 0.52, 0.1)
        for s in (-1, 1):
            parts = []

            def blob(p, r, sq=(1, 1, 1)):
                parts.append(ball("h", p, r, flesh, sq))

            def limb(p, q, r0, r1):
                p, q = Vector(p), Vector(q)
                for k in range(11):
                    t = k / 10
                    blob(tuple(p.lerp(q, t)), r0 + (r1 - r0) * t)

            cx = s * 0.50
            blob((cx, -0.20, 0), 0.34, (0.95, 1.1, 0.55))
            limb((cx, -0.30, 0), (cx + s * 0.20, -1.02, 0), 0.24, 0.20)
            for k, (dx, ln) in enumerate(((-0.24, 0.50), (-0.08, 0.62), (0.08, 0.66), (0.24, 0.55))):
                base = (cx + dx * 0.95, 0.04, 0)
                limb(base, (cx + dx * 1.45, 0.04 + ln, 0), 0.095, 0.072)
            limb((cx - s * 0.20, -0.34, 0), (cx - s * 0.48, 0.10, 0), 0.12, 0.085)
            for o in bpy.context.selected_objects:
                o.select_set(False)
            for o in parts:
                o.select_set(True)
            bpy.context.view_layer.objects.active = parts[0]
            bpy.ops.object.join()
            o = bpy.context.object
            bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
            mod = o.modifiers.new("One skin", "REMESH")
            mod.mode, mod.voxel_size = "VOXEL", 0.022
            sm = o.modifiers.new("Soft", "SMOOTH")
            sm.iterations, sm.factor = 8, 0.7


def render_drum(n):
    scene = setup_scene()
    scene.render.resolution_x = scene.render.resolution_y = 448
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = "RGBA"
    scene.cycles.samples = 40 if DRAFT else 128
    draw_instrument(n)
    lights()
    area("Top", (-3, 2, 6), 130, (1.0, 0.95, 0.9), 3, 3)
    camera(scene, G.PIC / G.PPU * 1.07)      # a little air round the widest drum
    scene.render.filepath = str(DRUM_DIR / ("%02d.png" % n))
    bpy.ops.render.render(write_still=True)


def cut():
    """build/drums/ -> chassis/drums.png: one strip, every instrument with the soft shadow it throws on the panel."""
    from PIL import Image, ImageFilter
    s = G.PIC
    strip = Image.new("RGBA", (s, s * len(panel.INSTR)))
    for n in range(len(panel.INSTR)):
        im = Image.open(DRUM_DIR / ("%02d.png" % n)).convert("RGBA").resize((s, s), Image.LANCZOS)
        shade = Image.new("RGBA", (s, s))
        a = im.getchannel("A").point(lambda v: v * 120 // 255)
        ink = Image.new("RGBA", (s, s), (40, 16, 6, 255))
        ink.putalpha(a)
        shade.paste(ink, (6, 9))
        shade = shade.filter(ImageFilter.GaussianBlur(5))
        shade.alpha_composite(im)
        strip.paste(shade, (0, n * s))
    strip.save(OUT / "drums.png", optimize=True)
    print("drums: %d pictures" % len(panel.INSTR))


if __name__ == "__main__":
    if bpy is None:
        cut()
    for pname in PAGES_TO_RENDER if bpy else []:
        print("Rendering 3D plate:", pname, flush=True)
        render_page(pname)
    if bpy and "--drums" in ARGS:
        DRUM_DIR.mkdir(parents=True, exist_ok=True)
        only = [int(b) for a, b in zip(ARGS, ARGS[1:]) if a == "--one"]
        for n in only or range(len(panel.INSTR)):
            print("Rendering instrument", n, panel.INSTR[n], flush=True)
            render_drum(n)
