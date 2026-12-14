"""psxconv.py (psx, 2026-12-13): the player's own No Mercy ROM -> ROSTER.BIN, the PS1 build's wrestler pack.

    python psx/tools/psxconv.py <No Mercy (USA) (Rev 1) ROM> <out ROSTER.BIN> [--limit N]

Like every other importer here it reads the ROM the player supplies and writes into the player's build folder; nothing it
makes is tracked by git (psx/.gitignore) and nothing from the game ships with the source. Without a ROSTER.BIN the PS1
build still runs with its own built-in wrestlers.

For each stock Superstar (ordinals 1-64, costume 1) it takes the model the game builds (handlers/nomercy/game.py: the
game's own model builder run on its looks), every drawn part's mesh and texture (tools/romrender/rr_model.py), and turns
them into the PS1 engine's format (psx/src/model.h):

  - each part is put on one of the engine's 11 bones (pelvis, chest, head, two arms, two legs of two segments each) and its
    points made relative to that bone's pivot; the pivots are measured from the parts themselves, so every wrestler keeps
    his own proportions
  - axes: the N64 model is y-up; the PS1 world is y-down. (x, y, z) -> (-x, -y, z) x SCALE: a rotation, so nothing mirrors
  - triangles are wound outward (by the mesh's own normals, or the part's centre where it has none)
  - textures become 4-bit (16 colours or fewer) or 8-bit CLUT pictures; N64 alpha 0 -> PS1 colour 0 (transparent); a part
    whose texture coordinates run past its picture gets the picture tiled (mirrored where the game mirrors) to cover them
  - lighting is baked into each vertex (a light from above-front-left), so the PS1 draws Gouraud-shaded textured triangles

ROSTER.BIN (little-endian):
  header (2048 bytes, one CD sector): "UNMR", u16 count, u16 version (1), then count x {char name[20], u32 sector, u32 size}
  each wrestler's blob starts on a 2048-byte sector boundary:
    u16 nparts, u16 ntex, s16 stand_h (pelvis pivot to the soles), s16 weight (pounds; 0 unknown)
    SVECTOR pivots[11] (x, y, z, 0: each bone's pivot in the model's rest pose)
    (version 2) u16 nmoves, u16 0, nmoves x { char name[20], u8 arc, u8 power, u16 0 }: his own moves (MOVE_SLOTS)
    ntex x { u8 mode (0 4-bit, 1 8-bit), u8 0, u16 w, u16 h, u16 0, u16 clut[16 | 256], pixels (padded to 4 bytes) }
    nparts x { u8 bone, u8 tex (0xFF none), u16 nv, u16 nt, u8 r, g, b, 0,
               nv x SVECTOR (x, y, z, shade), nt x { u8 a, b, c, 0, u8 u0, v0, u1, v1, u2, v2, u16 0 } }
"""
import math, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, SRC)
sys.path.insert(0, os.path.join(SRC, "tools", "handlers"))
sys.path.insert(0, os.path.join(SRC, "tools", "romrender"))
from handlers.nomercy import game as G      # noqa: E402
import rr, rr_model as M                    # noqa: E402

SCALE = 4
VERSION = 2
SECTOR = 2048

# the engine's bones (psx/src/model.h)
PELVIS, CHEST, HEAD, ARM_A_UP, ARM_A_LO, ARM_B_UP, ARM_B_LO, LEG_A_UP, LEG_A_LO, LEG_B_UP, LEG_B_LO = range(11)
NBONES = 11
# No Mercy's model parts -> bones (rr_model.drawn_parts numbering; 25-27, the attachments, by where they sit)
PART_BONE = {1: PELVIS, 22: PELVIS, 2: CHEST, 3: CHEST, 23: CHEST, 24: CHEST, 5: HEAD, 20: HEAD, 21: HEAD,
             12: ARM_A_UP, 11: ARM_A_LO, 9: ARM_A_LO, 10: ARM_A_LO, 19: ARM_B_UP, 16: ARM_B_LO, 17: ARM_B_LO, 18: ARM_B_LO,
             7: LEG_A_UP, 6: LEG_A_LO, 8: LEG_A_LO, 14: LEG_B_UP, 13: LEG_B_LO, 15: LEG_B_LO}

LIGHT = (-0.45, -0.75, 0.5)

# ---- the moveset ---------------------------------------------------------------------------------------------------------
# The engine's move table (psx/src/model.h MV_*): which slot of the game's 292-slot moveset each entry is read from.
# Front grapples: weak A x 4 directions (none, up, side, down), weak B x 4, strong A x 4, strong B x 4; then the front
# finisher, two back grapples, the running grapple, and the names of the punch, kick, stomp, elbow drop, running strike;
# then four ground moves on a lying man (at his head / his legs, he face up / face down): holds or strikes.
MOVE_SLOTS = [1, 2, 3, 4, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 70, 73, 79, 104, 173, 174, 212, 211, 196,
              236, 238, 242, 246]
GROUND = 25          # (the index of the first ground move)
HOLD_WORDS = ("hold", "lock", "clutch", "crab", "armbar", "arm bar", "choke", "stretch", "sleeper", "scissor", "bar",
              "crossface", "submission", "figure", "sharpshoot", "cradle", "surfboard", "bow", "twist", "claw", "abdominal")
NMOVES = len(MOVE_SLOTS)
# the engine's animation kinds (psx/src/anim.h ARC_*)
(ARC_STRIKE, ARC_SLAM, ARC_SUPLEX, ARC_DDT, ARC_DRIVER, ARC_LIFT, ARC_HOLD, ARC_TAKEDOWN, ARC_NAME,
 ARC_POWERBOMB, ARC_BELLY, ARC_GERMAN, ARC_NECKBREAKER, ARC_FACEBUSTER, ARC_STUNNER, ARC_FLIP, ARC_SPEAR,
 ARC_POWERSLAM, ARC_BACKBREAKER, ARC_ROLLUP, ARC_BEARHUG, ARC_KNEE, ARC_CHOP, ARC_GHOLD_SIT) = range(24)
# generic wrestling vocabulary, most specific family first: a move goes to the engine's own motion for its family
ARC_WORDS = [
    (ARC_BEARHUG, ("bear hug", "bearhug", "body squeeze")),
    (ARC_ROLLUP, ("roll up", "rollup", "roll-up", "small package", "cradle", " pin ", "school boy", "schoolboy")),
    (ARC_POWERBOMB, ("powerbomb", "power bomb", "sitout bomb", "bomb")),
    (ARC_DRIVER, ("piledriver", "pile driver", "driver")),
    (ARC_GERMAN, ("german", "dragon suplex", "bridging", "release suplex", "back suplex", "back drop", "backdrop",
                  "atomic")),
    (ARC_BELLY, ("belly to belly", "belly-to-belly", "exploder", "overhead", "t-bone")),
    (ARC_BACKBREAKER, ("backbreaker", "back breaker", "rib breaker", "argentine", "torture rack")),
    (ARC_NECKBREAKER, ("neckbreaker", "neck breaker", "shoulder breaker", "russian leg sweep", "leg sweep")),
    (ARC_FACEBUSTER, ("facebuster", "face buster", "face crusher", "bulldog", "face plant", "faceplant", "cutter")),
    (ARC_STUNNER, ("stunner", "jawbreaker", "jaw breaker", "jaw", "sitout")),
    (ARC_DDT, ("ddt",)),
    (ARC_SPEAR, ("spear", "tackle", "gore", "shoulder block")),
    (ARC_POWERSLAM, ("powerslam", "power slam", "spinebuster", "spine buster", "sidewalk", "pancake", "uranage",
                     "side slam", "carry")),
    (ARC_LIFT, ("choke lift", "chokeslam", "choke slam", "press", "lift", "hanging", "gorilla")),
    (ARC_SUPLEX, ("suplex", "plex", "brainbuster", "fallaway", "samoan", "fireman")),
    (ARC_FLIP, ("hip toss", "arm drag", "armdrag", "toss", "throw", "flip", "monkey", "headscissor", "head scissor",
                "snapmare", "swing")),
    (ARC_SLAM, ("slam", "buster", "drop", "breaker")),
    (ARC_HOLD, ("lock", "hold", "headlock", "sleeper", "armbar", "arm bar", "stretch", "crab", "clutch", "choke",
                "wrench", "submission", "surfboard", "abdominal", "nelson", "twist")),
    (ARC_TAKEDOWN, ("takedown", "take down", "sweep", "drag", "trip", "roll", "drop toe", "dragon screw", "shin")),
    (ARC_KNEE, ("knee",)),
    (ARC_CHOP, ("chop", "slap", "forearm", "clothesline", "lariat", "axe", "hammer", "club")),
    (ARC_STRIKE, ("punch", "kick", "elbow", "head butt", "headbutt", "rake", "gouge", "smash", "bite", "strike",
                  "uppercut", "thrust", "low blow", "boot")),
]
# on the mat: sitting on him (his back bent up), or a hold from beside him
SIT_WORDS = ("camel", "clutch", "crab", "crossface", "surfboard", "sit", "chinlock", "chin lock")

def arc_of(name, slot_kind):
    n = " %s " % " ".join(name.lower().replace("-", " ").split())    # (padded: " pin " is the word alone)
    for arc, words in ARC_WORDS:
        if any(w in n for w in words): return arc
    return {0: ARC_STRIKE, 1: ARC_SLAM, 2: ARC_DRIVER}.get(slot_kind, ARC_SLAM)

def clean(name):
    """a move's name for the screen: no take numbers, no notes in brackets, upper case"""
    import re
    n = re.sub(r"\(\(.*?\)\)|\[.*?\]", "", name)
    n = re.sub(r"\b[LR]?\s*\d+\b", "", n)
    n = " ".join(n.split()).upper()
    return n[:19]

def move_names(nm):
    """move number (a multiple of 10) -> its name: the move's record (file 0x69, 20 bytes a move / 10) starts with the
    number of its name in the name tables (files 0x6A-0x6E: u16 offsets, then strings)"""
    names = []
    for f in (0x6A, 0x6B, 0x6C, 0x6D, 0x6E):
        d = nm.files(f); n = struct.unpack_from(">H", d, 0)[0] // 2
        for o in struct.unpack_from(">%dH" % n, d, 0): names.append(d[o:d.index(b"\0", o)].decode("latin1"))
    rec = nm.files(0x69); out = {}
    for i in range(len(rec) // 20):
        k = struct.unpack_from(">H", rec, 20 * i)[0]
        if k < len(names) and names[k]: out[10 * i] = names[k]
    return out

def moveset_blob(slots, names):
    """NMOVES x { char name[20], u8 arc, u8 power, u16 0 }"""
    out = b""
    for i, sl in enumerate(MOVE_SLOTS):
        m = slots[sl][0]
        name = names.get(m - m % 10, "") if m not in (0, 0xFFFF) else ""
        if "no name" in name.lower() or name.upper() in ("NONE", "GENERIC"): name = ""
        kind = 2 if i == 16 else (1 if 8 <= i < 16 or i in (17, 18, 19) else 0)
        arc = arc_of(name, kind) if name else 0xFF
        if 20 <= i < GROUND: arc = ARC_NAME
        if i >= GROUND and name:
            ln = name.lower()
            arc = ARC_HOLD if any(w in ln for w in HOLD_WORDS) else ARC_STRIKE
            if arc == ARC_HOLD and any(w in ln for w in SIT_WORDS): arc = ARC_GHOLD_SIT
        power = (30 if i < 8 else 55 if i < 16 else 110 if i == 16 else 50) if i < 20 else 0
        if i >= GROUND: power = 44 if arc in (ARC_HOLD, ARC_GHOLD_SIT) else 36
        if arc in (ARC_DRIVER, ARC_POWERBOMB) and i != 16: power += 10
        out += clean(name).encode("latin1", "replace").ljust(20, b"\0")[:20] + struct.pack("<BBH", arc, power, 0)
    return out          # (engine axes, y down: from above, in front, to one side)

def to_engine(p):
    return (-p[0] * SCALE, -p[1] * SCALE, p[2] * SCALE)

def bounds(pts):
    return [min(p[i] for p in pts) for i in range(3)], [max(p[i] for p in pts) for i in range(3)]

# ---- the skeleton --------------------------------------------------------------------------------------------------------
def pivots_of(by_part):
    """each bone's pivot (engine axes, y down), measured from the body's own parts (not the attachments); the pelvis pivot
    is the model's origin"""
    def bb(*ks):
        pts = [q for k in ks for q in by_part.get(k, [])]
        return bounds(pts) if pts else None
    def mid(b, i): return (b[0][i] + b[1][i]) // 2
    piv = [(0, 0, 0)] * NBONES
    hips = bb(1, 22)
    piv[CHEST] = (0, hips[0][1] if hips else -88, 0)              # (the top of the hips: the waist)
    face = bb(5)
    piv[HEAD] = (0, face[1][1] if face else -248, 0)              # (the face's lowest point: the neck)
    for up, lo, ku, kl in ((ARM_A_UP, ARM_A_LO, 12, 11), (ARM_B_UP, ARM_B_LO, 19, 16)):
        u, l = bb(ku), bb(kl)
        if u: piv[up] = (mid(u, 0), u[0][1] + (u[1][1] - u[0][1]) // 8, mid(u, 2))
        if l: piv[lo] = (mid(l, 0), l[0][1] + (l[1][1] - l[0][1]) // 10, mid(l, 2))
    for up, lo, ku, kl in ((LEG_A_UP, LEG_A_LO, 7, 6), (LEG_B_UP, LEG_B_LO, 14, 13)):
        u, l = bb(ku), bb(kl)
        if u: piv[up] = (mid(u, 0), max(u[0][1], -20), mid(u, 2))
        if u and l: piv[lo] = (mid(l, 0), (u[1][1] + l[0][1]) // 2, mid(l, 2))
    return piv

# ---- textures ------------------------------------------------------------------------------------------------------------
def ps1_colour(c5551):
    r, g, b, a = (c5551 >> 11) & 31, (c5551 >> 6) & 31, (c5551 >> 1) & 31, c5551 & 1
    if not a: return 0
    c = r | (g << 5) | (b << 10)
    return c if c else 0x8000                      # (opaque black must not read as the transparent colour)

def tiled(t, nx, ny):
    """the texture repeated nx x ny times, mirrored where its wrap mode mirrors"""
    w, h = t.w, t.h
    out = []
    for y in range(h * ny):
        ty = y % h
        if t.wt == rr.MIRROR and (y // h) & 1: ty = h - 1 - ty
        for x in range(w * nx):
            tx = x % w
            if t.ws == rr.MIRROR and (x // w) & 1: tx = w - 1 - tx
            out.append(t.texels[ty * w + tx])
    return rr.Texture(w * nx, h * ny, out, t.ws, t.wt)

def tex_blob(t):
    cols = [ps1_colour(c) for c in t.texels]
    pal = sorted(set(cols), key=lambda c: (c != 0, c))
    if len(pal) > 256: raise ValueError("more than 256 colours")
    mode = 0 if len(pal) <= 16 else 1
    n = 16 if mode == 0 else 256
    idx = {c: i for i, c in enumerate(pal)}
    clut = pal + [0] * (n - len(pal))
    px = [idx[c] for c in cols]
    if mode == 0:
        if t.w % 4: raise ValueError("4-bit texture width not a multiple of 4")
        pix = bytes(px[i] | (px[i + 1] << 4) for i in range(0, len(px), 2))
    else:
        if t.w % 2: raise ValueError("8-bit texture width odd")
        pix = bytes(px)
    pix += bytes(-len(pix) % 4)
    return struct.pack("<BBHHH", mode, 0, t.w, t.h, 0) + struct.pack("<%dH" % n, *clut) + pix

# ---- a part --------------------------------------------------------------------------------------------------------------
def part_of(k, pts, tris, nrm, tex):
    epts = [to_engine(p) for p in pts]
    # texture coordinates in texels: (s - 8) / 32
    uv = [((p[3] - 8) // 32, (p[4] - 8) // 32) for p in pts]
    ntri = []
    for a, b, c in tris:
        if max(a, b, c) >= len(pts): continue
        ntri.append([a, b, c])
    if not ntri: return None
    # wind outward
    cen = [sum(p[i] for p in epts) / len(epts) for i in range(3)]
    for t in ntri:
        A, B, C = (epts[i] for i in t)
        e1 = [B[i] - A[i] for i in range(3)]; e2 = [C[i] - A[i] for i in range(3)]
        fn = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        if nrm:
            vn = [0, 0, 0]
            for i in t:
                n = (-pts[i][5], -pts[i][6], pts[i][7])
                vn = [vn[j] + n[j] for j in range(3)]
        else:
            vn = [(A[j] + B[j] + C[j]) / 3 - cen[j] for j in range(3)]
        if sum(fn[j] * vn[j] for j in range(3)) < 0: t[1], t[2] = t[2], t[1]
    # each triangle's texture coordinates moved by whole pictures into the first one, then the picture tiled to cover them
    tuv = []
    nx = ny = 1
    for t in ntri:
        us = [uv[i][0] for i in t]; vs = [uv[i][1] for i in t]
        du = (min(us) // tex.w) * tex.w; dv = (min(vs) // tex.h) * tex.h
        us = [u - du for u in us]; vs = [v - dv for v in vs]
        nx = max(nx, -(-max(us) // tex.w)); ny = max(ny, -(-max(vs) // tex.h))
        tuv.append((us, vs))
    nx = max(1, min(nx, 2, 256 // tex.w)); ny = max(1, min(ny, 2, 256 // tex.h))
    T = tiled(tex, nx, ny) if (nx, ny) != (1, 1) else tex
    tri_out = []
    for t, (us, vs) in zip(ntri, tuv):
        us = [max(0, min(u, T.w - 1)) for u in us]; vs = [max(0, min(v, T.h - 1)) for v in vs]
        tri_out.append((t, us, vs))
    # baked light
    L = LIGHT; ln = math.sqrt(sum(x * x for x in L)); L = [x / ln for x in L]
    shades = []
    for p in pts:
        if not nrm:
            shades.append(118); continue
        n = (-p[5], -p[6], p[7]); nn = math.sqrt(sum(x * x for x in n)) or 1
        d = max(0.0, -sum(n[i] * L[i] for i in range(3)) / nn)
        shades.append(min(150, int(128 * (0.62 + 0.5 * d))))
    return dict(k=k, pts=epts, shades=shades, tris=tri_out, tex=T)

def model_of(nm, C, costume):
    un = C.unpack_looks(C.pack_looks(costume["app"]))
    desc = C.model(un)
    get = lambda o: (lambda v: nm.files(v) if v else None)(struct.unpack_from(">H", desc, o)[0])
    parts = []
    for k, pts, tris, nrm, tex in M.model_parts(desc, get):
        p = part_of(k, pts, tris, nrm, tex)
        if p: parts.append(p)
    return parts

def blob_of(parts, weight=0, moves=b""):
    by_bone = {}
    for p in parts:
        b = PART_BONE.get(p["k"])
        if b is None:                              # (an attachment: by height, the head or the chest)
            ys = [q[1] for q in p["pts"]]
            b = HEAD if sum(ys) / len(ys) < -230 else CHEST
        p["bone"] = b
        by_bone.setdefault(b, []).append(p)
    piv = pivots_of({p["k"]: p["pts"] for p in parts})
    allp = [q for p in parts for q in p["pts"]]
    stand_h = max(q[1] for q in allp)
    texs = []
    out_parts = b""
    for p in parts:
        ti = len(texs); texs.append(tex_blob(p["tex"]))
        px, py, pz = piv[p["bone"]]
        h = struct.pack("<BBHHBBBB", p["bone"], ti, len(p["pts"]), len(p["tris"]), 128, 128, 128, 0)
        vs = b"".join(struct.pack("<hhhh", q[0] - px, q[1] - py, q[2] - pz, s) for q, s in zip(p["pts"], p["shades"]))
        ts = b"".join(struct.pack("<BBBBBBBBBBH", t[0], t[1], t[2], 0, us[0], vs_[0], us[1], vs_[1], us[2], vs_[2], 0)
                      for t, us, vs_ in p["tris"])
        out_parts += h + vs + ts
    head = struct.pack("<HHhh", len(parts), len(texs), stand_h, weight)
    head += b"".join(struct.pack("<hhhh", x, y, z, 0) for x, y, z in piv)
    head += struct.pack("<HH", NMOVES if moves else 0, 0) + moves
    return head + b"".join(texs) + out_parts

def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    if len(a) != 2: sys.exit(__doc__)
    limit = int(sys.argv[sys.argv.index("--limit") + 1]) if "--limit" in sys.argv else None
    nm = G.NoMercy(a[0])
    C = G.Code(nm)
    names = move_names(nm)
    entries, blobs = [], []
    for s in G.stock(nm):
        if limit and len(entries) >= limit: break
        c = s["costumes"][0]
        try:
            parts = model_of(nm, C, c)
        except Exception as e:                      # (a model the reader can't take: left out, said)
            print("ordinal %d: skipped (%s)" % (s["ordinal"], e)); continue
        if len(parts) < 8: continue                 # (no body: not a wrestler)
        name = G.text(c["name"]).upper()[:19]
        w = c["struct"]["weight"]
        slots, _ = C.unpack_moves(s["moves"], s["abilities"])
        blobs.append(blob_of(parts, w if 90 < w < 700 else 0, moveset_blob(slots, names))); entries.append(name)
    hdr = b"UNMR" + struct.pack("<HH", len(entries), VERSION)
    body = b""; sector = 1
    tab = b""
    for name, b in zip(entries, blobs):
        tab += name.encode("latin1").ljust(20, b"\0")[:20] + struct.pack("<II", sector, len(b))
        b += bytes(-len(b) % SECTOR)
        body += b; sector += len(b) // SECTOR
    hdr += tab
    if len(hdr) > SECTOR: sys.exit("too many wrestlers for one header sector")
    os.makedirs(os.path.dirname(os.path.abspath(a[1])), exist_ok=True)
    with open(a[1], "wb") as f: f.write(hdr + bytes(SECTOR - len(hdr)) + body)
    print("%d wrestlers -> %s (%d KB; the largest %d KB)" % (len(entries), a[1], (SECTOR + len(body)) // 1024,
                                                             max(map(len, blobs)) // 1024 if blobs else 0))

if __name__ == "__main__":
    main()
