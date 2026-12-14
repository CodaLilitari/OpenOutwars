use std::path::PathBuf;

use owedit_core::{
    ALL_OP_NAMES, EditError, MissionOp, MissionPatch, apply_mission_patch_file, diff_missions,
    export_schemas, inspect_mission_file, plan_mission_patch, render_mission_map_png,
    validate_mission,
};
use owformats::Mission;
use tempfile::tempdir;

#[test]
fn schemas_are_draft_2020_12_and_cover_all_21_ops() {
    let schemas = export_schemas();
    let op_schema = schemas.get("MissionOp").expect("MissionOp schema");
    assert_eq!(
        op_schema.get("$schema").and_then(|v| v.as_str()),
        Some("https://json-schema.org/draft/2020-12/schema")
    );
    let schema_text = serde_json::to_string(op_schema).unwrap();
    for name in ALL_OP_NAMES {
        assert!(
            schema_text.contains(name),
            "MissionOp JSON Schema missing operation variant {name}"
        );
    }
    assert_eq!(ALL_OP_NAMES.len(), 21);
}

#[test]
fn all_21_ops_plan_apply_diff_render_and_receipts() {
    let dir = tempdir().unwrap();
    let in_path = dir.path().join("orig.mis");
    let out_path = dir.path().join("patched.mis");

    let base = Mission::empty_v19("Base Mission", "rag01.dpc");
    std::fs::write(&in_path, base.to_bytes().unwrap()).unwrap();

    // Refuse overwriting the original path
    let trivial_patch = MissionPatch {
        description: Some("trivial".into()),
        ops: vec![MissionOp::SetFog {
            fog_on: Some(true),
            fog_range: Some(1500),
            fog_rgb: Some([64, 96, 128]),
            fog_power: Some([0.5, 0.5, 0.5]),
        }],
    };
    let err = apply_mission_patch_file(&in_path, &in_path, &trivial_patch, None).unwrap_err();
    assert!(matches!(err, EditError::OverwriteRefused(_)));

    // Exercise all 21 variants in one atomic patch (leaving clean valid references at the end)
    let patch = MissionPatch {
        description: Some("exercise all 21 MissionOp variants".into()),
        ops: vec![
            MissionOp::PlaceUnit {
                name: "Scout1".into(),
                size: 1,
                formation: 5,
                unit_file: "Laborer.dpc".into(),
                unit_type: 1020,
                side: 0,
                pos: [10, 20, 0],
                angles: [45, 0, 0],
                ammunition_type: 0,
                flags: 0x21,
                orders: vec![],
                auto_include: true,
            },
            MissionOp::PlaceUnit {
                name: "TempUnit".into(),
                size: 1,
                formation: 5,
                unit_file: "Laborer.dpc".into(),
                unit_type: 1020,
                side: 1,
                pos: [50, 50, 0],
                angles: [0, 0, 0],
                ammunition_type: 0,
                flags: 0x01,
                orders: vec![],
                auto_include: true,
            },
            MissionOp::MoveUnit {
                index: 0,
                pos: [100, 200, 10],
                angles: Some([90, 0, 0]),
            },
            MissionOp::RemoveUnit { index: 1 },
            MissionOp::PlaceModel {
                label: "BlueFlag".into(),
                model: "flag_blu.dpc".into(),
                object_type: 2810,
                pos: [0, 0, 0],
                angles: [0, 0, 0],
                auto_include: true,
            },
            MissionOp::PlaceModel {
                label: "TempModel".into(),
                model: "flag_blu.dpc".into(),
                object_type: 2810,
                pos: [10, 10, 0],
                angles: [0, 0, 0],
                auto_include: true,
            },
            MissionOp::MoveModel {
                index: 0,
                pos: [250, -100, 0],
                angles: Some([180, 0, 0]),
            },
            MissionOp::RemoveModel { index: 1 },
            MissionOp::PlacePickup {
                item: 2600,
                visible_range: 800,
                collision_range: 20,
                pos: [30, 40, 0],
            },
            MissionOp::PlacePickup {
                item: 2610,
                visible_range: 800,
                collision_range: 20,
                pos: [60, 70, 0],
            },
            MissionOp::MovePickup {
                index: 0,
                pos: [120, 140, 0],
                visible_range: Some(900),
                collision_range: Some(25),
            },
            MissionOp::RemovePickup { index: 1 },
            MissionOp::PlaceNavPoint {
                label: "LZ".into(),
                pos: [10, 10, 0],
                acceptance_radius: 10,
                deviation_radius: 20,
                flags: 0,
            },
            MissionOp::PlaceNavPoint {
                label: "TempNav".into(),
                pos: [99, 99, 0],
                acceptance_radius: 10,
                deviation_radius: 20,
                flags: 0,
            },
            MissionOp::MoveNavPoint {
                index: 0,
                pos: [300, 300, 0],
                acceptance_radius: Some(15),
                deviation_radius: Some(25),
                flags: Some(1),
            },
            MissionOp::RemoveNavPoint { index: 1 },
            MissionOp::AddTrigger {
                label: "Start".into(),
                kind: 5,
                params: [0, 10, 0, 0],
            },
            MissionOp::AddTrigger {
                label: "TempTrig".into(),
                kind: 5,
                params: [1, 0, 0, 0],
            },
            MissionOp::UpdateTrigger {
                index: 0,
                label: Some("StartUpdated".into()),
                kind: None,
                params: Some([0, 5, 0, 0]),
            },
            MissionOp::RemoveTrigger { index: 1 },
            MissionOp::AddAction {
                label: "Win".into(),
                trigger: 0,
                kind: 6,
                params: [0, 0, 0, 0],
            },
            MissionOp::AddAction {
                label: "TempAct".into(),
                trigger: 0,
                kind: 6,
                params: [1, 0, 0, 0],
            },
            MissionOp::UpdateAction {
                index: 0,
                label: Some("WinUpdated".into()),
                trigger: None,
                kind: None,
                params: Some([0, 0, 0, 0]),
            },
            MissionOp::RemoveAction { index: 1 },
            MissionOp::SetMissionParams {
                title: Some("Patched Mission".into()),
                multiplayer: None,
                default_codename: None,
                max_players: None,
                game_type: None,
                game_options: None,
                tech_level: Some(3),
                squadmates: None,
                suit: Some(2),
                weapons: None,
                environment_file: None,
                environment_id: None,
                climate: Some(1),
                time_limit: Some(120),
                mission_start: Some(1),
                map_size: None,
                panorama_file: None,
                text_lines: None,
            },
            MissionOp::SetFog {
                fog_on: Some(true),
                fog_range: Some(1400),
                fog_rgb: Some([40, 50, 60]),
                fog_power: Some([0.4, 0.5, 0.6]),
            },
            MissionOp::SetAtmosphere {
                background_rgb: Some([10, 20, 30]),
                clip_range: Some(1800),
                sensor_degradation: Some(100),
                lantern_range: Some(250),
                lantern_intensity: Some(80),
                sound_use_special_id: Some(1),
                cd_track: Some(7),
            },
        ],
    };

    let receipt = apply_mission_patch_file(&in_path, &out_path, &patch, None).unwrap();
    assert_eq!(receipt.ops_applied, patch.ops.len());
    assert!(receipt.validation.ok);
    assert!(receipt.validation.roundtrip_verified);
    assert_ne!(receipt.input.sha256, receipt.output.sha256);

    let inspect = inspect_mission_file(&out_path, None).unwrap();
    assert_eq!(inspect.title, "Patched Mission");
    assert_eq!(inspect.counts.units, 1);
    assert_eq!(inspect.counts.objects, 1);
    assert_eq!(inspect.counts.pickups, 1);
    assert_eq!(inspect.counts.nav_points, 1);
    assert_eq!(inspect.counts.triggers, 1);
    assert_eq!(inspect.counts.actions, 1);

    // Map render with diff overlay
    let after = Mission::from_bytes(&std::fs::read(&out_path).unwrap()).unwrap();
    let diff = diff_missions(&base, &after);
    assert!(diff.total_changes > 5);
    let png = render_mission_map_png(&after, Some(&diff), 320, 240).unwrap();
    assert_eq!(&png[0..8], b"\x89PNG\r\n\x1a\n");
}

#[test]
fn rejects_empty_oversized_and_invalid_reference_patches() {
    let base = Mission::empty_v19("Limits", "rag01.dpc");

    // 0 ops rejected
    let empty = MissionPatch {
        description: None,
        ops: vec![],
    };
    assert!(matches!(
        plan_mission_patch(&base, &empty, None),
        Err(EditError::InvalidPatch(_))
    ));

    // 1001 ops rejected
    let too_many = MissionPatch {
        description: None,
        ops: vec![
            MissionOp::SetFog {
                fog_on: Some(false),
                fog_range: None,
                fog_rgb: None,
                fog_power: None,
            };
            1001
        ],
    };
    assert!(matches!(
        plan_mission_patch(&base, &too_many, None),
        Err(EditError::InvalidPatch(_))
    ));

    // Action pointing to nonexistent trigger fails validation and refuses write
    let dir = tempdir().unwrap();
    let in_path = dir.path().join("in.mis");
    let out_path = dir.path().join("out.mis");
    std::fs::write(&in_path, base.to_bytes().unwrap()).unwrap();

    let bad_ref = MissionPatch {
        description: Some("broken action".into()),
        ops: vec![MissionOp::AddAction {
            label: "Dangling".into(),
            trigger: 9,
            kind: 6,
            params: [0, 0, 0, 0],
        }],
    };
    let (_, plan) = plan_mission_patch(&base, &bad_ref, None).unwrap();
    assert!(!plan.can_apply);
    assert!(plan
        .validation
        .issues
        .iter()
        .any(|i| i.code == "action_bad_trigger"));
    assert!(matches!(
        apply_mission_patch_file(&in_path, &out_path, &bad_ref, None),
        Err(EditError::ValidationFailed { .. })
    ));
    assert!(!out_path.exists());
}

#[test]
fn validates_all_real_gog_missions_when_game_dir_set() {
    let Ok(game_dir_str) = std::env::var("OW_TEST_GAME_DIR") else {
        let base = Mission::empty_v19("Synthetic", "mik01.dpc");
        assert!(validate_mission(&base, None).ok);
        return;
    };
    let game_dir = PathBuf::from(game_dir_str);
    let mut count = 0usize;
    for sub in ["misn", "netmisn"] {
        for entry in std::fs::read_dir(game_dir.join(sub)).unwrap().flatten() {
            let p = entry.path();
            if p.extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("mis"))
            {
                let rep = inspect_mission_file(&p, Some(&game_dir)).unwrap();
                assert!(
                    rep.validation.ok,
                    "{} failed validation: {:?}",
                    p.display(),
                    rep.validation.issues
                );
                count += 1;
            }
        }
    }
    assert_eq!(count, 38);

    // Apply a real patch on Rag01.MIS into a temp output file
    let dir = tempdir().unwrap();
    let out = dir.path().join("rag01_mod.mis");
    let patch = MissionPatch {
        description: Some("Add extra health pickup and nav point".into()),
        ops: vec![
            MissionOp::PlaceNavPoint {
                label: "ModLZ".into(),
                pos: [120, -240, 0],
                acceptance_radius: 12,
                deviation_radius: 24,
                flags: 0,
            },
            MissionOp::PlacePickup {
                item: 2600,
                visible_range: 1000,
                collision_range: 25,
                pos: [120, -240, 0],
            },
        ],
    };
    let receipt = apply_mission_patch_file(
        &game_dir.join("misn").join("Rag01.MIS"),
        &out,
        &patch,
        Some(&game_dir),
    )
    .unwrap();
    assert!(receipt.validation.ok);
    assert_eq!(receipt.ops_applied, 2);
}

#[test]
fn regression_overwrite_refusal_nonexistent_parent_and_hardlink() {
    let dir = tempdir().unwrap();
    let src = dir.path().join("src.mis");
    let base = Mission::empty_v19("Guard Test", "mik01.dpc");
    let orig_bytes = base.to_bytes().unwrap();
    std::fs::write(&src, &orig_bytes).unwrap();

    let patch = MissionPatch {
        description: Some("trivial".into()),
        ops: vec![MissionOp::SetFog {
            fog_on: Some(true),
            fog_range: Some(1200),
            fog_rgb: None,
            fog_power: None,
        }],
    };

    // 1. Non-existent intermediate directory + ".." traversal back to src.mis
    let sneaky = dir.path().join("nonexistent_dir").join("..").join("src.mis");
    let err = apply_mission_patch_file(&src, &sneaky, &patch, None).unwrap_err();
    assert!(matches!(err, EditError::OverwriteRefused(_)));
    assert_eq!(std::fs::read(&src).unwrap(), orig_bytes);
    assert!(!dir.path().join("nonexistent_dir").exists());

    // 2. Unix hardlink pointing to same inode
    #[cfg(unix)]
    {
        let hard = dir.path().join("hardlink_alias.mis");
        std::fs::hard_link(&src, &hard).unwrap();
        let err = apply_mission_patch_file(&src, &hard, &patch, None).unwrap_err();
        assert!(matches!(err, EditError::OverwriteRefused(_)));
        assert_eq!(std::fs::read(&src).unwrap(), orig_bytes);
    }
}

#[test]
fn regression_remove_ops_refuse_referenced_and_reindex_higher_refs() {
    use owformats::UnitOrder;

    let mut base = Mission::empty_v19("Reindex Test", "mik01.dpc");
    let setup = MissionPatch {
        description: Some("populate two of each + refs to higher indices".into()),
        ops: vec![
            MissionOp::PlaceNavPoint {
                label: "Nav0_Unused".into(),
                pos: [0, 0, 0],
                acceptance_radius: 10,
                deviation_radius: 20,
                flags: 0,
            },
            MissionOp::PlaceNavPoint {
                label: "Nav1_Used".into(),
                pos: [100, 0, 0],
                acceptance_radius: 10,
                deviation_radius: 20,
                flags: 0,
            },
            MissionOp::PlaceNavPoint {
                label: "Nav2_Route".into(),
                pos: [200, 0, 0],
                acceptance_radius: 10,
                deviation_radius: 20,
                flags: 0,
            },
            MissionOp::PlaceModel {
                label: "Model0_Unused".into(),
                model: "flag_b.dpc".into(),
                object_type: 0x0AFA,
                pos: [10, 10, 0],
                angles: [0, 0, 0],
                auto_include: true,
            },
            MissionOp::PlaceModel {
                label: "Model1_Used".into(),
                model: "flag_r.dpc".into(),
                object_type: 0x0AFB,
                pos: [20, 20, 0],
                angles: [0, 0, 0],
                auto_include: true,
            },
            MissionOp::PlaceUnit {
                name: "Unit0_Unused".into(),
                size: 1,
                formation: 5,
                unit_file: "Laborer.dpc".into(),
                unit_type: 1020,
                side: 0,
                pos: [0, 50, 0],
                angles: [0, 0, 0],
                ammunition_type: 0,
                flags: 1,
                orders: vec![],
                auto_include: true,
            },
            MissionOp::PlaceUnit {
                name: "Unit1_Used".into(),
                size: 1,
                formation: 5,
                unit_file: "Laborer.dpc".into(),
                unit_type: 1020,
                side: 0,
                pos: [50, 50, 0],
                angles: [0, 0, 0],
                ammunition_type: 0,
                flags: 1,
                orders: vec![
                    UnitOrder {
                        trigger: 1,
                        command: 0,
                        command_hi: 0,
                        target: 2,
                        target_hi: 0,
                        params: [0, 1, 0, 0, 0, 0, 0, 0, 0], // nav point 1
                    },
                    UnitOrder {
                        trigger: 1,
                        command: 0,
                        command_hi: 0,
                        target: 3,
                        target_hi: 0,
                        params: [2, 1, 2, 0, 0, 0, 0, 0, 0], // route [nav 1, nav 2]
                    },
                    UnitOrder {
                        trigger: 1,
                        command: 3,
                        command_hi: 0,
                        target: 1,
                        target_hi: 0,
                        params: [1, 0, 0, 0, 0, 0, 0, 0, 0], // model 1
                    },
                ],
                auto_include: true,
            },
            MissionOp::AddTrigger {
                label: "Trig0_Unused".into(),
                kind: 5,
                params: [0, 5, 0, 0],
            },
            MissionOp::AddTrigger {
                label: "Trig1_Unit1AtNav1".into(),
                kind: 1,
                params: [1, 4, 1, 0], // unit 1 reaches nav point 1
            },
            MissionOp::AddTrigger {
                label: "Trig2_Model1".into(),
                kind: 0,
                params: [1, 0, 0, 0], // model 1
            },
            MissionOp::AddAction {
                label: "Act0_OnTrig1_Unit1".into(),
                trigger: 1,
                kind: 2,
                params: [1, 0, 0, 0], // unit 1
            },
        ],
    };
    let (populated, rep) = plan_mission_patch(&base, &setup, None).unwrap();
    assert!(rep.can_apply, "{:?}", rep.validation.issues);
    base = populated;

    // Removing ANY referenced index must fail atomically
    for bad_op in [
        MissionOp::RemoveUnit { index: 1 },
        MissionOp::RemoveModel { index: 1 },
        MissionOp::RemoveNavPoint { index: 1 },
        MissionOp::RemoveNavPoint { index: 2 },
        MissionOp::RemoveTrigger { index: 1 },
    ] {
        let p = MissionPatch {
            description: None,
            ops: vec![bad_op.clone()],
        };
        assert!(
            plan_mission_patch(&base, &p, None).is_err(),
            "expected {bad_op:?} to be refused while referenced"
        );
    }

    // Removing unreferenced index 0 of each category succeeds and cleanly decrements higher references
    let cleanup = MissionPatch {
        description: Some("remove unreferenced index 0 items".into()),
        ops: vec![
            MissionOp::RemoveTrigger { index: 0 },
            MissionOp::RemoveUnit { index: 0 },
            MissionOp::RemoveModel { index: 0 },
            MissionOp::RemoveNavPoint { index: 0 },
        ],
    };
    let (after, rep) = plan_mission_patch(&base, &cleanup, None).unwrap();
    assert!(rep.can_apply, "{:?}", rep.validation.issues);
    assert_eq!(after.body.triggers.len(), 2);
    assert_eq!(after.body.triggers[0].params, [0, 4, 0, 0]); // unit 1->0, nav 1->0
    assert_eq!(after.body.triggers[1].params[0], 0); // model 1->0
    assert_eq!(after.body.actions[0].trigger, 0); // trigger 1->0
    assert_eq!(after.body.actions[0].params[0], 0); // unit 1->0
    assert_eq!(after.body.units[0].orders[0].trigger, 0); // trigger 1->0
    assert_eq!(after.body.units[0].orders[0].params[1], 0); // nav 1->0
    assert_eq!(after.body.units[0].orders[1].route(), Some(vec![0, 1])); // route [1,2]->[0,1]
    assert_eq!(after.body.units[0].orders[2].params[0], 0); // model 1->0
}
