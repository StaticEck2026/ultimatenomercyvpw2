//! The move editor: with no arguments its window; with a command, the same work from the command line (cli.rs).

mod cli;
mod gui;
mod view;

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if !args.is_empty() {
        if let Err(e) = cli::run(&args) {
            eprintln!("{e}");
            std::process::exit(1);
        }
        return;
    }
    let options = eframe::NativeOptions {
        viewport: eframe::egui::ViewportBuilder::default().with_inner_size([1400.0, 860.0]).with_title("UNM Move Editor"),
        ..Default::default()
    };
    if let Err(e) = eframe::run_native("UNM Move Editor", options, Box::new(|_cc| Ok(Box::new(gui::App::new())))) {
        eprintln!("couldn't open the window: {e}");
        std::process::exit(1);
    }
}
