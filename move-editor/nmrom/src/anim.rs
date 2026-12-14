//! An animation file: a 4-byte header, then key poses of 0x62 bytes each (the game streams them two frames to a key:
//! exe src/game/lifted.cpp, start_animation_stream). Header bytes 0-1: the stance it ends in (kind << 10) and its speed
//! (the low 10 bits) (mod/NOTES.md); bytes 2-3 kept as they are.
//!
//! What the 0x62 bytes of a key hold (the bones' angles and the man's place) is not decoded yet: the editor keeps them
//! as they are, so a move goes out and back in unchanged, and shows them raw.

pub const KEY_LEN: usize = 0x62;
pub const HEADER_LEN: usize = 4;
pub const FIRST_ANIM_FILE: u32 = 0x2DD9;
pub const ANIM_FILE_COUNT: u32 = 0x169B;

#[derive(Clone, Debug, PartialEq)]
pub struct Anim {
    pub header: [u8; HEADER_LEN],
    pub keys: Vec<[u8; KEY_LEN]>,
}

#[derive(Debug)]
pub enum AnimError {
    TooShort,
    Ragged(usize),
}

impl std::fmt::Display for AnimError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            AnimError::TooShort => write!(f, "shorter than its header"),
            AnimError::Ragged(n) => write!(f, "{n} bytes after the header isn't a whole number of keys"),
        }
    }
}

impl Anim {
    pub fn parse(d: &[u8]) -> Result<Anim, AnimError> {
        if d.len() < HEADER_LEN {
            return Err(AnimError::TooShort);
        }
        let body = &d[HEADER_LEN..];
        if body.len() % KEY_LEN != 0 {
            return Err(AnimError::Ragged(body.len()));
        }
        let mut header = [0u8; HEADER_LEN];
        header.copy_from_slice(&d[..HEADER_LEN]);
        let keys = body
            .chunks_exact(KEY_LEN)
            .map(|c| {
                let mut k = [0u8; KEY_LEN];
                k.copy_from_slice(c);
                k
            })
            .collect();
        Ok(Anim { header, keys })
    }

    pub fn to_bytes(&self) -> Vec<u8> {
        let mut out = self.header.to_vec();
        for k in &self.keys {
            out.extend_from_slice(k);
        }
        out
    }

    /// the stance the man is left in when it ends
    pub fn end_pose(&self) -> u16 {
        u16::from_be_bytes([self.header[0], self.header[1]]) >> 10
    }
    pub fn speed(&self) -> u16 {
        u16::from_be_bytes([self.header[0], self.header[1]]) & 0x3FF
    }
    pub fn set_end_pose(&mut self, k: u16) {
        let v = ((k & 0x3F) << 10) | self.speed();
        self.header[..2].copy_from_slice(&v.to_be_bytes());
    }
    pub fn set_speed(&mut self, s: u16) {
        let v = (self.end_pose() << 10) | (s & 0x3FF);
        self.header[..2].copy_from_slice(&v.to_be_bytes());
    }
    /// frames: two a key
    pub fn frames(&self) -> usize {
        self.keys.len() * 2
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn round_trip_and_header_fields() {
        let mut d = vec![0x10, 0x05, 0xAA, 0xBB];
        d.extend(std::iter::repeat(7u8).take(KEY_LEN * 3));
        let mut a = Anim::parse(&d).unwrap();
        assert_eq!(a.keys.len(), 3);
        assert_eq!(a.end_pose(), 4);
        assert_eq!(a.speed(), 5);
        assert_eq!(a.to_bytes(), d);
        a.set_speed(9);
        a.set_end_pose(2);
        assert_eq!((a.end_pose(), a.speed()), (2, 9));
        assert_eq!(&a.header[2..], &[0xAA, 0xBB]);
        assert!(Anim::parse(&d[..10]).is_err());
    }
}
