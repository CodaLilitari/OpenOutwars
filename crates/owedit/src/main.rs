use std::path::PathBuf;

use owedit::OwEditApp;

fn main() -> eframe::Result {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let mut mission_path: Option<PathBuf> = None;
    let mut game_dir: Option<PathBuf> = None;
    let mut i = 0;
    while i < args.len() {
        if args[i] == "--game-dir"
            && let Some(val) = args.get(i + 1)
        {
            game_dir = Some(PathBuf::from(val));
            i += 2;
            continue;
        }
        if mission_path.is_none() {
            mission_path = Some(PathBuf::from(&args[i]));
        }
        i += 1;
    }

    let mut app = OwEditApp::default();
    if let Some(gd) = game_dir {
        app.set_game_dir(Some(gd));
    }
    if let Some(mp) = mission_path
        && let Err(e) = app.load_mission_file(&mp)
    {
        eprintln!("warning: could not load {}: {e}", mp.display());
    }

    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("owedit — OpenOutwars Mission Editor")
            .with_inner_size([1280.0, 800.0]),
        ..Default::default()
    };

    eframe::run_native(
        "owedit",
        options,
        Box::new(move |_cc| Ok(Box::new(app))),
    )
}
