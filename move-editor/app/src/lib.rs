//! The move editor: its window (gui), its 3D view (view), its command line (cli), and what differs on Android (platform).

pub mod cli;
pub mod gui;
pub mod platform;
pub mod view;

/// the window, on the desktop
#[cfg(not(target_os = "android"))]
pub fn run_window() -> Result<(), String> {
    let options = eframe::NativeOptions {
        viewport: eframe::egui::ViewportBuilder::default().with_inner_size([1400.0, 860.0]).with_title("UNM Move Editor"),
        ..Default::default()
    };
    eframe::run_native("UNM Move Editor", options, Box::new(|_cc| Ok(Box::new(gui::App::new())))).map_err(|e| e.to_string())
}

/// The Android app's start (NativeActivity, android/java MainActivity).
#[cfg(target_os = "android")]
#[no_mangle]
fn android_main(app: winit::platform::android::activity::AndroidApp) {
    android_logger::init_once(android_logger::Config::default().with_max_level(log::LevelFilter::Info).with_tag("move-editor"));
    let _ = platform::APP.set(app.clone());
    let options = eframe::NativeOptions { android_app: Some(app), ..Default::default() };
    if let Err(e) = eframe::run_native("UNM Move Editor", options, Box::new(|cc| {
        // phones: a little larger for fingers
        cc.egui_ctx.set_zoom_factor(1.25);
        Ok(Box::new(gui::App::new()))
    })) {
        log::error!("couldn't start: {e}");
    }
}
