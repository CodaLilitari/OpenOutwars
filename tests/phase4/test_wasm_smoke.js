#!/usr/bin/env node
'use strict';

/* OpenOutwars Phase 4: Emscripten WebAssembly + WebGL 2 Node.js Smoke Test.
 *
 * Verifies:
 *   1. Compiled openoutwars.js + openoutwars.wasm loads cleanly in Node.js
 *   2. Exports all ow_wasm_* entrypoints cleanly
 *   3. Mounts a synthetic .MIS in Emscripten MEMFS, runs non-blocking ow_wasm_step,
 *      reaches victory (result=4), and produces identical state_hash on re-run
 *   4. When OW_TEST_GAME_DIR is set (read-only), mounts real Mik01.mis + mik01.dpc
 *      + mik01.tpc + mik01.gpc + mik01.rpc into MEMFS, executes the Mik01 walk-to-Charlie
 *      replay in WebAssembly, and verifies standalone victory (result=4) + deterministic hash!
 */

const fs = require('fs');
const path = require('path');

function assert(cond, msg) {
  if (!cond) {
    console.error('FAIL:', msg);
    process.exit(1);
  }
}

function buildSyntheticMis() {
  const chunks = [];
  const u8 = (v) => chunks.push(Buffer.from([v & 0xff]));
  const u16 = (v) => { const b = Buffer.alloc(2); b.writeUInt16LE(v & 0xffff); chunks.push(b); };
  const i32 = (v) => { const b = Buffer.alloc(4); b.writeInt32LE(v | 0); chunks.push(b); };
  const pstr = (s) => { const b = Buffer.from(s, 'latin1'); u8(b.length); chunks.push(b); };
  const zeros = (n) => chunks.push(Buffer.alloc(n));

  pstr('Mission Builder v1.9');
  pstr('WASM Synth');
  i32(0);
  pstr('WasmOp');
  i32(4); i32(0); u8(0x1f); i32(1);
  i32(-1); i32(-1); i32(-1);
  i32(1);
  for (let i = 0; i < 5; i++) i32(0);
  pstr('synth.dpc'); u16(1); i32(0); zeros(12);
  i32(0); i32(0); i32(0);
  i32(2000); i32(2000); i32(0);
  for (let i = 0; i < 6; i++) { i32(i % 2 === 0 ? 32000 : -32000); i32(0); }
  zeros(48);
  pstr(''); pstr(''); pstr(''); pstr('');
  zeros(32);
  i32(2000); i32(2000); i32(0); i32(0); pstr('');
  zeros(12);
  pstr('WASM Ready'); pstr(''); pstr(''); pstr(''); pstr('');
  i32(0); i32(0);
  i32(1); pstr('Goal'); i32(1); i32(0); i32(4); i32(0); i32(0);
  i32(1); pstr('Win');  i32(0); i32(6); i32(0); i32(0); i32(0); i32(0);
  i32(1); pstr('N0');   i32(0); i32(50); i32(0); i32(15); i32(20); u8(0);
  i32(0);
  i32(1); pstr('Pilot'); i32(1); i32(5); pstr('inf_ma.dpc'); u16(100); i32(0);
  i32(0); i32(0); i32(0); i32(0); i32(0); i32(0);
  i32(0); u8(0x21); zeros(8);
  // 1 order: Patrol & Evade over a point list holding N0, so N0 is in the
  // player's area list (player_spawn_finalize 0x482940), as in real missions
  i32(1);
  i32(-1); i32(0); i32(3); i32(1); i32(0); zeros(28);
  i32(0);
  return Buffer.concat(chunks);
}

function ensureDir(FS, dirPath) {
  const parts = dirPath.split('/').filter(Boolean);
  let cur = '';
  for (const p of parts) {
    cur += '/' + p;
    try { FS.mkdir(cur); } catch (e) {}
  }
}

async function main() {
  const wasmJsPath = process.argv[2];
  assert(wasmJsPath && fs.existsSync(wasmJsPath), `Missing built openoutwars.js path (got: ${wasmJsPath})`);

  const createOpenOutwars = require(path.resolve(wasmJsPath));
  const mod = await createOpenOutwars();
  assert(mod && typeof mod._ow_wasm_init === 'function', 'ow_wasm_init export missing');
  assert(typeof mod._ow_wasm_step === 'function', 'ow_wasm_step export missing');
  assert(typeof mod._ow_wasm_load_mission === 'function', 'ow_wasm_load_mission export missing');
  assert(typeof mod._ow_wasm_set_visual_mode === 'function', 'ow_wasm_set_visual_mode export missing');
  assert(typeof mod._ow_wasm_read_state_json === 'function', 'ow_wasm_read_state_json export missing');
  assert(typeof mod._ow_wasm_net_connect === 'function', 'ow_wasm_net_connect export missing');
  assert(typeof mod._ow_wasm_get_version === 'function', 'ow_wasm_get_version export missing');
  assert(typeof mod._ow_wasm_updater_evaluate_release_json === 'function', 'ow_wasm_updater_evaluate_release_json export missing');

  /* 0. Updater version & release-JSON evaluation check in WASM */
  const clientVer = mod.UTF8ToString(mod._ow_wasm_get_version());
  assert(/^\d+\.\d+\.\d+/.test(clientVer), `unexpected WASM client version: ${clientVer}`);
  const sampleRelease = JSON.stringify({
    tag_name: 'v9.9.9',
    draft: false,
    prerelease: false,
    html_url: 'https://github.com/CodaLilitari/OpenOutwars/releases/tag/v9.9.9',
    assets: []
  });
  const updSummary = JSON.parse(mod.ccall('ow_wasm_updater_evaluate_release_json', 'string',
    ['string', 'number'], [sampleRelease, 0]));
  assert(updSummary.ok === true && updSummary.available === true && updSummary.tag === 'v9.9.9',
    `unexpected WASM updater summary: ${JSON.stringify(updSummary)}`);
  const evilRelease = JSON.stringify({
    tag_name: 'v9.9.9',
    draft: false,
    prerelease: false,
    html_url: 'https://evil.example/phish',
    assets: []
  });
  const evilSummary = JSON.parse(mod.ccall('ow_wasm_updater_evaluate_release_json', 'string',
    ['string', 'number'], [evilRelease, 0]));
  assert(evilSummary.ok === false && evilSummary.error === 'security_rejected',
    `expected security_rejected for evil URL in WASM, got: ${JSON.stringify(evilSummary)}`);

  /* 1. Synthetic MEMFS test */
  const FS = mod.FS;
  ensureDir(FS, '/synth/misn');
  FS.writeFile('/synth/misn/wasm_synth.mis', buildSyntheticMis());

  let rc = mod.ccall('ow_wasm_init', 'number', ['string', 'number', 'number', 'number', 'number'],
                     ['/synth', 1, 1, 640, 480]);
  assert(rc === 0, `ow_wasm_init(/synth) failed: ${rc}`);

  rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], ['wasm_synth', 77]);
  assert(rc === 0, `ow_wasm_load_mission(wasm_synth) failed: ${rc}`);

  /* Regression: multiple ow_wasm_set_input calls accumulate mouse deltas before step */
  mod._ow_wasm_set_input(0, 10.0, 0.0);
  mod._ow_wasm_set_input(0, 15.0, 0.0);
  assert(mod._ow_wasm_step(33) === 0, 'ow_wasm_step mouse accum failed');
  const yawAfter = JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json())).player.angles[0];
  assert(Math.abs(yawAfter - (25.0 * 360 / 2048)) < 0.05, `expected accumulated yaw=4.39, got ${yawAfter}`);

  /* Regression: Classic Software visual mode (0) succeeds cleanly */
  assert(mod._ow_wasm_set_visual_mode(0, 640, 480) === 0, 'Classic Software visual mode (0) failed');

  /* Reload clean synthetic mission for victory check */
  rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], ['wasm_synth', 77]);
  assert(rc === 0, `ow_wasm_load_mission(wasm_synth) #2 failed: ${rc}`);

  mod._ow_wasm_set_input(1, 0.0, 0.0); /* OW_SIM_ACT_FORWARD */
  for (let i = 0; i < 80; i++) {
    assert(mod._ow_wasm_step(33) === 0, 'ow_wasm_step failed');
  }
  const synthState = JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json()));
  assert(synthState.mission_result === 4, `expected synthetic victory result=4, got ${synthState.mission_result}`);
  assert(synthState.victory === true, 'expected synthetic victory=true');

  /* The same way by the key that the page sends */
  rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], ['wasm_synth', 77]);
  assert(rc === 0, `ow_wasm_load_mission(wasm_synth) #3 failed: ${rc}`);
  mod._ow_wasm_set_input(0, 0.0, 0.0);
  mod._ow_wasm_set_key(0x11, 1); /* W */
  for (let i = 0; i < 80; i++) {
    assert(mod._ow_wasm_step(33) === 0, 'ow_wasm_step with a key failed');
  }
  mod._ow_wasm_set_key(0x11, 0);
  const keyState = JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json()));
  assert(keyState.state_hash === synthState.state_hash,
    `the key W went another way than its action: ${JSON.stringify(keyState.player.pos)}`);

  /* The mouse's buttons do what a key does, and so does a notch of its wheel, once */
  const hashAfter = (press) => {
    rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], ['wasm_synth', 77]);
    assert(rc === 0, `ow_wasm_load_mission(wasm_synth) #4 failed: ${rc}`);
    for (let i = 0; i < 12; i++) {
      press(i);
      assert(mod._ow_wasm_step(33) === 0, 'ow_wasm_step with a mouse failed');
    }
    return JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json())).state_hash;
  };
  const still = hashAfter(() => {});
  const fired = hashAfter((i) => mod._ow_wasm_set_key(0x1D, i < 6 ? 1 : 0)); /* Ctrl */
  assert(fired !== still, 'Ctrl did nothing');
  assert(fired === hashAfter((i) => mod._ow_wasm_set_mouse(i < 6 ? 1 : 0, 0)), 'the left button does not fire as Ctrl does');
  const changed = hashAfter((i) => mod._ow_wasm_set_key(0x34, i === 2 ? 1 : 0)); /* the full stop */
  assert(changed !== still, 'the key for the next weapon did nothing');
  assert(changed === hashAfter((i) => mod._ow_wasm_set_mouse(0, i === 2 ? -1 : 0)), 'a notch of the wheel is another weapon');
  console.log(`PASS wasm_synthetic: tick=${synthState.tick} result=${synthState.mission_result} hash=${synthState.state_hash}`);

  /* Verify WebRTC browser transport returns OW_NET_ERR_UNSUPPORTED (-3) cleanly in headless Node */
  const netRc = mod.ccall('ow_wasm_net_connect', 'number', ['string', 'string', 'string'],
                          ['http://127.0.0.1:27916', 'Vespera', '']);
  assert(netRc === -3 || netRc === -1, `unexpected headless netRc=${netRc}`);
  const net = JSON.parse(mod.UTF8ToString(mod._ow_wasm_net_json()));
  assert(net.session && net.session.role === 'offline' && net.session.state === 'none',
    `expected no session, got ${JSON.stringify(net)}`);
  assert(mod._ow_wasm_net_ready(1) === -2, 'nobody can be ready without a room');
  assert(mod.ccall('ow_wasm_net_say', 'number', ['string', 'number'], ['Hello', 0]) === -2, 'nor talk');
  assert(mod.ccall('ow_wasm_write', 'number', ['string'], ['x']) === 0, 'nor write where there are no menus');
  mod._ow_wasm_net_disconnect();

  /* 2. Real GOG Mik01 test in WASM MEMFS (strictly read-only!) */
  const gameDir = process.env.OW_TEST_GAME_DIR;
  if (gameDir && fs.existsSync(path.join(gameDir, 'misn', 'Mik01.mis'))) {
    ensureDir(FS, '/gog/misn');
    ensureDir(FS, '/gog/structs');
    const filesToMount = [
      ['misn/Mik01.mis', '/gog/misn/Mik01.mis'],
      ['structs/mik01.dpc', '/gog/structs/mik01.dpc'],
      ['structs/mik01.tpc', '/gog/structs/mik01.tpc'],
      ['structs/mik01.gpc', '/gog/structs/mik01.gpc'],
      ['structs/mik01.rpc', '/gog/structs/mik01.rpc'],
      ['outwars.mml', '/gog/outwars.mml'],
      ['owres.dll', '/gog/owres.dll'],
    ];
    let hasOwres = false;
    for (const [rel, dst] of filesToMount) {
      const src = path.join(gameDir, rel);
      if (fs.existsSync(src)) {
        FS.writeFile(dst, fs.readFileSync(src));
        if (rel === 'owres.dll') hasOwres = true;
      }
    }

    rc = mod.ccall('ow_wasm_init', 'number', ['string', 'number', 'number', 'number', 'number'],
                   ['/gog', 1, 1, 640, 480]);
    assert(rc === 0, `ow_wasm_init(/gog) failed: ${rc}`);
    rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], ['Mik01', 42]);
    assert(rc === 0, `ow_wasm_load_mission(Mik01) failed: ${rc}`);

    const csv = 'frame,actions_hex,mouse_dx,mouse_dy,dt_ms\n0,0x01,827,0,33\n160,0x01,-316,0,33\n161,0x01,0.0,0.0,33\n1320,0x01,512,0,33\n1321,0x01,0.0,0.0,33\n1800,0x00,0.0,0.0,33\n';
    const res1 = mod.ccall('ow_wasm_run_replay_csv', 'number', ['string', 'number', 'number'], [csv, 42, 33]);
    assert(res1 === 4, `WASM Mik01 replay expected result=4, got ${res1}`);
    const st1 = JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json()));
    if (hasOwres) {
      assert(Array.isArray(st1.text_log) && st1.text_log.length > 0, 'WASM Mik01 expected non-empty text_log');
      for (const line of st1.text_log) {
        assert(!line.includes('[RES#'), `WASM Mik01 unresolved resource string: ${line}`);
      }
    }

    const res2 = mod.ccall('ow_wasm_run_replay_csv', 'number', ['string', 'number', 'number'], [csv, 42, 33]);
    assert(res2 === 4, `WASM Mik01 replay #2 expected result=4, got ${res2}`);
    const st2 = JSON.parse(mod.UTF8ToString(mod._ow_wasm_read_state_json()));
    assert(st1.state_hash === st2.state_hash, `WASM Mik01 hash mismatch: ${st1.state_hash} vs ${st2.state_hash}`);

    console.log(`PASS wasm_real_mik01: frames=${st1.tick} pos=(${st1.player.pos.join(',')}) result=${st1.mission_result} hash=${st1.state_hash}`);
  } else {
    console.log('SKIP wasm_real_mik01 (OW_TEST_GAME_DIR unset)');
  }

  mod._ow_wasm_shutdown();
  console.log('ALL WASM SMOKE CHECKS PASSED');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
