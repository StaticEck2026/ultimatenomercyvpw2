//! The viewport's 3D: an orbiting camera, and the editor's own stand-in figure (a plain jointed mannequin, not any of the
//! game's wrestler models) built on the game's skeleton. Both the window and the PNG snapshots draw from this.

use nmrom::skeleton::BONES;
use nmrom::Skeleton;

#[derive(Clone, Copy)]
pub struct Camera {
    pub yaw: f32,
    pub pitch: f32,
    pub dist: f32,
    pub target: [f32; 3],
}

impl Default for Camera {
    fn default() -> Self {
        Camera { yaw: 0.6, pitch: 0.35, dist: 420.0, target: [0.0, 40.0, 0.0] }
    }
}

impl Camera {
    /// world (y up) -> screen (x right, y down, in pixels about the centre) and depth; None behind the eye
    pub fn project(&self, p: [f32; 3], w: f32, h: f32) -> Option<([f32; 2], f32)> {
        let (sy, cy) = self.yaw.sin_cos();
        let (sp, cp) = self.pitch.sin_cos();
        let d = [p[0] - self.target[0], p[1] - self.target[1], p[2] - self.target[2]];
        // turn the world by the yaw (about y), then the pitch (about x)
        let x1 = cy * d[0] - sy * d[2];
        let z1 = sy * d[0] + cy * d[2];
        let y2 = cp * d[1] - sp * z1;
        let z2 = sp * d[1] + cp * z1;
        let depth = self.dist - z2;
        if depth < 10.0 {
            return None;
        }
        let f = w.min(h) * 1.1 / depth;
        Some(([w / 2.0 + x1 * f, h / 2.0 - y2 * f], depth))
    }
    /// pixels a unit at a depth (`side`: the view's shorter side, as project uses it)
    pub fn scale_at(&self, depth: f32, side: f32) -> f32 {
        side * 1.1 / depth
    }
}

/// a man in the scene: where he stands and which way he faces
#[derive(Clone, Copy)]
pub struct Placement {
    pub x: f32,
    pub z: f32,
    pub facing: f32,
    pub colour: [u8; 3],
    /// his animation's own start (its first key's hips, x and z), taken off so he starts where he stands -- as the game
    /// does when a move starts (func_80012F48)
    pub shift: [f32; 2],
}

/// one limb of the stand-in figure: from one joint to the next, how thick
pub struct Limb {
    pub a: [f32; 3],
    pub b: [f32; 3],
    pub radius: f32,
    pub colour: [u8; 3],
}

pub type Pose = [Option<[f32; 16]>; BONES];

/// The bones' names, for the editor (the game has none): by where each is on the skeleton.
pub fn bone_name(b: usize) -> &'static str {
    match b {
        1 => "hips",
        2 => "waist",
        3 => "chest",
        4 => "neck",
        5 => "head",
        7 => "right thigh",
        6 => "right shin",
        8 => "right foot",
        14 => "left thigh",
        13 => "left shin",
        15 => "left foot",
        12 => "right shoulder",
        11 => "right upper arm",
        9 => "right forearm",
        10 => "right hand",
        19 => "left shoulder",
        16 => "left upper arm",
        17 => "left forearm",
        18 => "left hand",
        _ => "bone",
    }
}

/// a point of a man's own (the game's axes) into the scene: the game draws x the other way (func_80012130), then he is
/// turned to face his way and put where he stands
pub fn place(at: &Placement, p: [f32; 3]) -> [f32; 3] {
    let (x, z) = (-(p[0] - at.shift[0]), p[2] - at.shift[1]);
    let (s, c) = at.facing.sin_cos();
    [at.x + c * x + s * z, p[1], at.z - s * x + c * z]
}

/// where each bone's joint is in the scene
pub fn joints(pose: &Pose, at: &Placement) -> [Option<[f32; 3]>; BONES] {
    let mut out = [None; BONES];
    for (b, m) in pose.iter().enumerate() {
        if let Some(m) = m {
            out[b] = Some(place(at, [m[12], m[13], m[14]]));
        }
    }
    out
}

/// The stand-in figure's limbs: joint to joint, with a head, hands and feet of its own. `lit`: a bone drawn brighter.
pub fn figure(pose: &Pose, at: &Placement, lit: Option<usize>) -> Vec<Limb> {
    // (from, to, radius): each drawn as the bone `to`
    const LINKS: [(usize, usize, f32); 18] = [
        (1, 2, 9.0), (2, 3, 10.0), (3, 4, 9.5), (4, 5, 4.0),
        (1, 7, 6.0), (7, 6, 6.5), (6, 8, 5.0), (1, 14, 6.0), (14, 13, 6.5), (13, 15, 5.0),
        (4, 12, 5.0), (12, 11, 5.5), (11, 9, 4.5), (9, 10, 4.0),
        (4, 19, 5.0), (19, 16, 5.5), (16, 17, 4.5), (17, 18, 4.0),
    ];
    // a bone's own end, in its own axes: the head, the feet, the hands
    const ENDS: [(usize, [f32; 3], f32); 5] = [
        (5, [0.0, 13.0, -1.0], 9.0),
        (8, [0.0, -5.0, -11.0], 4.0),
        (15, [0.0, -5.0, -11.0], 4.0),
        (10, [0.0, -8.0, 0.0], 4.0),
        (18, [0.0, -8.0, 0.0], 4.0),
    ];
    let j = joints(pose, at);
    let colour = |b: usize| if lit == Some(b) { [255, 240, 140] } else { at.colour };
    let mut out = Vec::new();
    if let Some(a) = j[1] {
        out.push(Limb { a, b: a, radius: 10.0, colour: colour(1) });
    }
    for (f, t, r) in LINKS {
        if let (Some(a), Some(b)) = (j[f], j[t]) {
            // (a limb drawn as its bone: the one turning it is the bone it starts from, but the joint picked is `t`'s)
            out.push(Limb { a, b, radius: r, colour: colour(if f == 1 || f == 4 { t } else { f }) });
        }
    }
    for (b, end, r) in ENDS {
        if let (Some(m), Some(a)) = (&pose[b], j[b]) {
            out.push(Limb { a, b: place(at, nmrom::pose::xform(m, end)), radius: r, colour: colour(b) });
        }
    }
    out
}

/// A pose standing at rest (no move chosen yet)
pub fn rest_pose(skel: &Skeleton) -> Pose {
    nmrom::pose::pose(skel, &nmrom::pose::Key::standing(Some(skel), 88))
}

/// A floor grid's lines (the ring's canvas, plain).
pub fn floor_lines() -> Vec<([f32; 3], [f32; 3])> {
    let mut v = Vec::new();
    let n = 6;
    let step = 50.0;
    let e = n as f32 * step;
    for i in -n..=n {
        let t = i as f32 * step;
        v.push(([t, 0.0, -e], [t, 0.0, e]));
        v.push(([-e, 0.0, t], [e, 0.0, t]));
    }
    v
}

pub const COLOURS: [[u8; 3]; 3] = [[214, 92, 64], [70, 120, 210], [200, 170, 60]];

/// Where a man of a clip stands (x, z, facing): the attacker in the middle facing +z, the defender `gap` in front of
/// him facing back, a double team's partner beside the lead. (The game places them itself; this is its usual grapple:
/// the roots about 75 apart, face to face -- mod/NOTES.md.)
pub fn stand(who: &str, gap: f32) -> (f32, f32, f32) {
    match who {
        // (a man faces -z in his own axes: the attacker is turned round to face +z, the man in front of him not)
        "defender" | "the man" => (0.0, gap, 0.0),
        "partner" => (-70.0, 0.0, std::f32::consts::PI),
        _ => (0.0, 0.0, std::f32::consts::PI),
    }
}

/// A software drawing of the scene to an RGB image (for snapshots from the command line, with no window).
pub fn snapshot(cam: &Camera, men: &[(Pose, Placement)], w: usize, h: usize) -> Vec<u8> {
    let mut rgb = vec![0u8; w * h * 3];
    for px in rgb.chunks_exact_mut(3) {
        px.copy_from_slice(&[28, 30, 36]);
    }
    let mut zb = vec![f32::MAX; w * h];
    let (wf, hf) = (w as f32, h as f32);
    let seg = |a: [f32; 3], b: [f32; 3], r: f32, col: [u8; 3], rgb: &mut Vec<u8>, zb: &mut Vec<f32>| {
        let (Some((pa, da)), Some((pb, db))) = (cam.project(a, wf, hf), cam.project(b, wf, hf)) else { return };
        let ra = r * cam.scale_at(da, wf.min(hf));
        let rb = r * cam.scale_at(db, wf.min(hf));
        let rmax = ra.max(rb).max(0.6);
        let x0 = (pa[0].min(pb[0]) - rmax).floor().max(0.0) as i32;
        let x1 = (pa[0].max(pb[0]) + rmax).ceil().min(wf - 1.0) as i32;
        let y0 = (pa[1].min(pb[1]) - rmax).floor().max(0.0) as i32;
        let y1 = (pa[1].max(pb[1]) + rmax).ceil().min(hf - 1.0) as i32;
        let (dx, dy) = (pb[0] - pa[0], pb[1] - pa[1]);
        let l2 = (dx * dx + dy * dy).max(1e-6);
        for y in y0..=y1 {
            for x in x0..=x1 {
                let (fx, fy) = (x as f32 + 0.5, y as f32 + 0.5);
                let t = (((fx - pa[0]) * dx + (fy - pa[1]) * dy) / l2).clamp(0.0, 1.0);
                let (qx, qy) = (pa[0] + t * dx - fx, pa[1] + t * dy - fy);
                let rr = ra + (rb - ra) * t;
                let d2 = qx * qx + qy * qy;
                if d2 > rr.max(0.6) * rr.max(0.6) {
                    continue;
                }
                let depth = da + (db - da) * t;
                let i = y as usize * w + x as usize;
                if depth >= zb[i] {
                    continue;
                }
                zb[i] = depth;
                // a little shading across the limb
                let k = 1.0 - 0.45 * (d2.sqrt() / rr.max(0.6));
                for c in 0..3 {
                    rgb[i * 3 + c] = (col[c] as f32 * k) as u8;
                }
            }
        }
    };
    for (a, b) in floor_lines() {
        seg(a, b, 0.4, [70, 74, 86], &mut rgb, &mut zb);
    }
    for (pose, at) in men {
        for l in figure(pose, at, None) {
            seg(l.a, l.b, l.radius, l.colour, &mut rgb, &mut zb);
        }
    }
    rgb
}

/// one man drawn: which of the step's files he plays, who he is in the move, his pose now and where he stands
pub struct Man {
    pub role: usize,
    pub who: String,
    pub pose: Pose,
    pub at: Placement,
}

/// the pose of an animation at a frame, as the game plays it: a key every other frame, half way to the next between
pub fn key_at(a: &nmrom::Anim, frame: usize) -> Option<nmrom::pose::Key> {
    let k = (frame / 2).min(a.keys.len().checked_sub(1)?);
    let key = a.key(k)?;
    if frame % 2 == 1 && k + 1 < a.keys.len() {
        Some(key.blend(&a.key(k + 1)?, 0.5))
    } else {
        Some(key)
    }
}

/// the frames a clip lasts: its longest man's
pub fn clip_frames(step: &nmrom::movefile::StepFile, clip: &nmrom::Clip) -> usize {
    clip.men
        .iter()
        .filter_map(|(_, r)| step.roles.get(*r))
        .map(|r| (r.keys.len() * 2).saturating_sub(1))
        .max()
        .unwrap_or(0)
}

/// Everyone in a clip at a frame. `others` false: only the man `only` (the one being edited).
pub fn scene(skel: &Skeleton, step: &nmrom::movefile::StepFile, clip: &nmrom::Clip, frame: usize, gap: f32, others: bool, only: usize) -> Vec<Man> {
    let mut out = Vec::new();
    for (i, (who, role)) in clip.men.iter().enumerate() {
        if !others && *role != only {
            continue;
        }
        let Some(a) = step.roles.get(*role).and_then(|r| r.to_anim().ok()) else { continue };
        let Some(key) = key_at(&a, frame) else { continue };
        let hips0 = a.key(0).and_then(|k| k.places()[1]).unwrap_or([0.0; 3]);
        let (x, z, facing) = stand(who, gap);
        let at = Placement { x, z, facing, colour: COLOURS[i % COLOURS.len()], shift: [hips0[0], hips0[2]] };
        out.push(Man { role: *role, who: who.clone(), pose: nmrom::pose::pose(skel, &key), at });
    }
    out
}
