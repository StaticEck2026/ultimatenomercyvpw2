//! The move editor: with no arguments its window; with a command, the same work from the command line (cli.rs).

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if !args.is_empty() {
        if let Err(e) = move_editor::cli::run(&args) {
            eprintln!("{e}");
            std::process::exit(1);
        }
        return;
    }
    if let Err(e) = move_editor::run_window() {
        eprintln!("couldn't open the window: {e}");
        std::process::exit(1);
    }
}
