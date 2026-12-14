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
move-editor export-poses <rom> <folder>       every animation's positioning as JSON: each key's bone angles, places and
                                              joint positions (poses_XXXXX.json), and index.json (the skeleton, the moves)
move-editor export-physics <rom> <out.json>   the collision and physics: every wall record of the match overlay (corners,
                                              normals, flags), its chains, zone and floor tables, and the logic around them
move-editor export-control <rom> <out.json>   the control logic: buttons and the layout, the moveset menu (each button
                                              combination's slot), what each slot can hold, every moveset, the states
move-editor export-movesets-csv <rom> <folder>  the moveset data as CSV: movesets.csv (every Superstar entry's slots
                                              and moves), moveset_slots.csv (each slot's buttons), moveset_options.csv
                                              (every move each slot can hold)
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
        "export-poses" => {
            let n = export_poses(&open(a(1)?)?, Path::new(a(2)?))?;
            println!("{n} animations' positioning written");
            Ok(())
        }
        "export-physics" => {
            let n = export_physics(&open(a(1)?)?, Path::new(a(2)?))?;
            println!("{n} wall records written");
            Ok(())
        }
        "export-control" => {
            let n = export_control(&open(a(1)?)?, Path::new(a(2)?))?;
            println!("{n} moveset menu entries written, with the buttons, movesets and states");
            Ok(())
        }
        "export-movesets-csv" => {
            let n = export_movesets_csv(&open(a(1)?)?, Path::new(a(2)?))?;
            println!("{n} moveset rows written");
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

/// One animation's positioning as JSON: its header, and each key's bones -- the three angles (degrees), the place the
/// key gives (the hips' new place, the six stepped bones' places, in units), and every joint's position as the game
/// builds the skeleton from them (the man's own axes: y up, he faces -z, the hips' place as the key has it).
pub fn pose_json(sk: &Skeleton, f: u32, a: &Anim, moves: &[u32], record: Option<String>) -> Result<serde_json::Value, String> {
    use nmrom::pose::{pose, Key, Place};
    let r3 = |v: f32| (v as f64 * 1000.0).round() / 1000.0;
    let mut keys = Vec::with_capacity(a.keys.len());
    for (i, raw) in a.keys.iter().enumerate() {
        let k = Key::decode(raw).map_err(|e| format!("file {f} key {i}: {e}"))?;
        let places = k.places();
        let m = pose(sk, &k);
        let mut bones = serde_json::Map::new();
        for b in 1..nmrom::skeleton::BONES {
            let mut o = serde_json::Map::new();
            o.insert("angles".into(), serde_json::json!(k.bones[b].angle.map(|x| x as f64 * 0.3515625)));
            if let Some(p) = places[b] {
                o.insert("place".into(), serde_json::json!(p.map(|v| v as f64)));
                o.insert("place_kind".into(), serde_json::json!(if matches!(k.bones[b].place, Place::New(_)) { "new" } else { "step" }));
            }
            if let Some(mm) = &m[b] {
                o.insert("joint".into(), serde_json::json!([r3(mm[12]), r3(mm[13]), r3(mm[14])]));
            }
            bones.insert(b.to_string(), serde_json::Value::Object(o));
        }
        keys.push(serde_json::json!({ "key": i, "frame": 2 * i, "bones": bones }));
    }
    Ok(serde_json::json!({
        "file": f,
        "end_pose": a.end_pose(),
        "speed": a.speed(),
        "length": a.length(),
        "record": record,
        "moves": moves,
        "keys": keys,
    }))
}

/// Every animation's positioning, one JSON file each (poses_XXXXX.json), and index.json: the skeleton (bones, names,
/// parents, rest offsets), how to read the files, and every animation with the moves that use it.
/// The control logic as one JSON file; returns how many moveset menu entries it holds.
pub fn export_control(rom: &Rom, out: &Path) -> Result<usize, String> {
    let v = nmrom::control::export(rom)?;
    let n = v["moveset_menu"]["entries"].as_array().map(|a| a.len()).unwrap_or(0);
    write_json(&v, out)?;
    Ok(n)
}

fn csv_field(v: &serde_json::Value) -> String {
    let t = match v {
        serde_json::Value::Null => String::new(),
        serde_json::Value::String(s) => s.clone(),
        serde_json::Value::Array(a) => a.iter().map(|x| x.to_string().trim_matches('"').to_string()).collect::<Vec<_>>().join(" "),
        other => other.to_string(),
    };
    if t.contains([',', '"', '\n', '\r']) || t.starts_with(' ') || t.ends_with(' ') {
        format!("\"{}\"", t.replace('"', "\"\""))
    } else {
        t
    }
}

fn write_csv(path: &Path, head: &[&str], rows: &[Vec<serde_json::Value>]) -> Result<(), String> {
    let mut out = head.join(",") + "\n";
    for r in rows {
        out += &r.iter().map(csv_field).collect::<Vec<_>>().join(",");
        out.push('\n');
    }
    std::fs::write(path, out).map_err(|e| format!("{}: {e}", path.display()))
}

/// The moveset data as three CSV files in `dir`; returns how many rows movesets.csv has.
pub fn export_movesets_csv(rom: &Rom, dir: &Path) -> Result<usize, String> {
    use serde_json::{json, Value};
    let v = nmrom::control::export(rom)?;
    std::fs::create_dir_all(dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    let empty = vec![];
    let arr = |x: &Value| x.as_array().unwrap_or(&empty).clone();
    // each slot's menu entry
    let mut menu = std::collections::BTreeMap::new();
    for e in arr(&v["moveset_menu"]["entries"]) {
        let slot = e["slot"].as_u64().unwrap_or(0);
        menu.entry(slot).or_insert_with(|| e.clone());
        for f in arr(&e["slots_it_also_fills"]) {
            let mut d = e.clone();
            d["filled_from"] = json!(slot);
            menu.entry(f.as_u64().unwrap_or(0)).or_insert(d);
        }
    }
    let m = |slot: u64, k: &str| menu.get(&slot).map(|e: &Value| e[k].clone()).unwrap_or(Value::Null);

    // movesets.csv: one row per entry and slot (an entry sharing another's moves file gets its slots too)
    let sets = arr(&v["movesets"]);
    let by_entry: std::collections::BTreeMap<u64, Value> = sets.iter().filter(|s| s.get("slots").is_some()).map(|s| (s["entry"].as_u64().unwrap_or(0), s.clone())).collect();
    let mut rows = Vec::new();
    for s in &sets {
        let same = s.get("same_as_entry").cloned().unwrap_or(Value::Null);
        let src = match same.as_u64() {
            Some(o) => by_entry.get(&o),
            None => Some(s),
        };
        let Some(src) = src else { continue };
        for sl in arr(&src["slots"]) {
            let slot = sl["slot"].as_u64().unwrap_or(0);
            rows.push(vec![
                s["entry"].clone(), s["id"].clone(), s["moves_file"].clone(), same.clone(), json!(slot),
                m(slot, "page"), m(slot, "section"), m(slot, "label"), m(slot, "buttons"),
                sl["move"].clone(), sl["name"].clone(), sl["flags"].clone(), sl["list"].clone(), sl["index"].clone(),
            ]);
        }
    }
    write_csv(&dir.join("movesets.csv"), &["entry", "id", "moves_file", "same_as_entry", "slot", "page", "section", "label", "buttons", "move", "move_name", "flags", "list", "index"], &rows)?;

    // moveset_slots.csv: every packed slot, its buttons and lists
    let mut srows = Vec::new();
    for sl in arr(&v["moveset_layout"]["slots"]) {
        let slot = sl["slot"].as_u64().unwrap_or(0);
        let mut lists: Vec<u64> = arr(&sl["lists"]).iter().filter_map(|x| x.as_u64()).collect();
        lists.sort();
        lists.dedup();
        srows.push(vec![json!(slot), m(slot, "page"), m(slot, "section"), m(slot, "label"), m(slot, "buttons"), m(slot, "slots_it_also_fills"), json!(lists), sl["width_bits"].clone()]);
    }
    write_csv(&dir.join("moveset_slots.csv"), &["slot", "page", "section", "label", "buttons", "slots_it_also_fills", "value_lists", "width_bits"], &srows)?;

    // moveset_options.csv: every move each slot can hold
    let lists = arr(&v["moveset_layout"]["value_lists"]);
    let mut orows = Vec::new();
    for sl in arr(&v["moveset_layout"]["slots"]) {
        let slot = sl["slot"].as_u64().unwrap_or(0);
        let mut ls: Vec<u64> = arr(&sl["lists"]).iter().filter_map(|x| x.as_u64()).collect();
        ls.sort();
        ls.dedup();
        for l in ls {
            for mv in lists.get(l as usize).map(|x| arr(&x["moves"])).unwrap_or_default() {
                orows.push(vec![json!(slot), m(slot, "label"), m(slot, "buttons"), json!(l), mv["index"].clone(), mv["move"].clone(), mv["name"].clone()]);
            }
        }
    }
    write_csv(&dir.join("moveset_options.csv"), &["slot", "label", "buttons", "list", "index", "move", "move_name"], &orows)?;
    Ok(rows.len())
}

fn write_json(v: &serde_json::Value, out: &Path) -> Result<(), String> {
    if let Some(d) = out.parent().filter(|d| !d.as_os_str().is_empty()) {
        std::fs::create_dir_all(d).map_err(|e| format!("{}: {e}", d.display()))?;
    }
    let text = serde_json::to_string_pretty(v).map_err(|e| e.to_string())?;
    std::fs::write(out, text).map_err(|e| format!("{}: {e}", out.display()))
}

/// The collision and physics as one JSON file; returns how many wall records it holds.
pub fn export_physics(rom: &Rom, out: &Path) -> Result<usize, String> {
    let v = nmrom::physics::export(rom)?;
    let n = v["walls"].as_array().map(|a| a.len()).unwrap_or(0);
    write_json(&v, out)?;
    Ok(n)
}

pub fn export_poses(rom: &Rom, dir: &Path) -> Result<usize, String> {
    std::fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let sk = Skeleton::read(rom);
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
    for f in FIRST_ANIM_FILE..FIRST_ANIM_FILE + ANIM_FILE_COUNT {
        let a = Anim::parse(&rom.file(f).map_err(|e| e.to_string())?).map_err(|e| format!("animation file {f}: {e}"))?;
        let moves = users.get(&f).cloned().unwrap_or_default();
        let j = pose_json(&sk, f, &a, &moves, rom.anim_record(f).map(|r| nmrom::movefile::hex(&r)))?;
        let name = format!("poses_{f:05}.json");
        std::fs::write(dir.join(&name), serde_json::to_string(&j).unwrap()).map_err(|e| e.to_string())?;
        index.push(serde_json::json!({ "file": f, "json": name, "keys": a.keys.len(), "length": a.length(), "moves": moves }));
    }
    let bones: Vec<serde_json::Value> = sk.bones.iter().skip(1).map(|b| serde_json::json!({
        "bone": b.index, "name": crate::view::bone_name(b.index), "parent": b.parent, "rest_offset": [b.rest[0], b.rest[1]],
        "placed_by_key": b.parent == 0 })).collect();
    let about = serde_json::json!({
        "format": "unm-poses", "version": 1, "game": rom.title,
        "how_to_read": {
            "keys": "one a key; the game plays a key every other frame (frame = 2 x key) and half way to the next key between",
            "angles": "each bone's three angles in degrees (0..360, steps of 0.3515625); the turn is the game's func_80010E50: rows Rz*Ry*Rx as in nmrom pose.rs rotation()",
            "place": "a bone placed by the key itself (no parent): the hips' new place, or a step from it; units, the man's own axes",
            "joint": "where each bone's joint is, built as the game builds the skeleton: a parent-less bone at its place, any other at its parent's matrix applied to the two bones' rest offsets' difference",
            "axes": "y up; the man faces -z; the game draws x mirrored (x negated) in the world",
            "length": "the frames the game plays it for (header bytes 2-3)",
            "record": "the animation's 36-byte record, hex (file 0x2BF: when it's struck, its sounds ...)"
        },
        "skeleton": { "order": sk.order, "bones": bones },
        "animations": index,
    });
    std::fs::write(dir.join("index.json"), serde_json::to_string_pretty(&about).unwrap()).map_err(|e| e.to_string())?;
    Ok(index.len())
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

