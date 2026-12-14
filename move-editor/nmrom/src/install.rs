//! A move file put into the game: into a wrestler folder, as one of his own moves -- the form the game reads (exe
//! src/main/arcade_wrestlers.cpp read_own_moves; its folder README):
//!
//! ```text
//!     <wrestler folder>\moves\movex.json   {"moves": {"<name>": {"on": <the No Mercy move it's played on: its record,
//!                                          its timing>, "anims": [<files>], "records": [<36 bytes of hex each>],
//!                                          "then": {"anims": [8 files], "records": [8]}}}}
//!     <wrestler folder>\moves\anims\*.bin  the animations, as the game plays them (No Mercy's form)
//! ```
//!
//! and his moveset (moves.json, a slot list) names it "own:<name>" in place of the move it was. The game gives the
//! files game file numbers while a match has him in it. "anims": the first step's files -- the attacker's and the
//! defender's (a one-man move gets the game's own defender file, the one after his, as the game plays it), or more for
//! a move with more men (a double team's three, a dive's five: the game's exe from this branch on). "then": the hold the
//! move goes on to (a step of 8 files: the hold's pair and its three endings' pairs).

use crate::movefile::{unhex, MoveFile};
use crate::rom::Rom;
use serde_json::{json, Value};
use std::path::{Path, PathBuf};

pub struct Installed {
    /// the name the moveset uses: "own:<name>"
    pub id: String,
    pub files: Vec<PathBuf>,
    /// how many of his moveset's slots now play it
    pub slots: usize,
    pub notes: Vec<String>,
}

/// a name the game's moves.json can use (it compares them lower case)
pub fn own_name(s: &str) -> String {
    let n: String = s
        .trim()
        .to_lowercase()
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() { c } else { '_' })
        .collect::<String>()
        .split('_')
        .filter(|p| !p.is_empty())
        .collect::<Vec<_>>()
        .join("_");
    if n.is_empty() {
        "move".into()
    } else {
        n
    }
}

/// one step's animations into anims\: (the files' names relative to moves\, their records)
fn write_files(
    rom: Option<&Rom>,
    f: &MoveFile,
    step: usize,
    stem: &str,
    anims_dir: &Path,
    out: &mut Vec<PathBuf>,
) -> Result<(Vec<String>, Vec<String>), String> {
    let s = &f.steps[step];
    let mut names = Vec::new();
    let mut records = Vec::new();
    let mut put = |k: usize, bytes: Vec<u8>, record: String| -> Result<(), String> {
        let name = format!("{stem}_{k}.bin");
        let p = anims_dir.join(&name);
        std::fs::write(&p, bytes).map_err(|e| format!("{}: {e}", p.display()))?;
        out.push(p);
        names.push(format!("anims/{name}"));
        records.push(record);
        Ok(())
    };
    let record_of = |file: u32, given: &Option<String>| -> Result<String, String> {
        if let Some(r) = given {
            return Ok(r.to_uppercase());
        }
        rom.and_then(|r| r.anim_record(file)).map(|r| crate::movefile::hex(&r)).ok_or_else(|| {
            format!("animation file {file} has no record in the move file (a version 1 file): install it with its ROM")
        })
    };
    for (k, r) in s.roles.iter().enumerate() {
        let a = r.to_anim().map_err(|e| e.to_string())?;
        put(k, a.to_bytes(), record_of(r.file, &r.record)?)?;
    }
    if s.roles.len() == 1 {
        // a one-man move: the game plays the next file for the man (the defender's), so it comes along as the game has it
        let rom = rom.ok_or("a one-man move takes its defender's file from the ROM: install it with its ROM")?;
        let next = s.roles[0].file + 1;
        let d = rom.file(next).map_err(|e| e.to_string())?;
        put(1, d, record_of(next, &None)?)?;
    }
    Ok((names, records))
}

pub fn install(rom: Option<&Rom>, f: &MoveFile, folder: &Path, name: &str, put_in_moveset: bool) -> Result<Installed, String> {
    f.check().map_err(|e| e.to_string())?;
    if !folder.is_dir() {
        return Err(format!("{} isn't a folder", folder.display()));
    }
    if !folder.join("wrestler.json").is_file() {
        return Err(format!("{} has no wrestler.json: pick a wrestler's folder (the game's wrestlers\\...)", folder.display()));
    }
    let first = &f.steps[0];
    if first.roles.len() > 8 {
        return Err(format!("its first step has {} animations: the game takes 2 to 8", first.roles.len()));
    }
    let name = own_name(name);
    let moves_dir = folder.join("moves");
    let anims_dir = moves_dir.join("anims");
    std::fs::create_dir_all(&anims_dir).map_err(|e| format!("{}: {e}", anims_dir.display()))?;
    let mut files = Vec::new();
    let mut notes = Vec::new();
    let (anims, records) = write_files(rom, f, 0, &name, &anims_dir, &mut files)?;
    if anims.len() > 2 {
        notes.push(format!(
            "it has {} animations: the game reads more than two for a move of a folder's own from this branch's exe on",
            anims.len()
        ));
    }
    let mut entry = json!({ "on": f.number, "anims": anims, "records": records });
    let hold = f.steps.iter().position(|s| s.roles.len() == 8).filter(|&i| i > 0);
    if let Some(h) = hold {
        let (a, r) = write_files(rom, f, h, &format!("{name}_then"), &anims_dir, &mut files)?;
        entry["then"] = json!({ "anims": a, "records": r });
    }
    if f.steps.len() > 1 + hold.is_some() as usize {
        notes.push("its later steps play as the game has them: the move's record leads on to them".into());
    }
    // movex.json: his own moves, this one added (or put in place of one of the same name)
    let mx = moves_dir.join("movex.json");
    let mut doc: Value = std::fs::read_to_string(&mx)
        .ok()
        .and_then(|s| serde_json::from_str(&s).ok())
        .filter(|v: &Value| v.get("moves").map(|m| m.is_object()).unwrap_or(false))
        .unwrap_or_else(|| json!({ "moves": {} }));
    doc["moves"][&name] = entry;
    std::fs::write(&mx, serde_json::to_string_pretty(&doc).unwrap()).map_err(|e| format!("{}: {e}", mx.display()))?;
    files.push(mx);
    let id = format!("own:{name}");
    // his moveset: every slot that has the move gets his own instead
    let mut slots = 0;
    if put_in_moveset {
        let mj = folder.join("moves.json");
        match std::fs::read_to_string(&mj).ok().and_then(|s| serde_json::from_str::<Value>(&s).ok()) {
            Some(mut ms) => {
                let want = [json!(f.number), json!(format!("nomercy:{}", f.number))];
                if let Some(list) = ms.get_mut("slots").and_then(|s| s.as_array_mut()) {
                    for slot in list.iter_mut() {
                        if let Some(m) = slot.get_mut(0) {
                            if want.contains(m) {
                                *m = json!(id);
                                slots += 1;
                            }
                        }
                    }
                }
                if slots > 0 {
                    std::fs::write(&mj, serde_json::to_string_pretty(&ms).unwrap()).map_err(|e| format!("{}: {e}", mj.display()))?;
                    files.push(mj);
                } else {
                    notes.push(format!("no slot of his moveset has move {}: put \"{id}\" in a slot of moves.json", f.number));
                }
            }
            None => notes.push(format!(
                "this folder has no moves.json (his moveset is the game's packed one): put \"{id}\" in a slot of a moves.json"
            )),
        }
    }
    Ok(Installed { id, files, slots, notes })
}

/// the records in a move file are 36 bytes each (for a check before writing)
pub fn record_ok(r: &str) -> bool {
    unhex(r).map(|b| b.len() == 36).unwrap_or(false)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names() {
        assert_eq!(own_name("  Big Slam #2 "), "big_slam_2");
        assert_eq!(own_name("***"), "move");
    }

    #[test]
    fn installs_into_a_folder() {
        let dir = std::env::temp_dir().join(format!("nmrom_install_{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("wrestler.json"), "{}").unwrap();
        let slots: Vec<Value> = (0..292).map(|i| json!([if i == 7 { json!(1880) } else { json!(10) }, 0, 0, 0])).collect();
        std::fs::write(dir.join("moves.json"), serde_json::to_string(&json!({ "slots": slots })).unwrap()).unwrap();
        let mut f = crate::movefile::tests_sample();
        for r in &mut f.steps[0].roles {
            r.record = Some("00".repeat(36));
        }
        let got = install(None, &f, &dir, "My Slam", true).unwrap();
        assert_eq!((got.id.as_str(), got.slots), ("own:my_slam", 1));
        let mx: Value = serde_json::from_str(&std::fs::read_to_string(dir.join("moves/movex.json")).unwrap()).unwrap();
        assert_eq!(mx["moves"]["my_slam"]["on"], 1880);
        assert_eq!(mx["moves"]["my_slam"]["anims"][1], "anims/my_slam_1.bin");
        assert!(dir.join("moves/anims/my_slam_0.bin").is_file());
        let ms: Value = serde_json::from_str(&std::fs::read_to_string(dir.join("moves.json")).unwrap()).unwrap();
        assert_eq!(ms["slots"][7][0], "own:my_slam");
        let _ = std::fs::remove_dir_all(&dir);
    }
}
