use std::io::{BufRead, BufReader, Write};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};

use base64::Engine;
use base64::engine::general_purpose::STANDARD as BASE64_STANDARD;
use owedit_core::ALL_OP_NAMES;
use owformats::{Mission, sha256_hex};
use serde_json::{Value, json};
use tempfile::tempdir;

struct McpClient {
    child: Child,
    stdin: ChildStdin,
    stdout: BufReader<ChildStdout>,
    next_id: u64,
}

impl McpClient {
    fn spawn() -> Self {
        let mut child = Command::new(env!("CARGO_BIN_EXE_owedit-mcp"))
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .expect("spawn owedit-mcp");
        let stdin = child.stdin.take().unwrap();
        let stdout = BufReader::new(child.stdout.take().unwrap());
        Self {
            child,
            stdin,
            stdout,
            next_id: 1,
        }
    }

    fn send_notification(&mut self, method: &str, params: Option<Value>) {
        let mut msg = json!({
            "jsonrpc": "2.0",
            "method": method,
        });
        if let Some(p) = params {
            msg["params"] = p;
        }
        let line = serde_json::to_string(&msg).unwrap();
        writeln!(self.stdin, "{line}").unwrap();
        self.stdin.flush().unwrap();
    }

    fn request(&mut self, method: &str, params: Value) -> Value {
        let id = self.next_id;
        self.next_id += 1;
        let msg = json!({
            "jsonrpc": "2.0",
            "id": id,
            "method": method,
            "params": params,
        });
        let line = serde_json::to_string(&msg).unwrap();
        writeln!(self.stdin, "{line}").unwrap();
        self.stdin.flush().unwrap();

        loop {
            let mut resp_line = String::new();
            let n = self.stdout.read_line(&mut resp_line).unwrap();
            assert!(n > 0, "owedit-mcp closed stdout unexpectedly");
            let trimmed = resp_line.trim();
            if trimmed.is_empty() {
                continue;
            }
            let val: Value = serde_json::from_str(trimmed)
                .unwrap_or_else(|e| panic!("invalid JSON-RPC response {trimmed:?}: {e}"));
            // Ignore any server-initiated notifications without id
            if val.get("id").and_then(|v| v.as_u64()) == Some(id) {
                return val;
            }
        }
    }

    fn call_tool_json(&mut self, name: &str, arguments: Value) -> Value {
        let resp = self.request(
            "tools/call",
            json!({
                "name": name,
                "arguments": arguments,
            }),
        );
        assert!(
            resp.get("error").is_none(),
            "tool {name} returned JSON-RPC error: {resp}"
        );
        let result = &resp["result"];
        assert_ne!(
            result.get("isError").and_then(|v| v.as_bool()),
            Some(true),
            "tool {name} returned isError=true: {result}"
        );
        if let Some(structured) = result.get("structuredContent") {
            return structured.clone();
        }
        let text = result["content"][0]["text"]
            .as_str()
            .expect("tool content text");
        serde_json::from_str(text).expect("tool JSON content")
    }
}

impl Drop for McpClient {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

#[test]
fn live_mcp_stdio_initialize_list_and_call_all_tools() {
    let dir = tempdir().unwrap();
    let base_mis = dir.path().join("base.mis");
    let patched_mis = dir.path().join("patched.mis");
    let map_png = dir.path().join("preview.png");
    let export_json_path = dir.path().join("exported.json");

    let mission = Mission::empty_v19("MCP Live Mission", "mik01.dpc");
    let base_bytes = mission.to_bytes().unwrap();
    let base_sha = sha256_hex(&base_bytes);
    std::fs::write(&base_mis, &base_bytes).unwrap();

    let mut client = McpClient::spawn();

    // 1. initialize
    let init = client.request(
        "initialize",
        json!({
            "protocolVersion": "2025-11-25",
            "capabilities": {},
            "clientInfo": { "name": "owedit-mcp-e2e-test", "version": "0.1.0" }
        }),
    );
    assert!(init.get("error").is_none(), "init error: {init}");
    assert_eq!(
        init["result"]["serverInfo"]["name"].as_str(),
        Some("owedit-mcp")
    );
    assert!(init["result"]["capabilities"]["tools"].is_object());

    // 2. notifications/initialized
    client.send_notification("notifications/initialized", None);

    // 3. tools/list
    let list = client.request("tools/list", json!({}));
    assert!(list.get("error").is_none(), "tools/list error: {list}");
    let tools = list["result"]["tools"].as_array().expect("tools array");
    let names: Vec<&str> = tools
        .iter()
        .filter_map(|t| t["name"].as_str())
        .collect();
    for expected in [
        "inspect_mission",
        "validate_mission",
        "get_schemas",
        "plan_patch",
        "apply_patch",
        "diff_missions",
        "render_map",
        "export_mission_json",
        "pack_ff",
        "unpack_ff",
    ] {
        assert!(
            names.contains(&expected),
            "tools/list missing {expected}; got {names:?}"
        );
    }
    let apply_tool = tools
        .iter()
        .find(|t| t["name"].as_str() == Some("apply_patch"))
        .unwrap();
    let apply_schema_str = serde_json::to_string(&apply_tool["inputSchema"]).unwrap();
    for op_name in ALL_OP_NAMES {
        assert!(
            apply_schema_str.contains(op_name),
            "apply_patch inputSchema missing MissionOp variant {op_name}"
        );
    }

    // 4. get_schemas
    let schemas_res = client.call_tool_json("get_schemas", json!({}));
    assert_eq!(
        schemas_res["schemas"]["MissionOp"]["$schema"].as_str(),
        Some("https://json-schema.org/draft/2020-12/schema")
    );
    assert_eq!(
        schemas_res["all_op_names"].as_array().unwrap().len(),
        ALL_OP_NAMES.len()
    );

    // 5. inspect_mission & validate_mission
    let inspect_res = client.call_tool_json(
        "inspect_mission",
        json!({ "mission_path": base_mis.to_str().unwrap() }),
    );
    assert_eq!(inspect_res["input"]["sha256"].as_str(), Some(base_sha.as_str()));
    assert_eq!(inspect_res["validation"]["ok"].as_bool(), Some(true));

    let val_res = client.call_tool_json(
        "validate_mission",
        json!({ "mission_path": base_mis.to_str().unwrap() }),
    );
    assert_eq!(val_res["ok"].as_bool(), Some(true));
    assert_eq!(val_res["roundtrip_verified"].as_bool(), Some(true));

    // 6. plan_patch
    let patch = json!({
        "description": "Add squad, nav point, pickup, trigger, action, and fog",
        "ops": [
            {
                "op": "place_unit",
                "name": "AlphaLead",
                "unit_file": "Laborer.dpc",
                "type": 1020,
                "side": 0,
                "pos": [100, 200, 0],
                "flags": 33
            },
            {
                "op": "place_nav_point",
                "label": "DropZone",
                "pos": [300, 400, 0]
            },
            {
                "op": "place_pickup",
                "item": 2600,
                "pos": [200, 300, 0]
            },
            {
                "op": "add_trigger",
                "label": "t_arrive",
                "kind": 1,
                "params": [0, 4, 0, 0]
            },
            {
                "op": "add_action",
                "label": "a_win",
                "trigger": 0,
                "kind": 0,
                "params": [0, 0, 0, 0]
            },
            {
                "op": "set_fog",
                "fog_on": true,
                "fog_range": 1800,
                "fog_rgb": [24, 32, 48]
            }
        ]
    });

    let plan_res = client.call_tool_json(
        "plan_patch",
        json!({
            "input_path": base_mis.to_str().unwrap(),
            "patch": patch,
        }),
    );
    assert_eq!(plan_res["can_apply"].as_bool(), Some(true));
    assert_eq!(plan_res["ops_applied"].as_u64(), Some(6));
    let preview_sha = plan_res["preview_output_sha256"].as_str().unwrap().to_string();

    // 7. apply_patch overwrite refusal (direct, nonexistent parent .., and Unix hardlink)
    let sneaky = dir.path().join("nonexistent_mcp").join("..").join("base.mis");
    let mut bad_targets = vec![base_mis.clone(), sneaky];
    #[cfg(unix)]
    {
        let hard = dir.path().join("base_mcp_hardlink.mis");
        std::fs::hard_link(&base_mis, &hard).unwrap();
        bad_targets.push(hard);
    }
    for bad_out in bad_targets {
        let bad_resp = client.request(
            "tools/call",
            json!({
                "name": "apply_patch",
                "arguments": {
                    "input_path": base_mis.to_str().unwrap(),
                    "output_path": bad_out.to_str().unwrap(),
                    "patch": patch,
                }
            }),
        );
        let refused = bad_resp.get("error").is_some()
            || bad_resp["result"].get("isError").and_then(|v| v.as_bool()) == Some(true);
        assert!(
            refused,
            "expected overwrite refusal for {}, got: {bad_resp}",
            bad_out.display()
        );
        assert_eq!(sha256_hex(&std::fs::read(&base_mis).unwrap()), base_sha);
    }

    // 8. apply_patch positive test
    let apply_res = client.call_tool_json(
        "apply_patch",
        json!({
            "input_path": base_mis.to_str().unwrap(),
            "output_path": patched_mis.to_str().unwrap(),
            "patch": patch,
        }),
    );
    assert_eq!(apply_res["input"]["sha256"].as_str(), Some(base_sha.as_str()));
    assert_eq!(apply_res["output"]["sha256"].as_str(), Some(preview_sha.as_str()));
    assert_eq!(
        sha256_hex(&std::fs::read(&patched_mis).unwrap()),
        preview_sha
    );

    // 9. diff_missions
    let diff_res = client.call_tool_json(
        "diff_missions",
        json!({
            "before_path": base_mis.to_str().unwrap(),
            "after_path": patched_mis.to_str().unwrap(),
        }),
    );
    assert_eq!(diff_res["diff"]["counts_after"]["units"].as_u64(), Some(1));
    assert_eq!(diff_res["diff"]["counts_after"]["pickups"].as_u64(), Some(1));
    assert_eq!(diff_res["diff"]["counts_after"]["triggers"].as_u64(), Some(1));

    // 10. render_map with patch overlay + file receipt + base64
    let map_res = client.call_tool_json(
        "render_map",
        json!({
            "mission_path": base_mis.to_str().unwrap(),
            "output_path": map_png.to_str().unwrap(),
            "width": 320,
            "height": 240,
            "patch": patch,
            "include_base64": true,
        }),
    );
    assert_eq!(map_res["patch_overlay"].as_bool(), Some(true));
    let disk_png = std::fs::read(&map_png).unwrap();
    assert!(disk_png.starts_with(b"\x89PNG\r\n\x1a\n"));
    assert_eq!(
        map_res["output"]["sha256"].as_str(),
        Some(sha256_hex(&disk_png).as_str())
    );
    let decoded_b64 = BASE64_STANDARD
        .decode(map_res["png_base64"].as_str().unwrap())
        .unwrap();
    assert_eq!(decoded_b64, disk_png);

    // 11. export_mission_json
    let exp_res = client.call_tool_json(
        "export_mission_json",
        json!({
            "mission_path": patched_mis.to_str().unwrap(),
            "output_path": export_json_path.to_str().unwrap(),
        }),
    );
    assert!(exp_res["output"]["bytes"].as_u64().unwrap() > 100);
    let parsed_export: Mission =
        serde_json::from_slice(&std::fs::read(&export_json_path).unwrap()).unwrap();
    assert_eq!(parsed_export.body.units.len(), 1);

    // 12. pack_ff + unpack_ff
    let ff_src = dir.path().join("ff_in");
    let ff_out = dir.path().join("test.ff");
    let ff_unpack = dir.path().join("ff_out");
    std::fs::create_dir_all(&ff_src).unwrap();
    std::fs::write(ff_src.join("beta.dat"), b"hello beta").unwrap();
    std::fs::write(ff_src.join("Alpha.dat"), b"hello alpha").unwrap();

    // pack_ff must refuse overwriting an input file inside an input directory
    let bad_pack = client.request(
        "tools/call",
        json!({
            "name": "pack_ff",
            "arguments": {
                "output_path": ff_src.join("Alpha.dat").to_str().unwrap(),
                "input_paths": [ff_src.to_str().unwrap()],
            }
        }),
    );
    let pack_refused = bad_pack.get("error").is_some()
        || bad_pack["result"].get("isError").and_then(|v| v.as_bool()) == Some(true);
    assert!(pack_refused, "expected pack_ff overwrite refusal, got: {bad_pack}");
    assert_eq!(
        std::fs::read(ff_src.join("Alpha.dat")).unwrap(),
        b"hello alpha"
    );

    let pack_res = client.call_tool_json(
        "pack_ff",
        json!({
            "output_path": ff_out.to_str().unwrap(),
            "input_paths": [ff_src.to_str().unwrap()],
        }),
    );
    assert_eq!(pack_res["entry_count"].as_u64(), Some(2));
    assert_eq!(pack_res["entries"], json!(["Alpha.dat", "beta.dat"]));

    let unpack_res = client.call_tool_json(
        "unpack_ff",
        json!({
            "archive_path": ff_out.to_str().unwrap(),
            "output_dir": ff_unpack.to_str().unwrap(),
        }),
    );
    assert_eq!(unpack_res["file_count"].as_u64(), Some(2));
    assert_eq!(
        std::fs::read(ff_unpack.join("Alpha.dat")).unwrap(),
        b"hello alpha"
    );
}
