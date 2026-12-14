use std::path::PathBuf;

use egui::{Color32, RichText};
use owedit_core::{MissionOp, Severity};
use owformats::{MmlEntry, describe_action, describe_trigger};

use crate::map_view::show_map_canvas;
use crate::state::{EditorTool, OwEditApp, RightTab, SelectedEntity};

pub fn show_editor_ui(app: &mut OwEditApp, ui: &mut egui::Ui) {
    // 1. Top toolbar
    egui::Panel::top("owedit_top_toolbar").show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            ui.strong("owedit");
            ui.separator();

            for tool in [
                EditorTool::Select,
                EditorTool::PlaceNavPoint,
                EditorTool::PlaceModel,
                EditorTool::PlaceUnit,
                EditorTool::PlacePickup,
            ] {
                if ui.selectable_label(app.tool == tool, tool.label()).clicked() {
                    app.tool = tool;
                }
            }

            ui.separator();
            if ui.button("Undo").clicked() {
                app.undo();
            }
            if ui.button("Reset View").clicked() {
                app.reset_camera();
            }
            if ui.button("Zoom +").clicked() {
                app.zoom = (app.zoom * 1.25).min(25.0);
            }
            if ui.button("Zoom -").clicked() {
                app.zoom = (app.zoom / 1.25).max(0.15);
            }
            ui.separator();

            if ui.button("Test Play").clicked() {
                let _ = app.trigger_test_play();
            }

            ui.separator();
            let badge = if app.validation.ok {
                RichText::new(format!(
                    "VALID ({} warn)",
                    app.validation.warning_count
                ))
                .color(Color32::from_rgb(90, 235, 130))
            } else {
                RichText::new(format!(
                    "INVALID ({} err)",
                    app.validation.error_count
                ))
                .color(Color32::from_rgb(255, 95, 95))
            };
            if ui.button(badge).clicked() {
                app.active_tab = RightTab::Validation;
            }
        });
    });

    // 2. Bottom status + SHA-256 receipt bar
    egui::Panel::bottom("owedit_status_bar").show(ui, |ui| {
        ui.horizontal_wrapped(|ui| {
            let color = if app.status_is_error {
                Color32::from_rgb(255, 110, 110)
            } else {
                Color32::from_rgb(190, 215, 240)
            };
            ui.label(RichText::new(&app.status_message).color(color));
            ui.separator();
            ui.label(format!(
                "Units: {} | Models: {} | Pickups: {} | Navs: {} | Triggers: {} | Actions: {}",
                app.mission.body.units.len(),
                app.mission.body.objects.len(),
                app.mission.body.pickups.len(),
                app.mission.body.nav_points.len(),
                app.mission.body.triggers.len(),
                app.mission.body.actions.len(),
            ));
            ui.separator();
            let sha_preview = &app.validation.rebuilt_sha256[..12.min(app.validation.rebuilt_sha256.len())];
            ui.label(format!(
                "{} B | sha256:{sha_preview}",
                app.validation.rebuilt_bytes
            ));
        });
    });

    // 3. Left palette & Save As panel
    egui::Panel::left("owedit_left_panel")
        .default_size(230.0)
        .show(ui, |ui| {
            egui::ScrollArea::vertical().show(ui, |ui| {
                ui.heading("Mission File");
                ui.label(format!("Title: {}", app.mission.title));
                ui.label(format!("Env: {}", app.mission.environment_file));

                ui.add_space(6.0);
                ui.label("Save As (new .mis path):");
                ui.text_edit_singleline(&mut app.save_as_path);
                if ui.button("Save As").clicked() {
                    let p = PathBuf::from(app.save_as_path.trim());
                    if !p.as_os_str().is_empty() {
                        let _ = app.save_mission_as(&p);
                    }
                }
                if let Some(ref rec) = app.last_save_receipt {
                    ui.small(format!("Last write: {} ({} B)", rec.path, rec.bytes));
                }

                ui.separator();
                ui.heading("Placement Defaults");
                match app.tool {
                    EditorTool::Select => {
                        ui.label("Click entity to select; drag to move via MissionOp.");
                    }
                    EditorTool::PlaceNavPoint => {
                        ui.label("Nav Point label prefix:");
                        ui.text_edit_singleline(&mut app.nav_draft_label);
                    }
                    EditorTool::PlaceModel => {
                        ui.label("Model label:");
                        ui.text_edit_singleline(&mut app.model_draft.label);
                        ui.label("Model .dpc:");
                        ui.text_edit_singleline(&mut app.model_draft.model);
                        ui.add(
                            egui::DragValue::new(&mut app.model_draft.object_type)
                                .prefix("Type: "),
                        );
                    }
                    EditorTool::PlaceUnit => {
                        ui.label("Unit name prefix:");
                        ui.text_edit_singleline(&mut app.unit_draft.name);
                        ui.label("Unit .dpc:");
                        ui.text_edit_singleline(&mut app.unit_draft.unit_file);
                        ui.add(
                            egui::DragValue::new(&mut app.unit_draft.unit_type).prefix("Type: "),
                        );
                        ui.horizontal(|ui| {
                            ui.selectable_value(&mut app.unit_draft.side, 0, "Friend");
                            ui.selectable_value(&mut app.unit_draft.side, 1, "Enemy");
                            ui.selectable_value(&mut app.unit_draft.side, 2, "Neutral");
                        });
                    }
                    EditorTool::PlacePickup => {
                        ui.label("Pickup item ID:");
                        ui.horizontal_wrapped(|ui| {
                            for (id, name) in [
                                (2600, "Health"),
                                (2610, "Armor"),
                                (2630, "Cloak"),
                                (2500, "Grenade"),
                                (2510, "Mines"),
                                (2520, "Rifle"),
                                (2530, "Missile"),
                            ] {
                                ui.selectable_value(&mut app.pickup_draft_item, id, name);
                            }
                        });
                    }
                }

                ui.separator();
                ui.heading("Engine & Install Dir");
                ui.label("Game Dir (optional):");
                ui.text_edit_singleline(&mut app.game_dir_input);
                if ui.button("Apply Game Dir").clicked() {
                    let trimmed = app.game_dir_input.trim();
                    let dir = if trimmed.is_empty() {
                        None
                    } else {
                        Some(PathBuf::from(trimmed))
                    };
                    app.set_game_dir(dir);
                }
                ui.label("OpenOutwars binary:");
                ui.text_edit_singleline(&mut app.engine_bin_input);
            });
        });

    // 4. Right tabbed inspector
    egui::Panel::right("owedit_right_panel")
        .default_size(360.0)
        .show(ui, |ui| {
            ui.horizontal_wrapped(|ui| {
                for tab in [
                    RightTab::Entities,
                    RightTab::TriggersActions,
                    RightTab::MissionParams,
                    RightTab::FogAtmosphere,
                    RightTab::PatchReview,
                    RightTab::MmlCustom,
                    RightTab::Validation,
                ] {
                    let mut text = tab.label().to_string();
                    if tab == RightTab::PatchReview && app.pending_patch.is_some() {
                        text.push_str(" *");
                    }
                    if ui.selectable_label(app.active_tab == tab, text).clicked() {
                        app.active_tab = tab;
                    }
                }
            });
            ui.separator();

            egui::ScrollArea::vertical().show(ui, |ui| match app.active_tab {
                RightTab::Entities => show_entities_tab(app, ui),
                RightTab::TriggersActions => show_triggers_actions_tab(app, ui),
                RightTab::MissionParams => show_mission_params_tab(app, ui),
                RightTab::FogAtmosphere => show_fog_atmosphere_tab(app, ui),
                RightTab::PatchReview => show_patch_review_tab(app, ui),
                RightTab::MmlCustom => show_mml_custom_tab(app, ui),
                RightTab::Validation => show_validation_tab(app, ui),
            });
        });

    // 5. Central interactive 2D mission map
    egui::CentralPanel::default().show(ui, |ui| {
        show_map_canvas(app, ui);
    });
}

fn show_entities_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading("Units");
    let mut remove_unit: Option<usize> = None;
    for (i, u) in app.mission.body.units.iter().enumerate() {
        ui.horizontal(|ui| {
            let selected = app.selected == Some(SelectedEntity::Unit(i));
            if ui
                .selectable_label(
                    selected,
                    format!("#{i} {} ({}) {:?}", u.name, u.unit_file, u.pos),
                )
                .clicked()
            {
                app.selected = Some(SelectedEntity::Unit(i));
            }
            if ui.small_button("Del").clicked() {
                remove_unit = Some(i);
            }
        });
    }
    if let Some(i) = remove_unit {
        let _ = app.apply_op(MissionOp::RemoveUnit { index: i });
        app.selected = None;
    }

    ui.separator();
    ui.heading("Models");
    let mut remove_model: Option<usize> = None;
    for (i, o) in app.mission.body.objects.iter().enumerate() {
        ui.horizontal(|ui| {
            let selected = app.selected == Some(SelectedEntity::Model(i));
            if ui
                .selectable_label(
                    selected,
                    format!("#{i} {} ({}) {:?}", o.label, o.model, o.pos),
                )
                .clicked()
            {
                app.selected = Some(SelectedEntity::Model(i));
            }
            if ui.small_button("Del").clicked() {
                remove_model = Some(i);
            }
        });
    }
    if let Some(i) = remove_model {
        let _ = app.apply_op(MissionOp::RemoveModel { index: i });
        app.selected = None;
    }

    ui.separator();
    ui.heading("Pickups");
    let mut remove_pickup: Option<usize> = None;
    for (i, pk) in app.mission.body.pickups.iter().enumerate() {
        ui.horizontal(|ui| {
            let selected = app.selected == Some(SelectedEntity::Pickup(i));
            if ui
                .selectable_label(selected, format!("#{i} item {} {:?}", pk.item, pk.pos))
                .clicked()
            {
                app.selected = Some(SelectedEntity::Pickup(i));
            }
            if ui.small_button("Del").clicked() {
                remove_pickup = Some(i);
            }
        });
    }
    if let Some(i) = remove_pickup {
        let _ = app.apply_op(MissionOp::RemovePickup { index: i });
        app.selected = None;
    }

    ui.separator();
    ui.heading("Nav Points");
    let mut remove_nav: Option<usize> = None;
    for (i, n) in app.mission.body.nav_points.iter().enumerate() {
        ui.horizontal(|ui| {
            let selected = app.selected == Some(SelectedEntity::NavPoint(i));
            if ui
                .selectable_label(selected, format!("#{i} {} {:?}", n.label, n.pos))
                .clicked()
            {
                app.selected = Some(SelectedEntity::NavPoint(i));
            }
            if ui.small_button("Del").clicked() {
                remove_nav = Some(i);
            }
        });
    }
    if let Some(i) = remove_nav {
        let _ = app.apply_op(MissionOp::RemoveNavPoint { index: i });
        app.selected = None;
    }
}

fn show_triggers_actions_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading("Readable Script (Triggers & Actions)");
    let mut remove_trigger: Option<usize> = None;
    let mut remove_action: Option<usize> = None;

    for (ti, trig) in app.mission.body.triggers.iter().enumerate() {
        ui.group(|ui| {
            ui.horizontal(|ui| {
                ui.strong(format!("Trigger #{ti} {:?}", trig.label));
                if ui.small_button("Remove Trigger").clicked() {
                    remove_trigger = Some(ti);
                }
            });
            ui.label(describe_trigger(trig));
            for (ai, act) in app.mission.body.actions.iter().enumerate() {
                if act.trigger == ti as i32 {
                    ui.horizontal(|ui| {
                        ui.label(format!("  -> Action #{ai} {:?}: {}", act.label, describe_action(act)));
                        if ui.small_button("X").clicked() {
                            remove_action = Some(ai);
                        }
                    });
                }
            }
        });
    }

    if let Some(ti) = remove_trigger {
        let _ = app.apply_op(MissionOp::RemoveTrigger { index: ti });
    }
    if let Some(ai) = remove_action {
        let _ = app.apply_op(MissionOp::RemoveAction { index: ai });
    }

    ui.separator();
    ui.heading("New Trigger");
    ui.horizontal(|ui| {
        ui.label("Label:");
        ui.text_edit_singleline(&mut app.trigger_draft.label);
    });
    ui.horizontal(|ui| {
        ui.add(egui::DragValue::new(&mut app.trigger_draft.kind).prefix("Kind: "));
        ui.add(egui::DragValue::new(&mut app.trigger_draft.params[0]).prefix("p0: "));
        ui.add(egui::DragValue::new(&mut app.trigger_draft.params[1]).prefix("p1: "));
    });
    if ui.button("Add Trigger").clicked() {
        let op = MissionOp::AddTrigger {
            label: app.trigger_draft.label.clone(),
            kind: app.trigger_draft.kind,
            params: app.trigger_draft.params,
        };
        let _ = app.apply_op(op);
    }

    ui.separator();
    ui.heading("New Action");
    ui.horizontal(|ui| {
        ui.label("Label:");
        ui.text_edit_singleline(&mut app.action_draft.label);
    });
    ui.horizontal(|ui| {
        ui.add(egui::DragValue::new(&mut app.action_draft.trigger).prefix("Trigger: "));
        ui.add(egui::DragValue::new(&mut app.action_draft.kind).prefix("Kind: "));
        ui.add(egui::DragValue::new(&mut app.action_draft.params[0]).prefix("p0: "));
    });
    if ui.button("Add Action").clicked() {
        let op = MissionOp::AddAction {
            label: app.action_draft.label.clone(),
            trigger: app.action_draft.trigger,
            kind: app.action_draft.kind,
            params: app.action_draft.params,
        };
        let _ = app.apply_op(op);
    }
}

fn show_mission_params_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading("Mission Parameters");
    let mut title = app.mission.title.clone();
    let mut env_file = app.mission.environment_file.clone();
    let mut codename = app.mission.default_codename.clone();
    let mut multiplayer = app.mission.multiplayer != 0;
    let mut max_players = app.mission.max_players;
    let mut tech_level = app.mission.tech_level;
    let mut time_limit = app.mission.time_limit;

    let mut changed = false;
    ui.horizontal(|ui| {
        ui.label("Title:");
        if ui.text_edit_singleline(&mut title).changed() {
            changed = true;
        }
    });
    ui.horizontal(|ui| {
        ui.label("Environment .dpc:");
        if ui.text_edit_singleline(&mut env_file).changed() {
            changed = true;
        }
    });
    ui.horizontal(|ui| {
        ui.label("Default Codename:");
        if ui.text_edit_singleline(&mut codename).changed() {
            changed = true;
        }
    });
    if ui.checkbox(&mut multiplayer, "Multiplayer Mission").changed() {
        changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut max_players).range(1..=16).prefix("Max Players: "))
        .changed()
    {
        changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut tech_level).range(0..=10).prefix("Tech Level: "))
        .changed()
    {
        changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut time_limit).range(0..=36000).prefix("Time Limit: "))
        .changed()
    {
        changed = true;
    }

    if changed {
        let _ = app.apply_op(MissionOp::SetMissionParams {
            title: Some(title),
            multiplayer: Some(if multiplayer { 1 } else { 0 }),
            default_codename: Some(codename),
            max_players: Some(max_players),
            game_type: None,
            game_options: None,
            tech_level: Some(tech_level),
            squadmates: None,
            suit: None,
            weapons: None,
            environment_file: Some(env_file),
            environment_id: None,
            climate: None,
            time_limit: Some(time_limit),
            mission_start: None,
            map_size: None,
            panorama_file: None,
            text_lines: None,
        });
    }
}

fn show_fog_atmosphere_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    let atm = &app.mission.environment.atmosphere;
    ui.heading("Fog Settings");
    let mut fog_on = atm.fog_on != 0;
    let mut fog_range = atm.fog_range;
    let mut fog_rgb = atm.fog_rgb;

    let mut fog_changed = false;
    if ui.checkbox(&mut fog_on, "Enable Fog").changed() {
        fog_changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut fog_range).prefix("Fog Range: "))
        .changed()
    {
        fog_changed = true;
    }
    ui.horizontal(|ui| {
        ui.label("Fog RGB:");
        for ch in &mut fog_rgb {
            if ui.add(egui::DragValue::new(ch)).changed() {
                fog_changed = true;
            }
        }
    });
    if fog_changed {
        let _ = app.apply_op(MissionOp::SetFog {
            fog_on: Some(fog_on),
            fog_range: Some(fog_range),
            fog_rgb: Some(fog_rgb),
            fog_power: None,
        });
    }

    ui.separator();
    ui.heading("Atmosphere & Lighting");
    let atm = &app.mission.environment.atmosphere;
    let mut bg_rgb = atm.background_rgb;
    let mut clip_range = atm.clip_range;
    let mut cd_track = atm.cd_track;
    let mut lantern_range = atm.lantern_range;

    let mut atm_changed = false;
    ui.horizontal(|ui| {
        ui.label("Background RGB:");
        for ch in &mut bg_rgb {
            if ui.add(egui::DragValue::new(ch)).changed() {
                atm_changed = true;
            }
        }
    });
    if ui
        .add(egui::DragValue::new(&mut clip_range).prefix("Clip Range: "))
        .changed()
    {
        atm_changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut lantern_range).prefix("Lantern Range: "))
        .changed()
    {
        atm_changed = true;
    }
    if ui
        .add(egui::DragValue::new(&mut cd_track).range(0..=127).prefix("CD Track: "))
        .changed()
    {
        atm_changed = true;
    }
    if atm_changed {
        let _ = app.apply_op(MissionOp::SetAtmosphere {
            background_rgb: Some(bg_rgb),
            clip_range: Some(clip_range),
            sensor_degradation: None,
            lantern_range: Some(lantern_range),
            lantern_intensity: None,
            sound_use_special_id: None,
            cd_track: Some(cd_track),
        });
    }
}

fn show_patch_review_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading("Agent Patch Review Overlay");
    ui.label("Paste an owedit-core MissionPatch JSON to preview before-and-after changes on the 2D map and lists:");
    if ui.button("Preview Patch JSON").clicked() {
        let text = app.patch_json_input.clone();
        if let Err(e) = app.propose_patch_json(&text) {
            app.set_status(e, true);
        }
    }
    egui::ScrollArea::vertical()
        .id_salt("patch_json_editor_scroll")
        .max_height(120.0)
        .show(ui, |ui| {
            ui.add(
                egui::TextEdit::multiline(&mut app.patch_json_input)
                    .desired_rows(5)
                    .desired_width(f32::INFINITY)
                    .code_editor(),
            );
        });

    ui.separator();
    let mut action: Option<bool> = None;
    if let Some(ref pending) = app.pending_patch {
        let rep = &pending.report;
        ui.strong(format!(
            "Proposed Patch: {} ops, {} total changes, can_apply={}",
            rep.ops_applied, rep.diff.total_changes, rep.can_apply
        ));
        if let Some(ref desc) = rep.description {
            ui.label(format!("Description: {desc}"));
        }
        ui.label(format!(
            "Preview output: {} B (sha256: {}...)",
            rep.preview_output_bytes,
            &rep.preview_output_sha256[..12.min(rep.preview_output_sha256.len())]
        ));

        ui.horizontal(|ui| {
            if ui
                .add_enabled(rep.can_apply, egui::Button::new("Accept Patch"))
                .clicked()
            {
                action = Some(true);
            }
            if ui.button("Reject Patch").clicked() {
                action = Some(false);
            }
        });

        ui.separator();
        ui.strong("Before -> After Counts");
        let b = &rep.diff.counts_before;
        let a = &rep.diff.counts_after;
        ui.label(format!(
            "Units: {} -> {} | Models: {} -> {} | Pickups: {} -> {} | Navs: {} -> {}",
            b.units, a.units, b.objects, a.objects, b.pickups, a.pickups, b.nav_points, a.nav_points
        ));
        ui.label(format!(
            "Triggers: {} -> {} | Actions: {} -> {}",
            b.triggers, a.triggers, b.actions, a.actions
        ));

        if !rep.diff.spatial_changes.is_empty() {
            ui.strong("Spatial Changes");
            for sc in &rep.diff.spatial_changes {
                ui.label(format!(
                    "[{:?}] {} #{} {}: {:?} -> {:?}",
                    sc.change, sc.entity_kind, sc.index, sc.label, sc.before_pos, sc.after_pos
                ));
            }
        }
        if !rep.diff.logic_changes.is_empty() {
            ui.strong("Logic Changes");
            for lc in &rep.diff.logic_changes {
                ui.label(format!(
                    "[{:?}] {} #{}: {:?} -> {:?}",
                    lc.change, lc.entity_kind, lc.index, lc.before, lc.after
                ));
            }
        }
        if !rep.diff.field_changes.is_empty() {
            ui.strong("Field Changes");
            for fc in &rep.diff.field_changes {
                ui.label(format!("{}: {} -> {}", fc.field, fc.before, fc.after));
            }
        }
    } else {
        ui.label("No active patch review. Load or paste a MissionPatch JSON to inspect before-and-after changes.");
    }

    match action {
        Some(true) => {
            let _ = app.accept_pending_patch();
        }
        Some(false) => app.reject_pending_patch(),
        None => {}
    }
}

fn show_mml_custom_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading(".MML Multiplayer Mission List");
    ui.horizontal(|ui| {
        ui.label("MML Path:");
        ui.text_edit_singleline(&mut app.mml_path_input);
    });
    ui.horizontal(|ui| {
        if ui.button("Load MML").clicked() {
            let p = PathBuf::from(app.mml_path_input.trim());
            if let Err(e) = app.load_mml_file(&p) {
                app.set_status(e, true);
            }
        }
        if ui.button("Save MML").clicked() {
            let p = PathBuf::from(app.mml_path_input.trim());
            if let Err(e) = app.save_mml_file(&p) {
                app.set_status(e, true);
            }
        }
    });

    let mut remove_idx: Option<usize> = None;
    for (i, entry) in app.mml.entries.iter().enumerate() {
        ui.horizontal(|ui| {
            ui.label(format!("{i}: {}", entry.name));
            if ui.small_button("Remove").clicked() {
                remove_idx = Some(i);
            }
        });
    }
    if let Some(i) = remove_idx {
        app.mml.entries.remove(i);
    }

    ui.horizontal(|ui| {
        ui.text_edit_singleline(&mut app.mml_new_entry);
        if ui.button("Add MML Entry").clicked() {
            let trimmed = app.mml_new_entry.trim();
            if !trimmed.is_empty() {
                app.mml.entries.push(MmlEntry {
                    name: trimmed.to_string(),
                    raw_record: None,
                });
                app.mml_new_entry.clear();
            }
        }
    });

    ui.separator();
    ui.heading("Custom Missions Browser");
    ui.horizontal(|ui| {
        ui.label("Dir:");
        ui.text_edit_singleline(&mut app.custom_missions_dir_input);
        if ui.button("Scan Dir").clicked() {
            app.refresh_custom_missions();
        }
    });
    let mut to_open: Option<PathBuf> = None;
    for path in &app.custom_mission_files {
        let name = path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("mission.mis");
        if ui.button(format!("Open {name}")).clicked() {
            to_open = Some(path.clone());
        }
    }
    if let Some(p) = to_open
        && let Err(e) = app.load_mission_file(&p)
    {
        app.set_status(e, true);
    }
}

fn show_validation_tab(app: &mut OwEditApp, ui: &mut egui::Ui) {
    ui.heading("Live Mission Validation");
    ui.label(format!(
        "Status: {} | Roundtrip Verified: {}",
        if app.validation.ok { "OK" } else { "FAILED" },
        app.validation.roundtrip_verified
    ));
    ui.label(format!(
        "Errors: {} | Warnings: {} | Rebuilt: {} bytes",
        app.validation.error_count, app.validation.warning_count, app.validation.rebuilt_bytes
    ));
    ui.small(format!("SHA-256: {}", app.validation.rebuilt_sha256));
    if ui.button("Re-Validate").clicked() {
        app.revalidate();
    }
    ui.separator();
    if app.validation.issues.is_empty() {
        ui.label("No validation issues found.");
    } else {
        for issue in &app.validation.issues {
            let color = match issue.severity {
                Severity::Error => Color32::from_rgb(255, 95, 95),
                Severity::Warning => Color32::from_rgb(245, 200, 75),
            };
            ui.label(
                RichText::new(format!(
                    "[{:?}] {} ({}): {}",
                    issue.severity, issue.code, issue.path, issue.message
                ))
                .color(color),
            );
        }
    }
}
