//! The editor's window: the move list, the viewport with its timeline, and the editing panel (the pose of a key, the
//! move's header and records, the raw bytes, putting it into the game). Plain background; the figures are the editor's
//! own stand-in mannequin on the game's skeleton, posed by the game's keys. On a phone (narrow screens) the three are
//! pages, one at a time.

use crate::platform::{self, Pick};
use crate::view::{self, Camera};
use eframe::egui::{self, Color32, Pos2, Sense, Stroke};
use nmrom::anim::KEY_LEN;
use nmrom::movefile::{hex, unhex};
use nmrom::pose::{wrap, Key, Place, ANGLE_STEP};
use nmrom::{clips, Clip, Kind, MoveFile, MoveTable, Rom, Skeleton};
use std::collections::HashMap;
use std::path::PathBuf;

#[derive(PartialEq, Clone, Copy)]
enum Filter {
    All,
    Kind(Kind),
    Edited,
}

#[derive(PartialEq, Clone, Copy)]
enum Tab {
    Pose,
    Move,
    Bytes,
    Game,
}

#[derive(PartialEq, Clone, Copy)]
enum Page {
    View,
    Moves,
    Edit,
}

struct Loaded {
    rom: Rom,
    table: MoveTable,
    skel: Skeleton,
    /// the moves as they are being edited (by move number); a move not here is as the ROM has it
    edits: HashMap<u32, MoveFile>,
    /// the selected move, as a file (the edit when there is one)
    current: Option<MoveFile>,
}

pub struct App {
    rom_path: String,
    out_dir: String,
    import_path: String,
    status: String,
    loaded: Option<Loaded>,
    search: String,
    filter: Filter,
    selected: Option<u32>,
    step: usize,
    clip: usize,
    /// the file (of the step) being edited: one of the clip's men
    role: usize,
    bone: usize,
    frame: f32,
    playing: bool,
    others: bool,
    gap: f32,
    cam: Camera,
    undo: Vec<MoveFile>,
    redo: Vec<MoveFile>,
    /// an undo step is taken once per press: while it's held, a drag is one change
    undo_taken: bool,
    clipboard: Option<[u8; KEY_LEN]>,
    tab: Tab,
    page: Page,
    game_folder: String,
    own_name: String,
    put_in_moveset: bool,
}

fn config_path() -> PathBuf {
    platform::data_dir().join(".unm-move-editor.json")
}

impl App {
    pub fn new() -> App {
        let cfg: serde_json::Value = std::fs::read_to_string(config_path())
            .ok()
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default();
        let get = |k: &str, d: &str| cfg.get(k).and_then(|v| v.as_str()).unwrap_or(d).to_string();
        let default_out = if platform::PHONE { platform::data_dir().join("exports").display().to_string() } else { "exports".into() };
        let mut app = App {
            rom_path: get("rom", ""),
            out_dir: get("out", &default_out),
            import_path: String::new(),
            status: if platform::PHONE {
                "Open your WWF No Mercy (USA) Rev 1 ROM: \"Open ROM...\" below.".into()
            } else {
                "Open your WWF No Mercy (USA) Rev 1 ROM: type its path above, or drop the file on the window.".into()
            },
            loaded: None,
            search: String::new(),
            filter: Filter::All,
            selected: None,
            step: 0,
            clip: 0,
            role: 0,
            bone: 1,
            frame: 0.0,
            playing: false,
            others: true,
            gap: 75.0,
            cam: Camera::default(),
            undo: Vec::new(),
            redo: Vec::new(),
            undo_taken: false,
            clipboard: None,
            tab: Tab::Pose,
            page: Page::Moves,
            game_folder: get("game_folder", ""),
            own_name: String::new(),
            put_in_moveset: true,
        };
        if !app.rom_path.is_empty() {
            app.open();
        }
        app
    }

    fn save_config(&self) {
        let v = serde_json::json!({ "rom": self.rom_path, "out": self.out_dir, "game_folder": self.game_folder });
        let _ = std::fs::write(config_path(), serde_json::to_string_pretty(&v).unwrap());
    }

    fn open(&mut self) {
        match Rom::open(std::path::Path::new(self.rom_path.trim())) {
            Ok(rom) => match MoveTable::read(&rom) {
                Ok(table) => {
                    let skel = Skeleton::read(&rom);
                    self.status = format!("{}: {} moves", rom.title, table.moves.len());
                    self.loaded = Some(Loaded { rom, table, skel, edits: HashMap::new(), current: None });
                    self.selected = None;
                    self.undo.clear();
                    self.redo.clear();
                    self.save_config();
                }
                Err(e) => self.status = format!("Couldn't read the moves: {e}"),
            },
            Err(e) => self.status = format!("Couldn't open the ROM: {e}"),
        }
    }

    fn select(&mut self, n: u32) {
        let Some(l) = &mut self.loaded else { return };
        self.selected = Some(n);
        self.step = 0;
        self.clip = 0;
        self.role = 0;
        self.frame = 0.0;
        self.undo.clear();
        self.redo.clear();
        l.current = l.edits.get(&n).cloned().or_else(|| {
            let m = l.table.moves.iter().find(|m| m.number == n)?;
            match MoveFile::from_rom(&l.rom, m) {
                Ok(f) => Some(f),
                Err(e) => {
                    self.status = format!("Move {n}: {e}");
                    None
                }
            }
        });
        if let Some(f) = &l.current {
            self.own_name = nmrom::install::own_name(&f.name);
        }
    }

    /// the move as the ROM has it (for "reset")
    fn rom_move(&self) -> Option<MoveFile> {
        let l = self.loaded.as_ref()?;
        let n = self.selected?;
        MoveFile::from_rom(&l.rom, l.table.moves.iter().find(|m| m.number == n)?).ok()
    }

    /// a change to the move: `f` returns whether it changed anything. Taken as one undo step per press.
    fn edit(&mut self, f: impl FnOnce(&mut MoveFile) -> Result<bool, String>) {
        let Some(l) = &mut self.loaded else { return };
        let Some(cur) = &mut l.current else { return };
        let before = cur.clone();
        match f(cur) {
            Ok(true) => {
                if !self.undo_taken {
                    self.undo.push(before);
                    if self.undo.len() > 200 {
                        self.undo.remove(0);
                    }
                    self.redo.clear();
                    self.undo_taken = true;
                }
                l.edits.insert(cur.number, cur.clone());
            }
            Ok(false) => {}
            Err(e) => self.status = e,
        }
    }

    fn undo_redo(&mut self, back: bool) {
        let Some(l) = &mut self.loaded else { return };
        let Some(cur) = &mut l.current else { return };
        let (from, to) = if back { (&mut self.undo, &mut self.redo) } else { (&mut self.redo, &mut self.undo) };
        if let Some(prev) = from.pop() {
            to.push(std::mem::replace(cur, prev));
            l.edits.insert(cur.number, cur.clone());
            self.status = if back { "Undone".into() } else { "Redone".into() };
        }
    }

    /// the step, clip and man in view, kept in range
    fn clip_now(&mut self) -> Option<Clip> {
        let f = self.loaded.as_ref()?.current.as_ref()?;
        self.step = self.step.min(f.steps.len().saturating_sub(1));
        let cs = clips(f.steps.get(self.step)?.roles.len());
        self.clip = self.clip.min(cs.len().saturating_sub(1));
        let c = cs.get(self.clip)?.clone();
        if !c.men.iter().any(|(_, r)| *r == self.role) {
            self.role = c.men[0].1;
        }
        Some(c)
    }

    fn frames_now(&mut self) -> usize {
        let Some(c) = self.clip_now() else { return 0 };
        let f = self.loaded.as_ref().unwrap().current.as_ref().unwrap();
        view::clip_frames(&f.steps[self.step], &c)
    }

    /// the key being edited: the one at the frame (between two keys: the one before)
    fn key_index(&self) -> usize {
        self.frame as usize / 2
    }

    // ---- the move list ----
    fn list(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            ui.label("Find");
            ui.add(egui::TextEdit::singleline(&mut self.search).desired_width(f32::INFINITY));
        });
        ui.horizontal_wrapped(|ui| {
            let opts = [
                ("All", Filter::All),
                ("Pair", Filter::Kind(Kind::Pair)),
                ("Team", Filter::Kind(Kind::Team)),
                ("Dive", Filter::Kind(Kind::Dive)),
                ("Hold", Filter::Kind(Kind::Hold)),
                ("Solo", Filter::Kind(Kind::Solo)),
                ("Edited", Filter::Edited),
            ];
            for (label, f) in opts {
                ui.radio_value(&mut self.filter, f, label);
            }
        });
        ui.separator();
        let Some(l) = &self.loaded else {
            ui.label("No ROM open.");
            return;
        };
        let q = self.search.to_lowercase();
        let rows: Vec<(u32, String, bool)> = l
            .table
            .moves
            .iter()
            .filter(|m| match self.filter {
                Filter::All => true,
                Filter::Kind(k) => m.kind() == k,
                Filter::Edited => l.edits.contains_key(&m.number),
            })
            .filter(|m| q.is_empty() || m.name.to_lowercase().contains(&q) || m.number.to_string().contains(&q))
            .map(|m| (m.number, format!("{:5}  {}  · {}", m.number, m.name, m.kind().label()), l.edits.contains_key(&m.number)))
            .collect();
        ui.label(format!("{} moves", rows.len()));
        let mut pick = None;
        let row_h = if platform::PHONE { 30.0 } else { 18.0 };
        egui::ScrollArea::vertical().auto_shrink([false, false]).show_rows(ui, row_h, rows.len(), |ui, range| {
            for (n, text, edited) in &rows[range] {
                let t = if *edited { format!("{text}  *") } else { text.clone() };
                let r = ui.add_sized([ui.available_width(), row_h - 4.0], egui::Button::selectable(self.selected == Some(*n), t));
                if r.clicked() {
                    pick = Some(*n);
                }
            }
        });
        if let Some(n) = pick {
            self.select(n);
            if platform::PHONE {
                self.page = Page::View;
            }
        }
    }

    // ---- the editing panel ----
    fn details(&mut self, ui: &mut egui::Ui) {
        let Some(clip) = self.clip_now() else {
            ui.label("Pick a move in the list.");
            return;
        };
        let f = self.loaded.as_ref().unwrap().current.as_ref().unwrap();
        ui.heading(&f.name);
        ui.label(format!("Move {} · {} · {} step(s)", f.number, f.kind, f.steps.len()));
        let steps: Vec<u32> = f.steps.iter().map(|s| s.number).collect();
        let cs = clips(f.steps[self.step].roles.len());
        ui.horizontal_wrapped(|ui| {
            ui.label("Step");
            for (i, n) in steps.iter().enumerate() {
                if ui.radio(self.step == i, n.to_string()).clicked() && self.step != i {
                    self.step = i;
                    self.clip = 0;
                    self.frame = 0.0;
                }
            }
        });
        if cs.len() > 1 {
            ui.horizontal_wrapped(|ui| {
                ui.label("Part");
                for (i, c) in cs.iter().enumerate() {
                    if ui.radio(self.clip == i, &c.label).clicked() && self.clip != i {
                        self.clip = i;
                        self.frame = 0.0;
                    }
                }
            });
        }
        let files: Vec<u32> = f.steps[self.step].roles.iter().map(|r| r.file).collect();
        ui.horizontal_wrapped(|ui| {
            ui.label("Editing");
            for (who, r) in &clip.men {
                ui.radio_value(&mut self.role, *r, format!("{who} ({})", files.get(*r).copied().unwrap_or(0)));
            }
        });
        ui.horizontal(|ui| {
            if ui.add_enabled(!self.undo.is_empty(), egui::Button::new("Undo")).clicked() {
                self.undo_redo(true);
            }
            if ui.add_enabled(!self.redo.is_empty(), egui::Button::new("Redo")).clicked() {
                self.undo_redo(false);
            }
            if ui.button("Revert the move").on_hover_text("back to the ROM's, every step").clicked() {
                if let Some(m) = self.rom_move() {
                    self.edit(|f| {
                        *f = m;
                        Ok(true)
                    });
                    if let Some(l) = &mut self.loaded {
                        l.edits.remove(&self.selected.unwrap_or(0));
                    }
                }
            }
        });
        ui.separator();
        ui.horizontal(|ui| {
            ui.selectable_value(&mut self.tab, Tab::Pose, "Pose");
            ui.selectable_value(&mut self.tab, Tab::Move, "Move");
            ui.selectable_value(&mut self.tab, Tab::Bytes, "Bytes");
            if !platform::PHONE {
                ui.selectable_value(&mut self.tab, Tab::Game, "Into the game");
            }
        });
        ui.separator();
        match self.tab {
            Tab::Pose => self.pose_tab(ui),
            Tab::Move => self.move_tab(ui),
            Tab::Bytes => self.bytes_tab(ui),
            Tab::Game => self.game_tab(ui),
        }
    }

    fn anim_now(&self) -> Option<nmrom::Anim> {
        let f = self.loaded.as_ref()?.current.as_ref()?;
        f.steps.get(self.step)?.roles.get(self.role)?.to_anim().ok()
    }

    /// a change to the animation being edited
    fn edit_anim(&mut self, g: impl FnOnce(&mut nmrom::Anim) -> Result<bool, String>) {
        let (step, role) = (self.step, self.role);
        self.edit(|f| {
            let r = f.steps.get_mut(step).and_then(|s| s.roles.get_mut(role)).ok_or("no such animation")?;
            let mut a = r.to_anim().map_err(|e| e.to_string())?;
            let changed = g(&mut a)?;
            if changed {
                r.set_anim(&a);
            }
            Ok(changed)
        });
    }

    fn pose_tab(&mut self, ui: &mut egui::Ui) {
        let Some(a) = self.anim_now() else { return };
        let k = self.key_index().min(a.keys.len() - 1);
        let Some(key) = a.key(k) else {
            ui.label("This key doesn't read as a pose.");
            return;
        };
        ui.horizontal(|ui| {
            ui.label(format!("Key {} of {}", k + 1, a.keys.len()));
            if self.frame as usize % 2 == 1 {
                ui.label("(the frame is between two keys: edits go to the one before)");
            }
        });
        ui.horizontal(|ui| {
            if ui.button("< key").clicked() {
                self.frame = (2 * k.saturating_sub(1)) as f32;
                self.playing = false;
            }
            if ui.button("key >").clicked() {
                self.frame = (2 * (k + 1).min(a.keys.len() - 1)) as f32;
                self.playing = false;
            }
        });
        // the bone
        egui::ComboBox::from_label("Bone").selected_text(format!("{} ({})", view::bone_name(self.bone), self.bone)).show_ui(ui, |ui| {
            for b in [1, 2, 3, 4, 5, 12, 11, 9, 10, 19, 16, 17, 18, 7, 6, 8, 14, 13, 15] {
                ui.selectable_value(&mut self.bone, b, format!("{} ({b})", view::bone_name(b)));
            }
        });
        ui.label(egui::RichText::new("Or tap a joint in the view.").weak());
        let b = self.bone;
        let deg = key.degrees(b);
        let mut d = deg.map(wrap);
        let mut changed = false;
        for (i, axis) in ["X", "Y", "Z"].iter().enumerate() {
            ui.horizontal(|ui| {
                ui.label(*axis);
                ui.spacing_mut().slider_width = (ui.available_width() - 90.0).max(80.0);
                let was = d[i];
                // (a change is a turn of at least half a step: the slider's own rounding for its numbers isn't one)
                changed |= ui
                    .add(egui::Slider::new(&mut d[i], -180.0..=180.0).step_by(ANGLE_STEP as f64).fixed_decimals(1).suffix("°"))
                    .changed()
                    && (d[i] - was).abs() >= ANGLE_STEP / 2.0;
            });
        }
        let place = key.places()[b];
        let mut at = place.unwrap_or([0.0; 3]);
        let mut moved = false;
        if place.is_some() {
            ui.horizontal(|ui| {
                ui.label(if b == 1 { "Place" } else { "Place (from the hips' place, ±63)" });
            });
            ui.horizontal(|ui| {
                for (i, axis) in ["x", "y", "z"].iter().enumerate() {
                    ui.label(*axis);
                    let was = at[i];
                    moved |= ui.add(egui::DragValue::new(&mut at[i]).speed(0.5).fixed_decimals(1)).changed() && (at[i] - was).abs() >= 0.25;
                }
            });
        }
        if changed || moved {
            self.edit_anim(|a| {
                let mut kk = a.key(k).ok_or("the key doesn't read")?;
                if changed {
                    kk.set_degrees(b, d);
                }
                if moved {
                    kk.set_place(b, at);
                }
                a.keys[k] = kk.encode().map_err(|e| e.to_string())?;
                Ok(true)
            });
        }
        ui.separator();
        ui.label("This key");
        ui.horizontal_wrapped(|ui| {
            if ui.button("Copy").clicked() {
                self.clipboard = Some(a.keys[k]);
                self.status = format!("Key {} copied", k + 1);
            }
            if ui.add_enabled(self.clipboard.is_some(), egui::Button::new("Paste")).clicked() {
                let c = self.clipboard.unwrap();
                self.edit_anim(|a| {
                    let changed = a.keys[k] != c;
                    a.keys[k] = c;
                    Ok(changed)
                });
            }
            if ui.button("Duplicate").on_hover_text("a copy of it after it: the move gets 2 frames longer").clicked() {
                self.edit_anim(|a| {
                    a.insert_key(k + 1, a.keys[k]);
                    Ok(true)
                });
            }
            if ui.add_enabled(k + 1 < a.keys.len(), egui::Button::new("In-between")).on_hover_text("a key half way to the next, after it").clicked() {
                self.edit_anim(|a| {
                    let (x, y) = (a.key(k).ok_or("key")?, a.key(k + 1).ok_or("key")?);
                    a.insert_key(k + 1, x.blend(&y, 0.5).encode().map_err(|e| e.to_string())?);
                    Ok(true)
                });
            }
            if ui.add_enabled(a.keys.len() > 1, egui::Button::new("Delete")).clicked() {
                self.edit_anim(|a| {
                    a.remove_key(k);
                    Ok(true)
                });
                self.frame = (2 * k.min(a.keys.len().saturating_sub(2))) as f32;
            }
        });
        ui.horizontal_wrapped(|ui| {
            if ui.button("Reset this bone").on_hover_text("as the ROM has it in this key").clicked() {
                if let Some(orig) = self.rom_move().and_then(|m| m.steps.get(self.step)?.roles.get(self.role)?.to_anim().ok()) {
                    if let Some(ok) = orig.key(k) {
                        self.edit_anim(|a| {
                            let mut kk = a.key(k).ok_or("key")?;
                            let before = kk.clone();
                            kk.bones[b] = ok.bones[b];
                            a.keys[k] = kk.encode().map_err(|e| e.to_string())?;
                            Ok(kk != before)
                        });
                    }
                }
            }
            if ui.button("This bone on every key").on_hover_text("the bone's angles here, on all the animation's keys").clicked() {
                let want = key.bones[b].angle;
                self.edit_anim(|a| {
                    let mut changed = false;
                    for i in 0..a.keys.len() {
                        let mut kk = a.key(i).ok_or("key")?;
                        if kk.bones[b].angle != want {
                            kk.bones[b].angle = want;
                            a.keys[i] = kk.encode().map_err(|e| e.to_string())?;
                            changed = true;
                        }
                    }
                    Ok(changed)
                });
            }
        });
    }

    fn move_tab(&mut self, ui: &mut egui::Ui) {
        let Some(a) = self.anim_now() else { return };
        ui.label(format!("{} keys: {} frames of keys", a.keys.len(), a.frames()));
        let (mut pose, mut speed, mut len) = (a.end_pose(), a.speed(), a.length());
        let mut changed = false;
        egui::Grid::new("header").num_columns(2).show(ui, |ui| {
            ui.label("Ends in stance");
            changed |= ui.add(egui::DragValue::new(&mut pose).range(0..=63)).changed();
            ui.end_row();
            ui.label("Speed");
            changed |= ui.add(egui::DragValue::new(&mut speed).range(0..=1023)).changed();
            ui.end_row();
            ui.label("Length (frames)");
            changed |= ui.add(egui::DragValue::new(&mut len).range(1..=i16::MAX)).on_hover_text("how long the game plays it").changed();
            ui.end_row();
        });
        if changed {
            self.edit_anim(|a| {
                a.set_end_pose(pose);
                a.set_speed(speed);
                a.set_length(len);
                Ok(true)
            });
        }
        let (step, role) = (self.step, self.role);
        let rec = self.loaded.as_ref().and_then(|l| l.current.as_ref()).map(|f| (f.steps[step].record.clone(), f.steps[step].roles[role].record.clone()));
        let Some((step_rec, anim_rec)) = rec else { return };
        ui.separator();
        ui.label("The step's move record (36 bytes): +4 the move it goes on to, +0x20 its flags");
        if let Some(r) = step_rec {
            if let Some(b) = hex_grid(ui, "steprec", &r, 9) {
                self.edit(|f| {
                    f.steps[step].record = Some(hex(&b));
                    Ok(true)
                });
            }
        } else {
            ui.label("(this step has no record of its own)");
        }
        ui.separator();
        ui.label("This animation's record (36 bytes: when it's struck, its sounds ...)");
        if let Some(r) = anim_rec {
            if let Some(b) = hex_grid(ui, "animrec", &r, 9) {
                self.edit(|f| {
                    f.steps[step].roles[role].record = Some(hex(&b));
                    Ok(true)
                });
            }
        } else {
            ui.label("(none in this file: a version 1 move file)");
        }
    }

    fn bytes_tab(&mut self, ui: &mut egui::Ui) {
        let Some(a) = self.anim_now() else { return };
        let k = self.key_index().min(a.keys.len() - 1);
        ui.label(format!("Key {} as bytes (0x{KEY_LEN:X}): a change that doesn't read as a pose is refused", k + 1));
        if let Some(b) = hex_grid(ui, "key", &hex(&a.keys[k]), 7) {
            match Key::decode(&b) {
                Ok(_) => self.edit_anim(|a| {
                    a.keys[k].copy_from_slice(&b);
                    Ok(true)
                }),
                Err(e) => self.status = format!("Not taken: {e}"),
            }
        }
        if let Some(key) = a.key(k) {
            ui.separator();
            egui::Grid::new("decoded").striped(true).show(ui, |ui| {
                ui.label("bone");
                ui.label("angles °");
                ui.label("place");
                ui.end_row();
                let places = key.places();
                for b in 1..20 {
                    ui.label(format!("{b} {}", view::bone_name(b)));
                    let d = key.degrees(b);
                    ui.label(format!("{:6.1} {:6.1} {:6.1}", d[0], d[1], d[2]));
                    ui.label(match (key.bones[b].place, places[b]) {
                        (Place::None, _) => String::new(),
                        (Place::New(_), Some(p)) => format!("{:.0} {:.0} {:.0}", p[0], p[1], p[2]),
                        (Place::Step(_), Some(p)) => format!("{:.1} {:.1} {:.1} (step)", p[0], p[1], p[2]),
                        _ => String::new(),
                    });
                    ui.end_row();
                }
            });
        }
    }

    fn game_tab(&mut self, ui: &mut egui::Ui) {
        ui.label("Puts the move into a wrestler's folder of the game (Ultimate No Mercy) as one of his own moves: \
                  moves\\movex.json and moves\\anims\\, and his moveset (moves.json) names it in place of this move.");
        ui.horizontal(|ui| {
            ui.label("Wrestler folder");
            if ui.add(egui::TextEdit::singleline(&mut self.game_folder).desired_width(f32::INFINITY)).lost_focus() {
                self.save_config();
            }
        });
        ui.label(egui::RichText::new("the game's wrestlers\\<collection>\\<wrestler> (the folder with his wrestler.json)").weak());
        ui.horizontal(|ui| {
            ui.label("Name");
            ui.text_edit_singleline(&mut self.own_name);
        });
        ui.checkbox(&mut self.put_in_moveset, "In his moveset, in place of this move");
        if ui.button("Put it in the game").clicked() {
            let Some(l) = &self.loaded else { return };
            let Some(f) = &l.current else { return };
            self.status = match nmrom::install::install(Some(&l.rom), f, std::path::Path::new(self.game_folder.trim()), &self.own_name, self.put_in_moveset) {
                Ok(i) => {
                    let mut s = format!("In the game as \"{}\": {} files", i.id, i.files.len());
                    if self.put_in_moveset {
                        s += &format!(", {} slot(s) of his moveset", i.slots);
                    }
                    for n in i.notes {
                        s += &format!(". Note: {n}");
                    }
                    s
                }
                Err(e) => format!("Not put in: {e}"),
            };
            self.save_config();
        }
    }

    // ---- exports and imports ----
    fn exports(&mut self, ui: &mut egui::Ui) {
        if platform::PHONE {
            ui.horizontal_wrapped(|ui| {
                if ui.button("Open ROM...").clicked() && !platform::pick(Pick::Rom) {
                    self.status = "The file picker didn't open".into();
                }
                if ui.button("Import .nmmove...").clicked() && !platform::pick(Pick::Move) {
                    self.status = "The file picker didn't open".into();
                }
            });
        } else {
            ui.horizontal(|ui| {
                ui.label("Export to folder");
                if ui.text_edit_singleline(&mut self.out_dir).lost_focus() {
                    self.save_config();
                }
            });
        }
        let Some(l) = &self.loaded else { return };
        let dir = PathBuf::from(self.out_dir.trim());
        let mut msg = None;
        let mut saved = None;
        ui.horizontal_wrapped(|ui| {
            if ui.button("Export this move").clicked() {
                if let Some(f) = &l.current {
                    let p = dir.join("moves").join(f.file_name());
                    msg = Some(std::fs::create_dir_all(dir.join("moves")).and_then(|_| std::fs::write(&p, f.to_json()))
                        .map(|_| format!("Wrote {}", p.display())).unwrap_or_else(|e| format!("Couldn't write: {e}")));
                    saved = Some(p);
                }
            }
            if ui.button("Export all moves").clicked() {
                // every move, with the edits in place of the ROM's
                let r = crate::cli::export_all(&l.rom, &dir.join("moves")).and_then(|n| {
                    for f in l.edits.values() {
                        std::fs::write(dir.join("moves").join(f.file_name()), f.to_json()).map_err(|e| e.to_string())?;
                    }
                    Ok(n)
                });
                msg = Some(r.map(|n| format!("Wrote {n} moves ({} edited) to {}", l.edits.len(), dir.join("moves").display())).unwrap_or_else(|e| e));
                saved = Some(dir.join("moves"));
            }
            if ui.button("Export all animations").clicked() {
                msg = Some(crate::cli::export_anims(&l.rom, &dir.join("animations"))
                    .map(|n| format!("Wrote {n} animation files to {}", dir.join("animations").display())).unwrap_or_else(|e| e));
                saved = Some(dir.join("animations"));
            }
            if ui.button("Export all positions (JSON)").on_hover_text("every animation's keys: bone angles, places and joint positions").clicked() {
                msg = Some(crate::cli::export_poses(&l.rom, &dir.join("animation-poses"))
                    .map(|n| format!("Wrote {n} animations' positioning to {}", dir.join("animation-poses").display())).unwrap_or_else(|e| e));
                saved = Some(dir.join("animation-poses"));
            }
            if ui.button("Export collision & physics (JSON)").on_hover_text("every wall of the arena, its zones and floors, and the logic around them").clicked() {
                let p = dir.join("collision-physics.json");
                msg = Some(crate::cli::export_physics(&l.rom, &p).map(|n| format!("Wrote {n} walls to {}", p.display())).unwrap_or_else(|e| e));
                saved = Some(p);
            }
            if ui.button("Export controls (JSON)").on_hover_text("the buttons, every button combination's moveset slot, every moveset, the states").clicked() {
                let p = dir.join("control.json");
                msg = Some(crate::cli::export_control(&l.rom, &p).map(|n| format!("Wrote the controls ({n} moveset entries) to {}", p.display())).unwrap_or_else(|e| e));
                saved = Some(p);
            }
            if ui.button("Export movesets (CSV)").on_hover_text("every Superstar's moveset, each slot's buttons, every move each slot can hold").clicked() {
                let d = dir.join("movesets-csv");
                msg = Some(crate::cli::export_movesets_csv(&l.rom, &d).map(|n| format!("Wrote {n} moveset rows to {}", d.display())).unwrap_or_else(|e| e));
                saved = Some(d);
            }
            if ui.button("Export skeleton").clicked() {
                let p = dir.join("skeleton.json");
                msg = Some(std::fs::create_dir_all(&dir).map_err(|e| e.to_string()).and_then(|_| crate::cli::export_skeleton(&l.rom, &p))
                    .map(|_| format!("Wrote {}", p.display())).unwrap_or_else(|e| e));
                saved = Some(p);
            }
        });
        if !platform::PHONE {
            ui.horizontal(|ui| {
                ui.label("Import .nmmove");
                ui.text_edit_singleline(&mut self.import_path);
                if ui.button("Import").clicked() {
                    msg = Some(self.import_file(PathBuf::from(self.import_path.trim())));
                }
            });
        }
        // on a phone, what was written goes on to Downloads
        if platform::PHONE {
            if let Some(p) = saved.filter(|p| p.exists()) {
                msg = Some(match platform::save_to_downloads(&p) {
                    Ok(()) => "Saving to Downloads/UNM Move Editor ...".into(),
                    Err(e) => format!("Couldn't save to Downloads: {e}"),
                });
            }
        }
        if let Some(m) = msg {
            self.status = m;
        }
    }

    /// a move file brought in: checked, then it becomes that move's edit
    fn import_file(&mut self, p: PathBuf) -> String {
        let Some(l) = &mut self.loaded else { return "Open a ROM first.".into() };
        match crate::cli::check(&p) {
            Ok(f) => {
                if !l.table.moves.iter().any(|m| m.number == f.number) {
                    return format!("{}: move {} isn't one of this ROM's moves", p.display(), f.number);
                }
                let n = f.number;
                l.edits.insert(n, f);
                self.select(n);
                format!("Imported move {n} from {}", p.display())
            }
            Err(e) => e,
        }
    }

    // ---- the viewport and timeline ----
    fn viewport(&mut self, ui: &mut egui::Ui) {
        let avail = ui.available_size();
        let (resp, painter) = ui.allocate_painter(egui::vec2(avail.x, (avail.y - 64.0).max(160.0)), Sense::click_and_drag());
        let rect = resp.rect;
        painter.rect_filled(rect, 0.0, Color32::from_rgb(28, 30, 36));
        if resp.dragged() {
            let d = resp.drag_delta();
            self.cam.yaw += d.x * 0.01;
            self.cam.pitch = (self.cam.pitch + d.y * 0.01).clamp(-0.2, 1.4);
        }
        if resp.hovered() || resp.dragged() {
            let (s, z) = ui.input(|i| (i.smooth_scroll_delta.y, i.zoom_delta()));
            self.cam.dist = (self.cam.dist * (1.0 - s * 0.001) / z).clamp(120.0, 1500.0);
        }
        let (w, h) = (rect.width(), rect.height());
        let to = |p: [f32; 2]| Pos2::new(rect.left() + p[0], rect.top() + p[1]);
        for (a, b) in view::floor_lines() {
            if let (Some((pa, _)), Some((pb, _))) = (self.cam.project(a, w, h), self.cam.project(b, w, h)) {
                painter.line_segment([to(pa), to(pb)], Stroke::new(1.0, Color32::from_rgb(70, 74, 86)));
            }
        }
        let clip = self.clip_now();
        let Some(l) = &self.loaded else { return };
        let men: Vec<view::Man> = match (&l.current, &clip) {
            (Some(f), Some(c)) => view::scene(&l.skel, &f.steps[self.step], c, self.frame as usize, self.gap, self.others, self.role),
            _ => {
                let at = view::Placement { x: 0.0, z: 0.0, facing: 0.0, colour: view::COLOURS[0], shift: [0.0; 2] };
                vec![view::Man { role: usize::MAX, who: String::new(), pose: view::rest_pose(&l.skel), at }]
            }
        };
        // the limbs, farthest first
        let mut limbs: Vec<(f32, view::Limb)> = Vec::new();
        for m in &men {
            let lit = (m.role == self.role).then_some(self.bone);
            for limb in view::figure(&m.pose, &m.at, lit) {
                let mid = [(limb.a[0] + limb.b[0]) / 2.0, (limb.a[1] + limb.b[1]) / 2.0, (limb.a[2] + limb.b[2]) / 2.0];
                let d = self.cam.project(mid, w, h).map(|p| p.1).unwrap_or(0.0);
                limbs.push((d, limb));
            }
        }
        limbs.sort_by(|a, b| b.0.partial_cmp(&a.0).unwrap_or(std::cmp::Ordering::Equal));
        for (d, limb) in limbs {
            if let (Some((pa, _)), Some((pb, _))) = (self.cam.project(limb.a, w, h), self.cam.project(limb.b, w, h)) {
                let r = limb.radius * self.cam.scale_at(d, w.min(h));
                let c = Color32::from_rgb(limb.colour[0], limb.colour[1], limb.colour[2]);
                painter.line_segment([to(pa), to(pb)], Stroke::new(2.0 * r, c));
                painter.circle_filled(to(pa), r, c);
                painter.circle_filled(to(pb), r, c);
            }
        }
        // the edited man's joints: tap one to pick its bone
        let mut nearest: Option<(f32, usize)> = None;
        let tap = resp.clicked().then(|| resp.interact_pointer_pos()).flatten();
        for m in men.iter().filter(|m| m.role == self.role) {
            for (b, j) in view::joints(&m.pose, &m.at).iter().enumerate() {
                let Some(j) = j else { continue };
                let Some((p, _)) = self.cam.project(*j, w, h) else { continue };
                let sel = b == self.bone;
                painter.circle(to(p), if sel { 5.0 } else { 3.0 }, if sel { Color32::YELLOW } else { Color32::from_gray(230) }, Stroke::new(1.0, Color32::BLACK));
                if let Some(t) = tap {
                    let dd = to(p).distance(t);
                    if dd < 28.0 && nearest.map(|n| dd < n.0).unwrap_or(true) {
                        nearest = Some((dd, b));
                    }
                }
            }
        }
        if let Some((_, b)) = nearest {
            self.bone = b;
            self.tab = Tab::Pose;
        }
        let hint = if l.current.is_none() { "Pick a move" } else if self.others { "Drag to turn the view, scroll or pinch to zoom" } else { "Only the man being edited" };
        painter.text(rect.left_top() + egui::vec2(8.0, 8.0), egui::Align2::LEFT_TOP, hint, egui::FontId::proportional(13.0), Color32::from_gray(150));
    }

    fn timeline(&mut self, ui: &mut egui::Ui, dt: f32) {
        let frames = self.frames_now();
        if self.playing && frames > 0 {
            // the game's animations run at 30 frames a second
            self.frame = (self.frame + dt * 30.0) % frames as f32;
        }
        ui.horizontal_wrapped(|ui| {
            if ui.button(if self.playing { "Pause" } else { "Play" }).clicked() {
                self.playing = !self.playing;
            }
            if ui.button("|<").clicked() {
                self.frame = 0.0;
            }
            if ui.button("<").clicked() {
                self.frame = (self.frame.floor() - 1.0).max(0.0);
                self.playing = false;
            }
            if ui.button(">").clicked() {
                self.frame = (self.frame.floor() + 1.0).min(frames.saturating_sub(1) as f32);
                self.playing = false;
            }
            let max = frames.saturating_sub(1) as f32;
            ui.spacing_mut().slider_width = (ui.available_width() - 330.0).max(120.0);
            let mut fr = self.frame.floor();
            if ui.add(egui::Slider::new(&mut fr, 0.0..=max.max(0.0)).step_by(1.0).fixed_decimals(0).text("frame")).changed() {
                self.frame = fr;
                self.playing = false;
            }
            ui.checkbox(&mut self.others, "Opponents");
            ui.add(egui::DragValue::new(&mut self.gap).range(0.0..=300.0).prefix("gap ")).on_hover_text("how far apart the men stand");
        });
    }
}

/// bytes as hex boxes; Some(the bytes) when one was changed
fn hex_grid(ui: &mut egui::Ui, id: &str, h: &str, per_row: usize) -> Option<Vec<u8>> {
    let mut b = unhex(h)?;
    let mut changed = false;
    egui::Grid::new(id).spacing([4.0, 2.0]).show(ui, |ui| {
        for (i, v) in b.iter_mut().enumerate() {
            changed |= ui.add(egui::DragValue::new(v).hexadecimal(2, false, true)).on_hover_text(format!("+0x{i:02X}")).changed();
            if i % per_row == per_row - 1 {
                ui.end_row();
            }
        }
    });
    changed.then_some(b)
}

impl eframe::App for App {
    fn ui(&mut self, root: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = root.ctx().clone();
        // an undo step per press
        if !ctx.input(|i| i.pointer.any_down()) {
            self.undo_taken = false;
        }
        if ctx.input(|i| i.modifiers.command && i.key_pressed(egui::Key::Z)) && !ctx.egui_wants_keyboard_input() {
            self.undo_redo(true);
        }
        if ctx.input(|i| i.modifiers.command && i.key_pressed(egui::Key::Y)) && !ctx.egui_wants_keyboard_input() {
            self.undo_redo(false);
        }
        // a ROM or a move file dropped on the window, or picked on a phone
        let mut came: Vec<PathBuf> = ctx.input(|i| i.raw.dropped_files.iter().map(|f| f.path().to_path_buf()).collect());
        if let Some((_, p)) = platform::picked() {
            came.push(p);
        }
        for p in came {
            if p.extension().map(|e| e.eq_ignore_ascii_case("nmmove")).unwrap_or(false) {
                self.status = self.import_file(p);
            } else {
                self.rom_path = p.display().to_string();
                self.open();
            }
        }
        if let Some(m) = platform::saved() {
            self.status = m;
        }
        let dt = ctx.input(|i| i.stable_dt).min(0.1);
        let narrow = ctx.content_rect().width() < 900.0;
        if narrow {
            egui::Panel::top("pages").show(root, |ui| {
                ui.horizontal(|ui| {
                    ui.selectable_value(&mut self.page, Page::Moves, "Moves");
                    ui.selectable_value(&mut self.page, Page::View, "View");
                    ui.selectable_value(&mut self.page, Page::Edit, "Edit");
                });
                ui.label(egui::RichText::new(&self.status).small());
            });
            match self.page {
                Page::Moves => {
                    egui::Panel::bottom("exports").show(root, |ui| self.exports(ui));
                    egui::CentralPanel::default().show(root, |ui| self.list(ui));
                }
                Page::View => {
                    egui::CentralPanel::default().show(root, |ui| {
                        self.viewport(ui);
                        self.timeline(ui, dt);
                    });
                }
                Page::Edit => {
                    egui::CentralPanel::default().show(root, |ui| {
                        egui::ScrollArea::vertical().show(ui, |ui| self.details(ui));
                    });
                }
            }
        } else {
            egui::Panel::top("rom").show(root, |ui| {
                ui.horizontal(|ui| {
                    if platform::PHONE {
                        if ui.button("Open ROM...").clicked() {
                            platform::pick(Pick::Rom);
                        }
                    } else {
                        ui.label("ROM");
                        ui.add(egui::TextEdit::singleline(&mut self.rom_path).desired_width(420.0));
                        if ui.button("Open").clicked() {
                            self.open();
                        }
                    }
                    ui.label(&self.status);
                });
            });
            egui::Panel::bottom("exports").show(root, |ui| self.exports(ui));
            egui::Panel::left("moves").default_size(300.0).show(root, |ui| self.list(ui));
            egui::Panel::right("details").default_size(400.0).show(root, |ui| {
                egui::ScrollArea::vertical().show(ui, |ui| self.details(ui));
            });
            egui::CentralPanel::default().show(root, |ui| {
                self.viewport(ui);
                self.timeline(ui, dt);
            });
        }
        if self.playing {
            ctx.request_repaint();
        } else if platform::PHONE {
            // (a file picked, or a save to Downloads finished, comes as a note: looked for twice a second)
            ctx.request_repaint_after(std::time::Duration::from_millis(500));
        }
    }
}
