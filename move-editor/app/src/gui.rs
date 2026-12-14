//! The editor's window: the move list on the left, the viewport and timeline in the middle, the move's details and
//! editing on the right. Plain background; the figures are the editor's own stand-in mannequin on the game's skeleton.

use crate::view::{self, Camera};
use eframe::egui::{self, Color32, Pos2, Sense, Stroke};
use nmrom::anim::KEY_LEN;
use nmrom::movefile::{hex, unhex};
use nmrom::{Kind, MoveFile, MoveTable, Rom, Skeleton};
use std::collections::HashMap;
use std::path::PathBuf;

#[derive(PartialEq, Clone, Copy)]
enum Filter {
    All,
    Kind(Kind),
    Edited,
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
    role: usize,
    frame: f32,
    playing: bool,
    show_opponent: bool,
    cam: Camera,
}

fn config_path() -> PathBuf {
    std::env::var_os("HOME")
        .or_else(|| std::env::var_os("USERPROFILE"))
        .map(PathBuf::from)
        .unwrap_or_default()
        .join(".unm-move-editor.json")
}

impl App {
    pub fn new() -> App {
        let cfg: serde_json::Value = std::fs::read_to_string(config_path())
            .ok()
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default();
        let get = |k: &str, d: &str| cfg.get(k).and_then(|v| v.as_str()).unwrap_or(d).to_string();
        let mut app = App {
            rom_path: get("rom", ""),
            out_dir: get("out", "exports"),
            import_path: String::new(),
            status: "Open your WWF No Mercy (USA) Rev 1 ROM: type its path above, or drop the file on the window.".into(),
            loaded: None,
            search: String::new(),
            filter: Filter::All,
            selected: None,
            step: 0,
            role: 0,
            frame: 0.0,
            playing: false,
            show_opponent: true,
            cam: Camera::default(),
        };
        if !app.rom_path.is_empty() {
            app.open();
        }
        app
    }

    fn save_config(&self) {
        let v = serde_json::json!({ "rom": self.rom_path, "out": self.out_dir });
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
        self.role = 0;
        self.frame = 0.0;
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
    }

    fn list(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            ui.label("Find");
            ui.text_edit_singleline(&mut self.search);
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
        egui::ScrollArea::vertical().auto_shrink([false, false]).show_rows(ui, 18.0, rows.len(), |ui, range| {
            for (n, text, edited) in &rows[range] {
                let t = if *edited { format!("{text}  *") } else { text.clone() };
                if ui.selectable_label(self.selected == Some(*n), t).clicked() {
                    pick = Some(*n);
                }
            }
        });
        if let Some(n) = pick {
            self.select(n);
        }
    }

    fn details(&mut self, ui: &mut egui::Ui) {
        let Some(l) = &mut self.loaded else { return };
        let Some(f) = &mut l.current else {
            ui.label("Pick a move on the left.");
            return;
        };
        let mut changed = false;
        ui.heading(&f.name);
        ui.label(format!("Move {} · {} (from its animation files) · {} step(s)", f.number, f.kind, f.steps.len()));
        ui.separator();
        self.step = self.step.min(f.steps.len().saturating_sub(1));
        ui.horizontal_wrapped(|ui| {
            ui.label("Step");
            for (i, s) in f.steps.iter().enumerate() {
                ui.radio_value(&mut self.step, i, format!("{}", s.number));
            }
        });
        let s = &mut f.steps[self.step];
        self.role = self.role.min(s.roles.len().saturating_sub(1));
        ui.horizontal_wrapped(|ui| {
            ui.label("Man");
            for (i, r) in s.roles.iter().enumerate() {
                let who = match i {
                    0 => "attacker".to_string(),
                    1 => "defender".to_string(),
                    n => format!("#{}", n + 1),
                };
                ui.radio_value(&mut self.role, i, format!("{who} (file {})", r.file));
            }
        });
        // the animation's header: the stance it ends in, its speed
        if let Ok(mut a) = s.roles[self.role].to_anim() {
            ui.horizontal(|ui| {
                let (mut pose, mut speed) = (a.end_pose(), a.speed());
                ui.label("Ends in stance");
                changed |= ui.add(egui::DragValue::new(&mut pose).range(0..=63)).changed();
                ui.label("Speed");
                changed |= ui.add(egui::DragValue::new(&mut speed).range(0..=1023)).changed();
                if changed {
                    a.set_end_pose(pose);
                    a.set_speed(speed);
                    s.roles[self.role].header = hex(&a.header);
                }
            });
            ui.label(format!("{} keys ({} frames)", a.keys.len(), a.frames()));
        }
        // the record
        ui.separator();
        ui.label("Record (36 bytes): +4 the move it goes on to, +0x20 its flags");
        if let Some(r) = &mut s.record {
            if let Some(mut b) = unhex(r) {
                let mut rc = false;
                egui::Grid::new("record").spacing([4.0, 2.0]).show(ui, |ui| {
                    for (i, v) in b.iter_mut().enumerate() {
                        rc |= ui.add(egui::DragValue::new(v).hexadecimal(2, false, true)).on_hover_text(format!("+0x{i:02X}")).changed();
                        if i % 9 == 8 {
                            ui.end_row();
                        }
                    }
                });
                if rc {
                    *r = hex(&b);
                    changed = true;
                }
            }
        } else {
            ui.label("(this step has no record of its own)");
        }
        // the key under the timeline, raw (what its bytes mean isn't decoded yet)
        ui.separator();
        let anim_keys = s.roles[self.role].keys.len();
        let key = ((self.frame as usize) / 2).min(anim_keys.saturating_sub(1));
        ui.label(format!("Key {key} of the {} (raw; 0x{KEY_LEN:X} bytes)", s.roles[self.role].keys.len()));
        if let Some(k) = s.roles[self.role].keys.get_mut(key) {
            if let Some(mut b) = unhex(k) {
                let mut kc = false;
                egui::ScrollArea::vertical().id_salt("key").max_height(220.0).show(ui, |ui| {
                    egui::Grid::new("key").spacing([4.0, 2.0]).show(ui, |ui| {
                        for (i, v) in b.iter_mut().enumerate() {
                            kc |= ui.add(egui::DragValue::new(v).hexadecimal(2, false, true)).on_hover_text(format!("+0x{i:02X}")).changed();
                            if i % 7 == 6 {
                                ui.end_row();
                            }
                        }
                    });
                });
                if kc {
                    *k = hex(&b);
                    changed = true;
                }
            }
        }
        if changed {
            l.edits.insert(f.number, f.clone());
        }
        ui.separator();
        ui.horizontal(|ui| {
            if ui.button("Revert to the ROM's").clicked() {
                if let Some(n) = self.selected {
                    l.edits.remove(&n);
                    l.current = l.table.moves.iter().find(|m| m.number == n).and_then(|m| MoveFile::from_rom(&l.rom, m).ok());
                }
            }
        });
    }

    fn exports(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            ui.label("Export to folder");
            if ui.text_edit_singleline(&mut self.out_dir).lost_focus() {
                self.save_config();
            }
        });
        let Some(l) = &self.loaded else { return };
        let dir = PathBuf::from(self.out_dir.trim());
        let mut msg = None;
        ui.horizontal_wrapped(|ui| {
            if ui.button("Export this move").clicked() {
                if let Some(f) = &l.current {
                    let p = dir.join("moves").join(f.file_name());
                    msg = Some(std::fs::create_dir_all(dir.join("moves")).and_then(|_| std::fs::write(&p, f.to_json()))
                        .map(|_| format!("Wrote {}", p.display())).unwrap_or_else(|e| format!("Couldn't write: {e}")));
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
                msg = Some(r.map(|n| format!("Wrote {n} moves ({} edited) to {}", l.edits.len(), dir.join("moves").display()))
                    .unwrap_or_else(|e| e));
            }
            if ui.button("Export all animations").clicked() {
                msg = Some(crate::cli::export_anims(&l.rom, &dir.join("animations"))
                    .map(|n| format!("Wrote {n} animation files to {}", dir.join("animations").display())).unwrap_or_else(|e| e));
            }
            if ui.button("Export skeleton").clicked() {
                let p = dir.join("skeleton.json");
                msg = Some(std::fs::create_dir_all(&dir).map_err(|e| e.to_string()).and_then(|_| crate::cli::export_skeleton(&l.rom, &p))
                    .map(|_| format!("Wrote {}", p.display())).unwrap_or_else(|e| e));
            }
        });
        ui.horizontal(|ui| {
            ui.label("Import .nmmove");
            ui.text_edit_singleline(&mut self.import_path);
            if ui.button("Import").clicked() {
                msg = Some(self.import_file(PathBuf::from(self.import_path.trim())));
            }
        });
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

    fn viewport(&mut self, ui: &mut egui::Ui) {
        let avail = ui.available_size();
        let (resp, painter) = ui.allocate_painter(egui::vec2(avail.x, (avail.y - 70.0).max(200.0)), Sense::drag());
        let rect = resp.rect;
        painter.rect_filled(rect, 0.0, Color32::from_rgb(28, 30, 36));
        if resp.dragged() {
            let d = resp.drag_delta();
            self.cam.yaw += d.x * 0.01;
            self.cam.pitch = (self.cam.pitch + d.y * 0.01).clamp(-0.2, 1.4);
        }
        if resp.hovered() {
            let s = ui.input(|i| i.smooth_scroll_delta.y);
            self.cam.dist = (self.cam.dist * (1.0 - s * 0.001)).clamp(150.0, 1500.0);
        }
        let (w, h) = (rect.width(), rect.height());
        let to = |p: [f32; 2]| Pos2::new(rect.left() + p[0], rect.top() + p[1]);
        for (a, b) in view::floor_lines() {
            if let (Some((pa, _)), Some((pb, _))) = (self.cam.project(a, w, h), self.cam.project(b, w, h)) {
                painter.line_segment([to(pa), to(pb)], Stroke::new(1.0, Color32::from_rgb(70, 74, 86)));
            }
        }
        let Some(l) = &self.loaded else { return };
        let roles = l.current.as_ref().and_then(|f| f.steps.get(self.step)).map(|s| s.roles.len() as u32).unwrap_or(1);
        let joints = view::world_joints(&l.skel);
        // the limbs, farthest first
        let mut limbs: Vec<(f32, view::Limb)> = Vec::new();
        for at in view::cast(roles, self.show_opponent) {
            for limb in view::figure(&l.skel, &joints, at) {
                let mid = [(limb.a[0] + limb.b[0]) / 2.0, (limb.a[1] + limb.b[1]) / 2.0, (limb.a[2] + limb.b[2]) / 2.0];
                let d = self.cam.project(mid, w, h).map(|p| p.1).unwrap_or(0.0);
                limbs.push((d, limb));
            }
        }
        limbs.sort_by(|a, b| b.0.partial_cmp(&a.0).unwrap_or(std::cmp::Ordering::Equal));
        for (d, limb) in limbs {
            if let (Some((pa, _)), Some((pb, _))) = (self.cam.project(limb.a, w, h), self.cam.project(limb.b, w, h)) {
                let r = limb.radius * self.cam.scale_at(d, h);
                let c = Color32::from_rgb(limb.colour[0], limb.colour[1], limb.colour[2]);
                painter.line_segment([to(pa), to(pb)], Stroke::new(2.0 * r, c));
                painter.circle_filled(to(pa), r, c);
                painter.circle_filled(to(pb), r, c);
            }
        }
        painter.text(rect.left_top() + egui::vec2(8.0, 8.0), egui::Align2::LEFT_TOP,
            "Stand-in figures in the rest pose: the key poses play once the key data is decoded (next stage)",
            egui::FontId::proportional(13.0), Color32::from_gray(150));
    }

    fn timeline(&mut self, ui: &mut egui::Ui, dt: f32) {
        let frames = self
            .loaded
            .as_ref()
            .and_then(|l| l.current.as_ref())
            .and_then(|f| f.steps.get(self.step))
            .and_then(|s| s.roles.get(self.role))
            .map(|r| r.keys.len() * 2)
            .unwrap_or(0);
        if self.playing && frames > 0 {
            self.frame = (self.frame + dt * 60.0) % frames as f32;
        }
        ui.horizontal(|ui| {
            if ui.button(if self.playing { "Pause" } else { "Play" }).clicked() {
                self.playing = !self.playing;
            }
            if ui.button("|<").clicked() {
                self.frame = 0.0;
            }
            let max = frames.saturating_sub(1) as f32;
            ui.spacing_mut().slider_width = (ui.available_width() - 200.0).max(120.0);
            ui.add(egui::Slider::new(&mut self.frame, 0.0..=max.max(0.0)).step_by(1.0).fixed_decimals(0).text("frame"));
            ui.checkbox(&mut self.show_opponent, "Opponents");
        });
    }
}

impl eframe::App for App {
    fn ui(&mut self, root: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = root.ctx().clone();
        // a ROM or a move file dropped on the window
        let dropped: Vec<PathBuf> = ctx.input(|i| i.raw.dropped_files.iter().map(|f| f.path().to_path_buf()).collect());
        for p in dropped {
            if p.extension().map(|e| e == "nmmove").unwrap_or(false) {
                self.status = self.import_file(p);
            } else {
                self.rom_path = p.display().to_string();
                self.open();
            }
        }
        egui::Panel::top("rom").show(root, |ui| {
            ui.horizontal(|ui| {
                ui.label("ROM");
                ui.add(egui::TextEdit::singleline(&mut self.rom_path).desired_width(420.0));
                if ui.button("Open").clicked() {
                    self.open();
                }
                ui.label(&self.status);
            });
        });
        egui::Panel::bottom("exports").show(root, |ui| self.exports(ui));
        egui::Panel::left("moves").default_size(300.0).show(root, |ui| self.list(ui));
        egui::Panel::right("details").default_size(380.0).show(root, |ui| {
            egui::ScrollArea::vertical().show(ui, |ui| self.details(ui));
        });
        let dt = ctx.input(|i| i.stable_dt).min(0.1);
        egui::CentralPanel::default().show(root, |ui| {
            self.viewport(ui);
            self.timeline(ui, dt);
        });
        if self.playing {
            ctx.request_repaint();
        }
    }
}
