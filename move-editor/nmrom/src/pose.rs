//! A key's pose: what its 0x62 bytes hold, and the skeleton placed by it.
//!
//! The layout, from the game's own decoder (func_800135D0; the port's exe src/main/arcade_bones.cpp decode_key, proved
//! against the original on 600,000 keys): bones 1 to 19 in order, each a big-endian word --
//!
//! | bits   | |
//! |--------|---|
//! | 0-9    | angle 1 (x), in 1024ths of a turn (0.3515625 degrees) |
//! | 10-19  | angle 2 (y) |
//! | 20-29  | angle 3 (z) |
//! | 30     | with bit 31: the place that follows is a small step (3 bytes), not a new place (4 bytes). Without bit 31 the game
//!            ignores it; the game's files have it set on every angles-only bone, and the editor keeps it as it was |
//! | 31     | a place follows |
//!
//! A new place is a word of three sign-and-size numbers -- x bits 0-10, y 11-21, z 22-31 -- in whole units, and becomes
//! the "last place"; a small step is three sign-and-size bytes in half units from the last place. Every key of the game's
//! 5787 animation files has the same shape: bone 1 (the hips) a new place, bones 2, 3, 7, 12, 14 and 19 (the bones
//! placed on their own: the parent-less ones) a small step from it, the other twelve angles only -- 8 + 6 x 7 + 12 x 4 =
//! 98 = 0x62 bytes. The editor keeps that shape, so an edited key is always 0x62 bytes.
//!
//! The skeleton (func_80012BE0; arcade_bones.cpp build): each bone, in the game's order, is turned by its three angles
//! (func_80010E50) and placed either by the key (a parent-less bone) or on its parent, at the two bones' rest offsets'
//! difference turned by the parent. Between two keys (every other frame) the game goes half the way, each angle the
//! short way round (func_800132D8).

use crate::anim::KEY_LEN;
use crate::skeleton::{Skeleton, BONES};

/// one step of an angle: a 1024th of a turn
pub const ANGLE_STEP: f32 = 360.0 / 1024.0;
/// a small step's unit (half a unit)
pub const STEP_UNIT: f32 = 0.5;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Place {
    None,
    /// a new place, whole units: x and y -1023..=1023, z -511..=511
    New([i16; 3]),
    /// a step from the last new place, half units, -127..=127
    Step([i8; 3]),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoneKey {
    /// 0..=1023 each
    pub angle: [u16; 3],
    pub place: Place,
    /// bit 30 of an angles-only bone (unread by the game; kept)
    pub spare: bool,
}

impl Default for BoneKey {
    fn default() -> Self {
        BoneKey { angle: [0; 3], place: Place::None, spare: true }
    }
}

/// One key: bones 1..=19 (index 0 unused, as in the game)
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Key {
    pub bones: [BoneKey; BONES],
}

#[derive(Debug, PartialEq)]
pub enum PoseError {
    Short,
    /// the key's bones take a number of bytes other than 0x62
    Length(usize),
}

impl std::fmt::Display for PoseError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            PoseError::Short => write!(f, "the key ends before its 19th bone"),
            PoseError::Length(n) => write!(f, "the key's bones take {n} bytes, not {KEY_LEN}"),
        }
    }
}

fn sm(v: u32, bits: u32) -> i32 {
    let mag = (v & ((1 << (bits - 1)) - 1)) as i32;
    if v & (1 << (bits - 1)) != 0 {
        -mag
    } else {
        mag
    }
}
fn to_sm(v: i32, bits: u32) -> u32 {
    let max = (1i32 << (bits - 1)) - 1;
    let m = v.unsigned_abs().min(max as u32);
    if v < 0 {
        m | (1 << (bits - 1))
    } else {
        m
    }
}

/// the bones the game places on their own (parent-less) besides the hips, with a step from the hips' place
pub const STEPPED: [usize; 6] = [2, 3, 7, 12, 14, 19];

impl Key {
    /// A key of the game's shape standing at rest: every angle 0, the hips `hip_height` up, the bones placed on their
    /// own at their rest offsets from the hips. (`rest` the skeleton's offsets, or None for a plain one)
    pub fn standing(rest: Option<&Skeleton>, hip_height: i16) -> Key {
        let mut k = Key { bones: [BoneKey::default(); BONES] };
        k.bones[1].place = Place::New([0, hip_height, 0]);
        for &b in &STEPPED {
            let d = rest.map(|s| [s.bones[b].rest[0] - s.bones[1].rest[0], s.bones[b].rest[1] - s.bones[1].rest[1], 0]).unwrap_or([0; 3]);
            k.bones[b].place = Place::Step(d.map(|v| ((v as f32 / STEP_UNIT).round() as i32).clamp(-127, 127) as i8));
        }
        k
    }

    pub fn decode(b: &[u8]) -> Result<Key, PoseError> {
        let mut bones = [BoneKey::default(); BONES];
        let mut p = 0usize;
        let take = |p: &mut usize, n: usize| -> Result<&[u8], PoseError> {
            let s = b.get(*p..*p + n).ok_or(PoseError::Short)?;
            *p += n;
            Ok(s)
        };
        for bone in bones.iter_mut().skip(1) {
            let w = u32::from_be_bytes(take(&mut p, 4)?.try_into().unwrap());
            bone.angle = [(w & 0x3FF) as u16, ((w >> 10) & 0x3FF) as u16, ((w >> 20) & 0x3FF) as u16];
            bone.spare = w & 0xC000_0000 == 0x4000_0000;
            if w & 0x8000_0000 != 0 {
                if w & 0x4000_0000 != 0 {
                    let c = take(&mut p, 3)?;
                    bone.place = Place::Step([sm(c[0] as u32, 8) as i8, sm(c[1] as u32, 8) as i8, sm(c[2] as u32, 8) as i8]);
                } else {
                    let v = u32::from_be_bytes(take(&mut p, 4)?.try_into().unwrap());
                    bone.place = Place::New([sm(v & 0x7FF, 11) as i16, sm((v >> 11) & 0x7FF, 11) as i16, sm(v >> 22, 10) as i16]);
                }
            }
        }
        if p != KEY_LEN {
            return Err(PoseError::Length(p));
        }
        Ok(Key { bones })
    }

    pub fn encode(&self) -> Result<[u8; KEY_LEN], PoseError> {
        let mut out = Vec::with_capacity(KEY_LEN);
        for b in self.bones.iter().skip(1) {
            let mut w = (b.angle[0] as u32 & 0x3FF) | ((b.angle[1] as u32 & 0x3FF) << 10) | ((b.angle[2] as u32 & 0x3FF) << 20);
            match b.place {
                Place::None => {
                    if b.spare {
                        w |= 0x4000_0000;
                    }
                    out.extend_from_slice(&w.to_be_bytes())
                }
                Place::Step(s) => {
                    w |= 0xC000_0000;
                    out.extend_from_slice(&w.to_be_bytes());
                    out.extend(s.iter().map(|&v| to_sm(v as i32, 8) as u8));
                }
                Place::New(n) => {
                    w |= 0x8000_0000;
                    out.extend_from_slice(&w.to_be_bytes());
                    let v = to_sm(n[0] as i32, 11) | (to_sm(n[1] as i32, 11) << 11) | (to_sm(n[2] as i32, 10) << 22);
                    out.extend_from_slice(&v.to_be_bytes());
                }
            }
        }
        out.try_into().map_err(|v: Vec<u8>| PoseError::Length(v.len()))
    }

    /// a bone's angles in degrees, 0..360
    pub fn degrees(&self, bone: usize) -> [f32; 3] {
        self.bones[bone].angle.map(|a| a as f32 * ANGLE_STEP)
    }
    /// sets a bone's angles from degrees (any value: brought into a turn, to the nearest step)
    pub fn set_degrees(&mut self, bone: usize, d: [f32; 3]) {
        self.bones[bone].angle = d.map(|x| ((x / ANGLE_STEP).round() as i32).rem_euclid(1024) as u16);
    }

    /// every bone's place in units, as the game reads them in order (a step is from the last new place)
    pub fn places(&self) -> [Option<[f32; 3]>; BONES] {
        let mut out = [None; BONES];
        let mut last = [0.0f32; 3];
        for (i, b) in self.bones.iter().enumerate().skip(1) {
            match b.place {
                Place::None => {}
                Place::New(n) => {
                    last = n.map(|v| v as f32);
                    out[i] = Some(last);
                }
                Place::Step(s) => out[i] = Some([0, 1, 2].map(|k| last[k] + s[k] as f32 * STEP_UNIT)),
            }
        }
        out
    }

    /// moves a placed bone to `at` (units); for the bone with the new place, everything stepped from it moves too
    pub fn set_place(&mut self, bone: usize, at: [f32; 3]) {
        match self.bones[bone].place {
            Place::None => {}
            Place::New(_) => self.bones[bone].place = Place::New([at[0].round() as i16, at[1].round() as i16, at[2].round() as i16]),
            Place::Step(_) => {
                // the new place this bone steps from: the last one before it
                let base = (1..bone)
                    .rev()
                    .find_map(|i| match self.bones[i].place {
                        Place::New(n) => Some(n.map(|v| v as f32)),
                        _ => None,
                    })
                    .unwrap_or([0.0; 3]);
                self.bones[bone].place =
                    Place::Step([0, 1, 2].map(|k| ((at[k] - base[k]) / STEP_UNIT).round().clamp(-127.0, 127.0) as i8));
            }
        }
    }

    /// half way (or `share` of the way) to `next`, as the game blends: angles the short way round, places straight
    pub fn blend(&self, next: &Key, share: f32) -> Key {
        let mut out = self.clone();
        for i in 1..BONES {
            let (a, b) = (self.degrees(i), next.degrees(i));
            let mut d = [0, 1, 2].map(|k| wrap(b[k] - a[k]));
            // (the game's rule: when x or z would turn more than 120 degrees, the same pose the other way round)
            if d[0].abs() > 120.0 || d[2].abs() > 120.0 {
                d[0] = wrap(d[0] + 180.0);
                d[2] = wrap(d[2] + 180.0);
            }
            out.set_degrees(i, [0, 1, 2].map(|k| a[k] + d[k] * share));
        }
        let (pa, pb) = (self.places(), next.places());
        for i in 1..BONES {
            if let (Some(a), Some(b)) = (pa[i], pb[i]) {
                out.set_place_exact(i, [0, 1, 2].map(|k| a[k] + (b[k] - a[k]) * share));
            }
        }
        out
    }

    fn set_place_exact(&mut self, bone: usize, at: [f32; 3]) {
        // (for a blend shown on screen: the nearest the key's numbers can hold)
        self.set_place(bone, at);
    }
}

/// an angle brought into -180..180
pub fn wrap(mut d: f32) -> f32 {
    while d > 180.0 {
        d -= 360.0;
    }
    while d <= -180.0 {
        d += 360.0;
    }
    d
}

/// the game's turn of three angles (func_80010E50), as a row-major 4x4 whose rows are the turned axes
pub fn rotation(deg: [f32; 3]) -> [f32; 16] {
    let r = deg.map(|d| d.to_radians());
    let (sx, cx) = r[0].sin_cos();
    let (sy, cy) = r[1].sin_cos();
    let (sz, cz) = r[2].sin_cos();
    let (czsy, szsy) = (cz * sy, sz * sy);
    [
        cz * cy, sz * cx + czsy * sx, sz * sx - czsy * cx, 0.0,
        -sz * cy, cz * cx - szsy * sx, cz * sx + szsy * cx, 0.0,
        sy, -cy * sx, cy * cx, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]
}

/// a point through a bone's matrix, as the game does it (func_80038B20)
pub fn xform(q: &[f32; 16], p: [f32; 3]) -> [f32; 3] {
    [
        q[0] * p[0] + q[4] * p[1] + q[8] * p[2] + q[12],
        q[1] * p[0] + q[5] * p[1] + q[9] * p[2] + q[13],
        q[2] * p[0] + q[6] * p[1] + q[10] * p[2] + q[14],
    ]
}

/// The skeleton in a key's pose: each bone's matrix (its turn, and where its joint is at [12..15]), in the game's units
/// and axes (y up). `None` for the bones the skeleton doesn't use.
pub fn pose(skel: &Skeleton, key: &Key) -> [Option<[f32; 16]>; BONES] {
    let places = key.places();
    let mut m: [Option<[f32; 16]>; BONES] = [None; BONES];
    for &b in &skel.order {
        if b == 0 || b >= BONES {
            continue;
        }
        let p = skel.bones[b].parent;
        let at = if p != 0 {
            let Some(q) = m[p] else { continue };
            let (ob, op) = (skel.bones[b].rest, skel.bones[p].rest);
            xform(&q, [(ob[0] - op[0]) as f32, (ob[1] - op[1]) as f32, 0.0])
        } else {
            places[b].unwrap_or([0.0; 3])
        };
        let mut l = rotation(key.degrees(b));
        l[12] = at[0];
        l[13] = at[1];
        l[14] = at[2];
        m[b] = Some(l);
    }
    m
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample() -> [u8; KEY_LEN] {
        // the game's shape: bone 1 a new place, 2 3 7 12 14 19 a step, the rest angles only
        let mut k = Key { bones: [BoneKey::default(); BONES] };
        for i in 1..BONES {
            k.bones[i].angle = [(i * 37 % 1024) as u16, (i * 91 % 1024) as u16, (i * 13 % 1024) as u16];
            k.bones[i].place = match i {
                1 => Place::New([-12, 90, 300]),
                2 | 3 | 7 | 12 | 14 | 19 => Place::Step([i as i8, -(i as i8), 100]),
                _ => Place::None,
            };
        }
        k.encode().unwrap()
    }

    #[test]
    fn decode_encode_is_exact() {
        let b = sample();
        let k = Key::decode(&b).unwrap();
        assert_eq!(k.encode().unwrap(), b);
        let p = k.places();
        assert_eq!(p[1], Some([-12.0, 90.0, 300.0]));
        assert_eq!(p[7], Some([-12.0 + 3.5, 90.0 - 3.5, 350.0]));
        assert_eq!(p[4], None);
    }

    #[test]
    fn edits_round_trip() {
        let mut k = Key::decode(&sample()).unwrap();
        k.set_degrees(5, [90.0, -90.0, 359.9]);
        assert_eq!(k.bones[5].angle, [256, 768, 0]);
        k.set_place(12, [0.0, 100.0, 310.0]);
        let back = Key::decode(&k.encode().unwrap()).unwrap();
        assert_eq!(back, k);
        assert_eq!(back.places()[12], Some([0.0, 100.0, 310.0]));
        // a step past what 3 bytes hold is held at the most
        k.set_place(12, [0.0, 1000.0, 310.0]);
        assert_eq!(k.places()[12].unwrap()[1], 90.0 + 63.5);
    }

    #[test]
    fn blend_goes_the_short_way() {
        let mut a = Key::decode(&sample()).unwrap();
        let mut b = a.clone();
        a.set_degrees(4, [350.0, 0.0, 0.0]);
        b.set_degrees(4, [10.0, 0.0, 0.0]);
        let h = a.blend(&b, 0.5);
        assert!(h.degrees(4)[0] < 1.0 || h.degrees(4)[0] > 359.0);
    }

    #[test]
    fn zero_turn_is_identity() {
        let r = rotation([0.0; 3]);
        assert_eq!(xform(&r, [1.0, 2.0, 3.0]), [1.0, 2.0, 3.0]);
    }
}
