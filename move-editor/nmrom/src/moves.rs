//! The game's moves: each named move (a multiple of 10) and its steps (the move's number and the ones after it), each
//! step with its record (36 bytes: damage, timing, where it goes on to ...) and its run of animation files (one per man
//! in the move: the attacker's, the defender's, a partner's ...).
//!
//! Tables (the project's own findings: qa/move_audit.py, tools/handlers/movelib.py): file 0x1F0 [move] -> s16 animation
//! index (file = index + ANIM_FILE0), file 0x1F1 [move] -> s16 record number, file 0x1EF the records (36 bytes each),
//! files 0x6A..0x6E the move name strings and file 0x69 [move / 10] (20 bytes) the name's number.

use crate::rom::{be16, be32, bes16, Rom, RomError};

pub const ANIM_FILE0: u32 = 0x3322;
/// One past the last animation file: a step's files never run past it.
const ANIM_END: u32 = crate::anim::FIRST_ANIM_FILE + crate::anim::ANIM_FILE_COUNT;
const FILE_ANIM_INDEX: u32 = 0x1F0;
const FILE_RECORD_INDEX: u32 = 0x1F1;
const FILE_RECORDS: u32 = 0x1EF;
const FILE_NAME_RECORDS: u32 = 0x69;
const FILE_NAMES: [u32; 5] = [0x6A, 0x6B, 0x6C, 0x6D, 0x6E];
pub const RECORD_LEN: usize = 36;
/// the most steps a move has (its number to number + 9)
const MAX_STEPS: u32 = 10;

/// How many men a step animates, as the run of animation files says (inferred from where the next move's run starts:
/// 1 a man alone, 2 attacker and defender, 3 three men (a double team), 5 a dive's set, 8 a hold's block -- the hold's
/// loop and its endings). Shown as inferred in the editor.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord, serde::Serialize, serde::Deserialize)]
pub enum Kind {
    Solo,
    Pair,
    Team,
    Dive,
    Hold,
    Other(u8),
}

impl Kind {
    pub fn of_roles(n: u32) -> Kind {
        match n {
            1 => Kind::Solo,
            2 => Kind::Pair,
            3 => Kind::Team,
            5 => Kind::Dive,
            8 => Kind::Hold,
            n => Kind::Other(n as u8),
        }
    }
    pub fn label(&self) -> String {
        match self {
            Kind::Solo => "solo".into(),
            Kind::Pair => "pair".into(),
            Kind::Team => "team (3 men)".into(),
            Kind::Dive => "dive".into(),
            Kind::Hold => "hold".into(),
            Kind::Other(n) => format!("{n} files"),
        }
    }
}

/// What a step's run of animation files plays as, one clip at a time: who is in it (the man's name in the move, and which
/// of the run's files is his). A pair: the attacker and the defender. Three: a double team -- the lead, his partner, the
/// man (mod movex.c). Five: a turnbuckle dive's parts, one man each (its flight, its landing, the miss ...). Eight: a
/// hold's block -- the hold's pair, then its three endings' pairs. Otherwise pairs, then one left alone.
#[derive(Clone, Debug, PartialEq)]
pub struct Clip {
    pub label: String,
    pub men: Vec<(String, usize)>,
}

pub fn clips(files: usize) -> Vec<Clip> {
    let man = |who: &str, i: usize| (who.to_string(), i);
    let pairs = |n: usize, names: &dyn Fn(usize) -> String| -> Vec<Clip> {
        (0..n / 2)
            .map(|p| Clip { label: names(p), men: vec![man("attacker", 2 * p), man("defender", 2 * p + 1)] })
            .chain((n % 2 == 1).then(|| Clip { label: format!("file {}", n), men: vec![man("attacker", n - 1)] }))
            .collect()
    };
    match files {
        0 => vec![],
        1 => vec![Clip { label: "the move".into(), men: vec![man("attacker", 0)] }],
        2 => pairs(2, &|_| "the move".into()),
        3 => vec![Clip { label: "the move".into(), men: vec![man("lead", 0), man("partner", 1), man("the man", 2)] }],
        5 => (0..5).map(|i| Clip { label: format!("part {}", i + 1), men: vec![man("attacker", i)] }).collect(),
        8 => pairs(8, &|p| if p == 0 { "the hold".into() } else { format!("ending {p}") }),
        n => pairs(n, &|p| format!("pair {}", p + 1)),
    }
}

#[derive(Clone, Debug)]
pub struct Step {
    pub number: u32,
    /// the first animation file of the step's run
    pub first_file: u32,
    /// how many animation files the run has (inferred)
    pub roles: u32,
    pub record_number: i16,
    pub record: Option<[u8; RECORD_LEN]>,
}

impl Step {
    pub fn files(&self) -> impl Iterator<Item = u32> + '_ {
        (0..self.roles).map(move |k| self.first_file + k)
    }
    /// the record's way on: the moveset entry the move goes on to (0 none)
    pub fn way_on(&self) -> i16 {
        self.record.map(|r| bes16(&r, 4)).unwrap_or(0)
    }
    /// the record's flags word (+0x20)
    pub fn flags(&self) -> u32 {
        self.record.map(|r| be32(&r, 0x20)).unwrap_or(0)
    }
}

#[derive(Clone, Debug)]
pub struct Move {
    pub number: u32,
    pub name: String,
    pub steps: Vec<Step>,
}

impl Move {
    pub fn kind(&self) -> Kind {
        self.steps.first().map(|s| Kind::of_roles(s.roles)).unwrap_or(Kind::Solo)
    }
}

pub struct MoveTable {
    pub moves: Vec<Move>,
    pub records: Vec<u8>,
}

fn names(rom: &Rom) -> Result<Vec<String>, RomError> {
    let mut out = Vec::new();
    for f in FILE_NAMES {
        let d = rom.file(f)?;
        if d.len() < 2 {
            continue;
        }
        let n = be16(&d, 0) as usize / 2;
        for k in 0..n {
            if 2 * k + 2 > d.len() {
                break;
            }
            let o = be16(&d, 2 * k) as usize;
            let end = d[o.min(d.len())..].iter().position(|&b| b == 0).map(|p| o + p).unwrap_or(d.len());
            out.push(d[o.min(end)..end].iter().map(|&b| b as char).collect());
        }
    }
    Ok(out)
}

/// The move's name for the screen: no take numbers or notes in brackets.
pub fn clean_name(s: &str) -> String {
    let mut out = String::new();
    let mut depth = 0;
    for c in s.chars() {
        match c {
            '[' | '(' => depth += 1,
            ']' | ')' => depth = (depth - 1).max(0),
            _ if depth == 0 && (c == ' ' || c.is_ascii_graphic()) => out.push(c),
            _ => {}
        }
    }
    let out = out.split_whitespace().collect::<Vec<_>>().join(" ");
    // a slot without a real name holds stray bytes: no name at all
    if out.chars().filter(|c| c.is_ascii_alphabetic()).count() < 2 {
        return String::new();
    }
    out
}

impl MoveTable {
    pub fn read(rom: &Rom) -> Result<MoveTable, RomError> {
        let anim_ix = rom.file(FILE_ANIM_INDEX)?;
        let rec_ix = rom.file(FILE_RECORD_INDEX)?;
        let records = rom.file(FILE_RECORDS)?;
        let name_recs = rom.file(FILE_NAME_RECORDS)?;
        let strings = names(rom)?;
        let n_ix = (anim_ix.len() / 2) as u32;
        let ix = |m: u32| -> i16 { if m < n_ix { bes16(&anim_ix, 2 * m as usize) } else { 0 } };
        let rix = |m: u32| -> i16 { if (2 * m as usize + 2) <= rec_ix.len() { bes16(&rec_ix, 2 * m as usize) } else { 0 } };

        // each used animation index: how far it is to the next used one (the run's length)
        let mut used: Vec<i16> = (0..n_ix).map(ix).filter(|&a| a > 0).collect();
        used.sort_unstable();
        used.dedup();
        let run_len = |a: i16| -> u32 {
            match used.binary_search(&a) {
                Ok(p) if p + 1 < used.len() => {
                    let g = (used[p + 1] - a) as u32;
                    if g <= 8 { g } else { 2 }
                }
                _ => 2,
            }
        };

        let mut moves = Vec::new();
        for i in 0..(name_recs.len() / 20) as u32 {
            let k = be16(&name_recs, 20 * i as usize) as usize;
            let name = strings.get(k).map(|s| clean_name(s)).unwrap_or_default();
            if name.is_empty() {
                continue;
            }
            let number = 10 * i;
            let mut steps = Vec::new();
            for s in 0..MAX_STEPS {
                let m = number + s;
                let a = ix(m);
                if a <= 0 {
                    break;
                }
                let r = rix(m);
                let record = if r > 0 && (r as usize + 1) * RECORD_LEN <= records.len() {
                    let mut b = [0u8; RECORD_LEN];
                    b.copy_from_slice(&records[r as usize * RECORD_LEN..(r as usize + 1) * RECORD_LEN]);
                    Some(b)
                } else {
                    None
                };
                steps.push(Step { number: m, first_file: a as u32 + ANIM_FILE0, roles: run_len(a).min(ANIM_END.saturating_sub(a as u32 + ANIM_FILE0)).max(1), record_number: r, record });
            }
            moves.push(Move { number, name, steps });
        }
        Ok(MoveTable { moves, records })
    }
}
