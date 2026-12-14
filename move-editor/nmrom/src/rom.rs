//! The user's own ROM: byte order, the game's file table, and its LZSS packing.
//!
//! The game keeps its data as numbered files: a table of big-endian u32 offsets from a data base (bit 0 set: the file is
//! LZSS-packed, its unpacked size first). The numbers below are the project's own measurements of the USA Rev 1 ROM
//! (tools/handlers/handlers/aki/romtable.py); nothing of the ROM itself is in this source.

use std::fmt;

/// Where the file table is, how many entries it has, and the data base (USA Rev 1).
const TABLE_AT: usize = 0x16C31D8;
const TABLE_N: usize = 19459;
const DATA_BASE: usize = 0x1BD150;

/// The main code segment: RAM 0x80000400.. is ROM 0x1000.. (not packed).
const MAIN_VRAM: u32 = 0x8000_0400;
const MAIN_ROM: usize = 0x1000;

#[derive(Debug)]
pub enum RomError {
    Io(std::io::Error),
    NotN64,
    NotNoMercy(String),
    Table,
    NoFile(u32),
}

impl fmt::Display for RomError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            RomError::Io(e) => write!(f, "can't read the ROM: {e}"),
            RomError::NotN64 => write!(f, "not an N64 ROM (.z64, .n64 or .v64)"),
            RomError::NotNoMercy(t) => write!(f, "not WWF No Mercy (its header says \"{t}\")"),
            RomError::Table => write!(f, "the file table isn't where the USA Rev 1 ROM has it (another version?)"),
            RomError::NoFile(n) => write!(f, "no file {n}"),
        }
    }
}

impl std::error::Error for RomError {}

pub struct Rom {
    data: Vec<u8>,
    table: Vec<u32>,
    pub title: String,
    /// file 0x2BF, read once: every animation file's 36-byte record
    anim_records: std::sync::OnceLock<Vec<u8>>,
}

impl Rom {
    pub fn open(path: &std::path::Path) -> Result<Rom, RomError> {
        let raw = std::fs::read(path).map_err(RomError::Io)?;
        Rom::from_bytes(raw)
    }

    /// Any of the three byte orders, made big-endian (.z64).
    pub fn from_bytes(mut data: Vec<u8>) -> Result<Rom, RomError> {
        if data.len() < 0x40 {
            return Err(RomError::NotN64);
        }
        match &data[..4] {
            [0x80, 0x37, 0x12, 0x40] => {}
            [0x37, 0x80, 0x40, 0x12] => data.chunks_exact_mut(2).for_each(|c| c.swap(0, 1)),
            [0x40, 0x12, 0x37, 0x80] => data.chunks_exact_mut(4).for_each(|c| c.reverse()),
            _ => return Err(RomError::NotN64),
        }
        let title: String = data[0x20..0x34].iter().map(|&b| b as char).collect::<String>().trim().to_string();
        if !title.to_ascii_uppercase().contains("MERCY") {
            return Err(RomError::NotNoMercy(title));
        }
        if data.len() < TABLE_AT + 4 * TABLE_N {
            return Err(RomError::Table);
        }
        let table: Vec<u32> = (0..TABLE_N).map(|i| be32(&data, TABLE_AT + 4 * i)).collect();
        // sanity: the offsets only go up, and stay in the ROM
        let ok = table.windows(2).all(|w| (w[0] & !1) <= (w[1] & !1))
            && (table[TABLE_N - 1] & !1) as usize + DATA_BASE <= data.len();
        if !ok {
            return Err(RomError::Table);
        }
        Ok(Rom { data, table, title, anim_records: std::sync::OnceLock::new() })
    }

    /// How many files (numbered 1..=count).
    pub fn count(&self) -> u32 {
        (TABLE_N - 1) as u32
    }

    /// File `i` (1-based), unpacked.
    /// an animation file's 36-byte record (file 0x2BF: when it's struck, its sounds ...), by the file's number
    pub fn anim_record(&self, file: u32) -> Option<[u8; 36]> {
        let all = self.anim_records.get_or_init(|| self.file(0x2BF).unwrap_or_default());
        let i = file.checked_sub(crate::anim::FIRST_ANIM_FILE)? as usize;
        all.get(i * 36..i * 36 + 36).map(|s| s.try_into().unwrap())
    }

    pub fn file(&self, i: u32) -> Result<Vec<u8>, RomError> {
        let i = i as usize;
        if i == 0 || i >= TABLE_N {
            return Err(RomError::NoFile(i as u32));
        }
        let a = (self.table[i - 1] & !1) as usize + DATA_BASE;
        let b = (self.table[i] & !1) as usize + DATA_BASE;
        let raw = &self.data[a..b];
        if self.table[i - 1] & 1 != 0 && raw.len() >= 4 {
            let n = be32(raw, 0) as usize;
            if n <= 0x40_0000 {
                return Ok(lzss(raw, n));
            }
        }
        Ok(raw.to_vec())
    }

    /// `n` bytes of the ROM at offset `at` (None past its end).
    pub fn raw(&self, at: usize, n: usize) -> Option<&[u8]> {
        self.data.get(at..at.checked_add(n)?)
    }

    /// `n` bytes of the main code segment at RAM address `vaddr`.
    pub fn main(&self, vaddr: u32, n: usize) -> &[u8] {
        let o = (vaddr - MAIN_VRAM) as usize + MAIN_ROM;
        &self.data[o..o + n]
    }
}

pub fn be32(b: &[u8], o: usize) -> u32 {
    u32::from_be_bytes([b[o], b[o + 1], b[o + 2], b[o + 3]])
}

pub fn be16(b: &[u8], o: usize) -> u16 {
    u16::from_be_bytes([b[o], b[o + 1]])
}

pub fn bes16(b: &[u8], o: usize) -> i16 {
    be16(b, o) as i16
}

/// The LZSS the game's files use: a 4 KB ring starting at 0xFEE, flag bytes read low bit first, a back reference of a
/// 12-bit ring position and a 4-bit length + 3. The packed data starts after the 4-byte size.
pub fn lzss(src: &[u8], n: usize) -> Vec<u8> {
    let mut out = Vec::with_capacity(n);
    let mut ring = [0u8; 0x1000];
    let mut r = 0xFEEusize;
    let mut i = 4usize;
    let mut flags: u32 = 0;
    while out.len() < n && i < src.len() {
        flags >>= 1;
        if flags & 0x100 == 0 {
            flags = src[i] as u32 | 0xFF00;
            i += 1;
        }
        if flags & 1 != 0 {
            if i >= src.len() {
                break;
            }
            let c = src[i];
            i += 1;
            out.push(c);
            ring[r] = c;
            r = (r + 1) & 0xFFF;
        } else {
            if i + 1 >= src.len() {
                break;
            }
            let lo = src[i] as usize;
            let hi = src[i + 1] as usize;
            i += 2;
            let pos = lo | ((hi & 0xF0) << 4);
            let len = (hi & 0xF) + 3;
            for k in 0..len {
                let c = ring[(pos + k) & 0xFFF];
                if out.len() < n {
                    out.push(c);
                }
                ring[r] = c;
                r = (r + 1) & 0xFFF;
            }
        }
    }
    out.resize(n, 0);
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lzss_literals_and_a_back_reference() {
        // 4-byte size, then: flags 0b0000_0111 (three literals, then a reference), "abc", ref to ring 0xFEE len 3
        let src = [0, 0, 0, 6, 0x07, b'a', b'b', b'c', 0xEE, 0xF0];
        assert_eq!(lzss(&src, 6), b"abcabc");
    }

    #[test]
    fn byte_orders() {
        let mut z = vec![0u8; 0x40];
        z[..4].copy_from_slice(&[0x80, 0x37, 0x12, 0x40]);
        z[0x20..0x2C].copy_from_slice(b"WWF NO MERCY");
        let mut v = z.clone();
        v.chunks_exact_mut(2).for_each(|c| c.swap(0, 1));
        // too small for the table: but the byte order and title pass first
        assert!(matches!(Rom::from_bytes(z), Err(RomError::Table)));
        assert!(matches!(Rom::from_bytes(v), Err(RomError::Table)));
        assert!(matches!(Rom::from_bytes(vec![1u8; 0x40]), Err(RomError::NotN64)));
    }
}
