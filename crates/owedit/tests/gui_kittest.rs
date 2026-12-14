use std::collections::HashSet;

use egui::{Pos2, Vec2};
use egui_kittest::Harness;
use egui_kittest::kittest::Queryable;
use owedit::{EditorTool, OwEditApp, RightTab};
use owedit_core::{MissionOp, MissionPatch};
use owformats::{Mission, MmlFile, encode_rgba_png, sha256_hex};
use tempfile::tempdir;

fn make_harness(app: OwEditApp) -> Harness<'static, OwEditApp> {
    Harness::builder()
        .with_size(Vec2::new(1280.0, 800.0))
        .build_ui_state(|ui, state| state.show_ui(ui), app)
}

fn click_at(harness: &mut Harness<'static, OwEditApp>, pos: Pos2) {
    harness.hover_at(pos);
    harness.step();
    harness.drag_at(pos);
    harness.step();
    harness.drop_at(pos);
    harness.run();
}

#[test]
fn placement_tools_drive_mission_ops_and_undo() {
    let mut harness = make_harness(OwEditApp::default());
    harness.run();

    let map_rect = harness
        .state()
        .last_map_rect
        .expect("map canvas rect recorded");
    let c = map_rect.center();

    // 1. Place Nav Point via toolbar + map click
    harness.get_by_label("Place Nav Point").click();
    harness.run();
    assert_eq!(harness.state().tool, EditorTool::PlaceNavPoint);
    click_at(&mut harness, c + Vec2::new(-80.0, -40.0));
    assert_eq!(harness.state().mission.body.nav_points.len(), 1);
    assert!(harness.state().validation.ok);

    // 2. Place Model (verifies default CTF blue flag object_type 0x0AFA)
    assert_eq!(harness.state().model_draft.object_type, 0x0AFA);
    harness.get_by_label("Place Model").click();
    harness.run();
    assert_eq!(harness.state().tool, EditorTool::PlaceModel);
    click_at(&mut harness, c + Vec2::new(60.0, -40.0));
    assert_eq!(harness.state().mission.body.objects.len(), 1);
    assert_eq!(harness.state().mission.body.objects[0].object_type, 0x0AFA);
    assert_eq!(harness.state().mission.model_files.len(), 1);
    assert!(harness.state().validation.ok);

    // 3. Place Unit
    harness.get_by_label("Place Unit").click();
    harness.run();
    assert_eq!(harness.state().tool, EditorTool::PlaceUnit);
    click_at(&mut harness, c + Vec2::new(-60.0, 50.0));
    assert_eq!(harness.state().mission.body.units.len(), 1);
    assert_eq!(harness.state().mission.unit_files.len(), 1);
    assert!(harness.state().validation.ok);

    // 4. Place Pickup
    harness.get_by_label("Place Pickup").click();
    harness.run();
    assert_eq!(harness.state().tool, EditorTool::PlacePickup);
    click_at(&mut harness, c + Vec2::new(70.0, 60.0));
    assert_eq!(harness.state().mission.body.pickups.len(), 1);
    assert!(harness.state().validation.ok);

    // 5. Undo removes last pickup cleanly
    harness.get_by_label("Undo").click();
    harness.run();
    assert_eq!(harness.state().mission.body.pickups.len(), 0);
    assert_eq!(harness.state().mission.body.units.len(), 1);
    assert!(harness.state().validation.ok);
}

#[test]
fn triggers_actions_params_fog_and_validation_tabs() {
    let mut harness = make_harness(OwEditApp::default());
    harness.run();

    // Switch to Triggers & Actions tab and add trigger + action
    harness.get_by_label("Triggers & Actions").click();
    harness.run();
    assert_eq!(harness.state().active_tab, RightTab::TriggersActions);

    harness.get_by_label("Add Trigger").click();
    harness.run();
    assert_eq!(harness.state().mission.body.triggers.len(), 1);

    harness.get_by_label("Add Action").click();
    harness.run();
    assert_eq!(harness.state().mission.body.actions.len(), 1);
    assert!(harness.state().validation.ok);

    // Readable English trigger & action sentences are rendered in the accessibility tree
    assert!(harness.query_by_label_contains("mission time 0:10").is_some());
    assert!(
        harness
            .query_by_label_contains("-> Action #0 \"act_new\": mission completed")
            .is_some()
    );

    // Mission Params tab: toggle Multiplayer Mission via MissionOp::SetMissionParams
    harness.get_by_label("Mission Params").click();
    harness.run();
    assert_eq!(harness.state().active_tab, RightTab::MissionParams);
    harness.get_by_label("Multiplayer Mission").click();
    harness.run();
    assert_eq!(harness.state().mission.multiplayer, 1);

    // Fog & Atmosphere tab: toggle Enable Fog via MissionOp::SetFog
    harness.get_by_label("Fog & Atmosphere").click();
    harness.run();
    assert_eq!(harness.state().active_tab, RightTab::FogAtmosphere);
    harness.get_by_label("Enable Fog").click();
    harness.run();
    assert_eq!(harness.state().mission.environment.atmosphere.fog_on, 1);

    // Validation tab shows OK + roundtrip verified
    harness.get_by_label("Validation").click();
    harness.run();
    assert_eq!(harness.state().active_tab, RightTab::Validation);
    assert!(harness.query_by_label_contains("Status: OK | Roundtrip Verified: true").is_some());
}

#[test]
fn agent_patch_review_overlay_reject_accept_and_offscreen_wgpu_render() {
    let mut app = OwEditApp::default();
    app.apply_op(MissionOp::PlaceUnit {
        name: "VesperaLead".into(),
        size: 1,
        formation: 5,
        unit_file: "Laborer.dpc".into(),
        unit_type: 1020,
        side: 0,
        pos: [0, 0, 0],
        angles: [0, 0, 0],
        ammunition_type: 0,
        flags: 0x21,
        orders: vec![],
        auto_include: true,
    })
    .unwrap();

    let mut harness = Harness::builder()
        .with_size(Vec2::new(1280.0, 800.0))
        .wgpu()
        .build_ui_state(|ui, state| state.show_ui(ui), app);
    harness.run();

    // Offscreen wgpu render of the base editor state (zero display required via software Vulkan)
    let base_img = harness
        .render()
        .expect("offscreen wgpu base render should succeed");
    assert_eq!(base_img.dimensions(), (1280, 800));
    let unique_base_colors: HashSet<[u8; 4]> = base_img.pixels().map(|p| p.0).collect();
    assert!(
        unique_base_colors.len() > 20,
        "rendered UI should contain rich non-blank visuals, got {} colors",
        unique_base_colors.len()
    );
    let base_png = encode_rgba_png(base_img.width(), base_img.height(), base_img.as_raw()).unwrap();
    assert!(base_png.starts_with(b"\x89PNG\r\n\x1a\n"));

    // Propose an agent patch moving the unit, adding a pickup & nav point, and enabling fog
    let patch = MissionPatch {
        description: Some("Agent reposition + supply drop".into()),
        ops: vec![
            MissionOp::MoveUnit {
                index: 0,
                pos: [220, 140, 0],
                angles: Some([90, 0, 0]),
            },
            MissionOp::PlacePickup {
                item: 2600,
                visible_range: 1200,
                collision_range: 25,
                pos: [-160, 120, 0],
            },
            MissionOp::PlaceNavPoint {
                label: "LZ_East".into(),
                pos: [260, -120, 0],
                acceptance_radius: 20,
                deviation_radius: 40,
                flags: 0,
            },
            MissionOp::SetFog {
                fog_on: Some(true),
                fog_range: Some(1600),
                fog_rgb: Some([30, 40, 60]),
                fog_power: None,
            },
        ],
    };

    harness.state_mut().propose_patch(patch.clone()).unwrap();
    harness.run();

    // Verify overlay is active and base mission is NOT yet modified
    assert!(harness.state().pending_patch.is_some());
    assert_eq!(harness.state().mission.body.units[0].pos, [0, 0, 0]);
    assert_eq!(harness.state().mission.body.pickups.len(), 0);
    assert!(harness.query_by_label("Accept Patch").is_some());
    assert!(harness.query_by_label("Reject Patch").is_some());

    // Offscreen render with before-and-after patch review overlay active must visually differ
    let overlay_img = harness
        .render()
        .expect("offscreen wgpu patch review overlay render should succeed");
    assert_eq!(overlay_img.dimensions(), (1280, 800));
    assert_ne!(
        base_img.as_raw(),
        overlay_img.as_raw(),
        "before-and-after patch review overlay must visibly alter rendered framebuffer"
    );

    // Reject Patch leaves mission untouched
    harness.get_by_label("Reject Patch").click();
    harness.run();
    assert!(harness.state().pending_patch.is_none());
    assert_eq!(harness.state().mission.body.units[0].pos, [0, 0, 0]);
    assert_eq!(harness.state().mission.body.pickups.len(), 0);

    // Re-propose via JSON text box and click Accept Patch
    harness.state_mut().patch_json_input = serde_json::to_string_pretty(&patch).unwrap();
    harness.run();
    harness.get_by_label("Preview Patch JSON").click();
    harness.run();
    assert!(harness.state().pending_patch.is_some());

    harness.get_by_label("Accept Patch").click();
    harness.run();
    assert!(harness.state().pending_patch.is_none());
    assert_eq!(harness.state().mission.body.units[0].pos, [220, 140, 0]);
    assert_eq!(harness.state().mission.body.pickups.len(), 1);
    assert_eq!(harness.state().mission.body.nav_points.len(), 1);
    assert_eq!(harness.state().mission.environment.atmosphere.fog_on, 1);
    assert!(harness.state().validation.ok);
}

#[test]
fn mml_custom_missions_save_as_and_test_play() {
    let dir = tempdir().unwrap();
    let custom_mis = dir.path().join("arena01.mis");
    let saved_mis = dir.path().join("arena01_edited.mis");
    let mml_path = dir.path().join("outwars.mml");

    let mut m = Mission::empty_v19("Arena 01", "mik01.dpc");
    m.multiplayer = 1;
    let orig_bytes = m.to_bytes().unwrap();
    let orig_sha = sha256_hex(&orig_bytes);
    std::fs::write(&custom_mis, &orig_bytes).unwrap();

    let mml = MmlFile::from_names(["arena01.mis"]);
    std::fs::write(&mml_path, mml.to_bytes().unwrap()).unwrap();

    let mut app = OwEditApp::default();
    app.dry_run_test_play = true;
    app.mml_path_input = mml_path.display().to_string();
    app.custom_missions_dir_input = dir.path().display().to_string();

    let mut harness = make_harness(app);
    harness.run();

    // Switch to MML & Custom tab
    harness.get_by_label("MML & Custom").click();
    harness.run();
    assert_eq!(harness.state().active_tab, RightTab::MmlCustom);

    // Load MML, add entry, save MML
    harness.get_by_label("Load MML").click();
    harness.run();
    assert_eq!(harness.state().mml.entries.len(), 1);
    assert_eq!(harness.state().mml.entries[0].name, "arena01.mis");

    harness.state_mut().mml_new_entry = "arena02.mis".into();
    harness.run();
    harness.get_by_label("Add MML Entry").click();
    harness.run();
    assert_eq!(harness.state().mml.entries.len(), 2);

    harness.get_by_label("Save MML").click();
    harness.run();
    let reparsed_mml = MmlFile::from_bytes(&std::fs::read(&mml_path).unwrap()).unwrap();
    assert_eq!(reparsed_mml.entries.len(), 2);
    assert_eq!(reparsed_mml.entries[1].name, "arena02.mis");

    // Scan custom missions dir and open arena01.mis
    harness.get_by_label("Scan Dir").click();
    harness.run();
    harness.get_by_label("Open arena01.mis").click();
    harness.run();
    assert_eq!(harness.state().mission.title, "Arena 01");

    // Refuses to overwrite original source path
    assert!(harness.state_mut().save_mission_as(&custom_mis).is_err());
    assert_eq!(sha256_hex(&std::fs::read(&custom_mis).unwrap()), orig_sha);

    // Save As to new path succeeds with matching SHA-256 receipt
    harness.state_mut().save_as_path = saved_mis.display().to_string();
    harness.run();
    harness.get_by_label("Save As").click();
    harness.run();
    let save_rec = harness
        .state()
        .last_save_receipt
        .clone()
        .expect("save receipt recorded");
    assert_eq!(
        save_rec.sha256,
        sha256_hex(&std::fs::read(&saved_mis).unwrap())
    );

    // Test Play button stages a validated temporary .mis without touching the original
    harness.get_by_label("Test Play").click();
    harness.run();
    let play = harness
        .state()
        .last_test_play
        .clone()
        .expect("test play record");
    assert!(play.staged_mission_path.is_file());
    assert_eq!(
        play.staged_sha256,
        sha256_hex(&std::fs::read(&play.staged_mission_path).unwrap())
    );
    let _ = std::fs::remove_file(&play.staged_mission_path);
}
