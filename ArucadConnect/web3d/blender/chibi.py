"""Arugame chibi character, built procedurally with Blender's Python API (bpy 5.3, headless).

    PYTHONPATH=<dir with the bpy module> python3 chibi.py out/chibi_raw.glb [out/chibi.blend]

Everything is generated from code: head and face, hair styles, tops, bottoms, shoes, a rig,
skin weights and baked per-vertex ambient occlusion. Art direction and budgets: BRIEF.md.
Blender is Z up with the character facing -Y; the glTF exporter turns that into Y up, facing +Z.
Units are metres for a character about 1 m tall. Front view: +X is on the viewer's right.
"""
import sys, math, random
import bpy, bmesh
from mathutils import Vector as V, Matrix, Quaternion
from mathutils.bvhtree import BVHTree

ARGS = [a for a in sys.argv[1:] if not a.startswith('-')]
OUT = ARGS[0] if ARGS else 'chibi_raw.glb'
BLEND = ARGS[1] if len(ARGS) > 1 else None

bpy.ops.wm.read_factory_settings(use_empty=True)
SC = bpy.context.scene


def collection(name, parent=None):
    c = bpy.data.collections.new(name)
    (parent or SC.collection).children.link(c)
    return c


COL = collection('COL_Chibi')
C_RIG, C_BODY, C_FACE, C_HAIR, C_TOP, C_BOT, C_SHOE = (collection(n, COL) for n in
    ('COL_Rig', 'COL_Body', 'COL_Face', 'COL_Hair', 'COL_Top', 'COL_Bottom', 'COL_Shoes'))

# ---------------------------------------------------------------- materials


def lin(h):
    h = h.lstrip('#')
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple((x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4) for x in c) + (1.0,)


MATS = {}


def mat(name, hexc, rough=0.8, emit=None, strength=1.0, alpha=1.0, double=False):
    m = bpy.data.materials.new(name)
    if getattr(m, 'node_tree', None) is None:
        m.use_nodes = True
    nt = m.node_tree
    b = next((n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if b is None:
        b = nt.nodes.new('ShaderNodeBsdfPrincipled')
        o = next((n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL'), None) or nt.nodes.new('ShaderNodeOutputMaterial')
        nt.links.new(b.outputs['BSDF'], o.inputs['Surface'])
    b.inputs['Base Color'].default_value = lin(hexc)
    b.inputs['Roughness'].default_value = rough
    b.inputs['Metallic'].default_value = 0.0
    if emit:
        b.inputs['Emission Color'].default_value = lin(emit)
        b.inputs['Emission Strength'].default_value = strength
    if alpha < 1:
        b.inputs['Alpha'].default_value = alpha
        if hasattr(m, 'surface_render_method'):
            m.surface_render_method = 'BLENDED'
    m.use_backface_culling = not double
    MATS[name] = m
    return m


# Defaults follow the reference; the app recolours Skin, Hair, Brow, Iris, Top, Bottom, Shoe ... per character.
mat('Skin', '#f3cdb0', 0.55)
mat('Hair', '#1b1715', 0.45)
mat('Brow', '#1b1715', 0.6, double=True)
mat('EyeWhite', '#f6f3f0', 0.3, double=True)
mat('Iris', '#7a4a2c', 0.25, double=True)       # COLOR_0 darkens the top and the rim
mat('Pupil', '#120b08', 0.25, double=True)
mat('Shine', '#ffffff', 0.3, emit='#ffffff', strength=1.5, double=True)
mat('Line', '#1d1412', 0.6, double=True)         # upper lid, lashes
mat('LidLow', '#a27060', 0.6, double=True)
mat('Mouth', '#a65b4f', 0.6, double=True)
mat('Blush', '#f39a94', 0.7, alpha=0.35, double=True)
mat('Top', '#1b1b20', 0.88)
mat('TopTrim', '#e9e8e3', 0.45)                  # aglets, zips, prints
mat('Under', '#f2f1ec', 0.8)                     # tee collar under a hoodie
mat('Bottom', '#1c1c21', 0.86)
mat('Shoe', '#f2f2f0', 0.6)
mat('Sole', '#dcdcd8', 0.7)
mat('Lace', '#ecebe8', 0.7)
mat('Logo', '#2b2b31', 0.5)
mat('Sock', '#f4f4f2', 0.85)
mat('Tie', '#e2557a', 0.5)                       # hair tie
mat('Zip', '#c9ccd2', 0.35)                      # zipper

# ---------------------------------------------------------------- mesh helpers


def to_obj(name, bm, mats, coll, smooth=True, recalc=True):
    if recalc:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for m in mats:
        me.materials.append(MATS[m])
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    if smooth:
        me.shade_smooth()
    return ob


def subsurf(ob, levels=1):
    md = ob.modifiers.new('Subsurf', 'SUBSURF')
    md.levels = levels
    md.render_levels = levels
    return md


def quad_sphere(bm, cuts=7):
    """Equal-angle cube sphere: an all-quad unit sphere."""
    bmesh.ops.create_cube(bm, size=2.0)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=cuts, use_grid_fill=True)
    for v in bm.verts:
        c = v.co
        v.co = V((math.tan(c.x * math.pi / 4), math.tan(c.y * math.pi / 4), math.tan(c.z * math.pi / 4))).normalized()
    return bm


def spow(x, e):
    return math.copysign(abs(x) ** e, x)


def blob(bm, center, r, cuts=3, rot=None, ex=1.0, ey=1.0, ez=1.0, shape=None):
    """Ellipsoid (or superellipsoid when e < 1) appended to bm. shape(p) may reshape the unit point first."""
    tmp = bmesh.new()
    quad_sphere(tmp, cuts)
    R = rot.to_matrix() if rot else Matrix.Identity(3)
    for v in tmp.verts:
        p = v.co
        if shape:
            p = shape(p)
        q = V((spow(p.x, ex) * r[0], spow(p.y, ey) * r[1], spow(p.z, ez) * r[2]))
        v.co = center + R @ q
    merge(bm, tmp)


def merge(bm, other):
    me = bpy.data.meshes.new('_tmp')
    other.to_mesh(me)
    other.free()
    bm.from_mesh(me)
    bpy.data.meshes.remove(me)


def superring(cx, cy, z, a, b, n, seg):
    pts = []
    for i in range(seg):
        th = 2 * math.pi * i / seg
        pts.append(V((cx + a * spow(math.cos(th), 2 / n), cy + b * spow(math.sin(th), 2 / n), z)))
    return pts


def loft(bm, rings, cap0=True, cap1=True):
    vs = [[bm.verts.new(p) for p in ring] for ring in rings]
    seg = len(rings[0])
    for k in range(len(vs) - 1):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((vs[k][i], vs[k][j], vs[k + 1][j], vs[k + 1][i]))
    if cap0:
        fan(bm, vs[0], True)
    if cap1:
        fan(bm, vs[-1], False)
    return vs


def fan(bm, ring, reverse, center=None):
    c = center if center is not None else sum((v.co for v in ring), V()) / len(ring)
    cv = bm.verts.new(c)
    n = len(ring)
    faces = []
    for i in range(n):
        a, b = ring[i], ring[(i + 1) % n]
        faces.append(bm.faces.new((b, a, cv) if reverse else (a, b, cv)))
    return faces


def frames(path, up):
    n = len(path)
    T = [(path[min(i + 1, n - 1)] - path[max(i - 1, 0)]).normalized() for i in range(n)]
    N = []
    for i in range(n):
        u = up(i, path[i]) if callable(up) else up
        w = u - T[i] * u.dot(T[i])
        if w.length < 1e-7:
            w = N[-1].copy() if N else V((0, 0, 1))
        N.append(w.normalized())
    B = [T[i].cross(N[i]).normalized() for i in range(n)]
    return T, N, B


def sweep(bm, path, w, t, seg=8, up=V((0, -1, 0)), cap0=True, cap1=True, tip=False, lens=0.0, uv=False):
    """Tube along `path`; sections with half-width w[i] along B and half-thickness t[i] along N.
    lens > 0 thins the section towards its side edges (an eye-shaped ribbon, for hair locks).
    uv=True adds metric UVs: u runs around the section (across a lock), v along the path. The hair
    shader stretches its highlight along u, so highlights run across the locks like on real hair."""
    T, N, B = frames(path, up)
    n = len(path)
    vs = []
    for i, p in enumerate(path):
        vs.append([bm.verts.new(p + B[i] * (w[i] * math.cos(2 * math.pi * k / seg)) + N[i] * (t[i] * spow(math.sin(2 * math.pi * k / seg), 1 + lens)))
                   for k in range(seg)])
    L = bm.loops.layers.uv.verify() if uv else None
    per = 2 * math.pi * math.sqrt((sum(w) / n) ** 2 / 2 + (sum(t) / n) ** 2 / 2)       # mean perimeter: u in metres
    arc = [0.0]
    for i in range(1, n):
        arc.append(arc[-1] + (path[i] - path[i - 1]).length)

    def setuv(f, coords):
        if L is not None:
            for lp, (a, b) in zip(f.loops, coords):
                lp[L].uv = (a * per, b)
    for i in range(n - 1):
        for k in range(seg):
            j = (k + 1) % seg
            f = bm.faces.new((vs[i][k], vs[i][j], vs[i + 1][j], vs[i + 1][k]))
            setuv(f, ((k / seg, arc[i]), ((k + 1) / seg, arc[i]), ((k + 1) / seg, arc[i + 1]), (k / seg, arc[i + 1])))
    if cap0:
        for k, f in enumerate(fan(bm, vs[0], False)):
            setuv(f, ((k / seg, arc[0]), ((k + 1) / seg, arc[0]), ((k + 0.5) / seg, arc[0] - 0.002)))
    if tip:
        tv = bm.verts.new(path[-1] + T[-1] * (0.7 * max(w[-1], t[-1]) + 0.002))
        for k in range(seg):
            f = bm.faces.new((vs[-1][k], vs[-1][(k + 1) % seg], tv))
            setuv(f, ((k / seg, arc[-1]), ((k + 1) / seg, arc[-1]), ((k + 0.5) / seg, arc[-1] + 0.004)))
    elif cap1:
        for k, f in enumerate(fan(bm, vs[-1], True)):
            setuv(f, (((k + 1) / seg, arc[-1]), (k / seg, arc[-1]), ((k + 0.5) / seg, arc[-1] + 0.002)))
    return vs


def bez(p0, p1, p2, p3, n):
    out = []
    for i in range(n):
        u = i / (n - 1)
        out.append(p0 * (1 - u) ** 3 + p1 * (3 * u * (1 - u) ** 2) + p2 * (3 * u * u * (1 - u)) + p3 * u ** 3)
    return out


def smooth01(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3 - 2 * x)


def bvh_of(obs):
    """BVH over the evaluated (modifier-applied) meshes of `obs`, in world space."""
    dg = bpy.context.evaluated_depsgraph_get()
    verts, polys = [], []
    for ob in obs:
        ev = ob.evaluated_get(dg)
        me = ev.to_mesh()
        off = len(verts)
        M = ob.matrix_world
        verts += [M @ v.co for v in me.vertices]
        polys += [[off + i for i in p.vertices] for p in me.polygons]
        ev.to_mesh_clear()
    return BVHTree.FromPolygons(verts, polys)


def mirror(p, s):
    return V((s * p.x, p.y, p.z))


# ---------------------------------------------------------------- proportions (measured from the reference)
HC = V((0.0, 0.006, 0.800))          # head centre; chin ~0.66, skull top ~0.94, hair top ~0.98
HR = V((0.136, 0.128, 0.146))
EX, EZ = 0.052, 0.757                 # eye centre (x is per side)
EHW, ETOP, EBOT = 0.0290, 0.0210, 0.0185
IRX, IRZ = 0.0175, 0.0205             # iris radii
SHOULDER = V((0.090, 0.004, 0.604))
ELBOW = V((0.121, 0.012, 0.521))
WRIST = V((0.128, -0.004, 0.432))
HIP = V((0.050, 0.0, 0.352))
KNEE = V((0.060, -0.004, 0.210))
ANKLE = V((0.068, 0.004, 0.078))


def head_point(p):
    """Unit-sphere point -> chibi head surface (round cranium, full baby cheeks, small rounded chin).
    Below the eyes the face stays full: the cheeks widen the lower face, the jaw narrows late and gently
    (a soft U from the front, never a V), and the lower face is carried forward so the mouth and chin sit
    nearly under the nose instead of sloping back towards the neck (a plain sphere recedes there)."""
    x, y, z = p
    if z < -0.20:                                 # jaw: late, gentle narrowing
        x *= 1 - 0.10 * smooth01((-0.20 - z) / 0.72)
    x *= 1 + 0.10 * math.exp(-((z + 0.62) / 0.22) ** 2) * smooth01((0.6 - y) / 0.6)    # full lower cheeks
    if y < 0:
        wy = smooth01(-y / 0.35) * smooth01(1 - abs(x) / 0.85)                          # front, fading to the sides
        y -= wy * (0.18 * smooth01((-0.30 - z) / 0.55) + 0.05 * math.exp(-((z + 0.90) / 0.08) ** 2))
        y *= 0.90                                 # flatter face plane, full cheeks low on the face
        ck = math.exp(-((z + 0.46) / 0.30) ** 2) * math.exp(-((abs(x) - 0.62) / 0.34) ** 2)
        x *= 1 + 0.06 * ck
        y *= 1 + 0.06 * ck
    else:
        y *= 1.06                                 # rounder back of the skull
    if z > 0.55:
        z = 0.55 + (z - 0.55) * 0.92
    return V((HC.x + x * HR.x, HC.y + y * HR.y, HC.z + z * HR.z))


def hit_front(bvh, x, z):
    loc, nrm, _, _ = bvh.ray_cast(V((x, -0.6, z)), V((0, 1, 0)), 1.2)
    return (loc, nrm) if loc is not None else (V((x, -0.10, z)), V((0, -1, 0)))


def hit_side(bvh, s, y, z):
    loc, nrm, _, _ = bvh.ray_cast(V((s * 0.6, y, z)), V((-s, 0, 0)), 1.2)
    return (loc, nrm) if loc is not None else (V((s * 0.12, y, z)), V((s, 0, 0)))


# ---------------------------------------------------------------- head
def build_head():
    bm = bmesh.new()
    quad_sphere(bm, 8)
    for v in bm.verts:
        v.co = head_point(v.co)
    head = to_obj('Skin_head', bm, ['Skin'], C_BODY)
    subsurf(head, 1)
    bvh = bvh_of([head])
    bm = bmesh.new()
    for s in (1, -1):                              # ears: big, flared, top at eye level, a rim around a hollow
        loc, nrm = hit_side(bvh, s, 0.016, 0.738)
        rot = Quaternion(V((0, 0, 1)), -s * 0.52) @ Quaternion(V((0, 1, 0)), s * 0.10)   # face turned forward
        c = loc + nrm * 0.0015 + V((0, 0.004, 0))
        blob(bm, c, (0.0105, 0.021, 0.031), 3, rot,
             shape=lambda p: V((p.x * (0.45 if p.x * s < 0 else 1.0) - s * 0.35 * max(0.0, 1 - (p.y * p.y + p.z * p.z) * 1.6), p.y, p.z)))
    ears = to_obj('Skin_ears', bm, ['Skin'], C_BODY)
    subsurf(ears, 1)
    bm = bmesh.new()
    loc, nrm = hit_front(bvh, 0.0, 0.727)
    blob(bm, loc + nrm * 0.0005 + V((0, 0, 0.001)), (0.0075, 0.0055, 0.0065), 2)
    nose = to_obj('Skin_nose', bm, ['Skin'], C_BODY)
    subsurf(nose, 1)
    bm = bmesh.new()
    loft(bm, [superring(0, 0.010, z, r, r * 0.95, 2.0, 16) for z, r in ((0.605, 0.036), (0.650, 0.034), (0.705, 0.033))])
    neck = to_obj('Skin_neck', bm, ['Skin'], C_BODY)
    return head, ears, nose, neck, bvh


# ---------------------------------------------------------------- face decals (front-projected onto the head)
class Decal:
    def __init__(self, bvh):
        self.bvh = bvh

    def place(self, x, z, off):
        loc, nrm = hit_front(self.bvh, x, z)
        return loc + nrm * off

    def disc(self, bm, rings, off, center):
        """Convex shape from concentric rings (outer -> inner, CCW from the front) and a centre point."""
        vs = [[bm.verts.new(self.place(x, z, off)) for x, z in ring] for ring in rings]
        n = len(rings[0])
        for k in range(len(vs) - 1):
            for i in range(n):
                j = (i + 1) % n
                bm.faces.new((vs[k][i], vs[k][j], vs[k + 1][j], vs[k + 1][i]))
        cv = bm.verts.new(self.place(center[0], center[1], off))
        for i in range(n):
            bm.faces.new((vs[-1][i], vs[-1][(i + 1) % n], cv))
        return vs

    def stroke(self, bm, pts, left, right, off):
        """Strip along a 2D polyline; left(t)/right(t) are widths each side of the travel direction."""
        m = len(pts)
        L, R = [], []
        for i, (x, z) in enumerate(pts):
            a, b = pts[max(i - 1, 0)], pts[min(i + 1, m - 1)]
            dx, dz = b[0] - a[0], b[1] - a[1]
            ln = math.hypot(dx, dz) or 1.0
            nx, nz = -dz / ln, dx / ln
            t = i / (m - 1)
            tl, tr = max(left(t), 0.00015), max(right(t), 0.00015)
            L.append(bm.verts.new(self.place(x + nx * tl, z + nz * tl, off)))
            R.append(bm.verts.new(self.place(x - nx * tr, z - nz * tr, off)))
        for i in range(m - 1):
            bm.faces.new((R[i], R[i + 1], L[i + 1], L[i]))   # CCW from the front for any travel direction

    def band(self, bm, low, high, off):
        """Filled strip between two 2D polylines of equal length (a lash line hugging the eye opening)."""
        a = [bm.verts.new(self.place(x, z, off)) for x, z in low]
        b = [bm.verts.new(self.place(x, z, off)) for x, z in high]
        for i in range(len(low) - 1):
            ccw = (low[i + 1][0] - low[i][0]) * (high[i][1] - low[i][1]) - (low[i + 1][1] - low[i][1]) * (high[i][0] - low[i][0]) > 0
            bm.faces.new((a[i], a[i + 1], b[i + 1], b[i]) if ccw else (a[i + 1], a[i], b[i], b[i + 1]))


def ellipse2d(cx, cz, rx, rz, n=24):
    return [(cx + rx * math.cos(2 * math.pi * i / n), cz + rz * math.sin(2 * math.pi * i / n)) for i in range(n)]


def scale2d(ring, c, k):
    return [(c[0] + (x - c[0]) * k, c[1] + (z - c[1]) * k) for x, z in ring]


def eye_bounds(s, x):
    """Top and bottom of the eye opening at world x (almond, outer corner slightly raised)."""
    u = max(-0.999, min(0.999, (x - s * EX) / EHW))
    a = math.acos(u)
    tilt = 0.0015 * u * s
    return EZ + ETOP * math.sin(a) ** 0.8 + tilt, EZ - EBOT * math.sin(a) ** 1.1 + tilt


def eye_outline(s, n=32):
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        x = s * EX + EHW * math.cos(a)
        top, bot = eye_bounds(s, x)
        if abs(math.sin(a)) < 1e-6:
            pts.append((x, EZ + 0.0015 * math.cos(a) * s))
        else:
            pts.append((x, top if math.sin(a) > 0 else bot))
    return pts


def clip_eye(s, ring, margin=0.0004):
    out = []
    for x, z in ring:
        x = max(s * EX - EHW + margin, min(s * EX + EHW - margin, x))
        top, bot = eye_bounds(s, x)
        out.append((x, max(bot + margin, min(top - margin, z))))
    return out


def build_face(bvh):
    D = Decal(bvh)
    bw, bi, bp, bs, bl, bll = (bmesh.new() for _ in range(6))
    for s in (1, -1):
        cx = s * EX
        outline = eye_outline(s)
        D.disc(bw, [outline, scale2d(outline, (cx, EZ), 0.55)], 0.0008, (cx, EZ))
        ic = (cx - s * 0.0015, EZ - 0.0015)                          # looks very slightly inwards
        ir = ellipse2d(ic[0], ic[1], IRX, IRZ, 28)
        D.disc(bi, [clip_eye(s, ir), clip_eye(s, scale2d(ir, ic, 0.78)), clip_eye(s, scale2d(ir, ic, 0.45))], 0.0014, ic)
        pc = (ic[0], ic[1] + 0.0008)
        pr = ellipse2d(pc[0], pc[1], 0.0078, 0.0098, 20)
        D.disc(bp, [clip_eye(s, pr), scale2d(clip_eye(s, pr), pc, 0.5)], 0.0019, pc)
        for hx, hz, hr in ((-0.0068, 0.0072, 0.0052), (0.0062, -0.0080, 0.0022)):   # key light: viewer's upper left
            h = (ic[0] + hx, ic[1] + hz)
            D.disc(bs, [clip_eye(s, ellipse2d(h[0], h[1], hr, hr * 1.12, 14), 0.0008)], 0.0025, h)
        # upper lash line: its lower edge hugs the top of the eye opening (slightly inside it), its upper edge is a
        # smooth arc that thickens over the outer half and runs out past the outer corner into a short, slightly
        # drooping tip, like the reference. No separate wing, so no hook at the corner.
        top = lambda u: eye_bounds(s, cx + s * EHW * u)[0]
        tip_u, tip_z = 1.17, EZ + 0.0030
        arc_end = 0.80
        low, high = [], []
        for i in range(29):
            u = -0.97 + (tip_u + 0.97) * i / 28
            if u <= 1.0:
                lz = top(u) - 0.0007 * math.sin(math.pi * min(1.0, (u + 0.97) / 1.97)) ** 0.5
            else:
                lz = top(1.0) + (tip_z - top(1.0)) * (u - 1.0) / (tip_u - 1.0)
            k = smooth01((u - arc_end) / (tip_u - arc_end))
            hz = (top(min(u, arc_end)) * (1 - k) + tip_z * k) if u > arc_end else top(u)
            th = (0.0011 + 0.0023 * smooth01((u + 0.85) / 1.25)) * (1 - smooth01((u - 0.95) / (tip_u - 0.95)) ** 1.3)
            hz = max(hz + th, lz + 0.0002)
            low.append((cx + s * EHW * u, lz))
            high.append((cx + s * EHW * u, hz))
        D.band(bl, low, high, 0.0029)
        # lower lid: faint warm line under the outer half
        pts = [(cx + s * EHW * u, eye_bounds(s, cx + s * EHW * u)[1]) for u in [0.05 + 0.9 * i / 10 for i in range(11)]]
        thin = lambda t: 0.0006 * math.sin(math.pi * t) ** 0.6
        D.stroke(bll, pts, thin, thin, 0.0022)
    to_obj('Face_eyewhite', bw, ['EyeWhite'], C_FACE, recalc=False)
    iris = to_obj('Face_iris', bi, ['Iris'], C_FACE, recalc=False)
    to_obj('Face_pupil', bp, ['Pupil'], C_FACE, recalc=False)
    to_obj('Face_shine', bs, ['Shine'], C_FACE, recalc=False)
    to_obj('Face_lids', bl, ['Line'], C_FACE, recalc=False)
    to_obj('Face_lidlow', bll, ['LidLow'], C_FACE, recalc=False)
    # iris shading in COLOR_0: shadow under the upper lid, darker rim
    me = iris.data
    ca = me.color_attributes.new('Col', 'FLOAT_COLOR', 'POINT')
    for v in me.vertices:
        s = 1 if v.co.x > 0 else -1
        icx, icz = s * EX - s * 0.0015, EZ - 0.0015
        r = math.hypot((v.co.x - icx) / IRX, (v.co.z - icz) / IRZ)
        k = (0.40 + 0.60 * smooth01((icz + 0.017 - v.co.z) / 0.024)) * (1 - 0.35 * smooth01((r - 0.72) / 0.28))
        ca.data[v.index].color = (k, k, k, 1.0)
    me.color_attributes.active_color = ca
    me.color_attributes.render_color_index = 0

    # brows (reference): thick, low, nearly straight, rising slightly outwards. A full rounded head at the
    # inner end, an even body, and a tail that thins but ends rounded, so they read as brows, not wedges.
    # Short hair strokes break up the top edge of the head the way real brow hair grows (up, then outwards).
    bm = bmesh.new()
    for s in (1, -1):
        pts = [(s * (0.0245 + 0.0545 * t), 0.7912 + 0.0056 * t + 0.0026 * math.sin(math.pi * t ** 0.85)) for t in [i / 18 for i in range(19)]]

        def half(t):
            head = math.sqrt(max(0.0, 1 - (1 - min(1.0, t / 0.11)) ** 2))
            tail = math.sqrt(max(0.0, 1 - (1 - min(1.0, (1 - t) / 0.09)) ** 2))
            return 0.0049 * (1 - 0.42 * smooth01((t - 0.45) / 0.55)) * (0.35 + 0.65 * head) * (0.45 + 0.55 * tail)
        D.stroke(bm, pts, half, half, 0.0018)
        for j in range(7):                                            # hair strokes along the head and upper edge
            t0 = 0.015 + 0.075 * j
            x0, z0 = pts[0][0] + s * 0.0545 * t0, 0.7912 + 0.0056 * t0 + 0.0026 * math.sin(math.pi * t0 ** 0.85)
            ang = math.radians(78 - 9.5 * j)                           # upright at the head, leaning outwards later
            ln = 0.0062 - 0.0003 * j
            z0 += half(t0) * (0.15 + 0.05 * j)
            hp = [(x0 + s * ln * math.cos(ang) * u, z0 + ln * math.sin(ang) * u - 0.0008 * u * u) for u in [i / 5 for i in range(6)]]
            hw = lambda u: 0.00062 * (1 - u) ** 0.8 + 0.00008
            D.stroke(bm, hp, hw, hw, 0.0019)
    to_obj('Face_brows', bm, ['Brow'], C_FACE, recalc=False)
    # mouth: small, soft line with a hint of a smile
    bm = bmesh.new()
    pts = [(-0.0125 + 0.025 * t, 0.6965 - 0.0012 * math.sin(math.pi * t)) for t in [i / 12 for i in range(13)]]
    th = lambda t: 0.0009 * math.sin(math.pi * t) ** 0.5
    D.stroke(bm, pts, th, th, 0.0012)
    to_obj('Face_mouth', bm, ['Mouth'], C_FACE, recalc=False)
    # girl extras (the app shows/hides them): outer lashes and a soft blush
    bm = bmesh.new()
    for s in (1, -1):
        for dx, dz, L, ang in ((1.00, 0.0020, 0.0080, 0.35), (0.90, 0.0080, 0.0075, 0.75), (0.74, 0.0130, 0.0060, 1.05)):
            bx = s * EX + s * EHW * dx
            bz = eye_bounds(s, bx)[0] if dx < 1 else EZ + dz
            pts = [(bx + s * L * math.cos(ang) * t, bz + L * math.sin(ang) * t + 0.0010 * math.sin(math.pi * t)) for t in [i / 6 for i in range(7)]]
            w = lambda t: 0.0011 * (1 - t) + 0.0001
            D.stroke(bm, pts, w, w, 0.0031)
    to_obj('Face_lashes', bm, ['Line'], C_FACE, recalc=False)
    bm = bmesh.new()
    for s in (1, -1):
        c = (s * 0.080, 0.729)
        e = ellipse2d(c[0], c[1], 0.0155, 0.0080, 20)
        D.disc(bm, [e, scale2d(e, c, 0.5)], 0.0009, c)
    to_obj('Face_blush', bm, ['Blush'], C_FACE, recalc=False)


# ---------------------------------------------------------------- hair
def head_dir(theta, phi):
    """Unit direction from spherical angles: theta from the top, phi 0 = front, + = character's left (+x)."""
    return V((math.sin(theta) * math.sin(phi), -math.sin(theta) * math.cos(phi), math.cos(theta)))


def on_head(theta, phi):
    return head_point(head_dir(theta, phi))


def hairline_theta(phi, front=0.32, side=-0.12, back=-0.60):
    """Polar angle of the hairline for azimuth phi: high over the forehead, at the ear tops, low at the nape."""
    c = math.cos(phi)
    hz = side + ((front - side) if c >= 0 else (side - back)) * c
    return math.acos(max(-1.0, min(1.0, hz)))


def build_cap(name, thick=0.024, cols=44, rows=12, front_k=0.45, **hl):
    """Scalp shell under the locks on a polar grid, so its edge follows the hairline smoothly.
    Thin at the hairline and over the forehead (fringe locks must stay on top of it), fuller on the crown and
    at the back. UVs run around the head (u) and down from the crown (v), so the highlight forms a ring."""
    def point(th, phi):
        p = head_dir(th, phi)
        s = head_point(p)
        edge = smooth01((hairline_theta(phi, **hl) - th) / 0.32)
        fk = front_k + (1 - front_k) * smooth01((p.y + 0.2) / 0.8)
        off = (0.004 + thick * smooth01((p.z + 0.25) / 1.1) * fk + 0.008 * max(0.0, p.y)) * (0.10 + 0.90 * edge)
        return s + (s - HC).normalized() * off
    bm = bmesh.new()
    L = bm.loops.layers.uv.verify()
    R = 0.14
    ths = [[hairline_theta(2 * math.pi * j / cols, **hl) * (k / rows) ** 0.85 for j in range(cols)] for k in range(1, rows + 1)]
    top = bm.verts.new(point(0.0, 0.0))
    grid = [[bm.verts.new(point(ths[k][j], 2 * math.pi * j / cols)) for j in range(cols)] for k in range(rows)]

    def U(j):
        return 2 * math.pi * R * j / cols

    def setuv(f, coords):
        for lp, c in zip(f.loops, coords):
            lp[L].uv = c
    for j in range(cols):                               # CCW seen from above: normals point out
        j2 = (j + 1) % cols
        f = bm.faces.new((top, grid[0][j], grid[0][j2]))
        setuv(f, ((U(j + 0.5), 0.0), (U(j), ths[0][j] * R), (U(j + 1), ths[0][j2] * R)))
    for k in range(rows - 1):
        for j in range(cols):
            j2 = (j + 1) % cols
            f = bm.faces.new((grid[k][j], grid[k + 1][j], grid[k + 1][j2], grid[k][j2]))
            setuv(f, ((U(j), ths[k][j] * R), (U(j), ths[k + 1][j] * R), (U(j + 1), ths[k + 1][j2] * R), (U(j + 1), ths[k][j2] * R)))
    return to_obj(name, bm, ['Hair'], C_HAIR, recalc=False)


class Groom:
    """Stylised locks: rounded tapered tubes that follow the scalp at a height, wave sideways and flick at the tips.
    Each lock splits into `forks` sub-clumps that share the root and part towards uneven, rounded tips, so it
    reads as a bunch of hair rather than one flat pointed blade (the 'triangle' look)."""

    def __init__(self, bvh, seed, forks=2, curl=0.0, fork_var=0.25):
        self.bvh = bvh
        self.rnd = random.Random(seed)
        self.bm = bmesh.new()
        self.forks, self.curl, self.fork_var = forks, curl, fork_var

    def near(self, p):
        loc, nrm, _, _ = self.bvh.find_nearest(p)
        return loc, nrm

    def lock(self, root, toward, length, width, thick, lift=(0.016, 0.036, 0.022), wave=0.004, waves=1.0,
             flick=0.008, gravity=0.0, steps=10, seg=7, swirl=0.0, drape=0.0, drape_out=0.15, collider=None, clear=0.012, **kw):
        """A lock that follows the scalp; with drape > 0 it then hangs freely for `drape` metres (long hair)."""
        loc, nrm = self.near(root)
        p = loc + nrm * lift[0]
        d = toward - nrm * toward.dot(nrm)
        d = d.normalized() if d.length > 1e-6 else V((0, 0, -1))
        path, norms = [p], [nrm]
        step = length / steps
        for i in range(1, steps + 1):
            u = i / steps
            loc, nrm = self.near(path[-1])
            d = d - nrm * d.dot(nrm)
            if gravity:
                d = d + (V((0, 0, -1)) + nrm * nrm.z) * gravity
            if swirl:
                d = Quaternion(nrm, swirl * step * 12) @ d
            d = d.normalized()
            q = path[-1] + d * step
            loc, nrm = self.near(q)
            h = lift[0] + (lift[1] - lift[0]) * math.sin(math.pi * min(u, 0.5)) + (lift[2] - lift[1]) * smooth01((u - 0.5) / 0.5)
            q = loc + nrm * h
            path.append(q)
            norms.append(nrm)
            d = (q - path[-2]).normalized()
        if drape > 0:
            k = max(3, int(round(drape / step)))
            for j in range(k):
                last = path[-1]
                out = V((last.x, last.y - 0.01, 0.0))
                out = out.normalized() if out.length > 1e-6 else V((0, 1, 0))
                q = last + (V((0, 0, -1)) + out * drape_out).normalized() * (drape / k)
                if collider:
                    loc, nrm, _, _ = collider.find_nearest(q)
                    if loc is not None and (q - loc).dot(nrm) < clear:
                        q = loc + nrm * clear
                path.append(q)
                norms.append(out)
        self._finish(path, norms, width, thick, wave, waves, flick, seg, **kw)

    def lock_front(self, pts2d, width, thick, lift=(0.030, 0.026, 0.010), wave=0.0, flick=0.006, seg=8, **kw):
        """A lock designed in the front view: (x, z) samples projected onto the head from the front."""
        path, norms = [], []
        n = len(pts2d)
        for i, (x, z) in enumerate(pts2d):
            u = i / (n - 1)
            loc, nrm, _, _ = self.bvh.ray_cast(V((x, -0.6, z)), V((0, 1, 0)), 1.2)
            if loc is None:
                loc, nrm = self.near(V((x, 0.0, z)))
            h = lift[0] + (lift[1] - lift[0]) * math.sin(math.pi * min(u, 0.5)) + (lift[2] - lift[1]) * smooth01((u - 0.5) / 0.5)
            path.append(loc + nrm * h)
            norms.append(nrm)
        self._finish(path, norms, width, thick, wave, 1.0, flick, seg, **kw)

    def free(self, pts, width, thick, center=None, wave=0.0, waves=1.0, flick=0.0, seg=8, **kw):
        """A lock along explicit 3D points (spikes, a ponytail). Its flat side faces away from `center`:
        a point, a list of points (one per sample) or None for the head centre."""
        n = len(pts)
        norms = []
        for i, p in enumerate(pts):
            T = (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized()
            c = center[i] if isinstance(center, list) else (center if center is not None else HC)
            o = p - c
            o = o - T * o.dot(T)
            norms.append(o.normalized() if o.length > 1e-6 else V((0, 1, 0)))
        self._finish(list(pts), norms, width, thick, wave, waves, flick, seg, **kw)

    def _finish(self, path, norms, width, thick, wave, waves, flick, seg, forks=None, curl=None, fork_var=None, soft_root=False):
        r = self.rnd
        K = self.forks if forks is None else forks
        curl = self.curl if curl is None else curl
        fv = self.fork_var if fork_var is None else fork_var
        n = len(path)
        ph = r.uniform(0, math.pi * 2)
        T = [(path[min(i + 1, n - 1)] - path[max(i - 1, 0)]).normalized() for i in range(n)]
        Bv = [T[i].cross(norms[i]).normalized() for i in range(n)]
        base = []
        for i in range(n):                                     # sideways wave + outward tip flick
            u = i / (n - 1)
            p = path[i] + Bv[i] * (wave * math.sin(2 * math.pi * waves * u + ph) * math.sin(math.pi * u) ** 0.5)
            base.append(p + norms[i] * (flick * smooth01((u - 0.55) / 0.45) ** 1.6))

        def prof(u):                                           # full body, soft rounded end (no long needle)
            return (0.80 + 0.28 * math.sin(math.pi * min(1.0, u * 1.8))) * (1 - u) ** 0.5
        for k in range(K):
            c = 0.0 if K == 1 else 2 * k / (K - 1) - 1         # -1 .. 1 across the lock
            Lk = 1.0 - fv * r.uniform(0.2, 1.0) * (0.5 + 0.5 * abs(c)) if K > 1 else 1.0
            m = max(4, int(round((n - 1) * Lk)) + 1)
            bend = curl * r.uniform(0.6, 1.0) * (c if K > 1 else r.choice((-1, 1)))
            up = thick * 0.35 * (k % 2)                        # sub-clumps at slightly different heights
            pts, nr = [], []
            for jj in range(m):
                uu = Lk * jj / (m - 1)
                f = uu * (n - 1)
                i0 = min(int(f), n - 2)
                a = f - i0
                p = base[i0].lerp(base[i0 + 1], a)
                N = norms[i0].lerp(norms[i0 + 1], a).normalized()
                B = Bv[i0].lerp(Bv[i0 + 1], a).normalized()
                spread = width * (0.5 - 0.5 / K) * c * (0.35 + 0.65 * smooth01((uu - 0.30) / 0.70))
                pts.append(p + B * (spread + bend * smooth01((uu - 0.45) / 0.55) ** 2) + N * up)
                nr.append(N)
            us = [jj / (m - 1) for jj in range(m)]
            wk = width / K ** 0.6
            w = [wk * prof(u) + 0.0005 for u in us]
            t = [thick * (1.0 - 0.06 * k) * (1 - 0.45 * u) * ((0.30 + 0.70 * smooth01(u / 0.20)) if soft_root else 1.0) + 0.0005
                 for u in us]
            sweep(self.bm, pts, w, t, seg=seg if K == 1 else max(6, seg - 2), up=lambda i, q, nr=nr: nr[i],
                  cap0=True, tip=True, lens=0.35, uv=True)

    def done(self, name):
        return to_obj(name, self.bm, ['Hair'], C_HAIR)


def hair_messy(bvh):
    """The reference: voluminous, wavy, messy locks; fringe to the brows; sides flick out; flyaways on top."""
    g = Groom(bvh, 11, forks=2, curl=0.010, fork_var=0.28)
    r = g.rnd
    whorl = on_head(0.50, math.pi)                     # crown whorl, top-back
    part = 0.022                                       # fringe parts a little to the viewer's right
    for i in range(10):                                # fringe, designed in the front view: S-curved locks to the brows
        x0 = -0.100 + 0.200 * i / 9 + r.uniform(-0.004, 0.004)
        side = 1 if x0 > part else -1
        a = min(1.0, abs(x0) / 0.1)
        z0 = 0.935 - 0.040 * a * a
        x1 = x0 + side * (0.010 + 0.022 * a) + r.uniform(-0.004, 0.004)
        z1 = 0.800 + 0.030 * a * a + r.uniform(-0.005, 0.005)
        p0, p3 = V((x0, z0, 0)), V((x1, z1, 0))
        p1, p2 = p0 + V((-side * 0.006, -0.045, 0)), p3 + V((-side * 0.012, 0.035, 0))
        pts = [(q.x, q.y) for q in bez(p0, p1, p2, p3, 11)]
        g.lock_front(pts, r.uniform(0.044, 0.052) * (1.08 - 0.15 * a), 0.009, flick=r.uniform(0.004, 0.008), curl=0.005)
    for i in range(10):                                # crown: soft locks radiating from the whorl
        ph = 2 * math.pi * (i + 0.5) / 10 + r.uniform(-0.12, 0.12)
        root = on_head(r.uniform(0.18, 0.42), ph)
        g.lock(root, (root - whorl) + V((0, -0.15, 0.05)), r.uniform(0.11, 0.14), r.uniform(0.050, 0.058), 0.012,
               lift=(0.040, 0.058, 0.046), wave=0.007, flick=r.uniform(0.002, 0.006), swirl=r.uniform(-0.3, 0.3), seg=8)
    for s in (1, -1):
        for k in range(3):                             # sideburns hugging the head over the hairline edge
            ph = s * (1.20 + 0.22 * k)
            root = on_head(1.02 + 0.08 * k, ph)
            g.lock(root, V((0, -0.25 + 0.15 * k, -1.0)), 0.075, 0.042, 0.007,
                   lift=(0.010, 0.010, 0.007), wave=0.003, flick=0.003, swirl=-s * 0.3, seg=8, forks=1)
        for k in range(5):                             # outer side locks: over the temples to eye level, flaring out
            ph = s * (1.02 + 0.17 * k + r.uniform(-0.04, 0.04))
            root = on_head(0.52 + 0.07 * k + r.uniform(-0.03, 0.03), ph)
            g.lock(root, V((s * 0.06, 0.10 + 0.10 * k, -1.0)), r.uniform(0.165, 0.185), r.uniform(0.048, 0.056), 0.011,
                   lift=(0.030, 0.036, 0.030), wave=0.006, flick=r.uniform(0.016, 0.024), swirl=-s * 0.22, seg=8, curl=0.014)
    for k in range(16):                                # back: down to the nape, curling out at the ends
        ph = math.pi * (0.58 + 0.84 * (k + 0.5) / 16) * (1 if k % 2 else -1)
        root = on_head(0.75 + 0.35 * ((k * 0.382) % 1.0), ph)
        g.lock(root, V((math.sin(ph) * 0.20, 0.20, -1.0)), r.uniform(0.15, 0.18), r.uniform(0.050, 0.058), 0.012,
               lift=(0.032, 0.044, 0.034), wave=0.007, flick=r.uniform(0.016, 0.026), swirl=r.uniform(-0.3, 0.3), seg=8)
    return [g.done('Hair_messy'), build_cap('Hair_messy_cap', 0.030, front=0.18)]


def fringe(g, n, x_span, z_root, z_tip, sweep_x, width, thick, curve=0.006, lift=(0.030, 0.026, 0.010), flick=0.005,
           tip_jit=0.004, part=None, z_tip_side=0.030, **kw):
    """A row of fringe locks designed in the front view. sweep_x > 0 sweeps away from `part` (or all to +x if part is None)."""
    r = g.rnd
    for i in range(n):
        x0 = -x_span + 2 * x_span * i / (n - 1) + r.uniform(-0.003, 0.003)
        side = (1 if x0 > part else -1) if part is not None else 1
        a = min(1.0, abs(x0) / x_span)
        z0 = z_root - 0.040 * a * a
        x1 = x0 + side * sweep_x * (0.5 + 0.7 * a) + r.uniform(-0.003, 0.003)
        z1 = z_tip + z_tip_side * a * a + r.uniform(-tip_jit, tip_jit)
        p0, p3 = V((x0, z0, 0)), V((x1, z1, 0))
        p1, p2 = p0 + V((-side * curve, -0.4 * (z0 - z1), 0)), p3 + V((-side * 2 * curve, 0.3 * (z0 - z1), 0))
        g.lock_front([(q.x, q.y) for q in bez(p0, p1, p2, p3, 11)], width * (1.08 - 0.15 * a), thick, lift=lift,
                     flick=r.uniform(0.6, 1.2) * flick, **kw)


def hair_short(bvh):
    """Neat short crop: fringe swept to one side over the hairline, short layered top, tidy sides and nape."""
    g = Groom(bvh, 21, forks=2, curl=0.004, fork_var=0.18)
    r = g.rnd
    whorl = on_head(0.45, math.pi)
    fringe(g, 10, 0.098, 0.930, 0.830, -0.030, 0.046, 0.009, curve=-0.004, lift=(0.026, 0.022, 0.012), flick=0.003,
           z_tip_side=0.020)
    for i in range(14):
        ph = 2 * math.pi * (i + 0.5) / 14 + r.uniform(-0.1, 0.1)
        root = on_head(r.uniform(0.10, 0.50), ph)
        g.lock(root, (root - whorl) + V((-0.25, -0.1, 0)), r.uniform(0.09, 0.11), 0.052, 0.010,
               lift=(0.024, 0.030, 0.022), wave=0.003, flick=0.003, seg=8)
    for s in (1, -1):
        for k in range(5):
            root = on_head(0.70 + 0.07 * k, s * (1.10 + 0.17 * k))
            g.lock(root, V((0, 0.15 + 0.1 * k, -1.0)), 0.085, 0.046, 0.008, lift=(0.016, 0.016, 0.010), wave=0.002, flick=0.002, seg=8)
    for k in range(12):
        ph = math.pi * (0.60 + 0.80 * (k + 0.5) / 12) * (1 if k % 2 else -1)
        root = on_head(0.85 + 0.30 * ((k * 0.382) % 1.0), ph)
        g.lock(root, V((math.sin(ph) * 0.1, 0.2, -1.0)), r.uniform(0.09, 0.11), 0.052, 0.009,
               lift=(0.022, 0.024, 0.014), wave=0.003, flick=0.003, seg=8)
    return [g.done('Hair_short'), build_cap('Hair_short_cap', 0.018, front=0.30)]


def hair_spiky(bvh):
    """Upright ('Dikey'): short tidy sides and nape, the top styled up and slightly back in clumped spikes,
    tallest at the front like a quiff."""
    g = Groom(bvh, 31, forks=2, curl=0.003, fork_var=0.18)
    r = g.rnd
    for s in (1, -1):                                  # sides: short and flat, combed back
        for k in range(5):
            root = on_head(0.78 + 0.08 * k, s * (1.05 + 0.18 * k))
            g.lock(root, V((0, 0.6, -0.8)), 0.080, 0.046, 0.008, lift=(0.014, 0.015, 0.009), wave=0.002, flick=0.002, seg=8)
    for k in range(12):                                # nape: short, down
        ph = math.pi * (0.58 + 0.84 * (k + 0.5) / 12) * (1 if k % 2 else -1)
        root = on_head(0.95 + 0.30 * ((k * 0.382) % 1.0), ph)
        g.lock(root, V((math.sin(ph) * 0.1, 0.25, -1.0)), r.uniform(0.085, 0.10), 0.050, 0.009,
               lift=(0.018, 0.022, 0.014), wave=0.002, flick=0.004, seg=8)
    # top: broad tufts that lie back along the scalp first and then lift off into pointed, split tips, in
    # overlapping rows (crown last, front row from the hairline itself, tallest, like a quiff). Height comes
    # from the rise off the scalp, so the mass reads as one upswept shape with a spiky edge, not as sticks.
    rows = ((0.10, 4, 6.2832), (0.36, 8, 6.2832), (0.64, 10, 4.2), (None, 9, 2.5))
    for th, cnt, span in rows:
        for j in range(cnt):
            ph = (span * (j + 0.5) / cnt) if span > 6 else (-span / 2 + span * (j + 0.5) / cnt)
            ph += r.uniform(-0.10, 0.10)
            tth = (th if th is not None else hairline_theta(ph, front=0.30) - 0.035) + r.uniform(-0.02, 0.02)
            d0 = head_dir(tth, ph)
            loc, nrm = g.near(head_point(d0))
            back = V((0, 1.0, 0.35))
            back = (back - nrm * back.dot(nrm)).normalized()
            front = max(0.0, -d0.y)
            side = abs(d0.x)
            ln = r.uniform(0.070, 0.085) + 0.030 * front
            rise = (0.040 + 0.035 * front) * (1 - 0.55 * side)
            p0 = loc + nrm * 0.006
            p1 = p0 + back * ln * 0.38 + nrm * rise * (0.12 + 0.20 * front)
            p2 = p0 + back * ln * 0.72 + nrm * rise * 0.50
            p3 = p0 + back * ln + nrm * rise + V((0, 0, 0.010 * (1 - side)))
            g.free(bez(p0, p1, p2, p3, 10), r.uniform(0.058, 0.068), 0.012, center=HC, forks=2, fork_var=0.30,
                   curl=0.008, seg=8)
    return [g.done('Hair_spiky'), build_cap('Hair_spiky_cap', 0.026, front=0.30)]


def hair_long(bvh, collider):
    """Long straight hair to below the shoulders with a soft blunt fringe."""
    g = Groom(bvh, 41, forks=2, curl=0.003, fork_var=0.15)
    r = g.rnd
    whorl = on_head(0.15, math.pi)
    fringe(g, 11, 0.098, 0.930, 0.808, 0.006, 0.042, 0.008, curve=0.002, part=0.0, tip_jit=0.003, z_tip_side=0.018, fork_var=0.08)
    for s in (1, -1):                                  # face-framing locks in front of the ears, to the collarbone
        for k in range(3):
            ph = s * (0.95 + 0.20 * k)
            root = on_head(0.45 + 0.05 * k, ph)
            g.lock(root, V((s * 0.05, -0.05 + 0.1 * k, -1.0)), 0.17, 0.050, 0.009, lift=(0.026, 0.028, 0.022),
                   wave=0.004, flick=-0.004, drape=0.15 - 0.02 * k, drape_out=0.08, collider=collider, clear=0.014, seg=8)
    for k in range(18):                                # crown to the back: over the head, then hanging down the back
        ph = math.pi * (0.40 + 0.60 * (k + 0.5) / 18) * (1 if k % 2 else -1)
        root = on_head(r.uniform(0.15, 0.55), ph)
        g.lock(root, (root - whorl) + V((0, 0.3, -0.6)), 0.24, r.uniform(0.056, 0.064), 0.011, lift=(0.030, 0.034, 0.030),
               wave=0.005, flick=0.004, drape=r.uniform(0.17, 0.21), drape_out=0.12, collider=collider, clear=0.016, steps=12, seg=8)
    for i in range(8):                                 # top locks from the parting towards the sides
        ph = 2 * math.pi * (i + 0.5) / 8
        root = on_head(0.20, ph)
        g.lock(root, (root - whorl) + V((0, 0, -0.2)), 0.12, 0.060, 0.010, lift=(0.032, 0.036, 0.034), wave=0.004, flick=0.003,
               seg=8, forks=1)
    return [g.done('Hair_long'), build_cap('Hair_long_cap', 0.026, front=0.22)]


def hair_bob(bvh, collider):
    """Chin-length bob with a blunt fringe; ends curl slightly inwards."""
    g = Groom(bvh, 51, forks=2, curl=0.0, fork_var=0.08)
    r = g.rnd
    whorl = on_head(0.15, math.pi)
    fringe(g, 11, 0.100, 0.930, 0.806, 0.004, 0.044, 0.009, curve=0.001, part=0.0, tip_jit=0.002, z_tip_side=0.014)
    for k in range(22):
        ph = math.pi * (0.30 + 0.70 * (k + 0.5) / 22) * (1 if k % 2 else -1)
        root = on_head(r.uniform(0.15, 0.45), ph)
        g.lock(root, (root - whorl) + V((0, 0.1, -0.6)), 0.20, r.uniform(0.058, 0.066), 0.012, lift=(0.032, 0.040, 0.036),
               wave=0.004, flick=-0.012, drape=0.035, drape_out=0.05, collider=collider, clear=0.016, steps=11, seg=8)
    return [g.done('Hair_bob'), build_cap('Hair_bob_cap', 0.030, front=0.22)]


def hair_ponytail(bvh, collider):
    """Hair combed back from the hairline into a high ponytail, with two loose face-framing tendrils."""
    g = Groom(bvh, 61, forks=1)
    r = g.rnd
    tie = on_head(0.95, math.pi) + V((0, 0.030, 0.0))
    for k in range(30):                                # everything combs back towards the tie, roots on the hairline
        ph = math.pi * 2 * (k + 0.5) / 30 - math.pi + r.uniform(-0.05, 0.05)
        th = hairline_theta(ph, front=0.36) + 0.03
        root = on_head(th, ph)
        g.lock(root, tie - root, (tie - root).length * 0.95, 0.044, 0.006, lift=(0.005, 0.013, 0.020), wave=0.0015,
               flick=0.0, seg=8, soft_root=True)
    for s in (1, -1):                                  # face-framing tendrils from the temples, loosely curled
        root = on_head(hairline_theta(s * 0.75, front=0.36) - 0.02, s * 0.75)
        pts = bez(root, root + V((s * 0.012, -0.012, -0.03)), root + V((s * 0.022, -0.018, -0.10)), root + V((s * 0.012, -0.012, -0.15)), 12)
        g.free(pts, 0.020, 0.005, center=[V((0, 0.0, p.z)) for p in pts], wave=0.004, waves=1.5, forks=2, fork_var=0.25, curl=0.004)
    axis = bez(tie + V((0, 0.010, 0)), tie + V((0, 0.070, 0.012)), tie + V((0, 0.095, -0.11)), tie + V((0, 0.070, -0.245)), 14)
    for k in range(12):                                # the tail: clumps around a curved axis, fanning out and back in
        a = 2 * math.pi * k / 12 + r.uniform(-0.12, 0.12)
        pts = []
        for i, c in enumerate(axis):
            u = i / (len(axis) - 1)
            Ta = (axis[min(i + 1, len(axis) - 1)] - axis[max(i - 1, 0)]).normalized()
            e1 = V((1, 0, 0))
            e2 = Ta.cross(e1).normalized()
            rad = 0.009 + 0.017 * math.sin(math.pi * min(1.0, u * 1.25)) ** 0.8
            pts.append(c + (e1 * math.cos(a) * 1.15 + e2 * math.sin(a)) * rad + V((0, 0, -0.012 * u * r.uniform(0.0, 1.0))))
        g.free(pts, r.uniform(0.030, 0.036), 0.013, center=list(axis), wave=0.004, waves=1.2, forks=2, fork_var=0.22, curl=0.006)
    core = [c + V((0, 0, -0.004)) for c in axis[:12]]          # a thick core so the tail never looks hollow
    g.free(core, 0.026, 0.018, center=[c + V((0, -0.02, 0)) for c in core], forks=1)
    tb = bmesh.new()
    ring = [tie + V((0, 0.012, 0)) + V((0.017 * math.cos(2 * math.pi * i / 16), 0.0, 0.017 * math.sin(2 * math.pi * i / 16))) for i in range(17)]
    sweep(tb, ring, [0.0065] * 17, [0.0065] * 17, seg=8, up=V((0, 1, 0)), cap0=False, cap1=False)
    band = to_obj('Hair_ponytail_tie', tb, ['Tie'], C_HAIR)
    return [g.done('Hair_ponytail'), band, build_cap('Hair_ponytail_cap', 0.010, front=0.36)]


# ---------------------------------------------------------------- hands, skin limbs (shown under tees and skirts)
def arm_path(s, a=SHOULDER, b=ELBOW, c=WRIST, n=9):
    a, b, c = mirror(a, s), mirror(b, s), mirror(c, s)
    return bez(a, a + (b - a) * 0.66, b + (c - b) * 0.34, c, n)


def build_hands():
    bm = bmesh.new()
    for s in (1, -1):
        w = mirror(WRIST, s)
        down = V((s * 0.10, -0.03, -1)).normalized()
        rot = Quaternion(V((0, 1, 0)), s * 0.10)
        blob(bm, w + down * 0.031, (0.0125, 0.0175, 0.029), 3, rot)              # palm + fingers (mitten)
        blob(bm, w + down * 0.018 + V((-s * 0.004, -0.014, 0.0)), (0.0072, 0.0072, 0.0135), 2,
             Quaternion(V((1, 0, 0)), 0.45) @ Quaternion(V((0, 1, 0)), -s * 0.35))  # thumb, forward
        blob(bm, w + down * 0.004, (0.0125, 0.0135, 0.012), 2)                  # wrist stub under the cuff
    ob = to_obj('Skin_hands', bm, ['Skin'], C_BODY)
    subsurf(ob, 1)
    return ob


def build_skin_limbs():
    bm = bmesh.new()
    for s in (1, -1):                                  # starts inside the short sleeve: its end cap used to poke out
        r = [0.027 - 0.008 * i / 8 for i in range(9)]  # of the shoulder as a pale patch
        sweep(bm, arm_path(s)[2:], r[2:], r[2:], seg=10)
    arms = to_obj('Skin_arms', bm, ['Skin'], C_BODY)
    bm = bmesh.new()
    for s in (1, -1):
        a, b, c = mirror(HIP + V((0, 0, 0.02)), s), mirror(KNEE, s), mirror(ANKLE + V((0, 0, -0.01)), s)
        r = [0.040 - 0.003 * math.sin(math.pi * i / 8) - 0.012 * (i / 8) for i in range(9)]
        sweep(bm, bez(a, a + (b - a) * 0.6, b + (c - b) * 0.4, c, 9), r, r, seg=10)
    legs = to_obj('Skin_legs', bm, ['Skin'], C_BODY)
    return arms, legs


# ---------------------------------------------------------------- hoodie (reference outfit)
def build_hoodie():
    parts = []
    bm = bmesh.new()
    prof = [(0.398, 0.093, 0.070), (0.402, 0.097, 0.073), (0.428, 0.098, 0.074), (0.438, 0.101, 0.077),
            (0.480, 0.101, 0.076), (0.540, 0.101, 0.075), (0.578, 0.099, 0.074), (0.604, 0.092, 0.070),
            (0.622, 0.076, 0.062), (0.634, 0.054, 0.051), (0.641, 0.042, 0.042)]
    loft(bm, [superring(0, 0.006, z, a, b, 2.7, 24) for z, a, b in prof], cap0=True, cap1=False)
    for s in (1, -1):                                         # sleeves, bunched above a ribbed cuff
        path = arm_path(s, SHOULDER + V((-0.016, 0, 0.002)), ELBOW, WRIST + V((0, 0, 0.004)), 11)
        r = [0.041, 0.041, 0.040, 0.039, 0.038, 0.038, 0.038, 0.039, 0.039, 0.032, 0.031]
        sweep(bm, path, r, [x * 0.97 for x in r], seg=12)
    top = to_obj('Top_hoodie', bm, ['Top'], C_TOP)
    subsurf(top, 1)
    parts.append(top)
    # hood: thick roll from the chest V round the neck to the back, resting on the torso, plus the folded hood
    tb = bvh_of([top])
    bm = bmesh.new()
    path = []
    for i in range(21):
        a = math.pi * (-0.90 + 1.80 * i / 20)                 # 0 = back; the ends meet in a V on the chest
        c = math.cos(a)
        path.append(V((0.060 * math.sin(a), 0.008 + 0.062 * c, 0.645 + 0.034 * c - 0.020 * (1 - c) ** 1.5)))
    n = len(path)
    rad = [0.005 + 0.020 * math.sin(math.pi * i / (n - 1)) ** 0.5 for i in range(n)]
    ver = [0.006 + 0.026 * math.sin(math.pi * i / (n - 1)) ** 0.7 for i in range(n)]
    for i, p in enumerate(path):                              # push the roll out so it lies on the torso
        loc, nrm, _, _ = tb.find_nearest(p)
        d = (p - loc).dot(nrm)
        need = min(rad[i], ver[i]) * 0.85
        if d < need:
            path[i] = p + nrm * (need - d)
    sweep(bm, path, rad, ver, seg=12, up=V((0, 0, 1)))
    blob(bm, V((0.0, 0.070, 0.610)), (0.060, 0.026, 0.042), 3)
    hood = to_obj('Top_hoodie_hood', bm, ['Top'], C_TOP)
    subsurf(hood, 1)
    parts.append(hood)
    # kangaroo pocket: a soft slab on the belly, narrower at the top
    bm = bmesh.new()
    blob(bm, V((0.0, -0.0745, 0.472)), (0.070, 0.0055, 0.030), 4, ex=0.45, ey=1.0, ez=0.55,
         shape=lambda p: V((p.x * (1 - 0.14 * (p.z + 1) / 2), p.y, p.z)))
    pocket = to_obj('Top_hoodie_pocket', bm, ['Top'], C_TOP)
    subsurf(pocket, 1)
    parts.append(pocket)
    # drawstrings (hoodie colour) with light aglets
    bs, ba = bmesh.new(), bmesh.new()
    for s in (1, -1):
        a = V((s * 0.019, -0.066, 0.616))
        path = bez(a, a + V((s * 0.001, -0.006, -0.025)), a + V((s * 0.002, -0.010, -0.055)), a + V((s * 0.003, -0.012, -0.072)), 8)
        sweep(bs, path, [0.0028] * 8, [0.0028] * 8, seg=6)
        blob(ba, path[-1] + V((0, -0.0005, -0.006)), (0.0036, 0.0036, 0.0075), 1)
    parts.append(to_obj('Top_hoodie_strings', bs, ['Top'], C_TOP))
    parts.append(to_obj('Top_hoodie_aglets', ba, ['TopTrim'], C_TOP))
    # white tee collar showing in the hood's V
    bm = bmesh.new()
    arc = [math.pi * (-0.42 + 0.84 * i / 12) for i in range(13)]          # front arc only, under the hood roll
    path = [V((0.0405 * math.sin(a), 0.010 - 0.0405 * math.cos(a), 0.636 + 0.004 * math.cos(a))) for a in arc]
    sweep(bm, path, [0.0050] * 13, [0.0042] * 13, seg=6, up=V((0, 0, 1)))
    parts.append(to_obj('Top_hoodie_under', bm, ['Under'], C_TOP))
    return parts


# ---------------------------------------------------------------- tee (short sleeves; Skin_arms shows below)
def build_tee():
    bm = bmesh.new()
    prof = [(0.404, 0.097, 0.073), (0.412, 0.098, 0.074), (0.480, 0.098, 0.074), (0.540, 0.098, 0.073),
            (0.578, 0.096, 0.072), (0.604, 0.089, 0.068), (0.622, 0.072, 0.060), (0.634, 0.052, 0.049), (0.640, 0.041, 0.041)]
    loft(bm, [superring(0, 0.006, z, a, b, 2.6, 24) for z, a, b in prof], cap0=True, cap1=False)
    for s in (1, -1):                                  # built hem -> shoulder so the shoulder end is a dome inside the
        path = arm_path(s, SHOULDER + V((-0.016, 0, 0.002)), ELBOW, WRIST, 11)[:5][::-1]    # body, not a flat disc
        r = [0.0385, 0.0375, 0.038, 0.039, 0.039]                                          # poking out at the shoulder
        sweep(bm, path, r, [x * 0.97 for x in r], seg=12, cap0=True, tip=True)
    tee = to_obj('Top_tee', bm, ['Top'], C_TOP)
    subsurf(tee, 1)
    bm = bmesh.new()
    path = [V((0.0415 * math.sin(2 * math.pi * i / 24), 0.006 - 0.0415 * math.cos(2 * math.pi * i / 24), 0.637)) for i in range(25)]
    sweep(bm, path, [0.0042] * 25, [0.0042] * 25, seg=6, up=V((0, 0, 1)), cap0=False, cap1=False)
    return [tee, to_obj('Top_tee_collar', bm, ['Top'], C_TOP)]


# ---------------------------------------------------------------- puffer jacket (quilted, stand-up collar, zip)
def build_puffer():
    bm = bmesh.new()
    rings = []
    for i in range(27):
        z = 0.385 + 0.25 * i / 26
        a = 0.110 - 0.020 * smooth01((z - 0.585) / 0.05) - 0.040 * smooth01((z - 0.615) / 0.025)
        b = 0.085 - 0.012 * smooth01((z - 0.585) / 0.05) - 0.026 * smooth01((z - 0.615) / 0.025)
        q = 1 + 0.045 * abs(math.sin(math.pi * (z - 0.385) / 0.048)) ** 0.6 * (1 - smooth01((z - 0.60) / 0.02))
        rings.append(superring(0, 0.008, z, a * q, b * q, 2.5, 24))
    loft(bm, rings, cap0=True, cap1=False)
    for s in (1, -1):
        path = arm_path(s, SHOULDER + V((-0.018, 0, 0.004)), ELBOW, WRIST + V((0, 0, 0.006)), 13)
        r = [0.047 * (1 + 0.06 * abs(math.sin(math.pi * i / 3.0)) ** 0.6) for i in range(12)] + [0.033]
        sweep(bm, path, r, [x * 0.97 for x in r], seg=12)
    jacket = to_obj('Top_puffer', bm, ['Top'], C_TOP)
    subsurf(jacket, 1)
    bm = bmesh.new()                                         # stand-up collar: one strip, outside up and inside down
    loft(bm, [superring(0, 0.010, z, r, r * 0.97, 2.0, 24) for z, r in
              ((0.612, 0.060), (0.640, 0.050), (0.672, 0.046), (0.674, 0.043), (0.672, 0.040), (0.640, 0.043), (0.618, 0.050))],
         cap0=False, cap1=False)
    collar = to_obj('Top_puffer_collar', bm, ['Top'], C_TOP, recalc=False)
    subsurf(collar, 1)
    bm = bmesh.new()                                         # zip down the front
    tb = bvh_of([jacket, collar])
    path = []
    for i in range(14):
        z = 0.392 + 0.276 * i / 13
        loc, nrm, _, _ = tb.ray_cast(V((0, -0.5, z)), V((0, 1, 0)), 1.0)
        path.append(V((0, (loc.y if loc is not None else -0.09) - 0.0015, z)))
    sweep(bm, path, [0.0032] * 14, [0.0016] * 14, seg=6, up=V((0, -1, 0)))
    blob(bm, V((0.0, path[-3].y - 0.004, 0.640)), (0.0045, 0.0025, 0.009), 1)
    return [jacket, collar, to_obj('Top_puffer_zip', bm, ['Zip'], C_TOP)]


# ---------------------------------------------------------------- cargo trousers
def build_cargo():
    bm = bmesh.new()
    prof = [(0.326, 0.094, 0.068), (0.356, 0.100, 0.073), (0.400, 0.101, 0.075), (0.432, 0.098, 0.073)]
    loft(bm, [superring(0, 0.004, z, a, b, 2.6, 20) for z, a, b in prof])
    for s in (1, -1):
        a, b, c = mirror(HIP + V((0, 0, 0.010)), s), mirror(KNEE, s), mirror(ANKLE + V((0, -0.004, -0.016)), s)
        path = bez(a, a + (b - a) * 0.6, b + (c - b) * 0.45, c, 16)
        n = len(path)
        r = []
        for i in range(n):
            u = i / (n - 1)
            base = 0.055 - 0.004 * math.sin(math.pi * min(1.0, u * 1.4)) + 0.013 * smooth01((u - 0.55) / 0.45)
            stack = 0.004 * max(0.0, math.sin((u - 0.70) / 0.30 * math.pi * 2.5)) if u > 0.70 else 0.0
            r.append(base + stack)
        sweep(bm, path, r, [x * 0.94 for x in r], seg=16)
        pc = mirror(V((0.113, -0.006, 0.266)), s)              # cargo pocket with flap, outer thigh
        blob(bm, pc, (0.011, 0.034, 0.044), 3, ex=1.0, ey=0.55, ez=0.55)
        blob(bm, pc + V((s * 0.003, 0, 0.040)), (0.011, 0.036, 0.010), 2, ex=1.0, ey=0.55, ez=0.8)
    ob = to_obj('Bottom_cargo', bm, ['Bottom'], C_BOT)
    subsurf(ob, 1)
    return [ob]


# ---------------------------------------------------------------- jeans (straight, rolled hem)
def build_jeans():
    bm = bmesh.new()
    prof = [(0.326, 0.092, 0.067), (0.356, 0.097, 0.071), (0.400, 0.098, 0.073), (0.432, 0.096, 0.072)]
    loft(bm, [superring(0, 0.004, z, a, b, 2.6, 20) for z, a, b in prof])
    for s in (1, -1):
        a, b, c = mirror(HIP + V((0, 0, 0.010)), s), mirror(KNEE, s), mirror(ANKLE + V((0, -0.004, -0.006)), s)
        path = bez(a, a + (b - a) * 0.6, b + (c - b) * 0.45, c, 15)
        n = len(path)
        r = []
        for i in range(n):
            u = i / (n - 1)
            base = 0.052 - 0.006 * math.sin(math.pi * min(1.0, u * 1.3)) + 0.004 * u
            r.append(base + (0.006 if u > 0.90 else 0.0))   # rolled cuff
        sweep(bm, path, r, [x * 0.94 for x in r], seg=16)
    ob = to_obj('Bottom_jeans', bm, ['Bottom'], C_BOT)
    subsurf(ob, 1)
    return [ob]


# ---------------------------------------------------------------- pleated skirt + ankle socks (Skin_legs shows)
def build_skirt():
    bm = bmesh.new()
    prof = [(0.446, 0.097, 0.073, 0.0), (0.424, 0.101, 0.077, 0.15), (0.385, 0.114, 0.090, 0.45), (0.335, 0.130, 0.106, 0.80), (0.292, 0.142, 0.118, 1.0)]

    def ring(z, a, b, k, scale):
        pts = []
        for i in range(48):
            th = 2 * math.pi * i / 48
            pl = 1 + 0.045 * k * (abs(math.cos(8 * th)) - 0.5)          # 16 pleats, deeper towards the hem
            pts.append(V((a * scale * pl * spow(math.cos(th), 2 / 2.4), 0.004 + b * scale * pl * spow(math.sin(th), 2 / 2.4), z)))
        return pts
    outer = [ring(z, a, b, k, 1.0) for z, a, b, k in prof]
    inner = [ring(z, a, b, k, 0.95) for z, a, b, k in reversed(prof)]
    loft(bm, outer + inner, cap0=True, cap1=True)
    skirt = to_obj('Bottom_skirt', bm, ['Bottom'], C_BOT)
    bm = bmesh.new()
    for s in (1, -1):
        c = mirror(ANKLE, s)
        loft(bm, [superring(c.x, c.y + 0.002, z, r, r * 0.95, 2.0, 16) for z, r in ((0.070, 0.031), (0.115, 0.030), (0.125, 0.0315), (0.135, 0.031))])
    socks = to_obj('Bottom_skirt_socks', bm, ['Sock'], C_BOT)
    subsurf(socks, 1)
    return [skirt, socks]


# ---------------------------------------------------------------- chunky sneakers
def build_sneakers():
    bu, bs, bl, bg = bmesh.new(), bmesh.new(), bmesh.new(), bmesh.new()
    for s in (1, -1):
        cx, cy = s * ANKLE.x, ANKLE.y - 0.030                 # foot centre: heel +y, toe -y
        turn = Quaternion(V((0, 0, 1)), s * 0.10)             # toes out a little
        piv = V((cx, ANKLE.y, 0.0))

        def put(q):
            return piv + turn @ (q - piv)

        tmp = bmesh.new()                                     # upper
        quad_sphere(tmp, 6)
        for v in tmp.verts:
            x, y, z = v.co
            t = (1 - y) / 2                                   # 0 heel .. 1 toe
            h = 0.090 - 0.044 * smooth01((t - 0.30) / 0.62)
            hw = 0.040 + 0.006 * math.sin(math.pi * min(1.0, t * 1.25))
            v.co = put(V((cx + spow(x, 0.75) * hw, cy + spow(y, 0.85) * 0.074, 0.016 + (spow(z, 0.8) + 1) / 2 * (h - 0.016))))
        merge(bu, tmp)
        tmp = bmesh.new()                                     # sole: thick, flat, slight toe spring
        quad_sphere(tmp, 6)
        for v in tmp.verts:
            x, y, z = v.co
            spring = 0.007 * smooth01((-y - 0.55) / 0.45)
            v.co = put(V((cx + spow(x, 0.45) * 0.047, cy - 0.002 + spow(y, 0.55) * 0.081, (spow(z, 0.35) + 1) / 2 * 0.026 + spring * (z + 1) / 2)))
        merge(bs, tmp)
        for j in range(4):                                    # laces across the instep
            t = 0.36 + 0.10 * j
            y = cy + (1 - 2 * t) * 0.074
            h = 0.090 - 0.044 * smooth01((t - 0.30) / 0.62)
            blob(bl, put(V((cx, y, h - 0.0015))), (0.019, 0.0042, 0.0032), 1)
        blob(bg, put(V((cx + s * 0.0455, cy + 0.006, 0.050))), (0.0016, 0.016, 0.007), 2,
             Quaternion(V((1, 0, 0)), -0.25))                 # small dark logo on the outer side
    up = to_obj('Shoes_sneaker', bu, ['Shoe'], C_SHOE)
    subsurf(up, 1)
    so = to_obj('Shoes_sneaker_sole', bs, ['Sole'], C_SHOE)
    subsurf(so, 1)
    return [up, so, to_obj('Shoes_sneaker_laces', bl, ['Lace'], C_SHOE), to_obj('Shoes_sneaker_logo', bg, ['Logo'], C_SHOE)]


# ---------------------------------------------------------------- rig + weights
BONES = [
    ('hips', None, V((0, 0, 0.352)), V((0, 0, 0.44))),
    ('spine', 'hips', V((0, 0, 0.44)), V((0, 0, 0.52))),
    ('chest', 'spine', V((0, 0, 0.52)), V((0, 0, 0.612))),
    ('neck', 'chest', V((0, 0.008, 0.612)), V((0, 0.008, 0.668))),
    ('head', 'neck', V((0, 0.008, 0.668)), V((0, 0.008, 0.95))),
]
for _s, _x in ((1, 'L'), (-1, 'R')):
    BONES += [
        (f'upper_arm.{_x}', 'chest', mirror(SHOULDER, _s), mirror(ELBOW, _s)),
        (f'forearm.{_x}', f'upper_arm.{_x}', mirror(ELBOW, _s), mirror(WRIST, _s)),
        (f'hand.{_x}', f'forearm.{_x}', mirror(WRIST, _s), mirror(WRIST + V((0.006, -0.003, -0.062)), _s)),
        (f'thigh.{_x}', 'hips', mirror(HIP, _s), mirror(KNEE, _s)),
        (f'shin.{_x}', f'thigh.{_x}', mirror(KNEE, _s), mirror(ANKLE, _s)),
        (f'foot.{_x}', f'shin.{_x}', mirror(ANKLE, _s), mirror(ANKLE + V((0, -0.080, -0.050)), _s)),
    ]


def build_rig():
    arm = bpy.data.armatures.new('Rig')
    ob = bpy.data.objects.new('Rig', arm)
    C_RIG.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.mode_set(mode='EDIT')
    eb = {}
    for name, parent, h, t in BONES:
        b = arm.edit_bones.new(name)
        b.head, b.tail, b.roll = h, t, 0.0
        if parent:
            b.parent = eb[parent]
            b.use_connect = (b.head - eb[parent].tail).length < 1e-5
        eb[name] = b
    bpy.ops.object.mode_set(mode='OBJECT')
    return ob


def seg_u(p, a, b):
    ab = b - a
    return max(0.0, min(1.0, (p - a).dot(ab) / ab.length_squared))


def limb_t(p, a, b, c):
    """0 at a, 0.5 at b, 1 at c, by the nearest segment."""
    u1, u2 = seg_u(p, a, b), seg_u(p, b, c)
    d1 = (p - (a + (b - a) * u1)).length
    d2 = (p - (b + (c - b) * u2)).length
    return 0.5 * u1 if d1 < d2 else 0.5 + 0.5 * u2


def weights_for(p, kind):
    s = 'L' if p.x >= 0 else 'R'
    sx = 1 if p.x >= 0 else -1
    if kind == 'head':
        return {'head': 1.0}
    if kind == 'neck':
        u = smooth01((p.z - 0.615) / 0.06)
        return {'chest': 1 - u, 'neck': u}
    if kind == 'hand':
        return {f'hand.{s}': 1.0}
    if kind == 'foot':
        return {f'foot.{s}': 1.0}
    if kind in ('top', 'arm'):
        if kind == 'arm' or (abs(p.x) > 0.082 and p.z < 0.605):
            t = limb_t(p, mirror(SHOULDER, sx), mirror(ELBOW, sx), mirror(WRIST, sx))
            if kind == 'top' and t < 0.12 and abs(p.x) < 0.098:
                return {'chest': 1.0}
            fa = smooth01((t - 0.40) / 0.20)
            return {f'upper_arm.{s}': 1 - fa, f'forearm.{s}': fa}
        c = smooth01((p.z - 0.49) / 0.06)
        h = 1 - smooth01((p.z - 0.41) / 0.06)
        w = {'chest': c, 'spine': max(0.0, 1 - c - h), 'hips': h}
        if p.z > 0.612:
            k = smooth01((p.z - 0.615) / 0.04)
            w['neck'] = k
            w['chest'] *= 1 - k
        return w
    if kind == 'skirt':
        hp = smooth01((p.z - 0.30) / 0.12)
        return {'hips': hp, f'thigh.{s}': 1 - hp}
    if kind in ('bottom', 'leg'):
        if kind == 'bottom' and p.z > 0.345 and abs(p.x) < 0.082:
            return {'hips': 1.0}
        if p.z < 0.07:
            return {f'foot.{s}': 1.0}
        t = limb_t(p, mirror(HIP, sx), mirror(KNEE, sx), mirror(ANKLE, sx))
        hp = 1 - smooth01((0.345 - p.z) / 0.05)
        sh = smooth01((t - 0.42) / 0.16)
        return {'hips': hp, f'thigh.{s}': (1 - sh) * (1 - hp), f'shin.{s}': sh * (1 - hp)}
    return {'hips': 1.0}


def bind(ob, rig, kind):
    groups = {name: ob.vertex_groups.new(name=name) for name, *_ in BONES}
    used = set()
    for v in ob.data.vertices:
        w = {k: x for k, x in weights_for(ob.matrix_world @ v.co, kind).items() if x > 1e-4}
        tot = sum(w.values()) or 1.0
        for bone, x in w.items():
            groups[bone].add([v.index], x / tot, 'REPLACE')
            used.add(bone)
    for name in [n for n in groups if n not in used]:
        ob.vertex_groups.remove(groups[name])
    md = ob.modifiers.new('Rig', 'ARMATURE')
    md.object = rig
    ob.parent = rig


# ---------------------------------------------------------------- ambient occlusion baked into COLOR_0
def bake_ao(targets, occluders, rays=20, dist=0.10, strength=0.85, floor=0.40):
    bvh = bvh_of(occluders)
    dirs = []
    for i in range(rays):                                     # cosine-weighted hemisphere around +Z
        u1, u2 = (i + 0.5) / rays, (i * 0.618034) % 1.0
        r, a = math.sqrt(u1), 2 * math.pi * u2
        dirs.append(V((r * math.cos(a), r * math.sin(a), math.sqrt(max(0.0, 1 - u1)))))
    for ob in targets:
        me = ob.data
        ca = me.color_attributes.get('Col') or me.color_attributes.new('Col', 'FLOAT_COLOR', 'POINT')
        keep = ob.name == 'Face_iris'
        M = ob.matrix_world
        R3 = M.to_3x3()
        for v in me.vertices:
            p = M @ v.co
            n = (R3 @ v.normal).normalized()
            q = n.to_track_quat('Z', 'Y')
            hit = 0.0
            for d in dirs:
                loc = bvh.ray_cast(p + n * 0.0025, q @ d, dist)[0]
                if loc is not None:
                    hit += 1 - (loc - p).length / dist * 0.5
            ao = floor + (1 - floor) * max(0.0, 1 - strength * hit / rays)
            old = ca.data[v.index].color if keep else (1, 1, 1, 1)
            ca.data[v.index].color = (old[0] * ao, old[1] * ao, old[2] * ao, 1.0)
        me.color_attributes.active_color = ca
        me.color_attributes.render_color_index = list(me.color_attributes).index(ca)


# ---------------------------------------------------------------- build
head, ears, nose, neck, head_bvh = build_head()
build_face(head_bvh)
hands = build_hands()
arms, legs = build_skin_limbs()
tops = {'hoodie': build_hoodie(), 'tee': build_tee(), 'puffer': build_puffer()}
bottoms = {'cargo': build_cargo(), 'jeans': build_jeans(), 'skirt': build_skirt()}
shoes = build_sneakers()
collider = bvh_of([head, neck] + tops['hoodie'][:2] + tops['puffer'][:2])
hairs = {'messy': hair_messy(head_bvh), 'short': hair_short(head_bvh), 'spiky': hair_spiky(head_bvh),
         'long': hair_long(head_bvh, collider), 'ponytail': hair_ponytail(head_bvh, collider), 'bob': hair_bob(head_bvh, collider)}
rig = build_rig()

face_parts = list(C_FACE.objects)
for ob in [head, ears, nose] + face_parts + [o for parts in hairs.values() for o in parts]:
    bind(ob, rig, 'head')
bind(neck, rig, 'neck')
bind(hands, rig, 'hand')
bind(arms, rig, 'arm')
bind(legs, rig, 'leg')
for parts in tops.values():
    for ob in parts:
        bind(ob, rig, 'top')
for name, parts in bottoms.items():
    for ob in parts:
        bind(ob, rig, 'leg' if ob.name.endswith('socks') else 'skirt' if name == 'skirt' else 'bottom')
for ob in shoes:
    bind(ob, rig, 'foot')

base = [head, ears, nose, neck, hands]
bake_ao([head, ears, nose, neck], base + tops['hoodie'])
for parts in hairs.values():
    bake_ao(parts, [head, ears] + parts, dist=0.08)
bake_ao([hands], base + tops['hoodie'])
for parts in tops.values():
    bake_ao(parts, [head, neck, hands] + parts + bottoms['cargo'])
for name, parts in bottoms.items():
    bake_ao(parts, parts + (tops['tee'][:1] + [legs] if name == 'skirt' else tops['hoodie'][:1]) + shoes)
bake_ao(shoes, shoes + bottoms['cargo'])
bake_ao([arms], [arms, hands] + tops['tee'])
bake_ao([legs], [legs] + shoes + bottoms['skirt'])
bake_ao([o for o in face_parts if o.name != 'Face_iris'], [head], rays=8, strength=0.3)
bake_ao([o for o in face_parts if o.name == 'Face_iris'], [head], rays=4, strength=0.0)

tris = 0
dg = bpy.context.evaluated_depsgraph_get()
for ob in sorted(bpy.data.objects, key=lambda o: o.name):
    if ob.type == 'MESH':
        ev = ob.evaluated_get(dg)
        me = ev.to_mesh()
        me.calc_loop_triangles()
        tris += len(me.loop_triangles)
        print(f'{ob.name:26s} {len(me.loop_triangles):7d} tris {len(me.vertices):6d} verts')
        ev.to_mesh_clear()
print('TOTAL tris (every variant):', tris)

if BLEND:
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
bpy.ops.export_scene.gltf(
    filepath=OUT, export_format='GLB', export_apply=True, export_yup=True,
    export_texcoords=False, export_normals=True, export_tangents=False,
    export_vertex_color='ACTIVE', export_all_vertex_colors=False,
    export_skins=True, export_animations=False, export_morph=False,
    export_materials='EXPORT', export_extras=False)
print('wrote', OUT)
