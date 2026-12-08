"""Arugame home screen: one room per ARUCAD undergraduate programme, rendered in Cycles.

Each room is a portrait background for the game-style home screen. The live three.js character stands on the
platform baked into the middle of every room, so all rooms share one camera (CAM below, also written to
--cam as JSON for the app).

  python3 rooms.py --room ses --out room-ses.png [--w 1200 --h 2000 --samples 128] [--chibi chibi_raw.glb]

Runs with Blender 5.x as a Python module (bpy) or as `blender -b -P rooms.py -- ...`.
Blender axes: Z up, the character at the origin facing -Y, the camera at -Y looking along +Y.
three.js axes: (x, y, z)three = (x, z, -y)blender.
Fonts: Inter (SIL OFL), only baked into the images.
"""
import bpy, bmesh, math, sys, json, os, random, time
from mathutils import Vector

# ------------------------------------------------------------------ shared camera and stage
FOV = 45.0                    # vertical field of view, degrees
ASPECT = 0.6                  # rendered width / height; phones (0.46) crop the sides, iPads the top and bottom
CAM_D, CAM_H, CAM_PITCH = 2.388, 0.573, 1.34   # distance, height, downward pitch in degrees
FOCUS, FSTOP = 2.40, 2.8
FLOOR = -0.06                 # the platform top is z = 0, where the character's feet are
PLAT_R = 0.40
PHONE = 0.46                  # narrowest screen aspect the composition is designed for
WALL_Y = 3.2                  # back wall
FONT = '/usr/share/fonts/opentype/inter/Inter-Black.otf'
FONT_B = '/usr/share/fonts/opentype/inter/Inter-Bold.otf'
HERE = os.path.dirname(os.path.abspath(__file__))
TEX = None                    # texture folder, set in main()


def cam_json(w, h):
    th = math.radians(CAM_PITCH)
    pos = [0.0, CAM_H, CAM_D]
    tgt = [0.0, CAM_H - math.sin(th), CAM_D - math.cos(th)]
    return {'fov': FOV, 'w': w, 'h': h, 'pos': [round(v, 5) for v in pos], 'at': [round(v, 5) for v in tgt],
            'platformR': PLAT_R, 'floor': FLOOR}


def at(xc, yf, Y):
    """World (x, z) on the plane y = Y that shows at (xc, yf) on a phone screen: xc 0..1 across the
    0.46 crop, yf 0..1 from the top. Used to keep signs and hero props clear of the character and the UI."""
    th = math.radians(CAM_PITCH)
    T = math.tan(math.radians(FOV / 2))
    vx = (xc - 0.5) * 2 * PHONE / ASPECT
    vy = (0.5 - yf) * 2
    f = Vector((0, math.cos(th), -math.sin(th)))
    u = Vector((0, math.sin(th), math.cos(th)))
    d = f + Vector((1, 0, 0)) * vx * T * ASPECT + u * vy * T
    t = (Y + CAM_D) / d.y
    return (t * d.x, CAM_H + t * d.z)


# ------------------------------------------------------------------ colours and materials
def lin(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def hexc(h, a=1.0):
    h = h.lstrip('#')
    return tuple(lin(int(h[i:i + 2], 16) / 255) for i in (0, 2, 4)) + (a,)


_mats = {}


def mat(name, col='#808080', rough=0.5, metal=0.0, emit=None, power=0.0, coat=0.0, sheen=0.0, alpha=1.0):
    if name in _mats:
        return _mats[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = hexc(col)
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metal
    if emit:
        b.inputs['Emission Color'].default_value = hexc(emit)
        b.inputs['Emission Strength'].default_value = power
    if coat:
        b.inputs['Coat Weight'].default_value = coat
    if sheen:
        b.inputs['Sheen Weight'].default_value = sheen
    if alpha < 1:
        b.inputs['Alpha'].default_value = alpha
    _mats[name] = m
    return m


def glow(name, col, power):
    """Pure emission: neon tubes, LED strips, light panels."""
    key = 'glow:' + name
    if key in _mats:
        return _mats[key]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    e = nt.nodes.new('ShaderNodeEmission')
    o = nt.nodes.new('ShaderNodeOutputMaterial')
    e.inputs['Color'].default_value = hexc(col)
    e.inputs['Strength'].default_value = power
    nt.links.new(e.outputs[0], o.inputs['Surface'])
    _mats[key] = m
    return m


def img_mat(name, path, power=0.0, rough=0.45, metal=0.0):
    """Image on a surface. power > 0 makes it a screen or a backlit print."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes['Principled BSDF']
    t = nt.nodes.new('ShaderNodeTexImage')
    t.image = bpy.data.images.load(path, check_existing=True)
    t.extension = 'CLIP'
    nt.links.new(t.outputs['Color'], b.inputs['Base Color'])
    if power:
        nt.links.new(t.outputs['Color'], b.inputs['Emission Color'])
        b.inputs['Emission Strength'].default_value = power
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metal
    return m


def tiles_mat(name, col, grout, size=0.6, rough=(0.12, 0.38), bump=0.25, scale_noise=1.6, brick=False, ratio=0.5):
    """Glossy floor tiles with darker grout and patchy roughness, so neon reflects in streaks like polished
    concrete instead of a perfect mirror."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    N = nt.nodes
    b = N['Principled BSDF']
    tc = N.new('ShaderNodeTexCoord')
    br = N.new('ShaderNodeTexBrick')
    br.offset = 0.5 if brick else 0.0
    br.inputs['Scale'].default_value = 1.0 / size
    br.inputs['Mortar Size'].default_value = 0.006
    br.inputs['Mortar Smooth'].default_value = 0.2
    br.inputs['Brick Width'].default_value = 1.0
    br.inputs['Row Height'].default_value = 1.0 if not brick else ratio
    br.inputs['Color1'].default_value = hexc(col)
    c2 = hexc(col)
    br.inputs['Color2'].default_value = tuple(min(1, v * 1.12) for v in c2[:3]) + (1,)
    br.inputs['Mortar'].default_value = hexc(grout)
    br.inputs['Bias'].default_value = 0.0
    nt.links.new(tc.outputs['Object'], br.inputs['Vector'])
    nt.links.new(br.outputs['Color'], b.inputs['Base Color'])
    nz = N.new('ShaderNodeTexNoise')
    nz.inputs['Scale'].default_value = scale_noise
    nz.inputs['Detail'].default_value = 6
    nt.links.new(tc.outputs['Object'], nz.inputs['Vector'])
    mr = N.new('ShaderNodeMapRange')
    mr.inputs['From Min'].default_value = 0.35
    mr.inputs['From Max'].default_value = 0.7
    mr.inputs['To Min'].default_value = rough[0]
    mr.inputs['To Max'].default_value = rough[1]
    nt.links.new(nz.outputs['Fac'], mr.inputs['Value'])
    nt.links.new(mr.outputs['Result'], b.inputs['Roughness'])
    bp = N.new('ShaderNodeBump')
    bp.inputs['Strength'].default_value = bump
    bp.inputs['Distance'].default_value = 0.002
    nt.links.new(br.outputs['Fac'], bp.inputs['Height'])
    nt.links.new(bp.outputs['Normal'], b.inputs['Normal'])
    b.inputs['Specular IOR Level'].default_value = 0.6
    return m


def noise_mat(name, col, col2, rough=0.6, scale=4.0, metal=0.0, bump=0.0):
    """Two-tone noisy surface: plaster, concrete, clay, fabric."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    N = nt.nodes
    b = N['Principled BSDF']
    tc = N.new('ShaderNodeTexCoord')
    nz = N.new('ShaderNodeTexNoise')
    nz.inputs['Scale'].default_value = scale
    nz.inputs['Detail'].default_value = 8
    nz.inputs['Roughness'].default_value = 0.6
    nt.links.new(tc.outputs['Object'], nz.inputs['Vector'])
    ramp = N.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = 0.3
    ramp.color_ramp.elements[0].color = hexc(col)
    ramp.color_ramp.elements[1].position = 0.75
    ramp.color_ramp.elements[1].color = hexc(col2)
    nt.links.new(nz.outputs['Fac'], ramp.inputs['Fac'])
    nt.links.new(ramp.outputs['Color'], b.inputs['Base Color'])
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = metal
    if bump:
        bp = N.new('ShaderNodeBump')
        bp.inputs['Strength'].default_value = bump
        nt.links.new(nz.outputs['Fac'], bp.inputs['Height'])
        nt.links.new(bp.outputs['Normal'], b.inputs['Normal'])
    return m


# ------------------------------------------------------------------ meshes (bmesh, real dimensions, no object scale)
def _finish(bm, name, smooth=False, smooth_sides=False):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    if smooth or smooth_sides:
        for p in me.polygons:
            p.use_smooth = smooth or abs(p.normal.z) < 0.5
    return me


def M_box(sx, sy, sz):
    bm = bmesh.new()
    bm.loops.layers.uv.new('UVMap')
    bmesh.ops.create_cube(bm, size=1.0, calc_uvs=True)
    bmesh.ops.scale(bm, vec=(sx, sy, sz), verts=bm.verts)
    return _finish(bm, 'box')


def M_cyl(r, h, seg=32, r2=None, smooth=True):
    bm = bmesh.new()
    bm.loops.layers.uv.new('UVMap')
    bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r if r2 is None else r2, depth=h, calc_uvs=True)
    return _finish(bm, 'cyl', smooth_sides=smooth)


def M_sphere(r, seg=24):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=seg, v_segments=max(6, seg // 2), radius=r)
    return _finish(bm, 'sph', smooth=True)


def M_torus(R, r, seg=96, seg2=12):
    bm = bmesh.new()
    rings = []
    for i in range(seg):
        a = 2 * math.pi * i / seg
        ring = []
        for j in range(seg2):
            b = 2 * math.pi * j / seg2
            d = R + r * math.cos(b)
            ring.append(bm.verts.new((d * math.cos(a), d * math.sin(a), r * math.sin(b))))
        rings.append(ring)
    for i in range(seg):
        A, B = rings[i], rings[(i + 1) % seg]
        for j in range(seg2):
            bm.faces.new((A[j], B[j], B[(j + 1) % seg2], A[(j + 1) % seg2]))
    return _finish(bm, 'tor', smooth=True)


def M_lathe(profile, seg=32, cap=True):
    """Spin a (radius, z) profile around Z: vases, lamps, microphones, stands."""
    bm = bmesh.new()
    rings = []
    for r, z in profile:
        rings.append([bm.verts.new((r * math.cos(2 * math.pi * i / seg), r * math.sin(2 * math.pi * i / seg), z))
                      for i in range(seg)])
    for k in range(len(rings) - 1):
        A, B = rings[k], rings[k + 1]
        for i in range(seg):
            try:
                bm.faces.new((A[i], A[(i + 1) % seg], B[(i + 1) % seg], B[i]))
            except ValueError:
                pass
    if cap:
        for ring in (rings[0], rings[-1]):
            if ring[0].co.xy.length > 1e-5:
                try:
                    bm.faces.new(ring)
                except ValueError:
                    pass
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return _finish(bm, 'lathe', smooth=True)


def M_plane(w, h):
    """Upright plane facing -Y (towards the camera), UVs 0..1."""
    bm = bmesh.new()
    bm.loops.layers.uv.new('UVMap')
    bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=0.5, calc_uvs=True)
    bmesh.ops.scale(bm, vec=(w, h, 1), verts=bm.verts)
    bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=__import__('mathutils').Matrix.Rotation(math.radians(90), 3, 'X'), verts=bm.verts)
    return _finish(bm, 'plane')


def M_wedge(w, d, h):
    """Acoustic foam wedge row / roof: triangular prism along X."""
    bm = bmesh.new()
    v = [bm.verts.new(p) for p in [(-w / 2, -d / 2, 0), (w / 2, -d / 2, 0), (w / 2, d / 2, 0), (-w / 2, d / 2, 0),
                                   (-w / 2, 0, h), (w / 2, 0, h)]]
    for f in [(0, 1, 2, 3), (0, 4, 5, 1), (3, 2, 5, 4), (0, 3, 4), (1, 5, 2)]:
        bm.faces.new([v[i] for i in f])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return _finish(bm, 'wedge')


# ------------------------------------------------------------------ objects
def put(me, loc=(0, 0, 0), m=None, rot=(0, 0, 0), name=None, bevel=0.0, seg=2):
    """Place a mesh. Shared meshes keep their own material per object (object-linked slot)."""
    o = bpy.data.objects.new(name or me.name, me)
    bpy.context.scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = [math.radians(a) for a in rot]
    if m is not None:
        if not me.materials:
            me.materials.append(None)
        o.material_slots[0].link = 'OBJECT'
        o.material_slots[0].material = m
    if bevel:
        bv = o.modifiers.new('bv', 'BEVEL')
        bv.width = bevel
        bv.segments = seg
        bv.limit_method = 'ANGLE'
    return o


def box(loc, size, m, bevel=0.0, rot=(0, 0, 0)):
    return put(M_box(*size), loc, m, rot, bevel=bevel)


def cyl(loc, r, h, m, seg=32, rot=(0, 0, 0), r2=None, bevel=0.0):
    return put(M_cyl(r, h, seg, r2), loc, m, rot, bevel=bevel)


def sph(loc, r, m, seg=24):
    return put(M_sphere(r, seg), loc, m)


def tube(p0, p1, r, m, seg=12):
    """Cylinder from point p0 to p1 (stands, legs, cables, poles)."""
    p0, p1 = Vector(p0), Vector(p1)
    d = p1 - p0
    o = put(M_cyl(r, d.length, seg), (p0 + p1) / 2, m)
    o.rotation_euler = d.to_track_quat('Z', 'Y').to_euler()
    return o


def panel(loc, w, h, m, rot=(0, 0, 0)):
    """Flat picture / screen facing -Y."""
    return put(M_plane(w, h), loc, m, rot)


def text(body, loc, size, m, width=None, height=None, align='CENTER', extrude=0.01, font=FONT, line=0.9,
         rot=(90, 0, 0), track=0.0, bevel=0.0012):
    cu = bpy.data.curves.new('txt', 'FONT')
    cu.body = body
    cu.font = bpy.data.fonts.load(font, check_existing=True)
    cu.size = size
    cu.extrude = extrude
    cu.bevel_depth = bevel
    cu.align_x = align
    cu.align_y = 'CENTER'
    cu.space_line = line
    cu.space_character = 1.0 + track
    o = bpy.data.objects.new('txt', cu)
    bpy.context.scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = [math.radians(a) for a in rot]
    cu.materials.append(m)
    bpy.context.view_layer.update()
    k = 1.0
    if width and o.dimensions.x > width:
        k = min(k, width / o.dimensions.x)
    if height and o.dimensions.y > height:
        k = min(k, height / o.dimensions.y)
    if k < 1:
        cu.size *= k
        cu.extrude *= k
    return o


def aim(o, target):
    o.rotation_euler = (Vector(target) - Vector(o.location)).to_track_quat('-Z', 'Y').to_euler()


def light(kind, loc, col='#ffffff', power=100.0, target=None, size=0.5, size_y=None, spot=40, blend=0.5, rot=None):
    l = bpy.data.lights.new('l', kind)
    l.energy = power
    l.color = hexc(col)[:3]
    if kind == 'AREA':
        l.shape = 'RECTANGLE'
        l.size = size
        l.size_y = size_y if size_y else size
    elif kind == 'SPOT':
        l.spot_size = math.radians(spot)
        l.spot_blend = blend
        l.shadow_soft_size = size
    elif kind == 'POINT':
        l.shadow_soft_size = size
    o = bpy.data.objects.new('L', l)
    bpy.context.scene.collection.objects.link(o)
    o.location = loc
    if target is not None:
        aim(o, target)
    elif rot is not None:
        o.rotation_euler = [math.radians(a) for a in rot]
    return o


# ------------------------------------------------------------------ textures drawn with PIL (screens, art, posters)
def ptex(name, w, h, draw):
    from PIL import Image, ImageDraw
    path = os.path.join(TEX, name + '.png')
    im = Image.new('RGB', (w, h), (0, 0, 0))
    draw(im, ImageDraw.Draw(im))
    im.save(path)
    return path


def rgb(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


# ------------------------------------------------------------------ the shared set: floor, walls, platform, camera
def stage(accent, floor_col='#1a1d23', grout='#0c0e12', wall=None, wall_col='#1b1e24', ring_power=34.0,
          floor_rough=(0.10, 0.36), tile=0.6, side=True, planks=False):
    fl = tiles_mat('floor', floor_col, grout, size=tile, rough=floor_rough, brick=planks, ratio=0.16)
    put(M_box(9, 13, 0.1), (0, 0.4, FLOOR - 0.05), fl)
    wm = wall or mat('wall', wall_col, 0.8)
    put(M_box(9, 0.2, 7), (0, WALL_Y + 0.1, 3.4), wm)
    if side:
        for sx in (-1, 1):
            put(M_box(0.2, 13, 7), (sx * 2.6, 0.4, 3.4), wm)
    put(M_box(9, 13, 0.2), (0, 0.4, 3.9), mat('ceil', '#0d0f13', 0.9))
    platform(accent, ring_power)


def platform(accent, power):
    dark = mat('plat_dark', '#12161e', 0.32, 0.65)
    top = mat('plat_top', '#181d27', 0.5, 0.3)
    put(M_cyl(PLAT_R + 0.07, 0.024, 128), (0, 0, FLOOR + 0.012), dark, bevel=0.004)
    put(M_cyl(PLAT_R, 0.058, 128), (0, 0, -0.031), dark, bevel=0.005)
    put(M_cyl(PLAT_R - 0.04, 0.004, 128), (0, 0, -0.001), top)
    put(M_torus(PLAT_R - 0.021, 0.005, 192, 12), (0, 0, -0.0005), glow('ring', accent, power))
    put(M_torus(PLAT_R + 0.0015, 0.0026, 192, 8), (0, 0, -0.03), glow('band', accent, power * 0.45))
    put(M_torus(PLAT_R + 0.072, 0.002, 192, 8), (0, 0, FLOOR + 0.024), glow('band2', accent, power * 0.3))


def camera(w, h, dof=True):
    sc = bpy.context.scene
    c = bpy.data.cameras.new('cam')
    c.sensor_fit = 'VERTICAL'
    c.sensor_height = 24.0
    c.lens = 12.0 / math.tan(math.radians(FOV / 2))
    c.clip_start = 0.05
    c.clip_end = 80
    c.dof.use_dof = dof
    c.dof.focus_distance = FOCUS
    c.dof.aperture_fstop = FSTOP
    o = bpy.data.objects.new('cam', c)
    sc.collection.objects.link(o)
    o.location = (0, -CAM_D, CAM_H)
    o.rotation_euler = (math.radians(90 - CAM_PITCH), 0, 0)
    sc.camera = o
    sc.render.resolution_x = w
    sc.render.resolution_y = h
    sc.render.resolution_percentage = 100


def render_setup(samples, exposure=0.0, look='AgX - Punchy', bloom=(0.9, 0.55, 0.62), world='#06080c', world_power=0.6):
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    cy = sc.cycles
    cy.device = 'CPU'
    cy.samples = samples
    cy.use_adaptive_sampling = True
    cy.adaptive_threshold = 0.012
    cy.use_denoising = True
    cy.denoiser = 'OPENIMAGEDENOISE'
    cy.denoising_prefilter = 'ACCURATE'
    cy.max_bounces = 8
    cy.diffuse_bounces = 3
    cy.glossy_bounces = 3
    cy.transmission_bounces = 6
    cy.transparent_max_bounces = 8
    cy.volume_bounces = 0
    cy.caustics_reflective = False
    cy.caustics_refractive = False
    cy.blur_glossy = 0.6
    cy.sample_clamp_indirect = 6.0
    cy.use_light_tree = True
    sc.render.threads_mode = 'AUTO'
    sc.view_settings.view_transform = 'AgX'
    try:
        sc.view_settings.look = look
    except TypeError:
        pass
    sc.view_settings.exposure = exposure
    w = bpy.data.worlds.new('w')
    w.use_nodes = True
    bg = w.node_tree.nodes['Background']
    bg.inputs['Color'].default_value = hexc(world)
    bg.inputs['Strength'].default_value = world_power
    sc.world = w
    nt = bpy.data.node_groups.new('comp', 'CompositorNodeTree')
    rl = nt.nodes.new('CompositorNodeRLayers')
    gl = nt.nodes.new('CompositorNodeGlare')
    gl.inputs['Type'].default_value = 'Bloom'
    gl.inputs['Quality'].default_value = 'High'
    gl.inputs['Threshold'].default_value = bloom[0]
    gl.inputs['Strength'].default_value = bloom[1]
    gl.inputs['Size'].default_value = bloom[2]
    out = nt.nodes.new('NodeGroupOutput')
    nt.interface.new_socket('Image', in_out='OUTPUT', socket_type='NodeSocketColor')
    nt.links.new(rl.outputs['Image'], gl.inputs['Image'])
    nt.links.new(gl.outputs['Image'], out.inputs[0])
    sc.compositing_node_group = nt


def chibi(path):
    """Preview only: the default character, to judge scale and composition. Never in the delivered images."""
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    keep = ('Hair_messy', 'Top_hoodie', 'Bottom_cargo', 'Shoes_', 'Skin_', 'Face_')
    for o in set(bpy.data.objects) - before:
        if o.type == 'MESH':
            o.hide_render = not o.name.startswith(keep) or o.name.startswith('Face_blush')


# ------------------------------------------------------------------ rooms
ROOMS = {}


def room(key, sign, accent, **kw):
    def deco(fn):
        ROOMS[key] = dict(sign=sign, accent=accent, build=fn, **kw)
        return fn
    return deco


def wall_sign(body, x, z, width, m, height=0.75, size=0.16, align='CENTER', y=None, extrude=0.012):
    return text(body, (x, (WALL_Y if y is None else y) - 0.02, z), size, m, width=width, height=height,
                align=align, extrude=extrude)


def neon_frame(x, y, z, w, h, m, t=0.012):
    """Rectangular neon outline facing the camera."""
    box((x, y, z + h / 2), (w + t, t, t), m)
    box((x, y, z - h / 2), (w + t, t, t), m)
    box((x - w / 2, y, z), (t, t, h), m)
    box((x + w / 2, y, z), (t, t, h), m)


def sign_block(body, accent, side=-1, frame=True, col='#f2fbff', glow_power=1.2, z=None, width=0.56, height=0.6,
               size=0.3, backing='#101318', y=None, hang=False, underline=None):
    """Department name beside the character's head (left by default), inside the zone the UI leaves free on a
    phone. y brings the plate forward of the wall (in front of shelves); hang adds two cables to the ceiling."""
    Y = WALL_Y if y is None else y
    x0, z0 = at(0.165 if side < 0 else 0.835, 0.305, Y)
    k = (Y + CAM_D) / (WALL_Y + CAM_D)            # keep the same size on screen at any depth
    width, height, size = width * k, height * k, size * k
    if z is not None:
        z0 = z
    m = mat('signw', col, 0.4, emit=col, power=glow_power)
    t = text(body, (x0, Y - 0.065, z0), size, m, width=width, height=height, extrude=0.008)
    bpy.context.view_layer.update()
    tw, th = t.dimensions.x, t.dimensions.y
    pw, ph = tw + 0.12 * k, th + 0.12 * k
    if backing:
        box((x0, Y - 0.03, z0), (pw, 0.03, ph), mat('signbk', backing, 0.6), bevel=0.01)
    if frame:
        neon_frame(x0, Y - 0.05, z0, pw, ph, glow('sframe', accent, 14), 0.008)
    if underline:
        box((x0, Y - 0.05, z0 - ph / 2 + 0.025 * k), (tw, 0.01, 0.012 * k), glow('sline', underline, 12))
    if hang:
        cab = mat('cable', '#16171a', 0.4, 0.8)
        for dx in (-pw * 0.38, pw * 0.38):
            tube((x0 + dx, Y - 0.03, z0 + ph / 2), (x0 + dx, Y - 0.03, 3.9), 0.003, cab)
    return t


def plaque(body, accent, plate='#24211e', y=None, hang=False, side=-1):
    """Light walls: white letters on a dark plate with an accent line, readable at phone size."""
    return sign_block(body, accent, side, frame=False, col='#ffffff', glow_power=0.5, backing=plate, y=y,
                      hang=hang, underline=accent)


# ------------------------------------------------------------------ shared props (chibi scale: about 0.6 of a person's world)
def art_tex(name, seed, w=512, h=640, style='abstract'):
    """Generated artwork: abstract paintings, landscape photos, posters, game screens. No copied imagery."""
    from PIL import ImageFilter
    rnd = random.Random(seed)
    pals = [[(236, 92, 64), (250, 196, 72), (44, 112, 196), (244, 236, 220), (32, 40, 64)],
            [(52, 168, 160), (240, 120, 90), (250, 220, 150), (40, 50, 80), (230, 230, 240)],
            [(200, 60, 120), (90, 70, 200), (250, 170, 60), (30, 30, 40), (240, 240, 235)],
            [(90, 150, 80), (230, 200, 90), (60, 90, 140), (220, 120, 70), (245, 240, 225)]]
    pal = pals[seed % len(pals)]

    def draw(im, d):
        W, H = im.size
        if style == 'photo':
            top, bot = rnd.choice([((90, 150, 230), (250, 200, 150)), ((30, 40, 90), (240, 120, 90)), ((150, 200, 240), (240, 240, 250))])
            for y in range(H):
                t = y / H
                d.line([0, y, W, y], fill=tuple(int(top[i] * (1 - t) + bot[i] * t) for i in range(3)))
            for layer in range(3):
                c = tuple(int(v * (0.25 + 0.2 * layer)) for v in (60, 80, 110))
                pts = [(0, H)]
                base = H * (0.55 + 0.12 * layer)
                for x in range(0, W + 40, 40):
                    pts.append((x, base - rnd.uniform(0, H * 0.22)))
                pts.append((W, H))
                d.polygon(pts, fill=c)
            return
        if style == 'game':
            d.rectangle([0, 0, W, H], fill=rnd.choice([(20, 30, 70), (40, 20, 60), (10, 50, 60)]))
            for k in range(14):
                c = rnd.choice([(80, 200, 255), (255, 90, 160), (255, 210, 80), (120, 255, 160)])
                x, y = rnd.uniform(0, W), rnd.uniform(H * 0.3, H)
                r = rnd.uniform(10, 60)
                d.rectangle([x - r, y - r * 0.6, x + r, y + r * 0.6], fill=tuple(v // 2 for v in c))
            d.polygon([(0, H), (W * 0.3, H * 0.55), (W * 0.6, H * 0.7), (W, H * 0.5), (W, H)], fill=(30, 60, 50))
            d.ellipse([W * 0.42, H * 0.45, W * 0.58, H * 0.75], fill=(250, 220, 90))
            d.rectangle([20, 20, 180, 34], fill=(255, 80, 90))
            d.rectangle([20, 42, 140, 54], fill=(80, 200, 255))
            return
        bg = pal[3] if style != 'poster' else rnd.choice(pal)
        d.rectangle([0, 0, W, H], fill=bg)
        if style == 'poster':
            fg = [c for c in pal if c != bg]
            for k in range(rnd.randint(2, 4)):
                c = rnd.choice(fg)
                sh = rnd.random()
                x, y, r = rnd.uniform(0, W), rnd.uniform(0, H), rnd.uniform(W * 0.15, W * 0.5)
                if sh < 0.4:
                    d.ellipse([x - r, y - r, x + r, y + r], fill=c)
                elif sh < 0.7:
                    d.rectangle([x - r, y - r * 0.3, x + r, y + r * 0.3], fill=c)
                else:
                    d.polygon([(x, y - r), (x + r, y + r), (x - r, y + r)], fill=c)
            for k in range(3):
                d.rectangle([W * 0.1, H * (0.78 + k * 0.05), W * rnd.uniform(0.4, 0.9), H * (0.8 + k * 0.05)], fill=rnd.choice(fg))
            return
        for k in range(rnd.randint(6, 12)):
            c = rnd.choice(pal)
            x, y = rnd.uniform(0, W), rnd.uniform(0, H)
            r = rnd.uniform(W * 0.08, W * 0.4)
            if rnd.random() < 0.5:
                d.ellipse([x - r, y - r, x + r, y + r * rnd.uniform(0.5, 1.2)], fill=c)
            else:
                d.polygon([(x + rnd.uniform(-r, r), y + rnd.uniform(-r, r)) for _ in range(rnd.randint(3, 5))], fill=c)
        for k in range(18):
            c = rnd.choice(pal)
            x0, y0 = rnd.uniform(0, W), rnd.uniform(0, H)
            d.line([x0, y0, x0 + rnd.uniform(-W / 2, W / 2), y0 + rnd.uniform(-H / 3, H / 3)], fill=c, width=rnd.randint(4, 14))
    path = ptex(name, w, h, draw)
    if style == 'abstract':
        from PIL import Image
        Image.open(path).filter(ImageFilter.GaussianBlur(1.2)).save(path)
    return path


def framed(x, y, z, w, h, tex, frame='#1a1a1a', depth=0.025, power=0.0, rot=(0, 0, 0)):
    """Picture or screen in a frame, facing -Y."""
    put(M_box(w + 0.03, depth, h + 0.03), (x, y + depth / 2, z), mat('frame' + frame, frame, 0.5), rot)
    m = img_mat('img_' + os.path.basename(tex), tex, power=power, rough=0.6 if not power else 0.3)
    return put(M_plane(w, h), (x, y - 0.002, z), m, rot)


def easel(x, y, tex, rotz=0.0, h=0.72, w=0.34, ph=0.42):
    wd = mat('easel', '#8a5a34', 0.6)
    o = []
    for dx in (-0.12, 0.12):
        o.append(tube((x + dx, y, FLOOR), (x + dx * 0.4, y + 0.02, h), 0.008, wd))
    o.append(tube((x, y + 0.18, FLOOR), (x, y + 0.02, h * 0.85), 0.007, wd))
    o.append(box((x, y - 0.01, h * 0.42), (w + 0.06, 0.025, 0.014), wd))
    o.append(put(M_box(w, 0.02, ph), (x, y - 0.025, h * 0.42 + ph / 2 + 0.007), mat('canvas', '#f2eee6', 0.8)))
    o.append(put(M_plane(w - 0.012, ph - 0.012), (x, y - 0.037, h * 0.42 + ph / 2 + 0.007), img_mat('img_' + os.path.basename(tex), tex, rough=0.7)))
    for ob in o:
        ob.rotation_euler.z += math.radians(rotz)
    if rotz:
        piv = Vector((x, y, 0))
        R = __import__('mathutils').Matrix.Rotation(math.radians(rotz), 3, 'Z')
        for ob in o:
            ob.location = piv + R @ (ob.location - piv)


def plant(x, y, s=1.0, pot='#e8e2d8', leaf='#3f8f4a'):
    put(M_lathe([(0.0, 0.0), (0.06 * s, 0.0), (0.075 * s, 0.13 * s), (0.08 * s, 0.15 * s), (0.0, 0.15 * s)], 24),
        (x, y, FLOOR), mat('pot' + pot, pot, 0.45))
    lm = mat('leaf' + leaf, leaf, 0.5, sheen=0.3)
    rnd = random.Random(int(abs(x * 100 + y * 37)))
    sph_me = M_sphere(1.0, 12)
    for k in range(9):
        a = rnd.uniform(0, 2 * math.pi)
        r = rnd.uniform(0.0, 0.07) * s
        o = put(sph_me, (x + r * math.cos(a), y + r * math.sin(a), FLOOR + s * rnd.uniform(0.2, 0.42)), lm)
        o.scale = (0.07 * s, 0.03 * s, 0.11 * s)
        o.rotation_euler = (rnd.uniform(-0.6, 0.6), rnd.uniform(-0.6, 0.6), a)


def shelf_unit(x, y, w, h, levels, m, depth=0.16):
    for i in range(levels + 1):
        box((x, y, i * h / levels + 0.01), (w, depth, 0.016), m)
    for dx in (-w / 2, w / 2):
        box((x + dx, y, h / 2), (0.016, depth, h), m)


def stand_light(x, y, z, target, col, power, kind='soft', size=(0.22, 0.3)):
    """Photo/film light on a stand: softbox (glowing panel) or fresnel (lamp head + spot)."""
    blk = mat('stand', '#1b1d21', 0.35, 0.7)
    for a in (90, 210, 330):
        tube((x, y, FLOOR + 0.12), (x + 0.12 * math.cos(math.radians(a)), y + 0.12 * math.sin(math.radians(a)), FLOOR), 0.006, blk)
    tube((x, y, FLOOR + 0.12), (x, y, z), 0.009, blk)
    d = (Vector(target) - Vector((x, y, z))).normalized()
    if kind == 'soft':
        head = put(M_box(size[0], 0.06, size[1]), (x, y, z), blk)
        head.rotation_euler = d.to_track_quat('-Y', 'Z').to_euler()
        face = put(M_plane(size[0] - 0.02, size[1] - 0.02), Vector((x, y, z)) + d * 0.031, glow('soft' + col, col, 6))
        face.rotation_euler = d.to_track_quat('-Y', 'Z').to_euler()
        light('AREA', tuple(Vector((x, y, z)) + d * 0.05), col, power, target=target, size=size[0], size_y=size[1])
    else:
        head = put(M_cyl(0.06, 0.13, 24), (x, y, z), blk)
        head.rotation_euler = d.to_track_quat('Z', 'Y').to_euler()
        lens = put(M_cyl(0.05, 0.005, 24), Vector((x, y, z)) + d * 0.067, glow('fres' + col, col, 25))
        lens.rotation_euler = d.to_track_quat('Z', 'Y').to_euler()
        light('SPOT', tuple(Vector((x, y, z)) + d * 0.08), col, power, target=target, spot=45, size=0.03)


def tripod_cam(x, y, z, rotz=0):
    blk = mat('stand', '#1b1d21', 0.35, 0.7)
    for a in (90, 210, 330):
        tube((x, y, z - 0.03), (x + 0.14 * math.cos(math.radians(a + rotz)), y + 0.14 * math.sin(math.radians(a + rotz)), FLOOR), 0.006, blk)
    body = mat('cambody', '#151619', 0.35, 0.4)
    box((x, y, z + 0.035), (0.1, 0.06, 0.07), body, bevel=0.006, rot=(0, 0, rotz))
    lens = put(M_cyl(0.026, 0.07, 24), (x, y - 0.06, z + 0.035), mat('lens', '#0c0d0f', 0.2, 0.6), rot=(90, 0, rotz))
    put(M_cyl(0.02, 0.004, 24), (x, y - 0.096, z + 0.035), mat('glass', '#203040', 0.05, 0.8), rot=(90, 0, rotz))


def desk_monitor(x, y, z, w, h, tex, power=1.6, rotz=0):
    blk = mat('bezel', '#0a0c0f', 0.3, 0.5)
    box((x, y, z + h / 2 + 0.03), (w + 0.02, 0.02, h + 0.02), blk, rot=(0, 0, rotz))
    tube((x, y + 0.02, z), (x, y + 0.02, z + 0.05), 0.008, blk)
    put(M_plane(w, h), (x, y - 0.011, z + h / 2 + 0.03), img_mat('img_' + os.path.basename(tex) + str(power), tex, power=power, rough=0.25), (0, 0, rotz))


def chair_gaming(x, y, rotz, col):
    c = mat('gch' + col, col, 0.5)
    k = mat('gchk', '#16181c', 0.5)
    box((x, y, 0.2), (0.2, 0.2, 0.05), k, bevel=0.02, rot=(0, 0, rotz))
    back = box((x, y + 0.1, 0.38), (0.2, 0.05, 0.36), k, bevel=0.03, rot=(-8, 0, rotz))
    box((x, y + 0.072, 0.38), (0.07, 0.01, 0.3), c, rot=(-8, 0, rotz))
    tube((x, y, FLOOR), (x, y, 0.18), 0.012, k)


def bulbs_row(x0, x1, z, y, m, n=10, r=0.012):
    for i in range(n):
        sph((x0 + (x1 - x0) * i / (n - 1), y, z), r, m, 12)


# ---- Ses Sanatları Tasarımı: control room, mixing console, monitors, acoustic panels
@room('ses', 'SES SANATLARI\nTASARIMI', '#17e0d0')
def room_ses(A):
    stage(A, floor_col='#172027', grout='#0a0d10', wall_col='#10151a', floor_rough=(0.06, 0.28))
    fab = noise_mat('acoustic', '#18202a', '#202a36', rough=0.95, scale=60, bump=0.25)
    foam = mat('foam', '#141920', 0.95)
    # back wall: grid of fabric panels, a few framed in teal
    for x in (-1.5, -0.9, -0.3, 0.3, 0.9, 1.5):
        for z in (0.35, 0.95, 1.55, 2.15, 2.75):
            box((x, WALL_Y - 0.035, z), (0.56, 0.05, 0.56), fab, bevel=0.012)
    for (x, z) in ((0.9, 2.15), (-0.9, 2.15), (1.5, 0.95)):
        neon_frame(x, WALL_Y - 0.07, z, 0.58, 0.58, glow('pframe', A, 10), 0.007)
    box((0, WALL_Y - 0.08, 2.47), (3.6, 0.012, 0.012), glow('hline', A, 9))
    # wedge foam column on the right
    wedge = M_wedge(0.26, 0.06, 0.05)
    for r in range(14):
        for c in range(2):
            put(wedge, (0.72 + c * 0.27, WALL_Y - 0.1, 0.1 + r * 0.065), foam)
    sign_block('SES\nSANATLARI\nTASARIMI', A, -1)
    # waveform logo above the sign
    x0, z0 = at(0.165, 0.185, WALL_Y)
    for i, hgt in enumerate((0.03, 0.07, 0.11, 0.05, 0.09, 0.04, 0.02)):
        box((x0 - 0.09 + i * 0.03, WALL_Y - 0.06, z0), (0.012, 0.01, hgt), glow('logo', A, 16))
    # DAW screen on the wall, upper right
    def daw(im, d):
        W, H = im.size
        d.rectangle([0, 0, W, H], fill=(10, 14, 20))
        cols = [rgb(A), (90, 140, 255), (190, 110, 255), (255, 170, 60), (90, 220, 140), (255, 90, 120)]
        rnd = random.Random(4)
        for t in range(6):
            y0 = 40 + t * 66
            d.rectangle([0, y0, 120, y0 + 60], fill=(22, 28, 38))
            d.rectangle([4, y0 + 4, 14, y0 + 56], fill=cols[t])
            x = 130
            while x < W - 10:
                ln = rnd.randint(80, 260)
                c = cols[t]
                d.rectangle([x, y0 + 4, min(W - 10, x + ln), y0 + 56], fill=tuple(v // 4 for v in c))
                for k in range(x, min(W - 10, x + ln), 3):
                    a = int(22 * abs(math.sin(k * 0.05 + t)) * rnd.uniform(0.4, 1))
                    d.line([k, y0 + 30 - a, k, y0 + 30 + a], fill=c)
                x += ln + rnd.randint(6, 30)
        d.rectangle([0, 0, W, 30], fill=(26, 32, 44))
        d.line([520, 30, 520, H], fill=(255, 255, 255), width=2)
    scr = img_mat('daw', ptex('daw', 1024, 448, daw), power=2.4, rough=0.25)
    bez = mat('bezel', '#0a0c0f', 0.3, 0.5)
    box((0.62, WALL_Y - 0.12, 1.42), (0.98, 0.04, 0.46), bez, bevel=0.008)
    panel((0.62, WALL_Y - 0.145, 1.42), 0.94, 0.41, scr)
    # mixing console behind the character (chibi scale: desk height 0.42)
    desk = mat('desk', '#1c2128', 0.42, 0.3)
    deck = mat('deck', '#262c35', 0.45, 0.45)
    box((0, 1.15, 0.2), (2.1, 0.5, 0.4), desk, bevel=0.015)
    box((0, 1.08, 0.43), (2.04, 0.44, 0.04), deck, bevel=0.008, rot=(-10, 0, 0))
    edge = glow('cedge', A, 10)
    box((0, 0.895, 0.395), (2.06, 0.008, 0.008), edge)
    fader = M_box(0.008, 0.02, 0.012)
    knob = M_cyl(0.0055, 0.011, 12)
    capm = mat('cap', '#d6dbe2', 0.35)
    kn = mat('knob', '#0f1114', 0.4)
    ledg = glow('led', A, 10)
    ledr = glow('ledr', '#ff5a3c', 10)
    ledy = glow('ledy', '#ffc640', 10)
    rnd = random.Random(7)
    for k in range(52):
        x = -0.95 + k * 0.037
        put(fader, (x, 0.95 + rnd.uniform(0, 0.05), 0.455), capm, rot=(-10, 0, 0))
        for j in range(4):
            put(knob, (x, 1.07 + j * 0.035, 0.47 - j * 0.006), kn, rot=(-10, 0, 0))
        put(M_box(0.005, 0.003, 0.008), (x + 0.012, 1.22, 0.455), rnd.choice((ledg, ledg, ledg, ledy, ledr)), rot=(-10, 0, 0))
    # console front: outboard rows facing the camera (the desk top is edge-on from this low camera)
    face = mat('cface', '#171b21', 0.4, 0.5)
    amber = glow('amber', '#ffb347', 7)
    vu = M_box(0.07, 0.004, 0.035)
    for row, z in enumerate((0.33, 0.22, 0.11)):
        box((0, 0.892, z), (2.0, 0.012, 0.085), face, bevel=0.004)
        for k in range(26):
            x = -0.94 + k * 0.075
            if row == 0:
                put(vu, (x, 0.884, z), amber if k % 3 else ledg)
            else:
                put(M_cyl(0.011, 0.012, 16), (x, 0.882, z), kn, rot=(90, 0, 0))
                put(M_box(0.003, 0.003, 0.009), (x, 0.875, z + 0.006), capm)
                if k % 4 == row:
                    put(M_box(0.006, 0.003, 0.006), (x + 0.025, 0.884, z + 0.025), ledg)
    box((0, 0.9, 0.012), (2.1, 0.02, 0.01), glow('kick', A, 6))
    # warm wooden diffuser behind the left monitor
    wood = noise_mat('wood', '#6b3f22', '#8a5530', rough=0.55, scale=30)
    rnd3 = random.Random(3)
    for i in range(9):
        for j in range(5):
            d = rnd3.choice((0.02, 0.05, 0.08, 0.11))
            box((-1.42 + i * 0.07, WALL_Y - 0.04 - d / 2, 0.32 + j * 0.13), (0.064, d, 0.124), wood, bevel=0.003)
    # meter bridge with screens and near-field monitors
    box((0, 1.36, 0.55), (1.9, 0.1, 0.2), deck, bevel=0.01)
    def meters(im, d):
        W, H = im.size
        d.rectangle([0, 0, W, H], fill=(8, 12, 16))
        rnd2 = random.Random(9)
        n = 40
        for i in range(n):
            x = 8 + i * (W - 16) / n
            hgt = rnd2.uniform(0.25, 0.9) * (H - 16)
            for y in range(int(H - 8), int(H - 8 - hgt), -8):
                c = rgb(A) if y > H * 0.35 else (255, 200, 60) if y > H * 0.15 else (255, 70, 60)
                d.rectangle([x, y - 5, x + (W - 16) / n - 4, y], fill=c)
    panel((0, 1.305, 0.55), 1.82, 0.16, img_mat('meters', ptex('meters', 1024, 128, meters), power=2.6, rough=0.3))
    spk = mat('spk', '#14171c', 0.35, 0.2)
    cone = mat('cone', '#0b0c0e', 0.55)
    def monitor(x, y, z, w, h, ring):
        box((x, y, z + h / 2), (w, w * 1.05, h), spk, bevel=0.02)
        r = w * 0.36
        put(M_cyl(r, 0.012, 40), (x, y - w * 0.525, z + h * 0.36), cone, rot=(90, 0, 0))
        put(M_torus(r + 0.006, 0.0045, 64, 8), (x, y - w * 0.53, z + h * 0.36), glow('wring', A, ring), rot=(90, 0, 0))
        put(M_cyl(w * 0.12, 0.012, 24), (x, y - w * 0.525, z + h * 0.78), cone, rot=(90, 0, 0))
    for sx in (-1, 1):
        monitor(sx * 0.5, 1.33, 0.65, 0.16, 0.24, 12)
        tube((sx * 0.8, 2.15, FLOOR), (sx * 0.8, 2.15, 0.52), 0.018, mat('pole', '#2a2e35', 0.3, 0.8))
        box((sx * 0.8, 2.15, 0.53), (0.14, 0.14, 0.02), mat('pole', '#2a2e35', 0.3, 0.8))
        monitor(sx * 0.8, 2.15, 0.54, 0.24, 0.36, 16)
    # rack with blinking gear, left
    rack = mat('rack', '#111418', 0.4, 0.5)
    box((-0.95, 1.7, 0.3), (0.3, 0.3, 0.72), rack, bevel=0.01)
    for i in range(7):
        box((-0.95, 1.545, 0.06 + i * 0.095), (0.27, 0.01, 0.07), mat('unit', '#1d2229', 0.35, 0.6), bevel=0.003)
        for j in range(5):
            put(M_box(0.008, 0.004, 0.008), (-1.06 + j * 0.025, 1.538, 0.07 + i * 0.095),
                rnd.choice((ledg, ledg, ledy, ledr)))
    # condenser microphone on a boom, right foreground (slightly out of focus)
    blk = mat('mic_stand', '#15171b', 0.3, 0.7)
    tube((0.42, -0.62, FLOOR), (0.42, -0.62, 0.66), 0.011, blk)
    tube((0.42, -0.62, 0.66), (0.24, -0.58, 0.8), 0.009, blk)
    put(M_lathe([(0.0, 0.0), (0.03, 0.005), (0.033, 0.06), (0.034, 0.12), (0.03, 0.165), (0.0, 0.175)], 40),
        (0.24, -0.58, 0.72), mat('mic', '#d3d7de', 0.2, 0.95))
    put(M_torus(0.048, 0.0035, 48, 8), (0.24, -0.58, 0.8), blk)
    put(M_torus(0.0345, 0.003, 48, 8), (0.24, -0.58, 0.79), glow('micring', A, 12))
    # light
    light('AREA', (0, 1.0, 2.6), '#cdeeff', 220, target=(0, 1.2, 0), size=2.4, size_y=1.6)
    light('AREA', (0, -2.0, 1.6), '#e8f4ff', 50, target=(0, 1.0, 0.5), size=1.6)
    light('SPOT', (-0.75, 2.2, 2.4), A, 120, target=(-0.75, WALL_Y, 1.2), spot=70, size=0.1)
    light('SPOT', (0.75, 2.2, 2.4), A, 90, target=(0.75, WALL_Y, 1.0), spot=70, size=0.1)
    light('SPOT', (0, -0.5, 2.6), '#d8fbff', 60, target=(0, 1.15, 0.45), spot=50, size=0.2)


def curtain(x0, x1, y, z0, z1, m, folds=8, amp=0.03):
    bm = bmesh.new()
    n = folds * 8
    rows = []
    for zz in (z0, z1):
        rows.append([bm.verts.new((x0 + (x1 - x0) * i / n, y + amp * math.sin(i / n * folds * 2 * math.pi), zz)) for i in range(n + 1)])
    for i in range(n):
        bm.faces.new((rows[0][i], rows[0][i + 1], rows[1][i + 1], rows[1][i]))
    return put(_finish(bm, 'curtain', smooth=True), (0, 0, 0), m)


def light_wall_sign(body, side=-1, col='#24201c', **kw):
    """Dark painted letters straight on a light wall."""
    return sign_block(body, '#000000', side, frame=False, backing=None, col=col, glow_power=0.0, **kw)


def bust(x, y, z):
    pl = mat('bust', '#ede9e2', 0.55, sheen=0.15)
    box((x, y, (FLOOR + z) / 2), (0.17, 0.17, z - FLOOR), pl, bevel=0.008)
    box((x, y, z + 0.012), (0.2, 0.2, 0.024), pl, bevel=0.006)
    o = sph((x, y, z + 0.07), 1.0, pl)
    o.scale = (0.11, 0.06, 0.05)
    put(M_cyl(0.026, 0.06, 20), (x, y, z + 0.13), pl)
    o = sph((x, y - 0.005, z + 0.2), 1.0, pl, 32)
    o.scale = (0.052, 0.06, 0.068)
    o = sph((x, y + 0.02, z + 0.24), 1.0, pl)
    o.scale = (0.05, 0.05, 0.04)
    put(M_cyl(0.008, 0.03, 8, r2=0.002), (x, y - 0.062, z + 0.2), pl, rot=(90, 0, 0))


# ---- Plastik Sanatlar: painting studio, easels, a plaster bust
@room('plastik', 'PLASTİK\nSANATLAR', '#ff8a3d')
def room_plastik(A):
    wall = noise_mat('plaster', '#b7a48f', '#cbb9a4', rough=0.85, scale=6, bump=0.15)
    stage(A, floor_col='#58504a', grout='#2e2a27', wall=wall, floor_rough=(0.16, 0.42), tile=0.5)
    plaque('PLASTİK\nSANATLAR', A, '#3a2f28')
    framed(0.22, WALL_Y - 0.03, 1.6, 0.62, 0.46, art_tex('pa1', 1, 640, 480), frame='#2a2420')
    framed(0.98, WALL_Y - 0.03, 1.02, 0.36, 0.48, art_tex('pa2', 2), frame='#f0ebe4')
    framed(-1.02, WALL_Y - 0.03, 0.7, 0.3, 0.38, art_tex('pa3', 3), frame='#2a2420')
    easel(-0.5, 0.45, art_tex('pe1', 4), rotz=24)
    framed(-1.02, WALL_Y - 0.03, 1.25, 0.26, 0.3, art_tex('pa4', 13), frame='#f0ebe4')
    framed(1.05, WALL_Y - 0.03, 1.7, 0.4, 0.3, art_tex('pa5', 14, 500, 380), frame='#2a2420')
    framed(-0.55, WALL_Y - 0.03, 0.45, 0.34, 0.26, art_tex('pa6', 15, 500, 380), frame='#2a2420')
    box((0.78, WALL_Y - 0.2, 0.25), (0.5, 0.03, 0.62), mat('canvasb', '#f2eee6', 0.8), rot=(12, 0, 0))
    put(M_plane(0.48, 0.6), (0.78, WALL_Y - 0.25, 0.25), img_mat('img_big', art_tex('pa7', 16, 480, 600), rough=0.7), (12, 0, 0))
    easel(0.62, 1.55, art_tex('pe2', 5), rotz=-16)
    easel(-0.98, 2.2, art_tex('pe3', 6), rotz=8)
    hx, hz = at(0.87, 0.38, 0.55)
    bust(hx, 0.55, hz - 0.2)
    table = mat('ptable', '#6d4b33', 0.6)
    box((-0.42, -0.25, 0.2), (0.3, 0.2, 0.02), table)
    for dx in (-0.13, 0.13):
        tube((-0.42 + dx, -0.25, FLOOR), (-0.42 + dx, -0.25, 0.19), 0.01, table)
    rnd = random.Random(11)
    for k in range(6):
        c = rnd.choice(('#e64b3c', '#f7c548', '#2f6fd6', '#3cb371', '#f2f2f2', '#9b59b6'))
        put(M_cyl(0.022, 0.05, 16), (-0.52 + k * 0.04, -0.27 + rnd.uniform(-0.04, 0.04), 0.235), mat('jar' + c, c, 0.3, coat=0.5))
    for k in range(5):
        tube((-0.3, -0.22, 0.21), (-0.3 + rnd.uniform(-0.04, 0.04), -0.22 + rnd.uniform(-0.03, 0.03), 0.33), 0.004, mat('brush', '#c79a5a', 0.5))
    plant(1.05, 1.0, 1.4, pot='#d8d0c4')
    light('AREA', (0, 0.8, 2.8), '#ffe1c2', 320, target=(0, 0.9, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.6, 1.4), '#dce8ff', 140, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)
    light('SPOT', (0.4, -0.4, 2.2), '#ffd9b0', 90, target=(hx, 0.55, hz), spot=30, size=0.05)
    for x, y in ((-0.6, 0.95), (0.62, 1.55), (0.22, WALL_Y)):
        light('SPOT', (x, y - 1.0, 2.4), '#ffd2a0', 70, target=(x, y, 0.8), spot=35, size=0.05)
    for x in (-0.9, -0.3, 0.3, 0.9):
        put(M_cyl(0.03, 0.08, 16), (x, 1.6, 2.35), mat('track', '#1d1d1f', 0.4, 0.6), rot=(30, 0, 0))
    box((0, 1.65, 2.42), (2.2, 0.03, 0.03), mat('track', '#1d1d1f', 0.4, 0.6))


# ---- Seramik: shelves of pots, a wheel, a glowing kiln
def pot_profile(rnd, h):
    kind = rnd.randint(0, 3)
    if kind == 0:
        return [(0.0, 0), (0.035, 0), (0.06, h * 0.35), (0.05, h * 0.75), (0.025, h * 0.9), (0.03, h), (0.0, h)]
    if kind == 1:
        return [(0.0, 0), (0.03, 0), (0.05, h * 0.5), (0.045, h * 0.85), (0.04, h), (0.0, h)]
    if kind == 2:
        return [(0.0, 0), (0.025, 0), (0.065, h * 0.45), (0.03, h * 0.8), (0.018, h * 0.95), (0.024, h), (0.0, h)]
    return [(0.0, 0), (0.04, 0), (0.055, h * 0.2), (0.06, h * 0.7), (0.058, h), (0.0, h)]


@room('seramik', 'SERAMİK', '#ffb070')
def room_seramik(A):
    wall = noise_mat('plaster2', '#d2c6b8', '#e3d8cb', rough=0.9, scale=5, bump=0.1)
    stage(A, floor_col='#6d6157', grout='#3c3530', wall=wall, floor_rough=(0.18, 0.45), tile=0.45)
    plaque('SERAMİK', A, '#4a3428', y=2.55, hang=True)
    wd = mat('shelfwd', '#7a5536', 0.6)
    rnd = random.Random(5)
    cols = ['#b5643c', '#d9c9a8', '#8fb3a1', '#e8e2d6', '#a34f30', '#5d7d8c', '#c98c5a']
    for sx, x0 in ((-1, -0.78), (1, 0.98)):
        shelf_unit(x0, WALL_Y - 0.12, 0.62, 1.5, 4, wd)
        for lv in range(4):
            x = x0 - 0.26
            while x < x0 + 0.24:
                h = rnd.uniform(0.09, 0.2)
                pr = pot_profile(rnd, h)
                put(M_lathe(pr, 24), (x + 0.03, WALL_Y - 0.12, lv * 0.375 + 0.018), mat('pot' + str(len(_mats)), rnd.choice(cols), rnd.uniform(0.25, 0.6), coat=rnd.choice((0, 0.6))))
                x += 0.1 + rnd.uniform(0, 0.03)
    # kiln: brick dome with fire
    kx, kz = at(0.84, 0.47, 2.0)
    brick = noise_mat('brick', '#a8543a', '#c06a48', rough=0.8, scale=18, bump=0.3)
    box((kx, 2.0, 0.12), (0.62, 0.5, 0.36), brick, bevel=0.01)
    dome = put(M_sphere(0.3, 32), (kx, 2.0, 0.3), brick)
    dome.scale = (1.0, 0.82, 0.85)
    put(M_box(0.22, 0.04, 0.18), (kx, 1.75, 0.2), glow('fire', '#ff7a1a', 30))
    light('POINT', (kx, 1.6, 0.22), '#ff8a2a', 40, size=0.08)
    light('POINT', (kx, 1.7, 0.4), '#ff6a10', 15, size=0.1)
    # wheel with a pot in progress
    wx, wy = -0.5, 0.75
    put(M_cyl(0.16, 0.2, 32), (wx, wy, 0.04), mat('wheelb', '#3a3f45', 0.4, 0.5), bevel=0.01)
    put(M_cyl(0.12, 0.02, 32), (wx, wy, 0.15), mat('wheelh', '#9aa0a6', 0.3, 0.9))
    put(M_lathe(pot_profile(random.Random(2), 0.14), 32), (wx, wy, 0.16), mat('clay', '#b8764e', 0.7))
    box((wx + 0.1, wy + 0.25, 0.16), (0.24, 0.22, 0.02), wd)
    plant(0.55, 0.6, 1.3, pot='#b5643c')
    for k in range(5):
        h = rnd.uniform(0.12, 0.28)
        put(M_lathe(pot_profile(rnd, h), 24), (-0.95 + k * 0.12, 1.5 + rnd.uniform(-0.1, 0.1), FLOOR), mat('fp' + str(k), rnd.choice(cols), 0.5))
    light('AREA', (0, 0.9, 2.8), '#ffe6cc', 300, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.4, 1.3), '#e4ecff', 120, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)
    for x in (-0.78, 0.98):
        light('SPOT', (x, 1.9, 2.4), '#ffe0b8', 90, target=(x, WALL_Y, 0.7), spot=50, size=0.05)
    lampm = mat('pend', '#1f1f22', 0.4, 0.6)
    for x, y in ((-0.35, 1.3), (0.4, 1.8)):
        tube((x, y, 3.9), (x, y, 1.45), 0.003, lampm)
        put(M_lathe([(0.0, 0.0), (0.09, 0.0), (0.03, 0.09), (0.0, 0.1)], 32, cap=False), (x, y, 1.36), lampm)
        sph((x, y, 1.38), 0.025, glow('bulbw', '#ffd9a8', 25))


# ---- Fotoğraf: white studio, softboxes, cameras on tripods
@room('foto', 'FOTOĞRAF', '#e9eef7', look=dict(exposure=-1.05))
def room_foto(A):
    wall = mat('studiow', '#a9adb4', 0.9)
    stage(A, floor_col='#8e9198', grout='#73767c', wall=wall, floor_rough=(0.22, 0.5), tile=0.8, ring_power=24)
    plaque('FOTOĞRAF', '#ffffff', '#1c1e22', y=2.4, hang=True)
    paper = mat('paper', '#d8d8d4', 0.95)
    box((0.35, 2.75, 1.35), (1.5, 0.02, 2.7), paper)
    put(M_cyl(0.06, 1.7, 24), (0.35, 2.76, 2.68), mat('roll', '#e9e9e6', 0.8), rot=(0, 90, 0))
    box((0.35, 2.3, FLOOR + 0.005), (1.5, 0.9, 0.01), paper)
    stand_light(-0.72, 1.05, 0.78, (0, 0, 0.55), '#ffffff', 120, 'soft', (0.26, 0.34))
    stand_light(0.95, 1.9, 0.95, (0.2, 2.5, 0.5), '#ffffff', 90, 'soft', (0.3, 0.3))
    hx, hz = at(0.86, 0.34, 0.6)
    stand_light(hx, 0.6, hz, (0, 0, 0.5), '#fff6ea', 70, 'fresnel')
    tripod_cam(-0.42, 0.45, 0.52, rotz=-20)
    tripod_cam(0.6, 1.35, 0.5, rotz=15)
    o = put(M_cyl(0.16, 0.006, 40), (-1.0, 2.0, 0.55), mat('refl', '#d9b36a', 0.25, 1.0))
    o.rotation_euler = (math.radians(80), 0, math.radians(25))
    tube((-1.0, 2.0, FLOOR), (-1.0, 2.0, 0.4), 0.007, mat('stand', '#1b1d21', 0.35, 0.7))
    framed(-0.95, WALL_Y - 0.03, 0.78, 0.34, 0.24, art_tex('ph1', 7, 512, 360, 'photo'), frame='#111111')
    framed(-0.5, WALL_Y - 0.03, 0.78, 0.34, 0.24, art_tex('ph2', 8, 512, 360, 'photo'), frame='#111111')
    box((0.95, 1.0, 0.1), (0.3, 0.2, 0.3), mat('case', '#202226', 0.4, 0.3), bevel=0.01)
    for k, c in enumerate(('#2bb3a3', '#f08a3c', '#6b7380', '#e85d75')):
        put(M_cyl(0.035, 0.7, 24), (-0.95 + k * 0.0, 2.6 - k * 0.09, 1.6 + k * 0.0), mat('roll' + c, c, 0.8), rot=(0, 90, 0))
        box((-0.95, 2.6 - k * 0.09 - 0.01, 1.6 - 0.45), (0.66, 0.004, 0.9), mat('drop' + c, c, 0.9)) if k == 0 else None
    tube((-1.32, 2.5, FLOOR), (-1.32, 2.5, 1.7), 0.01, mat('stand', '#1b1d21', 0.35, 0.7))
    tube((-0.58, 2.5, FLOOR), (-0.58, 2.5, 1.7), 0.01, mat('stand', '#1b1d21', 0.35, 0.7))
    ux, uz = at(0.1, 0.5, -0.2)
    blk = mat('stand', '#1b1d21', 0.35, 0.7)
    tube((ux, -0.2, FLOOR), (ux, -0.2, uz), 0.008, blk)
    umb = put(M_lathe([(0.0, 0.12), (0.2, 0.0), (0.21, -0.01), (0.0, 0.11)], 32, cap=False), (ux, -0.2, uz + 0.05), mat('umb', '#f4f4f2', 0.6))
    umb.rotation_euler = (math.radians(-70), 0, math.radians(-30))
    light('AREA', (ux + 0.05, -0.1, uz + 0.08), '#ffffff', 10, target=(0, 0, 0.5), size=0.3)
    for k in range(3):
        framed(0.95, WALL_Y - 0.03, 0.55 + k * 0.3, 0.3, 0.2, art_tex('ph%d' % (k + 3), 9 + k, 450, 300, 'photo'), frame='#111111')
    light('AREA', (0, 0.8, 2.8), '#ffffff', 200, target=(0, 1.0, 0), size=2.6, size_y=2.0)
    light('AREA', (0, -2.0, 1.4), '#ffffff', 45, target=(0, 1.0, 0.6), size=1.6)


# ---- Mimarlık: daylight studio, big window to the city, models and drafting table
@room('mimarlik', 'MİMARLIK', '#5bb8ff')
def room_mimarlik(A):
    wall = mat('wallw', '#e6eaef', 0.85)
    stage(A, floor_col='#b4bac2', grout='#959ba4', wall=wall, floor_rough=(0.1, 0.32), tile=0.6, ring_power=28)
    plaque('MİMARLIK', A, '#20242a')

    def city(im, d):
        W, H = im.size
        for y in range(H):
            t = y / H
            d.line([0, y, W, y], fill=(int(120 + 110 * t), int(180 + 60 * t), int(240 + 10 * t)))
        rnd = random.Random(3)
        for layer, c in ((0, (150, 170, 195)), (1, (110, 128, 155)), (2, (80, 95, 120))):
            x = 0
            while x < W:
                w = rnd.randint(30, 90)
                h = rnd.randint(int(H * (0.15 + 0.1 * layer)), int(H * (0.4 + 0.12 * layer)))
                d.rectangle([x, H - h, x + w, H], fill=c)
                for wy in range(H - h + 8, H - 6, 14):
                    for wx in range(x + 5, x + w - 6, 12):
                        if rnd.random() < 0.5:
                            d.rectangle([wx, wy, wx + 5, wy + 6], fill=tuple(min(255, v + 40) for v in c))
                x += w + rnd.randint(0, 12)
        d.rectangle([0, int(H * 0.93), W, H], fill=(70, 110, 70))
    sky = img_mat('city', ptex('city', 1024, 1024, city), power=1.0, rough=0.9)
    put(M_plane(3.4, 3.2), (0.9, WALL_Y + 0.6, 1.3), sky)
    frm = mat('mullion', '#2b3038', 0.35, 0.7)
    gx0, gx1, gz0, gz1 = -0.1, 1.9, 0.05, 2.7
    put(M_box(gx1 - gx0, 0.25, gz1 - gz0), ((gx0 + gx1) / 2, WALL_Y + 0.1, (gz0 + gz1) / 2), mat('hole', '#000000', 1.0))
    bpy.context.scene.collection.objects[-1].hide_render = True
    for i in range(6):
        x = gx0 + (gx1 - gx0) * i / 5
        box((x, WALL_Y - 0.02, (gz0 + gz1) / 2), (0.035, 0.05, gz1 - gz0), frm)
    for z in (gz0, 0.95, 1.85, gz1):
        box(((gx0 + gx1) / 2, WALL_Y - 0.02, z), (gx1 - gx0, 0.05, 0.035), frm)
    glass = mat('glass', '#ffffff', 0.02, 0.0)
    glass.node_tree.nodes['Principled BSDF'].inputs['Transmission Weight'].default_value = 1.0
    put(M_plane(gx1 - gx0, gz1 - gz0), ((gx0 + gx1) / 2, WALL_Y + 0.02, (gz0 + gz1) / 2), glass)
    light('AREA', (0.9, WALL_Y - 0.2, 1.4), '#fff4e0', 260, target=(0.2, 0, 0.3), size=2.0, size_y=2.4)
    light('SUN', (0, 6, 5), '#ffeccc', 3.0, target=(0.3, 0, 0))
    wd = mat('model', '#f4f2ee', 0.7)
    tbl = mat('tablew', '#d9d4cc', 0.5)
    box((0.62, 1.25, 0.3), (0.72, 0.42, 0.025), tbl)
    for dx in (-0.33, 0.33):
        for dy in (-0.18, 0.18):
            tube((0.62 + dx, 1.25 + dy, FLOOR), (0.62 + dx, 1.25 + dy, 0.29), 0.008, frm)
    rnd = random.Random(9)
    for k in range(14):
        w, d_, h = rnd.uniform(0.04, 0.12), rnd.uniform(0.04, 0.12), rnd.uniform(0.03, 0.22)
        box((0.36 + rnd.uniform(0, 0.52), 1.12 + rnd.uniform(0, 0.26), 0.313 + h / 2), (w, d_, h), wd, bevel=0.002)
    for k in range(5):
        sph((0.36 + rnd.uniform(0, 0.52), 1.12 + rnd.uniform(0, 0.26), 0.34), 0.02, mat('tree', '#7fb07a', 0.6))
    o = box((-0.58, 0.95, 0.42), (0.5, 0.36, 0.02), mat('draft', '#f7f7f5', 0.6), rot=(-25, 0, 18))
    framed(-0.58, 0.93, 0.44, 0.4, 0.28, art_tex('plan', 12, 512, 360, 'poster'), frame='#f7f7f5', rot=(65, 0, 18))
    for dx in (-0.2, 0.2):
        tube((-0.58 + dx, 1.02, FLOOR), (-0.58 + dx, 0.98, 0.38), 0.009, frm)
    plant(-1.0, 1.9, 1.6)
    plant(1.15, 0.6, 1.2)
    shelf_unit(-0.95, WALL_Y - 0.12, 0.6, 0.8, 3, mat('shelfw', '#2b3038', 0.4, 0.6))
    rnd2 = random.Random(12)
    for lv in range(3):
        for k in range(8):
            c = rnd2.choice(('#2f6fd6', '#f2f2f2', '#d64b3c', '#1d1f24', '#f0c040'))
            box((-1.2 + k * 0.06, WALL_Y - 0.12, lv * 0.267 + 0.11), (0.035, 0.14, 0.18), mat('bind' + c, c, 0.6))
    box((-0.42, 0.25, 0.18), (0.2, 0.2, 0.36), mat('plinth', '#2b3038', 0.4, 0.3))
    for k in range(4):
        box((-0.42 + (k % 2) * 0.05 - 0.025, 0.25 + (k // 2) * 0.05 - 0.025, 0.4 + k * 0.03), (0.05, 0.05, 0.08 + k * 0.06), wd, bevel=0.002)
    light('AREA', (0, 0.4, 2.8), '#ffffff', 200, target=(0, 0.6, 0), size=2.4, size_y=1.6)


# ---- Film Tasarımı ve Yönetimi: black sound stage, fresnels, director chairs, cinema camera
def director_chair(x, y, rotz, col):
    wd = mat('dchw', '#2a1f18', 0.5)
    cv = mat('dchc' + col, col, 0.8)
    o = []
    for dx in (-0.1, 0.1):
        for dy in (-0.08, 0.08):
            o.append(tube((x + dx, y + dy, FLOOR), (x + dx, y + dy, 0.42 if dy > 0 else 0.28), 0.008, wd))
    o.append(box((x, y, 0.24), (0.22, 0.16, 0.01), cv))
    o.append(box((x, y + 0.08, 0.36), (0.22, 0.01, 0.1), cv))
    for dx in (-0.11, 0.11):
        o.append(box((x + dx, y, 0.3), (0.02, 0.18, 0.012), wd))
    for ob in o:
        piv = Vector((x, y, 0))
        R = __import__('mathutils').Matrix.Rotation(math.radians(rotz), 3, 'Z')
        ob.location = piv + R @ (ob.location - piv)
        ob.rotation_euler.z += math.radians(rotz)


@room('film', 'FİLM TASARIMI\nVE YÖNETİMİ', '#ff3b4e')
def room_film(A):
    stage(A, floor_col='#232327', grout='#131316', wall_col='#121214', floor_rough=(0.08, 0.3))
    sign_block('FİLM\nTASARIMI VE\nYÖNETİMİ', A, -1)
    truss = mat('truss', '#3a3b40', 0.35, 0.9)
    for z in (2.2, 2.32):
        tube((-1.6, 2.6, z), (1.6, 2.6, z), 0.012, truss)
    for k in range(16):
        x = -1.6 + k * 0.2
        tube((x, 2.6, 2.2), (x + 0.1, 2.6, 2.32), 0.006, truss)
    for x in (-0.9, 0.0, 0.9):
        put(M_cyl(0.05, 0.11, 20), (x, 2.5, 2.1), mat('fixt', '#141416', 0.4, 0.6), rot=(-35, 0, 0))
        light('SPOT', (x, 2.44, 2.05), '#ffd9b0', 60, target=(x * 0.6, 3.2, 0.6), spot=40, size=0.04)
    stand_light(-0.75, 1.1, 0.82, (0, 0, 0.5), '#ffd6a6', 120, 'fresnel')
    stand_light(0.98, 1.9, 0.9, (0.2, 0, 0.4), '#ffcf98', 90, 'fresnel')
    director_chair(-0.5, 1.4, 20, A)
    director_chair(0.45, 1.25, -15, '#1d1d20')
    hx, hz = at(0.85, 0.42, 0.2)
    tripod_cam(hx, 0.2, hz, rotz=-25)
    box((hx, 0.2, hz + 0.1), (0.16, 0.2, 0.05), mat('cambody', '#151619', 0.35, 0.4), bevel=0.01, rot=(0, 0, -25))
    put(M_cyl(0.05, 0.02, 24), (hx - 0.06, 0.16, hz + 0.16), mat('reel', '#222326', 0.4, 0.6), rot=(0, 90, -25))
    put(M_cyl(0.05, 0.02, 24), (hx + 0.06, 0.24, hz + 0.16), mat('reel', '#222326', 0.4, 0.6), rot=(0, 90, -25))
    # clapperboard leaning on a case, left foreground
    cx, cz = at(0.2, 0.75, 0.2)
    box((cx, 0.2, FLOOR + 0.06), (0.2, 0.012, 0.15), mat('slate', '#0d0d0f', 0.4), rot=(-70, 0, 15))
    for i in range(5):
        box((cx - 0.08 + i * 0.04, 0.17, FLOOR + 0.12), (0.02, 0.012, 0.03), mat('stripe', '#f0f0f0', 0.4), rot=(-70, 0, 15))
    rail = mat('rail', '#8d9096', 0.3, 0.9)
    for dx in (-0.12, 0.12):
        tube((0.35 + dx, -0.3, FLOOR + 0.01), (0.75 + dx, 2.2, FLOOR + 0.01), 0.008, rail)
    fx, fz = at(0.07, 0.53, -0.3)
    stand_light(fx, -0.3, fz, (0, 1.0, 0.5), '#ffd6a6', 40, 'fresnel')
    for x in (-1.1, 1.1):
        framed(x * 0.85, WALL_Y - 0.03, 0.75, 0.46, 0.64, art_tex('fp' + str(x), 20 + int(x * 10), 400, 560, 'poster'), frame='#0a0a0a', power=0.8)
    box((0, WALL_Y - 0.06, 2.0), (3.4, 0.012, 0.012), glow('redline', A, 10))
    light('AREA', (0, 0.6, 2.8), '#ffe2c8', 120, target=(0, 0.8, 0), size=2.2, size_y=1.4)
    light('SPOT', (-1.4, 2.6, 2.4), A, 120, target=(-0.7, 3.2, 1.2), spot=55, size=0.05)
    light('SPOT', (1.4, 2.6, 2.4), A, 80, target=(0.7, 3.2, 0.8), spot=55, size=0.05)

# ---- Modern Dans: wooden floor, barre, neon dancer, violet light
def neon_path(pts, y, m, r=0.006):
    for a, b in zip(pts, pts[1:]):
        tube((a[0], y, a[1]), (b[0], y, b[1]), r, m)


@room('dans', 'MODERN\nDANS', '#d14bff')
def room_dans(A):
    wall = noise_mat('dwall', '#2b2234', '#352a40', rough=0.8, scale=4)
    stage(A, floor_col='#7a5a3e', grout='#4e3826', wall=wall, floor_rough=(0.08, 0.28), tile=0.9, planks=True, ring_power=34)
    sign_block('MODERN\nDANS', A, -1, backing='#1a1420')
    steel = mat('barre', '#c9ccd2', 0.25, 1.0)
    for z in (0.38, 0.55):
        tube((-1.6, WALL_Y - 0.2, z), (1.6, WALL_Y - 0.2, z), 0.012, steel)
    for x in (-1.4, -0.7, 0.0, 0.7, 1.4):
        tube((x, WALL_Y - 0.2, 0.36), (x, WALL_Y - 0.02, 0.36), 0.008, steel)
        tube((x, WALL_Y - 0.2, 0.36), (x, WALL_Y - 0.2, 0.57), 0.008, steel)
    # free-standing barre in the room
    for z in (0.33, 0.48):
        tube((-1.2, 1.3, z), (-0.35, 1.3, z), 0.011, steel)
    for x in (-1.15, -0.4):
        tube((x, 1.3, FLOOR), (x, 1.3, 0.5), 0.009, steel)
        tube((x, 1.2, FLOOR), (x, 1.4, FLOOR), 0.009, steel)
    nm = glow('dancer', '#ff6be6', 22)
    cx, cz = at(0.8, 0.31, WALL_Y)
    y = WALL_Y - 0.06
    s = 0.55
    sph((cx + 0.03 * s, y, cz + 0.42 * s), 0.035 * s / 0.55, nm, 16)
    neon_path([(cx, cz + 0.36 * s), (cx - 0.02 * s, cz + 0.05 * s), (cx + 0.1 * s, cz - 0.35 * s), (cx + 0.12 * s, cz - 0.6 * s)], y, nm)
    neon_path([(cx - 0.02 * s, cz + 0.05 * s), (cx - 0.22 * s, cz - 0.15 * s), (cx - 0.45 * s, cz - 0.08 * s)], y, nm)
    neon_path([(cx, cz + 0.3 * s), (cx + 0.2 * s, cz + 0.5 * s), (cx + 0.32 * s, cz + 0.62 * s)], y, nm)
    neon_path([(cx, cz + 0.3 * s), (cx - 0.22 * s, cz + 0.4 * s), (cx - 0.36 * s, cz + 0.58 * s)], y, nm)
    for k in range(4):
        box((-1.2 + k * 0.8, WALL_Y - 0.08, 2.3), (0.6, 0.01, 0.01), glow('vneon', A, 10), rot=(0, 25, 0))
    for x in (-0.95, 0.95):
        box((x, 2.0, 0.25), (0.22, 0.2, 0.62), mat('spk', '#14171c', 0.35, 0.2), bevel=0.02)
        put(M_torus(0.06, 0.004, 48, 8), (x, 1.895, 0.38), glow('wring', A, 12), rot=(90, 0, 0))
    plant(1.15, 1.0, 1.5)
    light('AREA', (0, 0.6, 2.8), '#f0d8ff', 200, target=(0, 0.8, 0), size=2.4, size_y=1.6)
    light('SPOT', (-1.3, 2.4, 2.5), A, 160, target=(-0.6, 3.2, 1.0), spot=70, size=0.05)
    light('SPOT', (1.3, 2.4, 2.5), '#ff5fcf', 120, target=(0.6, 3.2, 1.0), spot=70, size=0.05)
    light('AREA', (0, -2.0, 1.2), '#ffffff', 40, target=(0, 1.0, 0.5), size=1.4)


# ---- Oyunculuk: theatre stage, velvet curtains, marquee sign, masks
@room('oyunculuk', 'OYUNCULUK', '#8b5cff')
def room_oyunculuk(A):
    stage(A, floor_col='#5a3b28', grout='#382518', wall_col='#160f1e', floor_rough=(0.1, 0.32), tile=0.9, planks=True)
    vel = mat('velvet', '#8a0f22', 0.6, sheen=1.0)
    curtain(-1.7, -0.35, WALL_Y - 0.25, FLOOR, 2.8, vel, folds=7, amp=0.04)
    curtain(0.35, 1.7, WALL_Y - 0.25, FLOOR, 2.8, vel, folds=7, amp=0.04)
    curtain(-1.7, 1.7, WALL_Y - 0.3, 1.95, 2.8, vel, folds=16, amp=0.03)
    box((0, WALL_Y - 0.1, 1.0), (1.0, 0.02, 2.0), mat('cyc', '#3a2a60', 0.9))
    # marquee sign with bulbs (left)
    x0, z0 = at(0.17, 0.3, WALL_Y)
    yb = WALL_Y - 0.36
    box((x0, yb, z0), (0.64, 0.04, 0.27), mat('marq', '#1a1222', 0.5), bevel=0.01)
    text('OYUNCULUK', (x0, yb - 0.025, z0), 0.12, mat('signw', '#fff3d6', 0.4, emit='#fff1c8', power=2.5), width=0.56, height=0.16, extrude=0.006)
    bulb = glow('bulb', '#ffd27a', 30)
    bulbs_row(x0 - 0.3, x0 + 0.3, z0 + 0.115, yb - 0.025, bulb, 12, 0.008)
    bulbs_row(x0 - 0.3, x0 + 0.3, z0 - 0.115, yb - 0.025, bulb, 12, 0.008)
    # masks on the right curtain
    mx, mz = at(0.84, 0.33, 1.6)
    gold = mat('maskg', '#e2b64e', 0.3, 0.9)
    white = mat('maskw', '#efe9df', 0.4)
    blk = mat('maskh', '#1a1210', 0.8)
    for dx, dz, m, sad, tilt in ((-0.07, 0.02, white, 0, -12), (0.08, -0.05, gold, 1, 14)):
        o = sph((mx + dx, 1.6, mz + dz), 1.0, m, 32)
        o.scale = (0.075, 0.03, 0.095)
        o.rotation_euler = (0, math.radians(tilt), 0)
        for ex in (-0.028, 0.028):
            e = sph((mx + dx + ex, 1.57, mz + dz + 0.025), 1.0, blk, 12)
            e.scale = (0.017, 0.008, 0.011)
        mo = sph((mx + dx, 1.57, mz + dz - 0.04 + (0.01 if sad else 0)), 1.0, blk, 12)
        mo.scale = (0.03, 0.008, 0.012)
    tube((mx, 1.62, FLOOR), (mx, 1.62, mz - 0.1), 0.008, mat('stand', '#1b1d21', 0.35, 0.7))
    # footlights along the stage line
    for k in range(9):
        x = -1.2 + k * 0.3
        put(M_box(0.08, 0.05, 0.04), (x, 2.35, FLOOR + 0.02), mat('foot', '#121214', 0.4, 0.6))
        sph((x, 2.32, FLOOR + 0.035), 0.012, glow('fl', '#ffd08a', 25), 12)
    box((0, 2.55, 0.06), (3.4, 0.4, 0.24), mat('stagefront', '#2a1a12', 0.6), bevel=0.01)
    light('SPOT', (0, 0.5, 2.6), '#fff0d8', 220, target=(0, 2.8, 0.5), spot=40, size=0.08)
    light('SPOT', (-1.0, 0.8, 2.4), A, 160, target=(-0.6, 3.0, 0.8), spot=45, size=0.05)
    light('SPOT', (1.0, 0.8, 2.4), A, 160, target=(0.6, 3.0, 0.8), spot=45, size=0.05)
    light('SPOT', (0.6, 0.6, 2.0), '#ffe6b0', 60, target=(mx, 1.6, mz), spot=30, size=0.04)
    light('AREA', (0, -1.6, 2.4), '#e8dcff', 70, target=(0, 0.8, 0.4), size=1.6)


# ---- Arkeoloji: excavation lab, amphorae, column, dig box
@room('arkeoloji', 'ARKEOLOJİ', '#e0a84a')
def room_arkeoloji(A):
    wall = tiles_mat('stonewall', '#b48d60', '#7d5f3d', size=0.5, rough=(0.6, 0.85), bump=0.6, brick=True, ratio=0.5)
    stage(A, floor_col='#6e5a45', grout='#463828', wall=wall, floor_rough=(0.25, 0.55), tile=0.55)
    plaque('ARKEOLOJİ', A, '#3b2a1a', y=2.5, hang=True)
    terra = ['#a85a32', '#c27a45', '#8c4a2a', '#d09a62']
    rnd = random.Random(21)
    wd = mat('shelfwd', '#5c3f27', 0.6)
    shelf_unit(0.95, WALL_Y - 0.12, 0.7, 1.4, 3, wd)
    for lv in range(3):
        for k in range(4):
            h = rnd.uniform(0.14, 0.3)
            put(M_lathe([(0.0, 0), (0.02, 0), (0.06, h * 0.35), (0.04, h * 0.85), (0.02, h * 0.92), (0.03, h), (0.0, h)], 24),
                (0.68 + k * 0.17, WALL_Y - 0.12, lv * 0.467 + 0.02), mat('terra' + str(k), rnd.choice(terra), 0.7))
    # amphorae on the floor
    for x, y, h in ((-0.62, 1.0, 0.5), (-0.85, 1.4, 0.42), (0.6, 0.9, 0.38)):
        put(M_lathe([(0.0, 0), (0.015, 0), (0.06, h * 0.25), (0.085, h * 0.55), (0.05, h * 0.82), (0.025, h * 0.9), (0.03, h), (0.0, h)], 32),
            (x, y, FLOOR), mat('amph' + str(x), rnd.choice(terra), 0.65))
    # broken column, hero
    hx, hz = at(0.86, 0.36, 1.2)
    stone = noise_mat('marble', '#ddd5c6', '#efe8dc', rough=0.6, scale=9, bump=0.15)
    put(M_cyl(0.11, 0.07, 24), (hx, 1.2, FLOOR + 0.035), stone, bevel=0.005)
    put(M_cyl(0.085, hz - 0.1, 20), (hx, 1.2, (hz - 0.1) / 2 + 0.01), stone)
    put(M_cyl(0.09, 0.05, 20, r2=0.07), (hx, 1.2, hz - 0.08), stone)
    box((0.1, 1.8, 0.0), (0.4, 0.2, 0.12), stone, bevel=0.01, rot=(0, 0, 15))
    # dig box with sand and shards
    sandm = noise_mat('sandbox', '#cfae7a', '#dcbf8e', rough=0.95, scale=20, bump=0.4)
    box((-0.45, 0.4, 0.04), (0.52, 0.36, 0.06), sandm)
    for dx in (-0.27, 0.27):
        box((-0.45 + dx, 0.4, 0.05), (0.02, 0.38, 0.1), wd)
    for dy in (-0.19, 0.19):
        box((-0.45, 0.4 + dy, 0.05), (0.56, 0.02, 0.1), wd)
    for k in range(5):
        box((-0.6 + rnd.uniform(0, 0.3), 0.3 + rnd.uniform(0, 0.2), 0.075), (0.04, 0.03, 0.01), mat('shard', '#a85a32', 0.7), rot=(0, 0, rnd.uniform(0, 90)))
    tube((-0.3, 0.32, 0.08), (-0.22, 0.27, 0.12), 0.005, mat('brushh', '#b08a5a', 0.5))
    glassm = mat('case', '#ffffff', 0.02)
    glassm.node_tree.nodes['Principled BSDF'].inputs['Transmission Weight'].default_value = 1.0
    box((-0.95, 2.4, 0.25), (0.34, 0.3, 0.5), mat('plinth', '#2b2420', 0.5))
    box((-0.95, 2.4, 0.67), (0.32, 0.28, 0.34), glassm)
    put(M_lathe([(0.0, 0), (0.03, 0), (0.07, 0.1), (0.03, 0.2), (0.04, 0.24), (0.0, 0.24)], 32), (-0.95, 2.4, 0.505), mat('vase', '#c98a4a', 0.4, coat=0.4))
    framed(-0.85, WALL_Y - 0.03, 0.62, 0.5, 0.34, art_tex('amap', 80, 600, 400, 'photo'), frame='#3b2a1a')
    shelf_unit(-1.0, 2.9, 0.5, 0.45, 2, wd)
    for k in range(4):
        put(M_lathe([(0.0, 0), (0.03, 0), (0.05, 0.05), (0.03, 0.1), (0.0, 0.1)], 20), (-1.18 + k * 0.12, 2.9, 0.245), mat('terra' + str(k), rnd.choice(terra), 0.7))
    light('AREA', (0, 0.8, 2.8), '#ffe2b8', 260, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('SPOT', (hx - 0.3, 0.4, 2.2), '#ffdcaa', 80, target=(hx, 1.2, hz - 0.3), spot=30, size=0.04)
    light('SPOT', (-0.95, 1.6, 2.2), '#ffe6c0', 60, target=(-0.95, 2.4, 0.6), spot=25, size=0.03)
    light('SPOT', (0.95, 2.2, 2.4), '#ffd9a0', 80, target=(0.95, WALL_Y, 0.7), spot=45, size=0.05)
    light('AREA', (-2.3, 0.6, 1.3), '#e8eeff', 80, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)


# ---- Tekstil ve Moda Tasarımı: dress forms, clothes rack, fabric rolls, sewing machine
def dress_form(x, y, col, skirt=None, h=0.78):
    body = mat('dform' + col, col, 0.6, sheen=0.4)
    st = mat('dstand', '#2a2523', 0.35, 0.8)
    tube((x, y, FLOOR), (x, y, h - 0.36), 0.008, st)
    for a in (90, 210, 330):
        tube((x, y, FLOOR + 0.01), (x + 0.1 * math.cos(math.radians(a)), y + 0.1 * math.sin(math.radians(a)), FLOOR), 0.007, st)
    tor = put(M_lathe([(0.0, 0), (0.07, 0), (0.08, 0.06), (0.062, 0.14), (0.078, 0.24), (0.07, 0.3), (0.035, 0.33), (0.02, 0.36), (0.0, 0.37)], 32), (x, y, h - 0.37), body)
    tor.scale = (1.0, 0.75, 1.0)
    if skirt:
        sk = put(M_lathe([(0.065, 0.0), (0.072, 0.0), (0.16, -0.26), (0.0, -0.26)], 40, cap=True), (x, y, h - 0.33), mat('skirt' + skirt, skirt, 0.75, sheen=0.6))
        sk.scale = (1.0, 0.85, 1.0)


@room('moda', 'TEKSTİL VE\nMODA TASARIMI', '#ff7aa8')
def room_moda(A):
    wall = noise_mat('pinkw', '#e7cfd3', '#f0dde0', rough=0.85, scale=5)
    stage(A, floor_col='#c9bcb4', grout='#a99c94', wall=wall, floor_rough=(0.1, 0.3), tile=0.7, ring_power=30)
    plaque('TEKSTİL VE\nMODA\nTASARIMI', A, '#3a2028')
    dress_form(-0.45, 0.5, '#efe6dc', '#c2185b')
    dress_form(-0.15, 2.2, '#efe6dc', '#ffd54f')
    dress_form(0.62, 1.55, '#2b2b2f', '#1e88e5')
    dress_form(-1.0, 2.1, '#efe6dc')
    # clothes rack, right hero
    rx, rz = at(0.85, 0.36, 0.9)
    st = mat('rack', '#c9ccd2', 0.25, 1.0)
    tube((rx - 0.25, 0.9, FLOOR), (rx - 0.25, 0.9, rz + 0.05), 0.008, st)
    tube((rx + 0.25, 0.9, FLOOR), (rx + 0.25, 0.9, rz + 0.05), 0.008, st)
    tube((rx - 0.25, 0.9, rz + 0.05), (rx + 0.25, 0.9, rz + 0.05), 0.007, st)
    rnd = random.Random(8)
    cols = ['#f06292', '#ffd54f', '#4db6ac', '#7986cb', '#f5f5f5', '#212121', '#ff8a65']
    for k in range(8):
        x = rx - 0.21 + k * 0.06
        c = rnd.choice(cols)
        hh = rnd.uniform(0.22, 0.36)
        box((x, 0.9, rz + 0.03 - hh / 2), (0.012, 0.16, hh), mat('gar' + c, c, 0.8, sheen=0.5), rot=(0, 0, rnd.uniform(-8, 8)))
    # fabric rolls on wall shelves
    wd = mat('shelfwd2', '#e9e4de', 0.6)
    for z in (0.25, 0.55):
        box((-0.85, WALL_Y - 0.12, z), (0.7, 0.2, 0.02), wd)
        for k in range(5):
            c = rnd.choice(cols)
            put(M_cyl(0.045, 0.18, 20), (-1.12 + k * 0.13, WALL_Y - 0.12, z + 0.055), mat('roll' + c, c, 0.8, sheen=0.5), rot=(90, 0, 0))
    for z in (0.5, 0.85, 1.2):
        box((0.75, WALL_Y - 0.12, z), (0.8, 0.2, 0.02), wd)
        for k in range(6):
            c = rnd.choice(cols)
            put(M_cyl(0.045, 0.18, 20), (0.42 + k * 0.13, WALL_Y - 0.12, z + 0.055), mat('roll' + c, c, 0.8, sheen=0.5), rot=(90, 0, 0))
    # sewing table
    tb = mat('stable', '#efe9e2', 0.5)
    box((-0.45, 0.35, 0.28), (0.42, 0.24, 0.02), tb)
    for dx in (-0.19, 0.19):
        tube((-0.45 + dx, 0.35, FLOOR), (-0.45 + dx, 0.35, 0.27), 0.008, st)
    sm = mat('sewm', '#f4f4f2', 0.35, coat=0.6)
    box((-0.45, 0.35, 0.31), (0.2, 0.08, 0.04), sm, bevel=0.01)
    box((-0.37, 0.35, 0.37), (0.04, 0.07, 0.1), sm, bevel=0.01)
    box((-0.45, 0.35, 0.41), (0.2, 0.07, 0.035), sm, bevel=0.01)
    box((-0.54, 0.35, 0.37), (0.02, 0.02, 0.07), sm)
    put(M_torus(0.22, 0.005, 96, 8), (0.0, WALL_Y - 0.05, 2.05), glow('pneon', A, 18), rot=(90, 0, 0))
    plant(1.15, 1.1, 1.4)
    light('AREA', (0, 0.8, 2.8), '#fff0f2', 300, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.6, 1.3), '#ffe8ee', 120, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)
    light('SPOT', (rx - 0.3, -0.2, 2.0), '#ffffff', 60, target=(rx, 0.9, rz - 0.1), spot=35, size=0.04)
    light('SPOT', (0.0, 0.2, 2.4), A, 70, target=(0.62, 1.55, 0.5), spot=30, size=0.04)

# ---- Endüstriyel Tasarım: workshop, pegboard, 3D printer, prototypes
@room('endustri', 'ENDÜSTRİYEL\nTASARIM', '#ffc21a')
def room_endustri(A):
    wall = noise_mat('concrete', '#55595f', '#62676e', rough=0.85, scale=6, bump=0.2)
    stage(A, floor_col='#3b3e43', grout='#26282c', wall=wall, floor_rough=(0.14, 0.4), tile=0.8)
    sign_block('ENDÜSTRİYEL\nTASARIM', A, -1, backing='#202226')
    for x in (-1.6, 1.6):
        for k in range(8):
            box((x * 0.75 + (k - 3.5) * 0.12 * (1 if x > 0 else -1) * 0 + (k - 3.5) * 0.1, 2.9, FLOOR + 0.003), (0.05, 0.6, 0.004), glow('stripe', A, 2.5), rot=(0, 0, 45))
    peg = mat('peg', '#b98b55', 0.7)
    px, pz = 0.75, 1.1
    box((px, WALL_Y - 0.03, pz), (0.9, 0.02, 0.75), peg)
    toolm = mat('tool', '#2b2d31', 0.35, 0.8)
    red = mat('toolr', '#d43a2f', 0.4)
    rnd = random.Random(4)
    for k in range(10):
        x = px - 0.38 + (k % 5) * 0.19
        z = pz + (0.18 if k < 5 else -0.12)
        if k % 3 == 0:
            box((x, WALL_Y - 0.06, z), (0.03, 0.02, 0.2), red if k % 2 else toolm, bevel=0.004)
        elif k % 3 == 1:
            put(M_torus(0.04, 0.008, 32, 8), (x, WALL_Y - 0.06, z), toolm, rot=(90, 0, 0))
        else:
            tube((x - 0.05, WALL_Y - 0.06, z - 0.06), (x + 0.05, WALL_Y - 0.06, z + 0.06), 0.008, toolm)
    # 3D printer, hero
    hx, hz = at(0.84, 0.4, 0.8)
    frm = mat('prnf', '#18191c', 0.35, 0.6)
    pw = 0.3
    base = hz - 0.3
    box((hx, 0.8, base / 2), (0.36, 0.32, base), mat('cab', '#2b2e33', 0.4, 0.4), bevel=0.01)
    for dx in (-pw / 2, pw / 2):
        for dy in (-pw / 2, pw / 2):
            box((hx + dx, 0.8 + dy, base + 0.2), (0.02, 0.02, 0.4), frm)
    box((hx, 0.8, base + 0.4), (pw + 0.02, pw + 0.02, 0.03), frm)
    box((hx, 0.8, base + 0.01), (pw, pw, 0.02), frm)
    box((hx, 0.8, base + 0.3), (pw, 0.03, 0.02), frm)
    box((hx, 0.8, base + 0.27), (0.04, 0.04, 0.05), glow('nozzle', A, 6))
    put(M_lathe([(0.0, 0), (0.04, 0), (0.055, 0.08), (0.035, 0.16), (0.04, 0.2), (0.0, 0.2)], 32), (hx, 0.8, base + 0.02), glow('print', '#ffd25a', 4))
    light('POINT', (hx, 0.75, base + 0.36), '#ffe6a8', 8, size=0.05)
    # workbench with prototypes
    bench = mat('bench', '#8a6a48', 0.6)
    box((-0.4, 1.2, 0.3), (1.2, 0.4, 0.03), bench)
    for dx in (-0.55, 0.55):
        box((-0.4 + dx, 1.2, 0.14), (0.04, 0.36, 0.3), mat('benchleg', '#2b2d31', 0.4, 0.7))
    proto = mat('proto', '#f2f2ef', 0.4)
    yel = mat('protoy', A, 0.4, coat=0.5)
    box((-0.75, 1.15, 0.37), (0.12, 0.12, 0.12), proto, bevel=0.03)
    put(M_lathe([(0.0, 0), (0.05, 0), (0.01, 0.02), (0.01, 0.16), (0.07, 0.22), (0.0, 0.22)], 32), (-0.45, 1.2, 0.315), yel)
    o = sph((-0.15, 1.2, 0.36), 1.0, proto, 32)
    o.scale = (0.07, 0.07, 0.04)
    box((0.05, 1.25, 0.34), (0.1, 0.06, 0.05), yel, bevel=0.015)
    lampm = mat('pend', '#1f1f22', 0.4, 0.6)
    for x, y in ((-0.6, 1.0), (0.5, 1.9)):
        tube((x, y, 3.9), (x, y, 1.5), 0.004, lampm)
        put(M_lathe([(0.0, 0.0), (0.11, 0.0), (0.04, 0.12), (0.0, 0.13)], 32, cap=False), (x, y, 1.38), mat('pendy', A, 0.4, 0.3))
        sph((x, y, 1.41), 0.025, glow('bulbw', '#fff0c8', 25))
        light('SPOT', (x, y, 1.36), '#fff0d0', 80, target=(x, y, 0), spot=70, size=0.03)
    light('AREA', (0, 0.8, 2.8), '#f2f4ff', 200, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('SPOT', (0.0, 2.2, 2.5), A, 90, target=(px, WALL_Y, pz), spot=50, size=0.05)
    light('AREA', (0, -1.8, 1.4), '#ffffff', 40, target=(0, 1.0, 0.5), size=1.4)


# ---- İç Mimarlık ve Çevre Tasarımı: showroom, slatted wood, sofa, lamps, material board
@room('icmimar', 'İÇ MİMARLIK VE\nÇEVRE TASARIMI', '#e8c08a')
def room_icmimar(A):
    wall = noise_mat('beige', '#d8cbb8', '#e4d8c6', rough=0.9, scale=4)
    stage(A, floor_col='#8c6a4c', grout='#5e4530', wall=wall, floor_rough=(0.1, 0.3), tile=0.9, planks=True)
    plaque('İÇ MİMARLIK\nVE ÇEVRE\nTASARIMI', A, '#3a2c20')
    slat = mat('slat', '#9a6b43', 0.55)
    for k in range(22):
        box((0.18 + k * 0.06, WALL_Y - 0.04, 1.3), (0.035, 0.04, 2.6), slat)
    box((0.83, WALL_Y - 0.08, 2.4), (1.4, 0.02, 0.02), glow('cove', '#ffcf8a', 8))
    # sofa
    fab = mat('sofa', '#c9b59a', 0.85, sheen=0.6)
    sx, sy = 0.62, 1.7
    box((sx, sy, 0.12), (0.8, 0.32, 0.12), fab, bevel=0.03)
    box((sx, sy + 0.14, 0.26), (0.8, 0.08, 0.26), fab, bevel=0.035)
    for dx in (-0.4, 0.4):
        box((sx + dx, sy, 0.19), (0.07, 0.32, 0.2), fab, bevel=0.03)
    for dx, c in ((-0.22, '#a7633a'), (0.2, '#5f7d6a')):
        box((sx + dx, sy + 0.07, 0.27), (0.16, 0.05, 0.14), mat('pill' + c, c, 0.8, sheen=0.5), bevel=0.03, rot=(-10, 0, 0))
    rug = put(M_cyl(0.55, 0.008, 64), (0.4, 1.2, FLOOR + 0.004), noise_mat('rug', '#e7dccb', '#d6c7b2', rough=0.95, scale=12))
    put(M_cyl(0.18, 0.02, 48), (0.45, 1.15, 0.16), mat('ctable', '#3b2b20', 0.3, coat=0.6))
    tube((0.45, 1.15, FLOOR), (0.45, 1.15, 0.15), 0.02, mat('ctable', '#3b2b20', 0.3, coat=0.6))
    # arc floor lamp, hero on the right
    hx, hz = at(0.88, 0.27, 0.6)
    brass = mat('brass', '#c8a15a', 0.25, 1.0)
    put(M_cyl(0.08, 0.02, 32), (hx, 0.6, FLOOR + 0.01), mat('marbleb', '#e8e4dc', 0.3))
    tube((hx, 0.6, FLOOR), (hx, 0.6, hz - 0.1), 0.007, brass)
    tube((hx, 0.6, hz - 0.1), (hx - 0.18, 0.55, hz + 0.05), 0.007, brass)
    put(M_lathe([(0.0, 0.1), (0.04, 0.1), (0.1, 0.0), (0.0, 0.0)], 40, cap=False), (hx - 0.22, 0.55, hz - 0.06), brass)
    sph((hx - 0.22, 0.55, hz - 0.03), 0.028, glow('bulbw', '#ffd9a8', 30))
    light('SPOT', (hx - 0.22, 0.55, hz - 0.05), '#ffd6a0', 60, target=(hx - 0.3, 0.6, 0), spot=80, size=0.04)
    # material board, left
    x0, z0 = at(0.15, 0.48, WALL_Y)
    box((x0, WALL_Y - 0.03, z0), (0.5, 0.02, 0.36), mat('board', '#f4f1ec', 0.6))
    sw = ['#8c6a4c', '#c9b59a', '#5f7d6a', '#a7633a', '#e0d6c8', '#2e2a26', '#b8a48a', '#7d8f99']
    for k in range(8):
        box((x0 - 0.18 + (k % 4) * 0.12, WALL_Y - 0.045, z0 + (0.08 if k < 4 else -0.08)), (0.09, 0.012, 0.11), mat('sw' + sw[k], sw[k], 0.6))
    plant(-0.7, 1.0, 1.8, pot='#2e2a26')
    plant(1.1, 2.3, 1.6, pot='#e0d6c8')
    for x, y in ((-0.3, 1.5), (0.6, 2.1)):
        tube((x, y, 3.9), (x, y, 1.7), 0.003, mat('pend', '#1f1f22', 0.4, 0.6))
        sph((x, y, 1.64), 0.07, mat('opal', '#fff7ea', 0.3, emit='#ffe2b8', power=6))
    light('AREA', (0, 0.8, 2.8), '#ffe9d2', 280, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.6, 1.3), '#eef2ff', 100, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)


# ---- Kentsel Tasarım ve Peyzaj Mimarlığı: green wall, city model, trees
def tree(x, y, h, s=1.0):
    put(M_cyl(0.12 * s, 0.14, 24), (x, y, FLOOR + 0.07), mat('planter', '#3a3d42', 0.5, 0.3), bevel=0.01)
    tube((x, y, FLOOR + 0.1), (x, y, h * 0.6), 0.015 * s, mat('trunk', '#5a3d28', 0.8))
    rnd = random.Random(int(abs(x * 77 + y * 13)))
    lm = [mat('lf1', '#3f8f4a', 0.6, sheen=0.3), mat('lf2', '#5aa84f', 0.6, sheen=0.3), mat('lf3', '#2f6f3c', 0.6, sheen=0.3)]
    me = M_sphere(1.0, 14)
    for k in range(12):
        o = put(me, (x + rnd.uniform(-0.15, 0.15) * s, y + rnd.uniform(-0.12, 0.12) * s, h * rnd.uniform(0.55, 0.95)), rnd.choice(lm))
        r = rnd.uniform(0.07, 0.12) * s
        o.scale = (r, r, r * 0.9)


@room('peyzaj', 'KENTSEL TASARIM VE\nPEYZAJ MİMARLIĞI', '#43d67b')
def room_peyzaj(A):
    stage(A, floor_col='#aab0b5', grout='#8a9096', wall_col='#2a3a2e', floor_rough=(0.12, 0.34), tile=0.6, ring_power=30)
    sign_block('KENTSEL\nTASARIM VE\nPEYZAJ\nMİMARLIĞI', A, -1, backing='#18241b', height=0.66)
    rnd = random.Random(31)
    lm = [mat('g1', '#2f7a3c', 0.6, sheen=0.4), mat('g2', '#4f9e48', 0.6, sheen=0.4), mat('g3', '#6dbb5a', 0.6, sheen=0.4), mat('g4', '#2a5e33', 0.6, sheen=0.4)]
    me = M_sphere(1.0, 10)
    for i in range(30):
        for j in range(26):
            x = -0.05 + i * 0.06 + rnd.uniform(-0.02, 0.02)
            z = 0.02 + j * 0.1 + rnd.uniform(-0.03, 0.03)
            o = put(me, (x, WALL_Y - 0.05, z), rnd.choice(lm))
            r = rnd.uniform(0.04, 0.07)
            o.scale = (r, r * 0.6, r)
    for z in (0.6, 1.4, 2.2):
        light('SPOT', (0.85, 2.3, z + 0.3), '#fffbe8', 40, target=(0.85, WALL_Y, z), spot=80, size=0.04)
    # city model on a table
    tbl = mat('ttable', '#e8e6e1', 0.5)
    box((-0.1, 1.2, 0.3), (1.6, 0.6, 0.03), tbl)
    for dx in (-0.75, 0.75):
        box((-0.1 + dx, 1.2, 0.14), (0.04, 0.56, 0.3), mat('tleg', '#2b2d31', 0.4, 0.7))
    wm = mat('model', '#f4f2ee', 0.7)
    gm = mat('lawn', '#7cc46e', 0.8)
    box((-0.1, 1.2, 0.322), (1.5, 0.52, 0.012), gm)
    for k in range(40):
        x, y = -0.8 + rnd.uniform(0, 1.4), 0.98 + rnd.uniform(0, 0.44)
        if rnd.random() < 0.6:
            h = rnd.uniform(0.02, 0.18)
            box((x, y, 0.33 + h / 2), (rnd.uniform(0.04, 0.09), rnd.uniform(0.04, 0.09), h), wm, bevel=0.002)
        else:
            sph((x, y, 0.35), rnd.uniform(0.012, 0.022), rnd.choice(lm), 10)
    box((-0.1, 1.2, 0.33), (1.5, 0.05, 0.006), mat('road', '#6b7075', 0.6))
    tree(-0.72, 0.7, 0.9, 1.1)
    hx, hz = at(0.86, 0.33, 0.9)
    tree(hx, 0.9, hz + 0.15, 1.2)
    tree(-1.05, 2.0, 1.1, 1.3)
    framed(-1.0, WALL_Y - 0.03, 0.62, 0.36, 0.26, art_tex('map', 33, 512, 360, 'poster'), frame='#f2f2f2')
    light('AREA', (0, 0.8, 2.8), '#f4fff0', 280, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.6, 1.3), '#fff6e0', 120, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)
    box((0, WALL_Y - 0.12, 2.75), (3.4, 0.012, 0.012), glow('gline', A, 10))


# ---- Yeni Medya ve İletişim: broadcast studio, video wall, podcast desk, ring light
@room('medya', 'YENİ MEDYA\nVE İLETİŞİM', '#a8ff3e')
def room_medya(A):
    stage(A, floor_col='#1c1f24', grout='#101215', wall_col='#14171b', floor_rough=(0.08, 0.3))
    sign_block('YENİ\nMEDYA VE\nİLETİŞİM', A, -1)

    def bc(seed):
        def draw(im, d):
            W, H = im.size
            rnd = random.Random(seed)
            d.rectangle([0, 0, W, H], fill=rnd.choice([(14, 22, 40), (30, 14, 40), (10, 30, 30)]))
            kind = seed % 3
            if kind == 0:
                pts = [(x, H * 0.7 - rnd.uniform(0, H * 0.5) * x / W) for x in range(0, W + 1, 32)]
                d.line(pts, fill=(168, 255, 62), width=6)
                for x in range(0, W, 48):
                    d.rectangle([x + 8, H - rnd.uniform(20, H * 0.4), x + 36, H], fill=(60, 120, 255))
            elif kind == 1:
                d.ellipse([W * 0.3, H * 0.15, W * 0.7, H * 0.75], fill=(240, 200, 170))
                d.rectangle([W * 0.25, H * 0.7, W * 0.75, H], fill=(60, 70, 120))
            else:
                for k in range(6):
                    d.rounded_rectangle([20, 20 + k * (H - 40) / 6, W - 20, 20 + (k + 0.8) * (H - 40) / 6], 12, fill=(40, 50, 70))
                    d.ellipse([30, 26 + k * (H - 40) / 6, 30 + (H - 40) / 6 * 0.6, 26 + (k + 0.6) * (H - 40) / 6], fill=(168, 255, 62))
            d.rounded_rectangle([W - 150, 16, W - 16, 60], 10, fill=(230, 30, 50))
            d.rectangle([W - 136, 30, W - 120, 46], fill=(255, 255, 255))
        return ptex('bc%d' % seed, 480, 270, draw)
    for i in range(3):
        for j in range(3):
            framed(0.35 + i * 0.5, WALL_Y - 0.04, 0.65 + j * 0.3, 0.47, 0.265, bc(i * 3 + j), frame='#050607', power=2.2)
    # ON AIR
    ox, oz = at(0.84, 0.22, WALL_Y)
    box((ox, WALL_Y - 0.04, oz), (0.42, 0.03, 0.14), mat('onairb', '#1a0a0c', 0.4), bevel=0.01)
    text('ON AIR', (ox, WALL_Y - 0.06, oz), 0.08, glow('onair', '#ff2a3a', 14), width=0.36, height=0.1, extrude=0.004)
    # podcast desk with two mics
    dk = mat('pdesk', '#2a2d33', 0.35, 0.4)
    box((-0.1, 1.15, 0.3), (1.4, 0.45, 0.03), dk, bevel=0.008)
    box((-0.1, 1.15, 0.15), (1.3, 0.4, 0.29), mat('pdeskf', '#191b1f', 0.5), bevel=0.01)
    box((-0.1, 0.94, 0.04), (1.3, 0.01, 0.01), glow('kick', A, 7))
    blk = mat('mic_stand', '#15171b', 0.3, 0.7)
    for x in (-0.55, 0.4):
        tube((x, 1.25, 0.32), (x, 1.25, 0.5), 0.006, blk)
        tube((x, 1.25, 0.5), (x, 1.05, 0.52), 0.006, blk)
        put(M_cyl(0.025, 0.11, 24), (x, 1.0, 0.52), mat('dyn', '#1b1c20', 0.4, 0.5), rot=(80, 0, 0))
        put(M_torus(0.05, 0.012, 32, 10), (x + 0.12, 1.2, 0.34), mat('hp', '#101114', 0.5), rot=(70, 0, 30))
        box((x + 0.18, 1.12, 0.32), (0.12, 0.08, 0.01), mat('tab', '#0c0d0f', 0.2), rot=(0, 0, -10))
    # ring light, hero right
    hx, hz = at(0.86, 0.36, 0.5)
    tube((hx, 0.5, FLOOR), (hx, 0.5, hz - 0.12), 0.007, blk)
    for a in (90, 210, 330):
        tube((hx, 0.5, FLOOR + 0.01), (hx + 0.1 * math.cos(math.radians(a)), 0.5 + 0.1 * math.sin(math.radians(a)), FLOOR), 0.006, blk)
    put(M_torus(0.12, 0.014, 64, 12), (hx, 0.5, hz), glow('ring_l', '#f4fbff', 12), rot=(90, 0, 25))
    box((hx, 0.48, hz), (0.05, 0.008, 0.09), mat('phone', '#0d0e10', 0.3, 0.3), rot=(0, 0, 25))
    light('AREA', (hx, 0.45, hz), '#ffffff', 25, target=(0, 0, 0.6), size=0.2)
    light('AREA', (0, 0.6, 2.8), '#e8f4ff', 140, target=(0, 0.9, 0), size=2.2, size_y=1.4)
    light('SPOT', (-1.3, 2.4, 2.4), A, 130, target=(-0.7, 3.2, 1.2), spot=60, size=0.05)
    light('AREA', (0, -1.8, 1.4), '#ffffff', 40, target=(0, 1.0, 0.5), size=1.4)
    box((0, WALL_Y - 0.06, 2.3), (3.4, 0.012, 0.012), glow('lline', A, 10))


# ---- Dijital Oyun Tasarımı (and the generic lobby): gaming lab
def gaming_room(A, sign_text, lobby=False):
    stage(A, floor_col='#161b26', grout='#0b0e15', wall_col='#111622', floor_rough=(0.06, 0.28))
    if lobby:
        x0, z0 = at(0.5, 0.215, WALL_Y)
        t = text(sign_text, (x0, WALL_Y - 0.06, z0), 0.4, glow('lobbysign', A, 16), width=1.3, height=0.26, extrude=0.012)
        bpy.context.view_layer.update()
        neon_frame(x0, WALL_Y - 0.05, z0, t.dimensions.x + 0.16, t.dimensions.y + 0.12, glow('sframe', '#ff4fd8', 12), 0.01)
    else:
        sign_block(sign_text, A, -1, backing='#0c111c')
    # big wall screen with a controller glyph, right
    def glyph(im, d):
        W, H = im.size
        for y in range(H):
            t = y / H
            d.line([0, y, W, y], fill=(int(10 + 30 * t), int(20 + 40 * t), int(60 + 120 * t)))
        cx, cy = W / 2, H / 2
        d.rounded_rectangle([cx - 170, cy - 70, cx + 170, cy + 70], 70, outline=(120, 200, 255), width=10)
        d.line([cx - 110, cy, cx - 50, cy], fill=(120, 200, 255), width=10)
        d.line([cx - 80, cy - 30, cx - 80, cy + 30], fill=(120, 200, 255), width=10)
        for dx, dy in ((80, -20), (110, 10), (50, 10), (80, 40)):
            d.ellipse([cx + dx - 12, cy + dy - 12, cx + dx + 12, cy + dy + 12], outline=(255, 120, 200), width=6)
    framed(0.72, WALL_Y - 0.05, 1.42, 0.86, 0.5, ptex('glyph', 768, 448, glyph), frame='#05070b', power=2.4)
    # desks with monitors
    dk = mat('gdesk', '#1b202b', 0.35, 0.4)
    for sx, y in ((-1, 1.25), (1, 1.6)):
        x = sx * 0.62
        box((x, y, 0.3), (0.7, 0.34, 0.025), dk, bevel=0.006)
        for dx in (-0.32, 0.32):
            box((x + dx, y, 0.15), (0.025, 0.3, 0.3), dk)
        box((x, y - 0.17, 0.27), (0.7, 0.008, 0.008), glow('dled', A, 9))
        for k, dx in enumerate((-0.2, 0.0, 0.2)):
            desk_monitor(x + dx, y + 0.06, 0.315, 0.18, 0.11, art_tex('gm%d%d' % (sx + 1, k), 40 + k * 3 + sx, 384, 224, 'game'), power=2.0, rotz=(-14 if dx < 0 else 14 if dx > 0 else 0))
        chair_gaming(x + 0.05, y - 0.3, 180 + sx * 10, A)
    if lobby:
        # arcade cabinet at the back right
        cab = mat('arc', '#141826', 0.4, 0.3)
        for ax, ay, c in ((1.15, 2.5, '#ff4fd8'), (-1.15, 2.4, '#3dd6ff')):
            box((ax, ay, 0.35), (0.3, 0.3, 0.8), cab, bevel=0.01)
            framed(ax, ay - 0.16, 0.58, 0.22, 0.17, art_tex('arc%d' % int(ax * 10), 50 + int(ax * 10), 384, 300, 'game'), frame='#05070b', power=2.5)
            box((ax, ay - 0.16, 0.85), (0.3, 0.02, 0.08), glow('marq' + c, c, 8))
    for x in (-1.2, 1.2):
        box((x, WALL_Y - 0.07, 1.4), (0.014, 0.014, 2.8), glow('vbar', A, 10))
    hexm = [glow('hex1', A, 9), glow('hex2', '#ff4fd8', 9), glow('hex3', '#9a5cff', 9)]
    for k, (hx_, hz_) in enumerate(((-0.95, 0.75), (-0.78, 0.66), (-0.78, 0.84), (-1.12, 0.84), (0.9, 0.62), (1.07, 0.71))):
        put(M_torus(0.075, 0.006, 6, 6), (hx_, WALL_Y - 0.06, hz_), hexm[k % 3], rot=(90, 0, 30))
    tw = mat('tower', '#0d1018', 0.3, 0.5)
    for sx in (-1, 1):
        box((sx * 1.02, 1.5 + (0.35 if sx > 0 else 0), 0.21), (0.12, 0.26, 0.42), tw, bevel=0.008)
        box((sx * 1.02 - sx * 0.061, 1.5 + (0.35 if sx > 0 else 0), 0.21), (0.004, 0.22, 0.38), glow('rgb' + str(sx), '#ff4fd8' if sx < 0 else A, 3))
    plant(1.12, 0.8, 1.3, pot='#1b202b')
    light('AREA', (0, 0.6, 2.8), '#cfe0ff', 140, target=(0, 0.9, 0), size=2.2, size_y=1.4)
    light('SPOT', (-1.3, 2.4, 2.4), A, 150, target=(-0.7, 3.2, 1.2), spot=60, size=0.05)
    light('SPOT', (1.3, 2.4, 2.4), '#9a5cff', 110, target=(0.7, 3.2, 1.0), spot=60, size=0.05)
    light('AREA', (0, -1.8, 1.4), '#ffffff', 40, target=(0, 1.0, 0.5), size=1.4)
    box((0, WALL_Y - 0.06, 2.35), (3.4, 0.012, 0.012), glow('bline', A, 10))


@room('oyun', 'DİJİTAL OYUN\nTASARIMI', '#2f7bff')
def room_oyun(A):
    gaming_room(A, 'DİJİTAL\nOYUN\nTASARIMI')


@room('lobi', 'ARUGAME', '#3d8bff')
def room_lobi(A):
    gaming_room(A, 'ARUGAME', lobby=True)


# ---- Görsel İletişim Tasarımı: poster wall, big 3D letters, swatches
@room('gorsel', 'GÖRSEL İLETİŞİM\nTASARIMI', '#ff3fa4')
def room_gorsel(A):
    wall = mat('gwall', '#e9e9ec', 0.85)
    stage(A, floor_col='#2a2b30', grout='#1a1b1f', wall=wall, floor_rough=(0.08, 0.3), tile=0.7)
    plaque('GÖRSEL\nİLETİŞİM\nTASARIMI', A, '#1a1a1f')
    for i in range(4):
        for j in range(3):
            framed(0.28 + i * 0.36, WALL_Y - 0.03, 0.62 + j * 0.46, 0.3, 0.4, art_tex('gp%d%d' % (i, j), 60 + i * 3 + j, 300, 400, 'poster'), frame='#111114')
    # big letters, hero
    hx, hz = at(0.84, 0.42, 0.7)
    text('Aa', (hx, 0.7, hz - 0.05), 0.42, mat('letter', A, 0.3, coat=0.8), rot=(90, 0, -18), extrude=0.06, font=FONT, align='CENTER', bevel=0.004)
    for k, (c, dx) in enumerate((('#00b7ff', -0.12), ('#ff3fa4', 0.0), ('#ffd400', 0.12))):
        put(M_cyl(0.12, 0.01, 48), (-0.9 + dx, WALL_Y - 0.02 - k * 0.004, 0.62 + (0.08 if k == 1 else 0)), mat('cm' + c, c, 0.5), rot=(90, 0, 0))
    framed(-0.55, WALL_Y - 0.03, 0.42, 0.26, 0.34, art_tex('gp_l1', 90, 300, 400, 'poster'), frame='#111114')
    framed(-1.15, WALL_Y - 0.03, 1.0, 0.26, 0.34, art_tex('gp_l2', 91, 300, 400, 'poster'), frame='#111114')
    dk = mat('gdesk2', '#f4f4f2', 0.4)
    box((-0.55, 1.2, 0.3), (0.62, 0.34, 0.025), dk)
    for dx in (-0.29, 0.29):
        box((-0.55 + dx, 1.2, 0.15), (0.025, 0.3, 0.3), mat('tleg', '#2b2d31', 0.4, 0.7))
    desk_monitor(-0.55, 1.26, 0.315, 0.34, 0.2, art_tex('layout', 71, 512, 300, 'poster'), power=1.8)
    rnd = random.Random(6)
    fan = ['#ff3fa4', '#00b7ff', '#ffd400', '#111111', '#ff7a1a', '#7a3fff', '#2ecc71']
    for k, c in enumerate(fan):
        box((-0.28, 1.1, 0.32), (0.025, 0.12, 0.004), mat('sw' + c, c, 0.5), rot=(0, 0, -40 + k * 12))
    for c, z in (('#00b7ff', 2.15), ('#ff3fa4', 2.25), ('#ffd400', 2.35)):
        box((0, WALL_Y - 0.06, z), (3.4, 0.012, 0.012), glow('cmyk' + c, c, 8))
    plant(1.15, 1.2, 1.4, pot='#111114')
    light('AREA', (0, 0.8, 2.8), '#ffffff', 280, target=(0, 1.0, 0), size=2.4, size_y=1.8)
    light('AREA', (-2.3, 0.6, 1.3), '#f2f0ff', 100, target=(0, 1.2, 0.6), size=1.2, size_y=1.6)
    light('SPOT', (hx - 0.4, -0.2, 2.0), '#ffffff', 70, target=(hx, 0.7, hz), spot=35, size=0.04)


# ------------------------------------------------------------------ main
def main(argv):
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('--room', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--w', type=int, default=1200)
    ap.add_argument('--h', type=int, default=2000)
    ap.add_argument('--samples', type=int, default=128)
    ap.add_argument('--chibi')
    ap.add_argument('--cam')
    ap.add_argument('--nodof', action='store_true')
    ap.add_argument('--blend')
    a = ap.parse_args(argv)
    global TEX
    TEX = os.path.join(os.path.dirname(os.path.abspath(a.out)), 'tex')
    os.makedirs(TEX, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    R = ROOMS[a.room]
    random.seed(a.room)
    t = time.time()
    R['build'](R['accent'])
    camera(a.w, a.h, not a.nodof)
    render_setup(a.samples, **R.get('look', {}))
    if a.chibi:
        chibi(a.chibi)
    if a.cam:
        with open(a.cam, 'w') as f:
            json.dump(cam_json(a.w, a.h), f, indent=1)
    if a.blend:
        bpy.ops.wm.save_as_mainfile(filepath=a.blend)
    sc = bpy.context.scene
    sc.render.image_settings.file_format = 'PNG'
    sc.render.image_settings.color_depth = '8'
    sc.render.filepath = a.out
    print('built in', round(time.time() - t, 1), 's; objects', len(bpy.data.objects))
    t = time.time()
    bpy.ops.render.render(write_still=True)
    print('rendered', a.room, a.w, 'x', a.h, 'in', round(time.time() - t, 1), 's')


if __name__ == '__main__':
    main(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:])
