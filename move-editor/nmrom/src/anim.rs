//! An animation file: a 4-byte header, then key poses of 0x62 bytes each (pose.rs: what a key holds). The game plays a
//! key every other frame and half the way to the next one between (exe src/main/arcade_bones.cpp drive). Header bytes
//! 0-1: the stance it ends in (kind << 10) and its speed (the low 10 bits; the game reads it x 0.3515625); bytes 2-3:
//! its length in frames, s16 (mod src/movex.c anim_frames: the game's func_80011A54 reads it -- in the game's files it
//! is 2 x keys less 1 to 3). Each file also has a 36-byte record in file 0x2BF (when it's struck, its sounds ...).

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
    /// frames there are keys for: two a key
    pub fn frames(&self) -> usize {
        self.keys.len() * 2
    }
    /// the length the game plays it for (header bytes 2-3)
    pub fn length(&self) -> i16 {
        i16::from_be_bytes([self.header[2], self.header[3]])
    }
    pub fn set_length(&mut self, n: i16) {
        self.header[2..].copy_from_slice(&n.to_be_bytes());
    }
    pub fn key(&self, i: usize) -> Option<crate::pose::Key> {
        crate::pose::Key::decode(self.keys.get(i)?).ok()
    }
    /// a key added (`at` its place), removed, the length kept as many frames short of two a key as it was
    pub fn insert_key(&mut self, at: usize, k: [u8; KEY_LEN]) {
        let short = self.frames() as i16 - self.length();
        self.keys.insert(at.min(self.keys.len()), k);
        self.set_length(self.frames() as i16 - short);
    }
    pub fn remove_key(&mut self, at: usize) {
        if self.keys.len() > 1 && at < self.keys.len() {
            let short = self.frames() as i16 - self.length();
            self.keys.remove(at);
            self.set_length((self.frames() as i16 - short).max(1));
        }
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
        a.set_length(5);
        a.insert_key(1, [0u8; KEY_LEN]);
        assert_eq!((a.keys.len(), a.length()), (4, 7));
        a.remove_key(0);
        assert_eq!((a.keys.len(), a.length()), (3, 5));
        assert!(Anim::parse(&d[..10]).is_err());
    }
}
