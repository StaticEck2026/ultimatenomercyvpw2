//! nmrom: the move editor's reading of the user's own WWF No Mercy ROM (moves, animation files, the skeleton) and its
//! per-move files. Nothing from the ROM is in this crate: it is read at run time from the file the user opens.

pub mod anim;
pub mod control;
pub mod control_doc;
pub mod movefile;
pub mod moves;
pub mod physics;
pub mod pose;
pub mod rom;
pub mod skeleton;
pub mod install;

pub use anim::Anim;
pub use movefile::MoveFile;
pub use moves::{clips, Clip, Kind, Move, MoveTable};
pub use rom::Rom;
pub use skeleton::Skeleton;
