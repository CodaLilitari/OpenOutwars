use std::path::PathBuf;
use std::process::{Command, Stdio};

use owedit_core::{MissionOp, MissionPatch};
use owformats::mis::{
    Mission, MissionAction, MissionCounter, MissionFlag, MissionTrigger, MissionUnit, NavPoint,
};
use owformats::sha256_hex;
use serde_json::Value;
use tempfile::tempdir;

fn bin() -> &'static str {
    env!("CARGO_BIN_EXE_owedit-agent")
}

fn synthetic_mission() -> Mission {
    let mut m = Mission::empty_v19("CLI Test Mission", "mik01.dpc");
    m.multiplayer = 1;
    m.default_codename = "Vespera".into();
    m.max_players = 8;
    m.body.text_lines[0] = "Line 0".into();
    m.body.flags.push(MissionFlag {
        label: "flag0".into(),
        value: 0,
        value_hi: 0,
    });
    m.body.counters.push(MissionCounter {
        label: "counter0".into(),
        value: 0,
    });
    m.body.triggers.push(MissionTrigger {
        label: "start".into(),
        kind: 6,
        kind_hi: 0,
        params: [5, 0, 0, 0],
    });
    m.body.actions.push(MissionAction {
        label: "setflag".into(),
        trigger: 0,
        kind: 3,
        kind_hi: 0,
        params: [0, 1, 0, 0],
    });
    m.body.nav_points.push(NavPoint {
        label: "Alpha".into(),
        pos: [100, 200, 0],
        acceptance_radius: 15,
        deviation_radius: 30,
        flags: 0,
    });
    m.body.units.push(MissionUnit {
        name: "Lead".into(),
        size: 1,
        size_hi: 0,
        formation: 5,
        formation_hi: 0,
        unit_file: "".into(),
        unit_type: -1,
        side: 0,
        pos: [0, 0, 0],
        angles: [0, 0, 0],
        ammunition_type: 0,
        flags: 0x21,
        reserved_8: [0; 8],
        orders: vec![],
    });
    m
}

#[test]
fn cli_full_mission_and_ff_workflow() {
    let dir = tempdir().unwrap();
    let mis_path = dir.path().join("base.mis");
    let out_mis = dir.path().join("patched.mis");
    let patch_path = dir.path().join("patch.json");
    let map_path = dir.path().join("map.png");
    let json_path = dir.path().join("mission.json");
    let schema_path = dir.path().join("schemas.json");

    let base_bytes = synthetic_mission().to_bytes().unwrap();
    let base_sha = sha256_hex(&base_bytes);
    std::fs::write(&mis_path, &base_bytes).unwrap();

    // 1. schemas
    let out = Command::new(bin())
        .args(["schemas", "--out", schema_path.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let schemas: Value = serde_json::from_slice(&std::fs::read(&schema_path).unwrap()).unwrap();
    assert_eq!(
        schemas["MissionOp"]["$schema"].as_str(),
        Some("https://json-schema.org/draft/2020-12/schema")
    );

    // 2. inspect & validate
    let out = Command::new(bin())
        .args(["inspect", mis_path.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(out.status.success());
    let inspect: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(inspect["input"]["sha256"].as_str(), Some(base_sha.as_str()));
    assert_eq!(inspect["validation"]["ok"].as_bool(), Some(true));

    let out = Command::new(bin())
        .args(["validate", mis_path.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(out.status.success());
    let val: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(val["roundtrip_verified"].as_bool(), Some(true));

    // 3. plan + apply (also testing stdin '-' for plan)
    let patch = MissionPatch {
        description: Some("Add pickup and move nav point".into()),
        ops: vec![
            MissionOp::PlacePickup {
                item: 2600,
                visible_range: 1200,
                collision_range: 25,
                pos: [250, 350, 0],
            },
            MissionOp::MoveNavPoint {
                index: 0,
                pos: [150, 250, 0],
                acceptance_radius: None,
                deviation_radius: None,
                flags: None,
            },
            MissionOp::SetFog {
                fog_on: Some(true),
                fog_range: Some(1500),
                fog_rgb: Some([20, 30, 40]),
                fog_power: None,
            },
        ],
    };
    let patch_json = serde_json::to_string_pretty(&patch).unwrap();
    std::fs::write(&patch_path, &patch_json).unwrap();

    // Plan via stdin '-'
    let mut child = Command::new(bin())
        .args(["plan", mis_path.to_str().unwrap(), "--patch", "-"])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .unwrap();
    use std::io::Write;
    child
        .stdin
        .take()
        .unwrap()
        .write_all(patch_json.as_bytes())
        .unwrap();
    let out = child.wait_with_output().unwrap();
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let plan: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(plan["can_apply"].as_bool(), Some(true));
    assert_eq!(plan["ops_applied"].as_u64(), Some(3));

    // Overwrite refusal (direct, non-existent parent .., and Unix hardlink)
    let bad = Command::new(bin())
        .args([
            "apply",
            mis_path.to_str().unwrap(),
            "--patch",
            patch_path.to_str().unwrap(),
            "--out",
            mis_path.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(!bad.status.success());
    assert_eq!(sha256_hex(&std::fs::read(&mis_path).unwrap()), base_sha);

    let sneaky_out = dir.path().join("nonexistent_cli").join("..").join("base.mis");
    let bad_sneaky = Command::new(bin())
        .args([
            "apply",
            mis_path.to_str().unwrap(),
            "--patch",
            patch_path.to_str().unwrap(),
            "--out",
            sneaky_out.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(!bad_sneaky.status.success());
    assert_eq!(sha256_hex(&std::fs::read(&mis_path).unwrap()), base_sha);

    #[cfg(unix)]
    {
        let hard = dir.path().join("base_hardlink.mis");
        std::fs::hard_link(&mis_path, &hard).unwrap();
        let bad_hard = Command::new(bin())
            .args([
                "apply",
                mis_path.to_str().unwrap(),
                "--patch",
                patch_path.to_str().unwrap(),
                "--out",
                hard.to_str().unwrap(),
            ])
            .output()
            .unwrap();
        assert!(!bad_hard.status.success());
        assert_eq!(sha256_hex(&std::fs::read(&mis_path).unwrap()), base_sha);
    }

    // Apply to new path
    let out = Command::new(bin())
        .args([
            "apply",
            mis_path.to_str().unwrap(),
            "--patch",
            patch_path.to_str().unwrap(),
            "--out",
            out_mis.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let receipt: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(receipt["input"]["sha256"].as_str(), Some(base_sha.as_str()));
    assert_eq!(
        receipt["output"]["sha256"].as_str(),
        Some(sha256_hex(&std::fs::read(&out_mis).unwrap()).as_str())
    );
    assert_eq!(
        receipt["output"]["sha256"].as_str(),
        plan["preview_output_sha256"].as_str()
    );

    // 4. diff
    let out = Command::new(bin())
        .args(["diff", mis_path.to_str().unwrap(), out_mis.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(out.status.success());
    let diff_val: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(diff_val["diff"]["counts_after"]["pickups"].as_u64(), Some(1));
    assert!(!diff_val["diff"]["spatial_changes"].as_array().unwrap().is_empty());

    // 5. render-map (with patch overlay)
    let out = Command::new(bin())
        .args([
            "render-map",
            mis_path.to_str().unwrap(),
            "--out",
            map_path.to_str().unwrap(),
            "--width",
            "320",
            "--height",
            "240",
            "--patch",
            patch_path.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let map_receipt: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(map_receipt["patch_overlay"].as_bool(), Some(true));
    let png_bytes = std::fs::read(&map_path).unwrap();
    assert!(png_bytes.starts_with(b"\x89PNG\r\n\x1a\n"));
    assert_eq!(
        map_receipt["output"]["sha256"].as_str(),
        Some(sha256_hex(&png_bytes).as_str())
    );

    // 6. export-json
    let out = Command::new(bin())
        .args([
            "export-json",
            out_mis.to_str().unwrap(),
            "--out",
            json_path.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(out.status.success());
    let exported: Mission =
        serde_json::from_slice(&std::fs::read(&json_path).unwrap()).unwrap();
    assert_eq!(exported.body.pickups.len(), 1);

    // 7. pack-ff & unpack-ff roundtrip
    let ff_src = dir.path().join("ff_src");
    let ff_out = dir.path().join("packed.ff");
    let ff_unpacked = dir.path().join("ff_unpacked");
    let ff_repacked = dir.path().join("repacked.ff");
    std::fs::create_dir_all(&ff_src).unwrap();
    std::fs::write(ff_src.join("z_last.bin"), b"zeta").unwrap();
    std::fs::write(ff_src.join("a_first.bin"), b"alpha").unwrap();
    std::fs::write(ff_src.join("M_mid.bin"), b"middle").unwrap();

    // pack-ff must refuse overwriting any direct input file or file inside input dir
    let self_pack = Command::new(bin())
        .args([
            "pack-ff",
            ff_src.join("a_first.bin").to_str().unwrap(),
            ff_src.join("a_first.bin").to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(!self_pack.status.success());
    assert_eq!(std::fs::read(ff_src.join("a_first.bin")).unwrap(), b"alpha");

    let dir_overwrite = Command::new(bin())
        .args([
            "pack-ff",
            ff_src.join("a_first.bin").to_str().unwrap(),
            ff_src.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(!dir_overwrite.status.success());
    assert_eq!(std::fs::read(ff_src.join("a_first.bin")).unwrap(), b"alpha");

    let out = Command::new(bin())
        .args(["pack-ff", ff_out.to_str().unwrap(), ff_src.to_str().unwrap()])
        .output()
        .unwrap();
    assert!(out.status.success(), "stderr: {}", String::from_utf8_lossy(&out.stderr));
    let pack_receipt: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(pack_receipt["entry_count"].as_u64(), Some(3));

    let out = Command::new(bin())
        .args([
            "unpack-ff",
            ff_out.to_str().unwrap(),
            ff_unpacked.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(out.status.success());
    let unpack_receipt: Value = serde_json::from_slice(&out.stdout).unwrap();
    assert_eq!(unpack_receipt["file_count"].as_u64(), Some(3));

    let out = Command::new(bin())
        .args([
            "pack-ff",
            ff_repacked.to_str().unwrap(),
            ff_unpacked.to_str().unwrap(),
        ])
        .output()
        .unwrap();
    assert!(out.status.success());
    assert_eq!(
        sha256_hex(&std::fs::read(&ff_out).unwrap()),
        sha256_hex(&std::fs::read(&ff_repacked).unwrap())
    );

    // Real GOG archive roundtrip when OW_TEST_GAME_DIR is set
    if let Ok(game_dir) = std::env::var("OW_TEST_GAME_DIR") {
        let real_ff = PathBuf::from(&game_dir).join("motion.ff");
        if real_ff.is_file() {
            let real_unpack = dir.path().join("motion_unpacked");
            let real_repack = dir.path().join("motion_repacked.ff");
            let out = Command::new(bin())
                .args([
                    "unpack-ff",
                    real_ff.to_str().unwrap(),
                    real_unpack.to_str().unwrap(),
                ])
                .output()
                .unwrap();
            assert!(out.status.success());
            let out = Command::new(bin())
                .args([
                    "pack-ff",
                    real_repack.to_str().unwrap(),
                    real_unpack.to_str().unwrap(),
                ])
                .output()
                .unwrap();
            assert!(out.status.success());
            assert_eq!(
                sha256_hex(&std::fs::read(&real_ff).unwrap()),
                sha256_hex(&std::fs::read(&real_repack).unwrap()),
                "motion.ff CLI unpack->pack roundtrip SHA-256 mismatch"
            );
        }
    }
}
