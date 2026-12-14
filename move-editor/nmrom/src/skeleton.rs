//! The game's skeleton, read from the user's ROM: 19 bones, the order they're built in, each one's parent, and each
//! joint's place in the rest pose (signed bytes x, y; z 0). Tables in the main segment, as the port's own native
//! skeleton reads them (exe src/main/arcade_bones.cpp: OFFS 0x80047ED0, ORDER 0x80047EF8, PARENT 0x80047F0C).

use crate::rom::Rom;

const OFFS: u32 = 0x8004_7ED0;
const ORDER: u32 = 0x8004_7EF8;
const PARENT: u32 = 0x8004_7F0C;
pub const BONES: usize = 20; // (bone 0 unused: 1..=19)

#[derive(Clone, Debug, serde::Serialize, serde::Deserialize)]
pub struct Bone {
    pub index: usize,
    /// 0: the root (placed by the animation itself)
    pub parent: usize,
    /// the joint's place in the rest pose
    pub rest: [i32; 3],
}

#[derive(Clone, Debug, serde::Serialize, serde::Deserialize)]
pub struct Skeleton {
    /// the order the game builds them in (parents first)
    pub order: Vec<usize>,
    pub bones: Vec<Bone>,
}

impl Skeleton {
    pub fn read(rom: &Rom) -> Skeleton {
        let offs = rom.main(OFFS, BONES * 2);
        let order = rom.main(ORDER, BONES);
        let parent = rom.main(PARENT, BONES);
        let bones = (0..BONES)
            .map(|b| Bone {
                index: b,
                parent: (parent[b] as i8).max(0) as usize,
                rest: [offs[2 * b] as i8 as i32, offs[2 * b + 1] as i8 as i32, 0],
            })
            .collect();
        let order = (1..BONES).map(|i| (order[i] as i8).max(0) as usize).collect();
        Skeleton { order, bones }
    }

    /// the joints' places in the rest pose, by bone
    pub fn rest_joints(&self) -> Vec<[f32; 3]> {
        self.bones.iter().map(|b| [b.rest[0] as f32, b.rest[1] as f32, b.rest[2] as f32]).collect()
    }

    /// does every bone in the order come after its parent (a sanity check of what was read)
    pub fn well_ordered(&self) -> bool {
        let mut seen = [false; BONES];
        for &b in &self.order {
            if b == 0 || b >= BONES {
                return false;
            }
            let p = self.bones[b].parent;
            if p != 0 && !seen[p] {
                return false;
            }
            seen[b] = true;
        }
        true
    }
}
