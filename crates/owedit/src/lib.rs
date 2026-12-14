pub mod map_view;
pub mod panels;
pub mod state;

pub use state::{
    EditorTool, NewActionDraft, NewModelDraft, NewTriggerDraft, NewUnitDraft, OwEditApp,
    PendingPatchReview, RightTab, SelectedEntity, TestPlayRecord,
};

impl OwEditApp {
    /// Render the complete `owedit` interface inside the given root [`egui::Ui`].
    /// Shared identically by the native `eframe` binary and headless `egui_kittest` tests.
    pub fn show_ui(&mut self, ui: &mut egui::Ui) {
        panels::show_editor_ui(self, ui);
    }
}

impl eframe::App for OwEditApp {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.show_ui(ui);
    }
}
