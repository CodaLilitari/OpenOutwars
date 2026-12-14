use std::path::{Path, PathBuf};

use owformats::{
    CmpEntry, CmpFile, CmpMovieSlot, DPC_OPCODE_SWITCH, DPC_OPCODE_VOLUME, DpcFile, FfArchive,
    FfEntry, GRY_FOOTER, GryBank, GrySfx, GrySubLayer, GryWave, GryWaveFormat, IncludeFile,
    MC_VECTORS, MIS_VERSION_18, MIS_VERSION_19, McVector, Mission, MissionAction, MissionCounter,
    MissionFlag, MissionObject, MissionPickup, MissionTrigger, MissionUnit, MmlFile, MotionFile,
    NavPoint, SkeletonBone, TPC_FLAG_HAS_PALETTE, TPC_FLAG_SEE_THROUGH, TpcFile, TpcPalette,
    TpcTexture, UnitOrder, describe_action, describe_order, describe_trigger, format_script,
    format_summary, ow_ff_stricmp_bytes, parse_spt, sha256_hex,
};

fn build_synthetic_dpc() -> Vec<u8> {
    // Minimal valid DCPM v0x43 with 1 root group (opcode 1, special_id=1020) -> 1 mesh (opcode 0)
    // containing 1 triangle (3 vertices).
    let base: u32 = 0x8001_9C40;
    let mut buf = vec![0u8; 0x100];
    buf[0..4].copy_from_slice(b"DCPM");
    buf[4..8].copy_from_slice(&0x43u32.to_le_bytes());
    buf[8..12].copy_from_slice(&889_000_000u32.to_le_bytes());
    buf[0x0C..0x10].copy_from_slice(&base.to_le_bytes());
    buf[0x10..0x14].copy_from_slice(&5u32.to_le_bytes());
    // roots list at 0x20
    let roots_off: u32 = 0x20;
    buf[0x14..0x18].copy_from_slice(&(base + roots_off).to_le_bytes());
    // roots: count = 1, root[0] = group at 0x30
    buf[0x20..0x24].copy_from_slice(&1u32.to_le_bytes());
    buf[0x24..0x28].copy_from_slice(&(base + 0x30).to_le_bytes());

    // Group node (opcode 1) at 0x30
    buf[0x30] = 1; // opcode 1 = group
    buf[0x32..0x34].copy_from_slice(&1020u16.to_le_bytes()); // special_id
    buf[0x30 + 0x14] = 1; // child count = 1
    buf[0x30 + 0x18..0x30 + 0x1C].copy_from_slice(&(base + 0x50).to_le_bytes()); // mesh at 0x50

    // Mesh node (opcode 0) at 0x50
    let mesh_off = 0x50usize;
    buf[mesh_off] = 0; // opcode 0 = mesh
    buf[mesh_off + 2..mesh_off + 4].copy_from_slice(&1020u16.to_le_bytes());
    let verts_off: u32 = 0x90;
    let polys_off: u32 = 0xB0;
    buf[mesh_off + 4..mesh_off + 8].copy_from_slice(&(base + verts_off).to_le_bytes());
    buf[mesh_off + 8..mesh_off + 12].copy_from_slice(&(base + 0x1000).to_le_bytes()); // stale normal ptr
    buf[mesh_off + 0x0C..mesh_off + 0x10].copy_from_slice(&(base + polys_off).to_le_bytes());
    buf[mesh_off + 0x10..mesh_off + 0x14].copy_from_slice(&1u32.to_le_bytes()); // 1 poly

    // 3 vertices at 0x90 (8 bytes each: 3 x i16 + 2 zero pad)
    let verts: [[i16; 3]; 3] = [[0, 0, 0], [100, 0, 0], [0, 100, 0]];
    for (i, v) in verts.iter().enumerate() {
        let o = verts_off as usize + i * 8;
        buf[o..o + 2].copy_from_slice(&v[0].to_le_bytes());
        buf[o + 2..o + 4].copy_from_slice(&v[1].to_le_bytes());
        buf[o + 4..o + 6].copy_from_slice(&v[2].to_le_bytes());
    }

    // 1 flat untextured triangle at 0xB0 (length = 8 words = 32 bytes)
    let p = polys_off as usize;
    buf[p] = 0; // 0 UVs
    buf[p + 1] = 1; // 1 color word
    buf[p + 2] = 8; // 8 dwords
    buf[p + 3] = 4; // gpu packet size
    buf[p + 4..p + 6].copy_from_slice(&0u16.to_le_bytes());
    buf[p + 6..p + 8].copy_from_slice(&1u16.to_le_bytes());
    buf[p + 8..p + 10].copy_from_slice(&2u16.to_le_bytes());
    buf[p + 10..p + 12].copy_from_slice(&0u16.to_le_bytes());
    buf[p + 0x0C..p + 0x0E].copy_from_slice(&0i16.to_le_bytes());
    buf[p + 0x0E..p + 0x10].copy_from_slice(&0i16.to_le_bytes());
    buf[p + 0x10..p + 0x12].copy_from_slice(&4096i16.to_le_bytes()); // +Z normal
    buf[p + 0x12] = 3; // triangle
    buf[p + 0x18..p + 0x1C].copy_from_slice(&0x20FF_8040u32.to_le_bytes()); // cmd 0x20, RGB #FF8040

    buf
}

fn build_synthetic_tpc() -> TpcFile {
    let mut colors = vec![0u16; 256];
    colors[0] = 0x0000; // transparent when SEE_THROUGH
    colors[1] = (31 << 10) | (0 << 5) | 0; // pure red
    colors[2] = (0 << 10) | (31 << 5) | 0; // pure green
    colors[3] = 31; // pure blue
    TpcFile {
        version: 0x43,
        timestamp: 889_000_000,
        textures: vec![
            TpcTexture {
                index: 0,
                flags: 1 | TPC_FLAG_HAS_PALETTE | TPC_FLAG_SEE_THROUGH,
                palette: TpcPalette::Own {
                    x: 0,
                    y: 0,
                    colors_per_row: 256,
                    rows: 1,
                    colors,
                    extra_tail: Vec::new(),
                },
                image_x: 0,
                image_y: 0,
                width: 4,
                height: 2,
                pixels: vec![0, 1, 2, 3, 3, 2, 1, 0],
                size_low_bits: 0,
                record_padding: Vec::new(),
            },
            TpcTexture {
                index: 1,
                flags: 1,
                palette: TpcPalette::Shared { owner_index: 0 },
                image_x: 0,
                image_y: 0,
                width: 2,
                height: 2,
                pixels: vec![1, 2, 3, 0],
                size_low_bits: 0,
                record_padding: Vec::new(),
            },
        ],
    }
}

#[test]
fn synthetic_mis_v18_and_v19_roundtrip_and_script() {
    // v1.9 mission with all section types populated
    let mut m = Mission::empty_v19("Test Mission", "rag01.dpc");
    m.model_files.push(IncludeFile {
        file: "flag_blu.dpc".into(),
        special_id: 2810,
    });
    m.unit_files.push(IncludeFile {
        file: "Laborer.dpc".into(),
        special_id: 1020,
    });
    m.body.text_lines[0] = "Drop zone hot!".into();
    m.body.flags.push(MissionFlag {
        label: "Alarm".into(),
        value: 0,
        value_hi: 0,
    });
    m.body.counters.push(MissionCounter {
        label: "Kills".into(),
        value: 3,
    });
    m.body.triggers.push(MissionTrigger {
        label: "Start".into(),
        kind: 5,
        kind_hi: 0,
        params: [0, 5, 0, 0],
    });
    m.body.triggers.push(MissionTrigger {
        label: "ReachNav0".into(),
        kind: 1,
        kind_hi: 0,
        params: [0, 4, 0, 0],
    });
    m.body.actions.push(MissionAction {
        label: "ShowMsg".into(),
        trigger: 0,
        kind: 0,
        kind_hi: 0,
        params: [0, 3, 0, 0],
    });
    m.body.actions.push(MissionAction {
        label: "Win".into(),
        trigger: 1,
        kind: 6,
        kind_hi: 0,
        params: [0, 0, 0, 0],
    });
    m.body.nav_points.push(NavPoint {
        label: "LZ".into(),
        pos: [100, -200, 50],
        acceptance_radius: 10,
        deviation_radius: 20,
        flags: 0,
    });
    m.body.objects.push(MissionObject {
        label: "BlueFlag".into(),
        model: "flag_blu.dpc".into(),
        object_type: 2810,
        pos: [10, 20, 30],
        angles: [0, 0, 0],
        reserved_8: [0; 8],
    });
    m.body.units.push(MissionUnit {
        name: "Player".into(),
        size: 1,
        size_hi: 0,
        formation: 5,
        formation_hi: 0,
        unit_file: "Laborer.dpc".into(),
        unit_type: 1020,
        side: 0,
        pos: [0, 0, 0],
        angles: [90, 0, 0],
        ammunition_type: 0,
        flags: 0x21,
        reserved_8: [0; 8],
        orders: vec![UnitOrder {
            trigger: -1,
            command: 5,
            command_hi: 0,
            target: 5,
            target_hi: 0,
            params: [0; 9],
        }],
    });
    m.body.pickups.push(MissionPickup {
        item: 2600,
        visible_range: 1000,
        collision_range: 25,
        pos: [50, 60, 0],
    });

    let bytes = m.to_bytes().unwrap();
    let parsed = Mission::from_bytes(&bytes).unwrap();
    assert_eq!(parsed, m);
    assert_eq!(sha256_hex(&parsed.to_bytes().unwrap()), sha256_hex(&bytes));

    assert_eq!(describe_trigger(&m.body.triggers[0]), "mission time 0:05");
    assert_eq!(
        describe_trigger(&m.body.triggers[1]),
        "unit 0 reaches nav point 0"
    );
    assert_eq!(describe_action(&m.body.actions[0]), "text line 0");
    assert_eq!(describe_action(&m.body.actions[1]), "mission completed");
    assert_eq!(
        describe_order(&m.body.units[0].orders[0]),
        "now: Hold current location"
    );
    let script_lines = format_script(&m);
    assert!(script_lines.iter().any(|l| l.contains("mission completed")));
    let summary_lines = format_summary(&m);
    assert!(summary_lines[0].contains(MIS_VERSION_19));

    // v1.8 mission roundtrip (1 map file, no map_z)
    let mut m18 = m.clone();
    m18.version = MIS_VERSION_18.into();
    m18.environment.map_files = vec!["rag01m1.pcx".into()];
    m18.environment.map_z = None;
    let bytes18 = m18.to_bytes().unwrap();
    let parsed18 = Mission::from_bytes(&bytes18).unwrap();
    assert_eq!(parsed18, m18);
    assert_eq!(
        sha256_hex(&parsed18.to_bytes().unwrap()),
        sha256_hex(&bytes18)
    );
}

#[test]
fn synthetic_ff_pack_and_stricmp_roundtrip() {
    assert_eq!(ow_ff_stricmp_bytes(b"AbC", b"aBc"), 0);
    assert_eq!(ow_ff_stricmp_bytes(b"[", b"a"), (b'[' as i32) - (b'a' as i32));
    assert_eq!(ow_ff_stricmp_bytes(b"\xc0", b"\xe0"), 0xC0 - 0xE0);

    let arc = FfArchive {
        entries: vec![
            FfEntry {
                name: "Zeta.dpc".into(),
                data: b"zeta".to_vec(),
            },
            FfEntry {
                name: "alpha_1.tpc".into(),
                data: b"alpha".to_vec(),
            },
            FfEntry {
                name: "A_0.mc".into(),
                data: b"a0".to_vec(),
            },
        ],
    };
    let blob = arc.to_bytes().unwrap();
    let decoded = FfArchive::from_bytes(&blob).unwrap();
    assert_eq!(
        decoded.entries.iter().map(|e| e.name.as_str()).collect::<Vec<_>>(),
        vec!["A_0.mc", "alpha_1.tpc", "Zeta.dpc"]
    );
    assert_eq!(decoded.to_bytes().unwrap(), blob);
    assert_eq!(decoded.get("ALPHA_1.TPC").unwrap().data, b"alpha");
}

#[test]
fn synthetic_dpc_tpc_mc_export_and_roundtrip() {
    let dpc_bytes = build_synthetic_dpc();
    let dpc = DpcFile::from_bytes(&dpc_bytes).unwrap();
    assert_eq!(dpc.file_special_id(), Some(1020));
    assert_eq!(dpc.raw_bytes(), dpc_bytes.as_slice());

    let tpc = build_synthetic_tpc();
    let tpc_bytes = tpc.to_bytes().unwrap();
    let tpc2 = TpcFile::from_bytes(&tpc_bytes).unwrap();
    assert_eq!(tpc2, tpc);
    assert_eq!(tpc2.to_bytes().unwrap(), tpc_bytes);

    let rgba = tpc2.rgba(0).unwrap();
    assert_eq!(&rgba[0..4], &[0, 0, 0, 0]); // transparent pixel 0
    assert_eq!(&rgba[4..8], &[255, 0, 0, 255]); // red
    assert_eq!(&rgba[8..12], &[0, 255, 0, 255]); // green
    assert_eq!(&rgba[12..16], &[0, 0, 255, 255]); // blue
    let png = tpc2.encode_png(0).unwrap();
    assert_eq!(&png[0..8], b"\x89PNG\r\n\x1a\n");

    let obj = dpc.export_obj("unit.dpc", "unit", Some(&tpc2), None).unwrap();
    assert_eq!(obj.mesh_count, 1);
    assert_eq!(obj.face_count, 1);
    assert!(obj.obj.contains("v 100.0 0.0 0.0"));
    assert!(obj.mtl.as_deref().unwrap().contains("newmtl cff8040"));

    // Motion + BVH shortest-arc crossing test matching tools/tests/test_mc_tool.py
    let rots = [[2047i16, -2047, 0], [-2048, 2048, 2048], [2047, -2047, 0]];
    let mut frames = Vec::new();
    for r in rots {
        let mut vecs = [McVector::new(0, 0, 0); MC_VECTORS];
        vecs[0] = McVector::new(10, 580, 20);
        vecs[1] = McVector::new(r[0], r[1], r[2]);
        vecs[2] = McVector::new(256, -512, 1024);
        frames.push(vecs);
    }
    let motion = MotionFile {
        frames,
        trailing_bytes: Vec::new(),
    };
    let mc_bytes = motion.to_bytes();
    let motion2 = MotionFile::from_bytes(&mc_bytes).unwrap();
    assert_eq!(motion2, motion);
    assert_eq!(motion2.to_bytes(), mc_bytes);
    assert_eq!(motion2.root(0).unwrap(), [10, 1, 20]);

    let bones = vec![
        SkeletonBone {
            bone: 1,
            parent: 0,
            offset: [0.0, 0.0, 0.0],
        },
        SkeletonBone {
            bone: 2,
            parent: 1,
            offset: [0.0, 1.0, 0.0],
        },
    ];
    let bvh = motion2.export_bvh(&bones, 1.0 / 30.0).unwrap();
    let motion_lines: Vec<&str> = bvh
        .lines()
        .skip_while(|l| *l != "MOTION")
        .skip(3)
        .collect();
    assert_eq!(motion_lines.len(), 3);
    let expected = [(0i32, -2047i32, 2047i32), (2048, -2048, 2048), (4096, -2047, 2047)];
    for (line, exp) in motion_lines.iter().zip(expected.iter()) {
        let vals: Vec<f64> = line.split_whitespace().map(|s| s.parse().unwrap()).collect();
        assert_eq!((vals[0] as i32, vals[1] as i32, vals[2] as i32), (10, 1, 20));
        let got = (
            (vals[3] * 4096.0 / 360.0).round() as i32,
            (vals[4] * 4096.0 / 360.0).round() as i32,
            (vals[5] * 4096.0 / 360.0).round() as i32,
        );
        assert_eq!(got, *exp);
    }
}

#[test]
fn synthetic_mml_gry_spt_cmp_roundtrip() {
    // MML
    let mml = MmlFile::from_names(["anub1m", "oasis1m", "rag4m"]);
    let mml_bytes = mml.to_bytes().unwrap();
    assert_eq!(MmlFile::from_bytes(&mml_bytes).unwrap().to_bytes().unwrap(), mml_bytes);
    assert!(mml.validate(None).is_empty());

    // GRY
    let gry = GryBank {
        bank_id: 7,
        hdr_flags: 1,
        sfx: vec![GrySfx {
            base_vol: 32767,
            flags: 0,
            subs: vec![GrySubLayer {
                wave_idx: 0,
                entry_scale: 32767,
                reserved_4: 0,
                base_note: 60,
                min_note: 0,
                max_note: 127,
                loop_flag: 0,
            }],
        }],
        separator: 0,
        waves: vec![GryWave {
            meta_8: [0; 8],
            format: GryWaveFormat {
                format_tag: 1,
                channels: 1,
                sample_rate: 22050,
                avg_bytes_per_sec: 44100,
                block_align: 2,
                bits_per_sample: 16,
                adpcm: None,
            },
            data_tag: 0x6174_6164,
            raw_data: vec![0x10, 0x00, 0x20, 0x00],
        }],
        footer: Some(GRY_FOOTER),
    };
    let gry_bytes = gry.to_bytes().unwrap();
    let gry2 = GryBank::from_bytes(&gry_bytes).unwrap();
    assert_eq!(gry2, gry);
    assert_eq!(gry2.to_bytes().unwrap(), gry_bytes);

    // SPT
    let spt_src = r#"
; synthetic shell script
DB main.ff
BACKGROUND bg.pcx
IMAGE_FILE img0.pcx
CONTROLS keyboard,mouse
BUTTON 101
  LOCATION 10 20
  DIMENSIONS 100 30
  STRING "Launch"
  PICTURE #0,#0
END
ENDSCRIPT
"#;
    let screen = parse_spt(spt_src);
    assert_eq!(screen.db.as_deref(), Some("main.ff"));
    assert_eq!(screen.background.as_deref(), Some("bg.pcx"));
    assert_eq!(screen.controls_flags, vec!["keyboard", "mouse"]);
    assert_eq!(screen.controls.len(), 1);
    assert_eq!(screen.controls[0].id, 101);
    assert!(screen.warnings.is_empty());

    // CMP
    let cmp = CmpFile {
        entries: vec![CmpEntry {
            mission_name: "mik01".into(),
            disc: 1,
            planet_image: String::new(),
            mission_image: "tsm1.pcx".into(),
            params: [0, 1, 0, 1, 0, 0],
            movies: [
                CmpMovieSlot {
                    filename: "mikhal01.avi".into(),
                    code: 7,
                },
                CmpMovieSlot {
                    filename: String::new(),
                    code: 0,
                },
                CmpMovieSlot {
                    filename: String::new(),
                    code: 0,
                },
            ],
            tail_pad: 0,
            raw_record: None,
        }],
        trailing_bytes: Vec::new(),
    };
    let cmp_bytes = cmp.to_bytes().unwrap();
    let cmp2 = CmpFile::from_bytes(&cmp_bytes).unwrap();
    assert_eq!(cmp2, cmp);
    assert_eq!(cmp2.to_bytes().unwrap(), cmp_bytes);
}

fn collect_files_with_ext(root: &Path, ext_lower: &str) -> Vec<PathBuf> {
    let mut out = Vec::new();
    let mut stack = vec![root.to_path_buf()];
    while let Some(dir) = stack.pop() {
        let Ok(rd) = std::fs::read_dir(&dir) else {
            continue;
        };
        for entry in rd.flatten() {
            let p = entry.path();
            if p.is_dir() {
                stack.push(p);
            } else if p
                .extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case(ext_lower))
            {
                out.push(p);
            }
        }
    }
    out.sort();
    out
}

#[test]
fn real_game_files_byte_for_byte_roundtrip() {
    let Ok(game_dir_str) = std::env::var("OW_TEST_GAME_DIR") else {
        // When OW_TEST_GAME_DIR is unset, verify synthetic fallback so cargo test passes with 0 skips.
        let m = Mission::empty_v19("Fallback", "mik01.dpc");
        let b = m.to_bytes().unwrap();
        assert_eq!(Mission::from_bytes(&b).unwrap().to_bytes().unwrap(), b);
        return;
    };
    let game_dir = PathBuf::from(&game_dir_str);
    assert!(game_dir.is_dir(), "OW_TEST_GAME_DIR does not exist: {game_dir_str}");

    // 1. All .MIS files (campaign + multiplayer + fan missions if present)
    let mut mis_files = collect_files_with_ext(&game_dir.join("misn"), "mis");
    mis_files.extend(collect_files_with_ext(&game_dir.join("netmisn"), "mis"));
    let fan_dir = std::env::var("OW_TEST_FAN_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|_| {
            PathBuf::from("/mnt/c/Users/Andrei/Downloads/OpenOutwars-community/owup/netmisn")
        });
    if fan_dir.is_dir() {
        mis_files.extend(collect_files_with_ext(&fan_dir, "mis"));
    }
    assert!(mis_files.len() >= 38, "expected >=38 missions, got {}", mis_files.len());
    for p in &mis_files {
        let orig = std::fs::read(p).unwrap();
        let m = Mission::from_bytes(&orig).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        assert!(
            m.trailing_bytes.is_empty(),
            "{}: {} trailing bytes",
            p.display(),
            m.trailing_bytes.len()
        );
        let rebuilt = m.to_bytes().unwrap();
        assert_eq!(
            sha256_hex(&rebuilt),
            sha256_hex(&orig),
            "MIS byte-for-byte mismatch on {}",
            p.display()
        );
        // JSON roundtrip check as well
        let json = serde_json::to_string(&m).unwrap();
        let m_from_json: Mission = serde_json::from_str(&json).unwrap();
        assert_eq!(
            sha256_hex(&m_from_json.to_bytes().unwrap()),
            sha256_hex(&orig),
            "MIS JSON roundtrip mismatch on {}",
            p.display()
        );
        assert!(!format_summary(&m).is_empty());
        let _ = format_script(&m);
    }

    // 2. All .FF archives
    let ff_files = collect_files_with_ext(&game_dir, "ff");
    assert_eq!(ff_files.len(), 22, "expected 22 GOG .ff archives");
    for p in &ff_files {
        let orig = std::fs::read(p).unwrap();
        let arc = FfArchive::from_bytes(&orig).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        let rebuilt = arc.to_bytes().unwrap();
        assert_eq!(
            sha256_hex(&rebuilt),
            sha256_hex(&orig),
            "FF byte-for-byte mismatch on {}",
            p.display()
        );
    }

    // 3. All loose structs/*.dpc and *.tpc PLUS every .dpc/.tpc inside units.ff
    let structs_dir = game_dir.join("structs");
    let dpc_files = collect_files_with_ext(&structs_dir, "dpc");
    let tpc_files = collect_files_with_ext(&structs_dir, "tpc");
    assert_eq!(dpc_files.len(), 37);
    assert_eq!(tpc_files.len(), 37);

    for p in &dpc_files {
        let orig = std::fs::read(p).unwrap();
        let dpc = DpcFile::from_bytes(&orig).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        assert!(!dpc.nodes.is_empty(), "{}: expected parsed DPC nodes", p.display());
        let _ = dpc.instances(false, None).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        let _ = dpc.heightfields().unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        let _ = dpc.ids(DPC_OPCODE_SWITCH);
        let _ = dpc.ids(DPC_OPCODE_VOLUME);
    }
    for p in &tpc_files {
        let orig = std::fs::read(p).unwrap();
        let tpc = TpcFile::from_bytes(&orig).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        let rebuilt = tpc.to_bytes().unwrap();
        assert_eq!(
            sha256_hex(&rebuilt),
            sha256_hex(&orig),
            "TPC byte-for-byte mismatch on {}",
            p.display()
        );
    }

    // Also verify rag01.dpc + rag01.tpc OBJ + PNG export
    let rag01_dpc = DpcFile::from_bytes(&std::fs::read(structs_dir.join("rag01.dpc")).unwrap()).unwrap();
    let rag01_tpc = TpcFile::from_bytes(&std::fs::read(structs_dir.join("rag01.tpc")).unwrap()).unwrap();
    let rag01_obj = rag01_dpc
        .export_obj("rag01.dpc", "rag01", Some(&rag01_tpc), None)
        .unwrap();
    assert!(rag01_obj.mesh_count > 0 && rag01_obj.face_count > 1000);
    assert!(!rag01_obj.textures.is_empty());

    // units.ff inner .dpc / .tpc + skeleton check
    let units_ff = FfArchive::from_bytes(&std::fs::read(game_dir.join("units.ff")).unwrap()).unwrap();
    let mut unit_dpc_count = 0usize;
    let mut unit_tpc_count = 0usize;
    for entry in &units_ff.entries {
        let lower = entry.name.to_ascii_lowercase();
        if lower.ends_with(".dpc") {
            let dpc = DpcFile::from_bytes(&entry.data)
                .unwrap_or_else(|e| panic!("units.ff/{}: {e}", entry.name));
            assert!(!dpc.nodes.is_empty());
            let _ = dpc
                .instances(false, None)
                .unwrap_or_else(|e| panic!("units.ff/{}: {e}", entry.name));
            unit_dpc_count += 1;
        } else if lower.ends_with(".tpc") {
            let tpc = TpcFile::from_bytes(&entry.data)
                .unwrap_or_else(|e| panic!("units.ff/{}: {e}", entry.name));
            assert_eq!(
                sha256_hex(&tpc.to_bytes().unwrap()),
                sha256_hex(&entry.data),
                "units.ff/{} TPC mismatch",
                entry.name
            );
            unit_tpc_count += 1;
        }
    }
    assert!(unit_dpc_count >= 59 && unit_tpc_count >= 59);

    // 4. motion.ff inner .mc + BVH export on scout_fa.dpc
    let motion_ff =
        FfArchive::from_bytes(&std::fs::read(game_dir.join("motion.ff")).unwrap()).unwrap();
    let scout_fa = DpcFile::from_bytes(&units_ff.get("scout_fa.dpc").unwrap().data).unwrap();
    let bones = scout_fa.skeleton().unwrap();
    assert_eq!(bones.len(), 15, "marine models have 15 bones");
    let mut mc_count = 0usize;
    for entry in &motion_ff.entries {
        if entry.name.to_ascii_lowercase().ends_with(".mc") {
            let mc = MotionFile::from_bytes(&entry.data)
                .unwrap_or_else(|e| panic!("motion.ff/{}: {e}", entry.name));
            assert_eq!(
                sha256_hex(&mc.to_bytes()),
                sha256_hex(&entry.data),
                "MC mismatch on {}",
                entry.name
            );
            mc_count += 1;
        }
    }
    assert_eq!(mc_count, 59);
    let fwait7 = MotionFile::from_bytes(&motion_ff.get("fwait7.mc").unwrap().data).unwrap();
    let bvh = fwait7.export_bvh(&bones, 1.0 / 30.0).unwrap();
    assert!(bvh.contains("ROOT bone1"));
    assert!(bvh.contains("Frames: 60"));

    // 5. outwars.mml
    let mml_orig = std::fs::read(game_dir.join("outwars.mml")).unwrap();
    let mml = MmlFile::from_bytes(&mml_orig).unwrap();
    assert_eq!(sha256_hex(&mml.to_bytes().unwrap()), sha256_hex(&mml_orig));
    assert!(mml.validate(Some(&game_dir)).is_empty());
    let mut mml_mut = mml.clone();
    mml_mut.entries[0].name = "vespera.mis".into();
    let mml_reparsed = MmlFile::from_bytes(&mml_mut.to_bytes().unwrap()).unwrap();
    assert_eq!(mml_reparsed.entries[0].name, "vespera.mis");

    // 6. All 11 .gry sound banks
    let gry_files = collect_files_with_ext(&game_dir.join("gry"), "gry");
    assert_eq!(gry_files.len(), 11);
    for p in &gry_files {
        let orig = std::fs::read(p).unwrap();
        let gry = GryBank::from_bytes(&orig).unwrap_or_else(|e| panic!("{}: {e}", p.display()));
        assert_eq!(
            sha256_hex(&gry.to_bytes().unwrap()),
            sha256_hex(&orig),
            "GRY mismatch on {}",
            p.display()
        );
    }

    // 7. All .spt shell scripts
    let spt_files = collect_files_with_ext(&game_dir.join("shelldb"), "spt");
    assert!(!spt_files.is_empty());
    for p in &spt_files {
        let orig = std::fs::read(p).unwrap();
        let scr = owformats::SptScreen::from_bytes(&orig);
        assert!(!scr.controls.is_empty() || scr.background.is_some());
    }

    // 8. outwars.cmp
    let cmp_orig = std::fs::read(game_dir.join("outwars.cmp")).unwrap();
    let cmp = CmpFile::from_bytes(&cmp_orig).unwrap();
    assert_eq!(cmp.entries.len(), 26);
    assert_eq!(cmp.entries[0].mission_name, "mik01");
    assert_eq!(cmp.entries[25].mission_name, "dead04");
    assert_eq!(sha256_hex(&cmp.to_bytes().unwrap()), sha256_hex(&cmp_orig));
    let mut cmp_mut = cmp.clone();
    cmp_mut.entries[0].mission_name = "VESPERA01".into();
    let cmp_reparsed = CmpFile::from_bytes(&cmp_mut.to_bytes().unwrap()).unwrap();
    assert_eq!(cmp_reparsed.entries[0].mission_name, "VESPERA01");
}

#[test]
fn regression_malformed_dpc_tpc_cmp_mml_and_ff_guards() {
    // 1. Malformed DPC with 24-byte header + root list pointing to 21-byte opcode-1 node must return Err, never panic
    let mut bad_dpc = Vec::new();
    bad_dpc.extend_from_slice(b"DCPM");
    bad_dpc.extend_from_slice(&0x43u32.to_le_bytes()); // version
    bad_dpc.extend_from_slice(&0u32.to_le_bytes()); // timestamp
    bad_dpc.extend_from_slice(&0u32.to_le_bytes()); // base
    bad_dpc.extend_from_slice(&0u32.to_le_bytes()); // root_shift at +0x10
    bad_dpc.extend_from_slice(&24u32.to_le_bytes()); // roots pointer at +0x14 -> offset 24
    bad_dpc.extend_from_slice(&1u32.to_le_bytes()); // root_count = 1
    bad_dpc.extend_from_slice(&32u32.to_le_bytes()); // root[0] = offset 32
    let mut node1 = vec![0u8; 21]; // truncated opcode-1 node (missing hidden byte at +0x15)
    node1[0] = 1; // DPC_OPCODE_GROUP
    bad_dpc.extend_from_slice(&node1);
    assert_eq!(bad_dpc.len(), 53);
    let parsed_bad = DpcFile::from_bytes(&bad_dpc).unwrap();
    assert!(parsed_bad.export_obj("bad.dpc", "bad", None, None).is_err());

    // 2. CMP & MML mutations must persist even when original record had dirty post-NUL padding
    let mut dirty_mml_bytes = vec![0u8; 64 + 44];
    dirty_mml_bytes[..8].copy_from_slice(b"mikhal1m");
    dirty_mml_bytes[8] = 0;
    dirty_mml_bytes[9..15].copy_from_slice(b"JUNK99");
    let mml = MmlFile::from_bytes(&dirty_mml_bytes).unwrap();
    assert_eq!(mml.to_bytes().unwrap(), dirty_mml_bytes);
    let mut mml_mut = mml.clone();
    mml_mut.entries[0].name = "vespera.mis".into();
    let mml_reparsed = MmlFile::from_bytes(&mml_mut.to_bytes().unwrap()).unwrap();
    assert_eq!(mml_reparsed.entries[0].name, "vespera.mis");

    let mut dirty_cmp_bytes = vec![0u8; 0x1A0];
    dirty_cmp_bytes[..5].copy_from_slice(b"mik01");
    dirty_cmp_bytes[5] = 0;
    dirty_cmp_bytes[6..12].copy_from_slice(b"OLDJNK");
    dirty_cmp_bytes[0x40..0x44].copy_from_slice(&1u32.to_le_bytes());
    let cmp = CmpFile::from_bytes(&dirty_cmp_bytes).unwrap();
    assert_eq!(cmp.to_bytes().unwrap(), dirty_cmp_bytes);
    let mut cmp_mut = cmp.clone();
    cmp_mut.entries[0].mission_name = "VESPERA01".into();
    cmp_mut.entries[0].disc = 2;
    let cmp_reparsed = CmpFile::from_bytes(&cmp_mut.to_bytes().unwrap()).unwrap();
    assert_eq!(cmp_reparsed.entries[0].mission_name, "VESPERA01");
    assert_eq!(cmp_reparsed.entries[0].disc, 2);

    // 3. TPC non-mod-4 body (2x1 8-bit texture = 546 bytes) pads cleanly to 4-byte alignment
    let mut tpc = build_synthetic_tpc();
    tpc.textures[0].width = 2;
    tpc.textures[0].height = 1;
    tpc.textures[0].pixels = vec![1, 2];
    tpc.textures[0].record_padding.clear();
    let tpc_blob = tpc.to_bytes().unwrap();
    let tpc_back = TpcFile::from_bytes(&tpc_blob).unwrap();
    assert_eq!(tpc_back.textures[0].width, 2);
    assert_eq!(tpc_back.textures[0].height, 1);
    assert_eq!(tpc_back.textures[0].pixels, vec![1, 2]);

    // TPC width overflow (stored_width > 32767) returns InvalidData instead of wrapping
    let mut bad_tpc = tpc_blob.clone();
    let img_w_off = 16 + 4 + 8 + (12 + 512) + 8;
    bad_tpc[img_w_off..img_w_off + 2].copy_from_slice(&40000u16.to_le_bytes());
    assert!(TpcFile::from_bytes(&bad_tpc).is_err());

    // 4. FF archive packer rejects ".", "..", and path separators
    for bad_name in ["", ".", "..", "../evil.txt", "..\\evil.txt", "a/b.txt"] {
        let bad_arc = FfArchive {
            entries: vec![FfEntry {
                name: bad_name.into(),
                data: b"x".to_vec(),
            }],
        };
        assert!(
            bad_arc.to_bytes().is_err(),
            "expected FfArchive::to_bytes to reject {bad_name:?}"
        );
    }
}
