//! The viewport's 3D: an orbiting camera, and the editor's own stand-in figure (a plain jointed mannequin, not any of the
//! game's wrestler models) built on the game's skeleton. Both the window and the PNG snapshots draw from this.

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
        let f = h * 1.1 / depth;
        Some(([w / 2.0 + x1 * f, h / 2.0 - y2 * f], depth))
    }
    pub fn scale_at(&self, depth: f32, h: f32) -> f32 {
        h * 1.1 / depth
    }
}

/// a man in the scene: where he stands and which way he faces
#[derive(Clone, Copy)]
pub struct Placement {
    pub x: f32,
    pub z: f32,
    pub facing: f32,
    pub colour: [u8; 3],
}

/// one limb of the stand-in figure: from one joint to the next, how thick
pub struct Limb {
    pub a: [f32; 3],
    pub b: [f32; 3],
    pub radius: f32,
    pub colour: [u8; 3],
}

/// The rest pose's joints, made into the viewport's world: y up, standing on the floor (y 0), about 180 tall whatever
/// the skeleton's own units are.
pub fn world_joints(skel: &Skeleton) -> Vec<[f32; 3]> {
    let j = skel.rest_joints();
    let used: Vec<&[f32; 3]> = skel.order.iter().map(|&b| &j[b]).collect();
    if used.is_empty() {
        return j;
    }
    let (mut lo, mut hi) = (f32::MAX, f32::MIN);
    for p in &used {
        lo = lo.min(p[1]);
        hi = hi.max(p[1]);
    }
    let span = (hi - lo).max(1.0);
    // the game's joints have y up: the feet sit lowest (about -74), the head highest; stand the feet on the mat
    let s = 150.0 / span;
    j.iter()
        .map(|p| {
            let y = p[1] - lo;
            [p[0] * s, y * s + 20.0, p[2] * s]
        })
        .collect()
}

/// The figure's limbs for a man at `at`, from his joints.
pub fn figure(skel: &Skeleton, joints: &[[f32; 3]], at: Placement) -> Vec<Limb> {
    let (s, c) = at.facing.sin_cos();
    let place = |p: [f32; 3]| [at.x + c * p[0] + s * p[2], p[1], at.z - s * p[0] + c * p[2]];
    let mut out = Vec::new();
    let mut top = (0usize, f32::MIN);
    for &b in &skel.order {
        let p = skel.bones[b].parent;
        if joints[b][1] > top.1 {
            top = (b, joints[b][1]);
        }
        if p == 0 {
            continue;
        }
        out.push(Limb { a: place(joints[p]), b: place(joints[b]), radius: 7.0, colour: at.colour });
    }
    // a head on the highest joint, and a little below it a neck line already comes from its bone
    if top.1 > f32::MIN {
        let h = place(joints[top.0]);
        out.push(Limb { a: h, b: [h[0], h[1] + 14.0, h[2]], radius: 13.0, colour: at.colour });
    }
    out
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

/// Who's in the scene for a move: the attacker always, the opponent (and a partner in a three-man move) when asked.
pub fn cast(roles: u32, show_opponent: bool) -> Vec<Placement> {
    let mut v = vec![Placement { x: -45.0, z: 0.0, facing: std::f32::consts::FRAC_PI_2, colour: [214, 92, 64] }];
    if show_opponent && roles >= 2 {
        v.push(Placement { x: 45.0, z: 0.0, facing: -std::f32::consts::FRAC_PI_2, colour: [70, 120, 210] });
    }
    if show_opponent && roles >= 3 {
        v.push(Placement { x: -45.0, z: 80.0, facing: std::f32::consts::FRAC_PI_2, colour: [200, 170, 60] });
    }
    v
}

/// A software drawing of the scene to an RGB image (for snapshots from the command line, with no window).
pub fn snapshot(skel: &Skeleton, cam: &Camera, cast: &[Placement], w: usize, h: usize) -> Vec<u8> {
    let mut rgb = vec![0u8; w * h * 3];
    for px in rgb.chunks_exact_mut(3) {
        px.copy_from_slice(&[28, 30, 36]);
    }
    let mut zb = vec![f32::MAX; w * h];
    let (wf, hf) = (w as f32, h as f32);
    let seg = |a: [f32; 3], b: [f32; 3], r: f32, col: [u8; 3], rgb: &mut Vec<u8>, zb: &mut Vec<f32>| {
        let (Some((pa, da)), Some((pb, db))) = (cam.project(a, wf, hf), cam.project(b, wf, hf)) else { return };
        let ra = r * cam.scale_at(da, hf);
        let rb = r * cam.scale_at(db, hf);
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
    let joints = world_joints(skel);
    for at in cast {
        for l in figure(skel, &joints, *at) {
            seg(l.a, l.b, l.radius, l.colour, &mut rgb, &mut zb);
        }
    }
    rgb
}
