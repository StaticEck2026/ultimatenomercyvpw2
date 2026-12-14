//! The game's collision and physics, read from the match overlay (ovl_e) of the user's ROM and laid out as JSON.
//!
//! The match overlay is loaded at 0x800D9960 from ROM 0x144BE0. Its data holds the arena's collision:
//!
//! - **wall records**, 0x30 bytes each: four corners as s16 x, y, z (+0x00..+0x17), the normal as three f32 (+0x18,
//!   zero in the ROM: the game works it out when a match is set up), the id (u16 +0x24), the side flags (u16 +0x26),
//!   the kind flags (u16 +0x28) and the next record (+0x2C, zero in the ROM: linked when a match is set up);
//! - **spans** `{first, last}`: a run of records walked by `next` from `first` to `last`;
//! - **zone lists**: spans ended by 0 — the walls one place in the arena collides with;
//! - the **zone table** 0x8014D290 (rows of four zone lists, one per quadrant of the arena round the ring), the
//!   **floor zones** 0x8014DA6C (per row: entries `{floor span, zone list per quadrant}`), the **master list**
//!   0x8014D06C (every wall chain: what the game walks to link the records and work out their normals),
//!   the **floor pieces** 0x8014675C (per match area) and the **wall push table** 0x8014D70C.
//!
//! What the code does with them (the push, the probes, gravity) is described in the `logic` part of the output, from
//! the reverse engineering in the repository (exe/WWFNoMercyRecomp/src/game/lifted.cpp, mod/NOTES.md).

use crate::rom::Rom;
use serde_json::{json, Map, Value};
use std::collections::{BTreeMap, BTreeSet};

pub const OVL_E_ROM: usize = 0x144BE0;
pub const OVL_E_VRAM: u32 = 0x800D9960;
/// how much of the overlay is read: its code and data, to the end of the collision tables and the constants after them
pub const OVL_E_END: u32 = 0x80152000;

pub const MASTER_LIST: u32 = 0x8014D06C;
pub const ZONE_TABLE: u32 = 0x8014D290;
pub const FLOOR_ZONES: u32 = 0x8014DA6C;
pub const FLOOR_PIECES: u32 = 0x8014675C;
pub const PUSH_TABLE: u32 = 0x8014D70C;
pub const RING_LIST: u32 = 0x80146BF0;

/// The writes link_collision_walls (func_8012DAF0) makes when a match is set up, after linking: spans and floor zone
/// entries the ROM leaves empty or pointing elsewhere. Applied before anything is read, as the game would.
pub const SETUP_WRITES: [(u32, u32); 13] = [
    (0x80147C40, 0x80147A50),
    (0x8014CACC, 0x80147E74),
    (0x8014CB94, 0x8014B88C),
    (0x8014B5D8, 0x8014B470),
    (0x8014B5DC, 0x8014B500),
    (0x8014C39C, 0x8014C1F8),
    (0x8014C3A0, 0x8014C288),
    (0x8014C3A4, 0x8014C078),
    (0x8014C3A8, 0x8014C108),
    (0x8014C3AC, 0x8014C138),
    (0x8014C3B0, 0x8014C1C8),
    (0x8014CBD0, 0x8014C588),
    (0x8014B61C, 0x8014B5D8),
];

/// The overlay as the game has it in memory once a match is set up.
struct Overlay {
    mem: Vec<u8>,
}

impl Overlay {
    fn load(rom: &Rom) -> Result<Overlay, String> {
        let n = (OVL_E_END - OVL_E_VRAM) as usize;
        let mem = rom.raw(OVL_E_ROM, n).ok_or("the ROM is too short for the match overlay")?.to_vec();
        let mut o = Overlay { mem };
        // the layout check: the barricade's first record (id 10) and the ring's ropes (id 1) where this ROM has them
        if o.h(0x801470F8 + 0x24) != Some(10) || o.h(0x80146A20 + 0x24) != Some(1) {
            return Err("the match overlay isn't laid out as in WWF No Mercy (USA) (Rev 1): the collision can't be read".into());
        }
        for (at, v) in SETUP_WRITES {
            o.put32(at, v);
        }
        Ok(o)
    }
    fn at(&self, a: u32, n: usize) -> Option<&[u8]> {
        let o = a.checked_sub(OVL_E_VRAM)? as usize;
        self.mem.get(o..o + n)
    }
    fn w(&self, a: u32) -> Option<u32> {
        self.at(a, 4).map(|b| u32::from_be_bytes([b[0], b[1], b[2], b[3]]))
    }
    fn h(&self, a: u32) -> Option<u16> {
        self.at(a, 2).map(|b| u16::from_be_bytes([b[0], b[1]]))
    }
    fn f(&self, a: u32) -> Option<f32> {
        self.w(a).map(f32::from_bits)
    }
    fn put32(&mut self, a: u32, v: u32) {
        let o = (a - OVL_E_VRAM) as usize;
        self.mem[o..o + 4].copy_from_slice(&v.to_be_bytes());
    }
    fn inside(&self, a: u32) -> bool {
        a >= OVL_E_VRAM && a < OVL_E_END && a % 4 == 0
    }
}

/// One wall (or floor) record.
#[derive(Clone, Debug)]
pub struct Record {
    pub addr: u32,
    pub id: u16,
    pub corners: [[i16; 3]; 4],
    pub side: u16,
    pub kind: u16,
}

impl Record {
    fn read(o: &Overlay, addr: u32) -> Option<Record> {
        let b = o.at(addr, 0x30)?;
        let s = |i: usize| i16::from_be_bytes([b[2 * i], b[2 * i + 1]]);
        let mut corners = [[0i16; 3]; 4];
        for (k, c) in corners.iter_mut().enumerate() {
            *c = [s(3 * k), s(3 * k + 1), s(3 * k + 2)];
        }
        let u = |i: usize| u16::from_be_bytes([b[i], b[i + 1]]);
        Some(Record { addr, id: u(0x24), corners, side: u(0x26), kind: u(0x28) })
    }

    /// The unit normal as the game works it out (triangle_normal of corners 0, 1, 2): (c1 - c0) x (c2 - c0). It points
    /// to the side a man may be on; a man behind it is pushed back out along it.
    pub fn normal(&self) -> [f64; 3] {
        let c = |k: usize, i: usize| self.corners[k][i] as f64;
        let a = [c(1, 0) - c(0, 0), c(1, 1) - c(0, 1), c(1, 2) - c(0, 2)];
        let b = [c(2, 0) - c(0, 0), c(2, 1) - c(0, 1), c(2, 2) - c(0, 2)];
        let n = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
        let l = (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]).sqrt();
        if l == 0.0 {
            [0.0; 3]
        } else {
            n.map(|v| v / l)
        }
    }

    /// Plausible corners: every coordinate inside the arena's reach (the overlay's data has other things in it).
    fn plausible(&self) -> bool {
        self.corners.iter().flatten().all(|&v| v.abs() <= 6000)
    }
}

fn round(v: f64, places: i32) -> f64 {
    let m = 10f64.powi(places);
    (v * m).round() / m
}

fn hex(v: u32) -> String {
    format!("0x{v:08X}")
}

fn hex16(v: u16) -> String {
    format!("0x{v:04X}")
}

/// Names of the bits of a record's side flags (+0x26), from the code's tests (some are readings: see `logic`).
pub const SIDE_BITS: [(u16, &str); 11] = [
    (0x0001, "solid to its full width (segment_hits_wall_quad mode 3 widens a wall by 1000 only without this bit)"),
    (0x0002, "an edge a man can dive / go through to the floor below (dive 114, through the ropes 154 / 155, corner post)"),
    (0x0004, "ropes side: dives at a man outside (117)"),
    (0x0008, "a solid crash wall (with kind bit 0x0001: a whipped man crashes, state 21)"),
    (0x0010, "the impact sound's kind / no third-object stand-up (141)"),
    (0x0020, "with 0x0040 / 0x0080 / 0x1000: a wall a man on the floor can be dived on from (192)"),
    (0x0100, "faces -x: the D-pad direction into it, and the walkable side (normal) is -x"),
    (0x0200, "faces +x"),
    (0x0400, "faces +z"),
    (0x0800, "faces -z"),
    (0x2000, "a drop edge: nothing behind it (with kind bit 0x0400 a man teeters, state 193)"),
];

/// Names of the bits of a record's kind flags (+0x28).
pub const KIND_BITS: [(u16, &str); 9] = [
    (0x0001, "crash: a whipped or running man hits it (state 21; within 55 of a ring post, 22)"),
    (0x0004, "a rope / corner-post wall: dives 117 / 192, the corner tag, out through the ropes (110)"),
    (0x0010, "the ropes: a runner rebounds, C-up goes through (154 / 155), a cage climb in a cage match"),
    (0x0020, "(set on the barricade's side records; no test found)"),
    (0x0040, "a spot to pick up / put down an object with C-left (145 / 142, a reading)"),
    (0x0080, "a prop a man can be slammed into from a grapple (with ids 1-4, 0x1D..)"),
    (0x0100, "a wall a man can be whipped into (pick_whip_direction, within 100)"),
    (0x0200, "a plain barricade / door wall (the barricade's ends; a stage door)"),
    (0x0400, "teeter: a man pushed to it teeters on the edge (state 193)"),
];

fn bits(v: u16, table: &[(u16, &str)]) -> Value {
    let mut m = Map::new();
    let mut rest = v;
    for &(b, what) in table {
        if v & b != 0 {
            m.insert(hex16(b), json!(what));
            rest &= !b;
        }
    }
    if rest != 0 {
        m.insert(hex16(rest), json!("(not worked out)"));
    }
    Value::Object(m)
}

/// A name for the group a wall record belongs to, by id (the ids of the game's own records; the arena areas past the
/// ring are numbered on from 87).
pub fn group(id: u16, addr: u32) -> &'static str {
    match id {
        0 if addr != 0x80147B38 => "placeholder (a 10-wide ceiling quad at y 1000: an empty chain)",
        1..=4 => "ring ropes (the four sides, inside the ring)",
        5..=8 => "ring edge planes (x / z +-230, full height)",
        9 => "ring mat (y 90)",
        10..=21 => "barricade loop round the ring (10 / 11 / 21: the aisle's mouth)",
        22 | 23 => "aisle (the entrance way)",
        24..=28 => "announce table's front (in the barricade loop)",
        29..=40 => "ring apron (outside the ropes)",
        41..=44 => "ring skirt",
        45..=54 => "ring steps (in the apron loop)",
        55 | 56 => "arena floor",
        57..=72 => "rope walls seen from the apron (y 90-220)",
        73..=77 => "ring-area planes (+-198)",
        78..=81 => "announce table's sides",
        82 => "announce table's top",
        83..=86 => "announce table's planes",
        297..=317 => "stage area (RAW IS WAR's ramp and stage)",
        0 => "far plane (behind the barricade / table, z -690)",
        _ => "backstage / other match areas",
    }
}

/// The whole collision and physics description as JSON, read from `rom`.
pub fn export(rom: &Rom) -> Result<Value, String> {
    let o = Overlay::load(rom)?;
    let mut records: BTreeMap<u32, Record> = BTreeMap::new();
    let mut next: BTreeMap<u32, u32> = BTreeMap::new();
    let mut in_chain: BTreeMap<u32, Vec<usize>> = BTreeMap::new();
    let get = |a: u32, records: &mut BTreeMap<u32, Record>| -> Option<Record> {
        if !o.inside(a) {
            return None;
        }
        if let Some(r) = records.get(&a) {
            return Some(r.clone());
        }
        let r = Record::read(&o, a)?;
        if !r.plausible() {
            return None;
        }
        records.insert(a, r.clone());
        Some(r)
    };

    // the master list: every chain, linked first to last as link_collision_walls does
    let mut chains = Vec::new();
    let mut m = MASTER_LIST;
    while let Some(list) = o.w(m).filter(|&v| v != 0) {
        let mut ids = Vec::new();
        let mut p = list;
        let mut prev: Option<u32> = None;
        while let Some(a) = o.w(p).filter(|&v| v != 0) {
            if get(a, &mut records).is_none() || ids.len() > 256 {
                break;
            }
            if let Some(q) = prev {
                next.insert(q, a);
            }
            let c = in_chain.entry(a).or_default();
            if !c.contains(&chains.len()) {
                c.push(chains.len());
            }
            ids.push(a);
            prev = Some(a);
            p += 4;
        }
        let closed = ids.len() > 1 && ids.first() == ids.last();
        chains.push(json!({
            "list": hex(list),
            "records": ids.iter().map(|a| json!({"id": records[a].id, "at": hex(*a)})).collect::<Vec<_>>(),
            "closed_loop": closed,
        }));
        m += 4;
    }

    // which tables reach each record (by address): filled as the spans are walked
    let reach: std::cell::RefCell<BTreeMap<u32, BTreeSet<String>>> = Default::default();
    let here: std::cell::RefCell<String> = Default::default();
    // a span {first, last}, walked by next
    let span = |a: u32, records: &mut BTreeMap<u32, Record>| -> Option<Value> {
        let first = o.w(a)?;
        let last = o.w(a + 4)?;
        let rf = get(first, records)?;
        let rl = get(last, records)?;
        let mut walk = vec![rf.id];
        let mut at = first;
        let mark = |a: u32| {
            reach.borrow_mut().entry(a).or_default().insert(here.borrow().clone());
        };
        mark(first);
        while at != last && walk.len() < 128 {
            match next.get(&at) {
                Some(&n) => {
                    at = n;
                    mark(n);
                    walk.push(records.get(&n).map(|r| r.id).unwrap_or(0));
                }
                None => break,
            }
        }
        Some(json!({"span": hex(a), "first": rf.id, "last": rl.id, "walk": walk}))
    };
    // a zone list: spans ended by 0
    let zone_list = |a: u32, records: &mut BTreeMap<u32, Record>| -> Value {
        if a == 0 {
            return Value::Null;
        }
        let mut spans = Vec::new();
        let mut p = a;
        while let Some(s) = o.w(p).filter(|&v| v != 0) {
            match span(s, records) {
                Some(v) => spans.push(v),
                None => spans.push(json!({"span": hex(s), "unreadable": true})),
            }
            p += 4;
            if spans.len() > 32 {
                break;
            }
        }
        json!({"list": hex(a), "spans": spans})
    };

    // the zone table: rows of four quadrant entries, a zone list each, or (row 18, 0x8014D3B0) the nearest wall
    let mut zone_rows = Vec::new();
    for row in 0..32u32 {
        let base = ZONE_TABLE + 16 * row;
        *here.borrow_mut() = format!("zone_table row {row}");
        let q: Vec<u32> = (0..4).map(|k| o.w(base + 4 * k).unwrap_or(0)).collect();
        if q.iter().all(|&v| v == 0) {
            break;
        }
        let quads: Vec<Value> = q
            .iter()
            .map(|&a| match records.get(&a).map(|r| r.id) {
                Some(id) => json!({"record": id, "at": hex(a)}),
                None => zone_list(a, &mut records),
            })
            .collect();
        zone_rows.push(json!({"row": row, "at": hex(base), "quadrants": quads}));
    }

    // the floor zones: per row, entries {floor span, a zone list per quadrant} until a 0 span
    let mut floor_rows = Vec::new();
    for row in 0..32u32 {
        let r = match o.w(FLOOR_ZONES + 4 * row) {
            Some(v) if v != 0 && o.inside(v) => v,
            _ => break,
        };
        *here.borrow_mut() = format!("floor_zones row {row}");
        let mut entries = Vec::new();
        let mut e = r;
        while let Some(s) = o.w(e).filter(|&v| v != 0) {
            let lists: Vec<Value> = (1..5).map(|k| zone_list(o.w(e + 4 * k).unwrap_or(0), &mut records)).collect();
            entries.push(json!({"floor": span(s, &mut records), "quadrants": lists}));
            e += 20;
            if entries.len() > 16 {
                break;
            }
        }
        floor_rows.push(json!({"row": row, "at": hex(r), "entries": entries}));
    }

    // inside the ring (area bit 1): its own zone list
    *here.borrow_mut() = "ring_zone".into();
    let ring = zone_list(RING_LIST, &mut records);

    // the floor pieces each match area casts its height ray through: lists of records (their own numbering)
    let mut pieces: BTreeMap<u32, Record> = BTreeMap::new();
    let mut piece_areas = Vec::new();
    for area in 0..10u32 {
        let l = o.w(FLOOR_PIECES + 4 * area).unwrap_or(0);
        let mut ids = Vec::new();
        let mut p = l;
        while let Some(a) = o.w(p).filter(|&v| v != 0 && o.inside(v)) {
            if let Some(r) = Record::read(&o, a).filter(Record::plausible) {
                ids.push(hex(a));
                pieces.insert(a, r);
            }
            p += 4;
            if ids.len() > 64 {
                break;
            }
        }
        piece_areas.push(json!({"area": area, "list": hex(l), "pieces": ids}));
    }

    // the wall push table: 20-byte rows until a state <= 0
    let mut push = Vec::new();
    for i in 0..256u32 {
        let a = PUSH_TABLE + 20 * i;
        let st = o.h(a).map(|v| v as i16).unwrap_or(-1);
        if st <= 0 {
            break;
        }
        let s = |k: u32| o.h(a + k).map(|v| v as i16).unwrap_or(-1);
        push.push(json!({
            "state": st, "partner_state": s(2), "third_state": s(4),
            "softness": o.f(a + 8), "mode": o.w(a + 12).map(hex), "softness_alone": o.f(a + 16),
        }));
    }

    let rec_json = |r: &Record, next: Option<u32>, chains: Option<&Vec<usize>>| -> Value {
        let n = r.normal();
        let c0 = r.corners[0];
        let d = n[0] * c0[0] as f64 + n[1] * c0[1] as f64 + n[2] * c0[2] as f64;
        let (mut lo, mut hi) = ([i16::MAX; 3], [i16::MIN; 3]);
        for c in r.corners {
            for k in 0..3 {
                lo[k] = lo[k].min(c[k]);
                hi[k] = hi[k].max(c[k]);
            }
        }
        json!({
            "id": r.id,
            "at": hex(r.addr),
            "group": group(r.id, r.addr),
            "reached_from": reach.borrow().get(&r.addr).cloned().unwrap_or_default(),
            "corners": r.corners,
            "normal": n.map(|v| round(v, 6)),
            "plane_d": round(d, 3),
            "box": {"min": lo, "max": hi},
            "horizontal": n[1].abs() > 0.99,
            "side_flags": hex16(r.side),
            "side_bits": bits(r.side, &SIDE_BITS),
            "kind_flags": hex16(r.kind),
            "kind_bits": bits(r.kind, &KIND_BITS),
            "next": next.and_then(|a| records.get(&a)).map(|r| json!({"id": r.id, "at": hex(r.addr)})),
            "chains": chains,
        })
    };
    let walls: Vec<Value> = records.values().map(|r| rec_json(r, next.get(&r.addr).copied(), in_chain.get(&r.addr))).collect();
    let floor_pieces: Vec<Value> = pieces.values().map(|r| rec_json(r, None, None)).collect();

    let ids: BTreeSet<u16> = records.values().map(|r| r.id).collect();
    let bounce: Vec<f32> = (0..3).map(|k| f32::from_bits(u32::from_be_bytes(rom.main(0x80050890 + 4 * k, 4).try_into().unwrap()))).collect();

    Ok(json!({
        "format": "unm-collision",
        "version": 1,
        "source": {
            "rom": rom.title,
            "overlay": "ovl_e (the match overlay)",
            "overlay_rom": format!("0x{OVL_E_ROM:X}"),
            "overlay_vram": hex(OVL_E_VRAM),
            "note": "read as the game has it once a match is set up: the setup writes applied, every chain linked, normals worked out",
        },
        "how_to_read": {
            "units": "the game's world units: y is up, the ring mat is at y 90, the arena floor at y 0, the ring's ropes at x and z +-230; a man is about 150 tall",
            "record": "a wall quad: corners[4] = [x, y, z] (s16); normal = unit (c1 - c0) x (c2 - c0), pointing to the side a man may stand on; a man is behind it when normal . p < plane_d",
            "span": "{first, last}: the records from first to last by next",
            "zone list": "spans, ended by 0: the walls a man in that place collides with",
            "zone table": "rows of four zone lists, one per quadrant round the ring (quadrant 0 the +z side, 1 +x, 2 -z, 3 -x: from the apron points the tag man climbs back at); row 0 the arena, row 1 the stage area (RAW IS WAR), the rest other match areas (backstage); row 18 holds the nearest wall per quadrant (records)",
            "floor zones": "per row: {floor span, the zone list per quadrant used when he is over that floor}; func_8012DDD8 picks the floor under a point",
            "reached_from": "which tables' spans reach the record: the zone table's rows, the floor zones' rows, the ring zone (none: only linked, or reached by pointers the code holds itself)",
            "chains": "the master list's chains: what link_collision_walls walks to link next and work out normals; a closed loop ends on its first record",
            "area bits": "a wrestler's +0x82 says where he is and so which walls he collides with: 1 in the ring (ring_zone), 4 at ringside (the zone table's row by venue and quadrant), 0x40 / 0x100 / 0x200 backstage areas with breakable objects",
        },
        "counts": {"walls": walls.len(), "distinct_ids": ids.len(), "chains": chains.len(), "zone_rows": zone_rows.len(), "floor_rows": floor_rows.len(), "floor_pieces": floor_pieces.len(), "push_rows": push.len()},
        "walls": walls,
        "chains": chains,
        "ring_zone": ring,
        "zone_table": zone_rows,
        "floor_zones": floor_rows,
        "floor_pieces": {"by_area": piece_areas, "pieces": floor_pieces, "note": "the floor heights the game casts a ray through (floor_height_under_wrestler) per match area; numbered on their own"},
        "wall_push_table": {"at": hex(PUSH_TABLE), "rows": push, "note": "states that carry their partners with them when pushed out of a wall (push_out_of_walls_with_partners): his state, the partner's (and a third man's) states, the softness (the push is the depth / softness), the axis mask / mode"},
        "setup_writes": SETUP_WRITES.iter().map(|(a, v)| json!({"at": hex(*a), "value": hex(*v)})).collect::<Vec<_>>(),
        "logic": logic(&bounce),
    }))
}

/// What the game's code does with the tables, and the physics numbers around it.
fn logic(bounce: &[f32]) -> Value {
    json!({
        "functions": [
            {"name": "link_collision_walls", "n64": "0x8012DAF0", "what": "at match set-up: walks the master list 0x8014D06C, links each chain's records by next (+0x2C) and works out every normal (triangle_normal of corners 0-2 into +0x18); then makes the setup writes, and sets record 11's kind to 0x1121 when the match rules have 0x100000 (else 0x0200)"},
            {"name": "push_out_of_walls_worker", "n64": "0x8012CB8C", "what": "keeps a wrestler out of the walls of his zone (his +0x350, or his area bits +0x82 -> the zone table row by quadrant): tests his position against each wall of the zone list, pushes him out along the deepest wall's normal (and a second wall's at a corner) by the depth / softness, only along the axes the wall mask allows (0 all; 0x300 across x; 0xC00 across z), notes the nearest walls in +0x348 / +0x34C, returns the kinds of wall hit. About 80 callers, usually softness 2.0"},
            {"name": "find_wall_at_body_offset", "n64": "0x8012D58C", "what": "a probe: the wall of his zone a point ahead of him (vector_from_angle along his facing) is behind; used by the whip (100 ahead), the grab at ringside (80), the run (45 / 50) and the AI"},
            {"name": "floor_zone_at_point", "n64": "0x8012DDD8", "what": "which floor (the floor zones' row by area) a point is over, and so its zone lists; used for 'in the ring or outside' tests and the objects"},
            {"name": "relink_walls_for_broken_object", "n64": "0x8012DCC0", "what": "relinks the chains when a breakable thing goes: 0 / 1 the ring steps, 2 the announce table (its straight -z barricade record 16 linked in, the table top's floor zone cleared), 3 / 4 backstage objects"},
            {"name": "segment_hits_wall_quad", "what": "whether a move from a point to a point passes through a wall from its front: the end behind the plane, the start in front, the crossing inside the quad (point_in_wall_quad); mode 1 lowers the top (flag 0x800), 2 raises the bottom (0x1000), 3 widens it by 1000 (without side bit 0x0001)"},
            {"name": "apply_vertical_velocity", "what": "each step while +0x8A bit 15 is set: height (+0x100) += vertical speed (+0x2DC); vertical speed += gravity (+0x2E0); landing at height 0 ends it (end level 7: at the lowest body point); unless +0x8A bit 6 (a dive in the air)"},
            {"name": "floor_height_under_wrestler", "what": "the floor's height under him: a ray down through the floor pieces of his match area (0x8014675C[area])"},
            {"name": "bounce_ring", "what": "a fall's sound (0x118-0x11D) starts the ring mat's bounce: target = the table at 0x80050890 by strength / 2, the current half of it, the step a third of the difference; update_arena moves the ring by it and swings it back, damped"},
        ],
        "numbers": {
            "ring_mat_height": 90,
            "floor_height": 0,
            "end_height_codes": {"1 / 3 / 7": "the mat, 90", "2": "the floor, 0"},
            "ring_bounce_targets": bounce,
            "falling_with_a_broken_object": {"vertical_speed": -8.0, "gravity": -4.0},
            "thrown_object": {"speed_along_facing": 30, "rise": 5, "landing_surface_heights": [126, 216]},
            "probe_distances": {"whip_target_wall": 100, "grab_blocked_at_ringside": 80, "run_into_ropes": 50, "cage_run": 45, "crash_by_ring_post": 55},
            "wall_push_softness_usual": 2.0,
            "body_for_collision_y": {"from": 12, "to": 110, "source": "measured in mod/gen/arenas_collide.py"},
            "narrowest_gap_a_man_goes_through": {"value": 60, "source": "measured in mod/gen/arenas_collide.py"},
        },
        "states": {
            "21": "crash into a wall (kind bit 0x0001): turns over 6 steps to face away from it (its normal)",
            "22": "crash into a ring post (a crash wall within 55 of a post)",
            "23": "staggering back into the ropes in the ring (from 53 at animation frames 5-10, an 80% roll)",
            "110": "out through the ropes (C-up at a rope wall)",
            "112": "over the top rope (staggering back at the ropes' back square)",
            "154 / 155": "through the ropes by side bit 0x0002",
            "193": "teeter at a drop edge (kind bit 0x0400)",
            "200": "cage: running into the cage wall with C-right",
        },
        "notes": [
            "walls are one-sided: the normal points to the walkable side; a man is pushed out only from behind",
            "the bits' meanings are from the code's tests in the lifted C++; those marked 'a reading' there are not proven in the game",
        ],
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normal_points_to_the_walkable_side() {
        // record 10 of the game: the aisle's end at z 800, a man in front of it at z < 800
        let r = Record { addr: 0, id: 10, corners: [[-140, 100, 800], [140, 100, 800], [140, 0, 800], [-140, 0, 800]], side: 0, kind: 0 };
        let n = r.normal();
        assert!(n[2] < -0.99 && n[0].abs() < 1e-9 && n[1].abs() < 1e-9);
    }

    #[test]
    fn bits_name_what_is_set() {
        let v = bits(0x0409, &SIDE_BITS);
        let m = v.as_object().unwrap();
        assert!(m.contains_key("0x0001") && m.contains_key("0x0008") && m.contains_key("0x0400"));
        assert_eq!(m.len(), 3);
    }
}
