//! What differs between the desktop and Android: where the editor keeps its settings and exports, and how files come
//! in and go out. On the desktop: paths typed or dropped on the window. On Android: the system's file picker and the
//! Downloads folder, through the app's small Java activity (android/java: MainActivity), which copies a picked file into
//! the app's own folder and leaves a note there that it has (polled here, once a frame).

use std::path::PathBuf;

/// what a picked file is for
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Pick {
    Rom = 1,
    Move = 2,
}

#[cfg(not(target_os = "android"))]
mod imp {
    use super::*;
    pub const PHONE: bool = false;
    pub fn data_dir() -> PathBuf {
        std::env::var_os("HOME").or_else(|| std::env::var_os("USERPROFILE")).map(PathBuf::from).unwrap_or_default()
    }
    pub fn pick(_: Pick) -> bool {
        false
    }
    pub fn picked() -> Option<(Pick, PathBuf)> {
        None
    }
    pub fn save_to_downloads(_: &std::path::Path) -> Result<(), String> {
        Err("only on Android".into())
    }
    pub fn saved() -> Option<String> {
        None
    }
}

#[cfg(target_os = "android")]
mod imp {
    use super::*;
    use jni::objects::{JObject, JValue};
    use std::sync::OnceLock;
    pub const PHONE: bool = true;
    pub static APP: OnceLock<winit::platform::android::activity::AndroidApp> = OnceLock::new();

    pub fn data_dir() -> PathBuf {
        APP.get().and_then(|a| a.internal_data_path()).unwrap_or_else(|| PathBuf::from("/data/local/tmp"))
    }
    fn activity<R>(f: impl FnOnce(&mut jni::JNIEnv, &JObject) -> jni::errors::Result<R>) -> Result<R, String> {
        let ctx = ndk_context::android_context();
        let vm = unsafe { jni::JavaVM::from_raw(ctx.vm().cast()) }.map_err(|e| e.to_string())?;
        let mut env = vm.attach_current_thread_permanently().map_err(|e| e.to_string())?;
        let act = unsafe { JObject::from_raw(ctx.context().cast()) };
        let r = f(&mut env, &act);
        if env.exception_check().unwrap_or(false) {
            let _ = env.exception_describe();
            let _ = env.exception_clear();
        }
        r.map_err(|e| e.to_string())
    }
    pub fn pick(what: Pick) -> bool {
        activity(|env, act| env.call_method(act, "pick", "(I)V", &[JValue::Int(what as i32)]).map(|_| ())).is_ok()
    }
    /// a file the picker brought in: (what for, its copy in the app's folder)
    pub fn picked() -> Option<(Pick, PathBuf)> {
        let dir = data_dir().join("picked");
        for what in [Pick::Rom, Pick::Move] {
            let note = dir.join(format!("{}.done", what as i32));
            if let Ok(name) = std::fs::read_to_string(&note) {
                let _ = std::fs::remove_file(&note);
                return Some((what, dir.join((what as i32).to_string()).join(name.trim())));
            }
        }
        None
    }
    /// copies a folder (or one file) into Downloads/UNM Move Editor, in the background: `saved` says when it's done
    pub fn save_to_downloads(p: &std::path::Path) -> Result<(), String> {
        let s = p.display().to_string();
        activity(|env, act| {
            let js = env.new_string(&s)?;
            env.call_method(act, "saveToDownloads", "(Ljava/lang/String;)V", &[JValue::Object(&js)]).map(|_| ())
        })
    }
    pub fn saved() -> Option<String> {
        let note = data_dir().join("saved.done");
        let m = std::fs::read_to_string(&note).ok()?;
        let _ = std::fs::remove_file(&note);
        Some(m)
    }
}

pub use imp::*;
