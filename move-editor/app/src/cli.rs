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
move-editor verify <rom>                      decodes and re-encodes every key of every animation: all must come back the same
move-editor check <file.nmmove>               reads a move file and checks every part of it
move-editor import <file.nmmove> <folder>     checks it, then puts it in <folder> (the game's custom moves) by its number
move-editor install <rom> <file.nmmove> <wrestler folder> [name] [--keep-moveset]
                                              puts the move into the game (Ultimate No Mercy) as one of his own moves:
                                              moves/movex.json + moves/anims/, and his moves.json names it (\"own:<name>\")
                                              in place of the move, unless --keep-moveset
move-editor snapshot <rom> <move> <out.png> [step] [frame] [yaw] [pitch]
                                              a move's stand-in figures at a frame, drawn without a window (move 0: at rest)";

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
        "install" => {
            let rom = open(a(1)?)?;
            let f = check(Path::new(a(2)?))?;
            let rest: Vec<&String> = args.iter().skip(4).collect();
            let keep = rest.iter().any(|a| a.as_str() == "--keep-moveset");
            let name = rest.iter().find(|a| !a.starts_with("--")).map(|s| s.to_string()).unwrap_or_else(|| f.name.clone());
            let i = nmrom::install::install(Some(&rom), &f, Path::new(a(3)?), &name, !keep)?;
            println!("in the game as \"{}\": {} files written, {} slot(s) of his moveset", i.id, i.files.len(), i.slots);
            for n in i.notes {
                println!("note: {n}");
            }
            Ok(())
        }
        "verify" => verify(&open(a(1)?)?),
        "check" => check(Path::new(a(1)?)).map(|m| println!("ok: {} {} ({} steps)", m.number, m.name, m.steps.len())),
        "import" => import(Path::new(a(1)?), Path::new(a(2)?)).map(|p| println!("ok: {}", p.display())),
        "snapshot" => {
            let rom = open(a(1)?)?;
            let num = |i: usize, d: usize| args.get(i).map(|v| v.parse::<usize>().map_err(|_| format!("{v} isn't a number"))).unwrap_or(Ok(d));
            let mv = num(2, 0)? as u32;
            let cam = |i: usize, d: f32| args.get(i).and_then(|v| v.parse::<f32>().ok()).unwrap_or(d);
            let c = crate::view::Camera { yaw: cam(6, 0.6), pitch: cam(7, 0.35), ..Default::default() };
            snapshot(&rom, mv, num(4, 0)?, num(5, 0)?, c, Path::new(a(3)?))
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

/// A move's men at a frame of a step (its first clip), drawn to a PNG without a window. Move 0: the stand-in at rest.
fn snapshot(rom: &Rom, number: u32, step: usize, frame: usize, cam: crate::view::Camera, out: &Path) -> Result<(), String> {
    let sk = Skeleton::read(rom);
    let (w, h) = (480usize, 360usize);
    let men: Vec<(crate::view::Pose, crate::view::Placement)> = if number == 0 {
        let at = crate::view::Placement { x: 0.0, z: 0.0, facing: 0.0, colour: crate::view::COLOURS[0], shift: [0.0; 2] };
        vec![(crate::view::rest_pose(&sk), at)]
    } else {
        let t = MoveTable::read(rom).map_err(|e| e.to_string())?;
        let m = t.moves.iter().find(|m| m.number == number).ok_or_else(|| format!("no move {number}"))?;
        let f = MoveFile::from_rom(rom, m).map_err(|e| e.to_string())?;
        let s = f.steps.get(step).ok_or_else(|| format!("move {number} has {} steps", f.steps.len()))?;
        let clip = nmrom::clips(s.roles.len()).into_iter().next().ok_or("no animations")?;
        crate::view::scene(&sk, s, &clip, frame, 75.0, true, 0).into_iter().map(|m| (m.pose, m.at)).collect()
    };
    let rgb = crate::view::snapshot(&cam, &men, w, h);
    let f = std::fs::File::create(out).map_err(|e| e.to_string())?;
    let mut enc = png::Encoder::new(std::io::BufWriter::new(f), w as u32, h as u32);
    enc.set_color(png::ColorType::Rgb);
    enc.set_depth(png::BitDepth::Eight);
    enc.write_header().and_then(|mut wr| wr.write_image_data(&rgb)).map_err(|e| e.to_string())
}

/// Every key of every animation file decoded and encoded again: the editor's reading of the keys, proved on the ROM.
fn verify(rom: &Rom) -> Result<(), String> {
    let (mut files, mut keys, mut bad, mut shapes) = (0u32, 0u64, 0u64, std::collections::BTreeMap::<String, u64>::new());
    for f in FIRST_ANIM_FILE..FIRST_ANIM_FILE + ANIM_FILE_COUNT {
        let a = Anim::parse(&rom.file(f).map_err(|e| e.to_string())?).map_err(|e| format!("file {f}: {e}"))?;
        files += 1;
        for k in &a.keys {
            keys += 1;
            match nmrom::pose::Key::decode(k) {
                Ok(d) => {
                    if d.encode().ok().as_ref() != Some(k) {
                        bad += 1;
                    }
                    let shape: String = d.bones[1..].iter().map(|b| match b.place {
                        nmrom::pose::Place::None => '-',
                        nmrom::pose::Place::New(_) => 'N',
                        nmrom::pose::Place::Step(_) => 's',
                    }).collect();
                    *shapes.entry(shape).or_default() += 1;
                }
                Err(_) => bad += 1,
            }
        }
    }
    println!("{files} animation files, {keys} keys: {} the same after decoding and encoding again, {bad} not", keys - bad);
    for (s, n) in &shapes {
        println!("  shape {s}: {n} keys");
    }
    if bad == 0 { Ok(()) } else { Err(format!("{bad} keys didn't come back the same")) }
}

