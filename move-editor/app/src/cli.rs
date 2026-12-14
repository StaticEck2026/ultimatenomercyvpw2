//! The editor from the command line: everything the window's export and import buttons do, for scripts and for checks.

use nmrom::anim::{Anim, ANIM_FILE_COUNT, FIRST_ANIM_FILE};
use nmrom::{MoveFile, MoveTable, Rom, Skeleton};
use std::path::{Path, PathBuf};

pub const USAGE: &str = "\
move-editor                                   the editor's window
move-editor info <rom>                        what the ROM holds
move-editor list <rom>                        every move: number, kind, steps, name
move-editor export-move <rom> <number> <out.nmmove>
move-editor export-all <rom> <folder>         every move, one .nmmove file each, and index.json
move-editor export-anims <rom> <folder>       every animation file (.bin as the game has it) and index.json
move-editor export-skeleton <rom> <out.json>  the 19 bones: order, parents, rest joints
move-editor check <file.nmmove>               reads a move file and checks every part of it
move-editor import <file.nmmove> <folder>     checks it, then puts it in <folder> (the game's custom moves) by its number
move-editor snapshot <rom> <roles> <out.png>  the viewport's figures, drawn without a window";

pub fn run(args: &[String]) -> Result<(), String> {
    let a = |i: usize| args.get(i).map(String::as_str).ok_or_else(|| format!("missing arguments\n\n{USAGE}"));
    match a(0)? {
        "info" => info(&open(a(1)?)?),
        "list" => list(&open(a(1)?)?),
        "export-move" => {
            let rom = open(a(1)?)?;
            let n: u32 = a(2)?.parse().map_err(|_| "the move number isn't a number".to_string())?;
            export_move(&rom, n, Path::new(a(3)?))
        }
        "export-all" => export_all(&open(a(1)?)?, Path::new(a(2)?)).map(|n| println!("{n} moves written")),
        "export-anims" => export_anims(&open(a(1)?)?, Path::new(a(2)?)).map(|n| println!("{n} animation files written")),
        "export-skeleton" => export_skeleton(&open(a(1)?)?, Path::new(a(2)?)),
        "check" => check(Path::new(a(1)?)).map(|m| println!("ok: {} {} ({} steps)", m.number, m.name, m.steps.len())),
        "import" => import(Path::new(a(1)?), Path::new(a(2)?)).map(|p| println!("ok: {}", p.display())),
        "snapshot" => {
            let rom = open(a(1)?)?;
            let roles: u32 = a(2)?.parse().map_err(|_| "roles isn't a number".to_string())?;
            snapshot(&rom, roles, Path::new(a(3)?))
        }
        "help" | "--help" | "-h" => {
            println!("{USAGE}");
            Ok(())
        }
        other => Err(format!("unknown command \"{other}\"\n\n{USAGE}")),
    }
}

pub fn open(p: &str) -> Result<Rom, String> {
    Rom::open(Path::new(p)).map_err(|e| e.to_string())
}

fn info(rom: &Rom) -> Result<(), String> {
    let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
    let sk = Skeleton::read(rom);
    let mut kinds = std::collections::BTreeMap::new();
    for m in &t.moves {
        *kinds.entry(m.kind().label()).or_insert(0) += 1;
    }
    println!("{}: {} files, {} named moves", rom.title, rom.count(), t.moves.len());
    for (k, n) in kinds {
        println!("  {k:>14}: {n}");
    }
    println!("skeleton: {} bones, built parents first: {}", sk.order.len(), sk.well_ordered());
    Ok(())
}

fn list(rom: &Rom) -> Result<(), String> {
    let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
    for m in &t.moves {
        println!("{:6} {:>13} {:2} {}", m.number, m.kind().label(), m.steps.len(), m.name);
    }
    Ok(())
}

fn find(rom: &Rom, n: u32) -> Result<(MoveTable, usize), String> {
    let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
    let i = t.moves.iter().position(|m| m.number == n).ok_or_else(|| format!("no move {n}"))?;
    Ok((t, i))
}

fn export_move(rom: &Rom, n: u32, out: &Path) -> Result<(), String> {
    let (t, i) = find(rom, n)?;
    let f = MoveFile::from_rom(rom, &t.moves[i]).map_err(|e| e.to_string())?;
    std::fs::write(out, f.to_json()).map_err(|e| e.to_string())
}

/// Every move, one file each, and an index of them.
pub fn export_all(rom: &Rom, dir: &Path) -> Result<usize, String> {
    std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
    let mut index = Vec::new();
    for m in &t.moves {
        let f = match MoveFile::from_rom(rom, m) {
            Ok(f) => f,
            Err(e) => {
                eprintln!("skipped move {} ({}): {e}", m.number, m.name);
                continue;
            }
        };
        let name = f.file_name();
        std::fs::write(dir.join(&name), f.to_json()).map_err(|e| e.to_string())?;
        index.push(serde_json::json!({ "number": m.number, "name": m.name, "kind": m.kind().label(),
                                       "steps": m.steps.len(), "file": name }));
    }
    std::fs::write(dir.join("index.json"), serde_json::to_string_pretty(&index).unwrap()).map_err(|e| e.to_string())?;
    Ok(index.len())
}

/// Every animation file as the game has it, and an index (keys, frames, end pose, speed, the moves that use it).
pub fn export_anims(rom: &Rom, dir: &Path) -> Result<usize, String> {
    std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
    let mut users: std::collections::HashMap<u32, Vec<u32>> = Default::default();
    for m in &t.moves {
        for s in &m.steps {
            for f in s.files() {
                users.entry(f).or_default().push(s.number);
            }
        }
    }
    let mut index = Vec::new();
    let mut n = 0;
    for f in FIRST_ANIM_FILE..FIRST_ANIM_FILE + ANIM_FILE_COUNT {
        let d = rom.file(f).map_err(|e| e.to_string())?;
        let a = Anim::parse(&d).map_err(|e| format!("animation file {f}: {e}"))?;
        std::fs::write(dir.join(format!("anim_{f:05}.bin")), &d).map_err(|e| e.to_string())?;
        index.push(serde_json::json!({ "file": f, "keys": a.keys.len(), "frames": a.frames(), "end_pose": a.end_pose(),
                                       "speed": a.speed(), "moves": users.get(&f).cloned().unwrap_or_default() }));
        n += 1;
    }
    std::fs::write(dir.join("index.json"), serde_json::to_string_pretty(&index).unwrap()).map_err(|e| e.to_string())?;
    Ok(n)
}

pub fn export_skeleton(rom: &Rom, out: &Path) -> Result<(), String> {
    let sk = Skeleton::read(rom);
    std::fs::write(out, serde_json::to_string_pretty(&sk).unwrap()).map_err(|e| e.to_string())
}

pub fn check(p: &Path) -> Result<MoveFile, String> {
    let s = std::fs::read_to_string(p).map_err(|e| format!("{}: {e}", p.display()))?;
    MoveFile::from_json(&s).map_err(|e| format!("{}: {e}", p.display()))
}

/// Checks a move file, then writes it into the custom moves folder under its own number (the game's side reads them
/// from there; a file for the same move is replaced).
pub fn import(p: &Path, dir: &Path) -> Result<PathBuf, String> {
    let m = check(p)?;
    std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let out = dir.join(m.file_name());
    // one file a move: drop any other file for the same number
    if let Ok(rd) = std::fs::read_dir(dir) {
        let prefix = format!("{:05}_", m.number);
        for e in rd.flatten() {
            let n = e.file_name().to_string_lossy().to_string();
            if n.starts_with(&prefix) && n.ends_with(".nmmove") && e.path() != out {
                let _ = std::fs::remove_file(e.path());
            }
        }
    }
    std::fs::write(&out, m.to_json()).map_err(|e| e.to_string())?;
    Ok(out)
}

fn snapshot(rom: &Rom, roles: u32, out: &Path) -> Result<(), String> {
    let sk = Skeleton::read(rom);
    let (w, h) = (480usize, 360usize);
    let rgb = crate::view::snapshot(&sk, &crate::view::Camera::default(), &crate::view::cast(roles, true), w, h);
    let f = std::fs::File::create(out).map_err(|e| e.to_string())?;
    let mut enc = png::Encoder::new(std::io::BufWriter::new(f), w as u32, h as u32);
    enc.set_color(png::ColorType::Rgb);
    enc.set_depth(png::BitDepth::Eight);
    enc.write_header().and_then(|mut wr| wr.write_image_data(&rgb)).map_err(|e| e.to_string())
}
