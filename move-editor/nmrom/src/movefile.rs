//! The editor's file for one move (`.nmmove`, JSON): everything the move is in the game -- its steps' records and every
//! animation file of each step -- so it can be edited, kept, and brought back in on its own. Byte data is hex, so the
//! file stays readable and diffable. A file is checked whole before anything takes it in.

use crate::anim::{Anim, HEADER_LEN, KEY_LEN};
use crate::moves::{Move, RECORD_LEN};
use crate::rom::{Rom, RomError};
use serde::{Deserialize, Serialize};

pub const FORMAT: &str = "unm-move";
pub const VERSION: u32 = 1;

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct MoveFile {
    pub format: String,
    pub version: u32,
    /// the ROM it came from (its header title)
    pub game: String,
    pub number: u32,
    pub name: String,
    pub kind: String,
    pub steps: Vec<StepFile>,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct StepFile {
    pub number: u32,
    /// 36 bytes, hex; none when the step has no record of its own
    pub record: Option<String>,
    /// one per man in the step, in the game's order (0 the attacker, 1 the defender, 2 ...)
    pub roles: Vec<AnimFile>,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct AnimFile {
    pub role: u32,
    /// the game's file number it came from
    pub file: u32,
    pub header: String,
    pub keys: Vec<String>,
}

pub fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02X}")).collect()
}

pub fn unhex(s: &str) -> Option<Vec<u8>> {
    let s = s.trim();
    if s.len() % 2 != 0 {
        return None;
    }
    (0..s.len()).step_by(2).map(|i| u8::from_str_radix(&s[i..i + 2], 16).ok()).collect()
}

#[derive(Debug)]
pub enum MoveFileError {
    Rom(RomError),
    Json(String),
    Bad(String),
}

impl std::fmt::Display for MoveFileError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            MoveFileError::Rom(e) => write!(f, "{e}"),
            MoveFileError::Json(e) => write!(f, "not a move file: {e}"),
            MoveFileError::Bad(e) => write!(f, "{e}"),
        }
    }
}

impl From<RomError> for MoveFileError {
    fn from(e: RomError) -> Self {
        MoveFileError::Rom(e)
    }
}

impl AnimFile {
    pub fn from_anim(role: u32, file: u32, a: &Anim) -> AnimFile {
        AnimFile { role, file, header: hex(&a.header), keys: a.keys.iter().map(|k| hex(k)).collect() }
    }
    pub fn to_anim(&self) -> Result<Anim, MoveFileError> {
        let h = unhex(&self.header).filter(|h| h.len() == HEADER_LEN).ok_or_else(|| {
            MoveFileError::Bad(format!("role {}: the header isn't {HEADER_LEN} bytes of hex", self.role))
        })?;
        let mut header = [0u8; HEADER_LEN];
        header.copy_from_slice(&h);
        let mut keys = Vec::with_capacity(self.keys.len());
        for (i, k) in self.keys.iter().enumerate() {
            let b = unhex(k).filter(|b| b.len() == KEY_LEN).ok_or_else(|| {
                MoveFileError::Bad(format!("role {}: key {i} isn't {KEY_LEN} bytes of hex", self.role))
            })?;
            let mut a = [0u8; KEY_LEN];
            a.copy_from_slice(&b);
            keys.push(a);
        }
        if keys.is_empty() {
            return Err(MoveFileError::Bad(format!("role {}: no keys", self.role)));
        }
        Ok(Anim { header, keys })
    }
}

impl MoveFile {
    /// A move as the ROM has it.
    pub fn from_rom(rom: &Rom, m: &Move) -> Result<MoveFile, MoveFileError> {
        let mut steps = Vec::new();
        for s in &m.steps {
            let mut roles = Vec::new();
            for (k, f) in s.files().enumerate() {
                let a = Anim::parse(&rom.file(f)?)
                    .map_err(|e| MoveFileError::Bad(format!("animation file {f}: {e}")))?;
                roles.push(AnimFile::from_anim(k as u32, f, &a));
            }
            steps.push(StepFile { number: s.number, record: s.record.map(|r| hex(&r)), roles });
        }
        Ok(MoveFile {
            format: FORMAT.into(),
            version: VERSION,
            game: rom.title.clone(),
            number: m.number,
            name: m.name.clone(),
            kind: m.kind().label(),
            steps,
        })
    }

    pub fn to_json(&self) -> String {
        serde_json::to_string_pretty(self).expect("a move file always serializes")
    }

    /// Reads and checks a move file: the format, the version, every record and every animation.
    pub fn from_json(s: &str) -> Result<MoveFile, MoveFileError> {
        let f: MoveFile = serde_json::from_str(s).map_err(|e| MoveFileError::Json(e.to_string()))?;
        f.check()?;
        Ok(f)
    }

    pub fn check(&self) -> Result<(), MoveFileError> {
        if self.format != FORMAT {
            return Err(MoveFileError::Bad(format!("format \"{}\", not \"{FORMAT}\"", self.format)));
        }
        if self.version != VERSION {
            return Err(MoveFileError::Bad(format!("version {} (this editor reads {VERSION})", self.version)));
        }
        if self.steps.is_empty() {
            return Err(MoveFileError::Bad("no steps".into()));
        }
        for s in &self.steps {
            if let Some(r) = &s.record {
                if unhex(r).map(|b| b.len()) != Some(RECORD_LEN) {
                    return Err(MoveFileError::Bad(format!("step {}: the record isn't {RECORD_LEN} bytes", s.number)));
                }
            }
            if s.roles.is_empty() {
                return Err(MoveFileError::Bad(format!("step {}: no animations", s.number)));
            }
            for r in &s.roles {
                r.to_anim()?;
            }
        }
        Ok(())
    }

    /// A file-name-safe name: "01880_Some_Move.nmmove"
    pub fn file_name(&self) -> String {
        let n: String = self
            .name
            .chars()
            .map(|c| if c.is_ascii_alphanumeric() { c } else { '_' })
            .collect::<String>()
            .split('_')
            .filter(|s| !s.is_empty())
            .collect::<Vec<_>>()
            .join("_");
        format!("{:05}_{}.nmmove", self.number, if n.is_empty() { "move".into() } else { n })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample() -> MoveFile {
        let mut a = vec![0x10, 0x05, 0, 0];
        a.extend(std::iter::repeat(3u8).take(KEY_LEN * 2));
        let anim = Anim::parse(&a).unwrap();
        MoveFile {
            format: FORMAT.into(),
            version: VERSION,
            game: "TEST".into(),
            number: 1880,
            name: "Test Slam".into(),
            kind: "pair".into(),
            steps: vec![StepFile {
                number: 1880,
                record: Some(hex(&[1u8; RECORD_LEN])),
                roles: vec![AnimFile::from_anim(0, 100, &anim), AnimFile::from_anim(1, 101, &anim)],
            }],
        }
    }

    #[test]
    fn json_round_trip() {
        let m = sample();
        let back = MoveFile::from_json(&m.to_json()).unwrap();
        assert_eq!(back, m);
        assert_eq!(m.file_name(), "01880_Test_Slam.nmmove");
    }

    #[test]
    fn rejects_damaged_files() {
        let mut m = sample();
        m.steps[0].roles[1].keys[0].pop();
        assert!(MoveFile::from_json(&m.to_json()).is_err());
        let mut m = sample();
        m.version = 99;
        assert!(MoveFile::from_json(&m.to_json()).is_err());
        let mut m = sample();
        m.steps[0].record = Some("00".into());
        assert!(MoveFile::from_json(&m.to_json()).is_err());
        assert!(MoveFile::from_json("{}").is_err());
    }
}
