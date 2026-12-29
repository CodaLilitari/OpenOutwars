#!/usr/bin/env node
'use strict';

/* OpenOutwars Stage 2 Track 4: Automated Cross-Client & Dogfood E2E Suite.
 *
 * Strictly zero external npm packages (uses Node v22 built-in fetch, http, net,
 * crypto, child_process, WebSocket + headless /usr/bin/google-chrome CDP).
 *
 * Verifies all 4 live end-to-end workflows:
 *   (a) Custom .MIS Modding -> Outwars Dropzone -> openoutwars:
 *       owedit-agent patches a .MIS -> uploads dropzone_dogfood.mis to live ow-lobby ->
 *       verifies listing + download + SHA-256 -> runs openoutwars --headless on it.
 *   (b) A network game between the native openoutwars and headless Chrome with the WASM
 *       build, via Outwars Dropzone:
 *       the native one hosts through the Dropzone WebRTC relay -> headless Chrome loads
 *       web/index.html + openoutwars.{js,wasm} and mounts assets in MEMFS, but not the
 *       mission -> goes into the waiting room by RTCPeerConnection ("ow-rel" + "ow-unrel")
 *       -> brings the mission from the Dropzone by itself -> is ready, the host launches ->
 *       walks, sees the host in his place, and talks.
 *   (c) blender-outwars Custom Asset Audit & glTF (.glb) Export:
 *       runs /root/blender-outwars against read-only GOG scout_ma.dpc + mwalk1.mc ->
 *       confirms 0 audit errors + animated .glb export + SHA-256 receipt.
 *   (d) Optional Native Windows RTX 5070 Ti Live Visual Check:
 *       runs openoutwars.exe GL3 + SDL3 GPU D3D12 --capture-png when invoked on Windows
 *       (or --windows-visual), otherwise documents exact Windows command cleanly.
 */

import crypto from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const REPO_ROOT = path.resolve(__dirname, '..', '..');

function fail(msg) {
  console.error('DOGFOOD E2E FAIL:', msg);
  process.exit(1);
}

function assert(cond, msg) {
  if (!cond) fail(msg);
}

function sha256Hex(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex');
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function findFreePort() {
  return new Promise((resolve, reject) => {
    const srv = net.createServer();
    srv.unref();
    srv.on('error', reject);
    srv.listen(0, '127.0.0.1', () => {
      const addr = srv.address();
      const port = typeof addr === 'object' && addr ? addr.port : 0;
      srv.close(() => resolve(port));
    });
  });
}

function firstExisting(candidates) {
  for (const c of candidates) {
    if (c && fs.existsSync(c)) return c;
  }
  return null;
}

function buildSyntheticMisV19() {
  const chunks = [];
  const u8 = (v) => chunks.push(Buffer.from([v & 0xff]));
  const u16 = (v) => { const b = Buffer.alloc(2); b.writeUInt16LE(v & 0xffff); chunks.push(b); };
  const i32 = (v) => { const b = Buffer.alloc(4); b.writeInt32LE(v | 0); chunks.push(b); };
  const pstr = (s) => { const b = Buffer.from(s, 'latin1'); u8(b.length); chunks.push(b); };
  const zeros = (n) => chunks.push(Buffer.alloc(n));

  pstr('Mission Builder v1.9');
  pstr('Dropzone Dogfood Base');
  i32(1); /* multiplayer */
  pstr('DogfoodOp');
  i32(8); i32(0); u8(0x1f); i32(1);
  i32(-1); i32(-1); i32(-1);
  i32(1);
  for (let i = 0; i < 5; i++) i32(0);
  pstr('mik01.dpc'); u16(1); i32(0); zeros(12);
  i32(0);
  i32(1); pstr('scout_ma.dpc'); u16(100);
  i32(0);
  i32(2000); i32(2000); i32(0);
  for (let i = 0; i < 6; i++) { i32(i % 2 === 0 ? 32000 : -32000); i32(0); }
  zeros(48);
  pstr(''); pstr(''); pstr(''); pstr('');
  zeros(32);
  i32(2000); i32(2000); i32(0); i32(0); pstr('');
  zeros(12);
  pstr('Dropzone Ready'); pstr(''); pstr(''); pstr(''); pstr('');
  i32(0); /* flags */
  i32(0); /* counters */
  i32(0); /* triggers */
  i32(0); /* actions */
  i32(1); pstr('StartNav'); i32(0); i32(40); i32(0); i32(15); i32(20); u8(0);
  i32(0); /* objects */
  i32(8); /* where the players begin, of neither side */
  for (let i = 0; i < 8; i++) {
    pstr('Mark'); i32(1); i32(5); pstr('scout_ma.dpc'); u16(100); i32(2);
    i32(20 * i); i32(0); i32(0); i32(0); i32(0); i32(0);
    i32(0); u8(0x21); zeros(8); i32(0);
  }
  i32(0); /* pickups */
  return Buffer.concat(chunks);
}

/* ---------------------------------------------------------------------------
 * Minimal Native Node 22 WebSocket Chrome DevTools Protocol (CDP) Client
 * --------------------------------------------------------------------------- */

class CdpClient {
  constructor(wsUrl) {
    this.wsUrl = wsUrl;
    this.ws = null;
    this.nextId = 1;
    this.pending = new Map();
    this.consoleErrors = [];
    this.pageErrors = [];
  }

  async connect() {
    await new Promise((resolve, reject) => {
      const ws = new WebSocket(this.wsUrl);
      this.ws = ws;
      ws.addEventListener('open', () => resolve());
      ws.addEventListener('error', (ev) => reject(new Error('CDP WS error: ' + String(ev.message || ev))));
      ws.addEventListener('message', (ev) => {
        let msg;
        try {
          msg = JSON.parse(typeof ev.data === 'string' ? ev.data : Buffer.from(ev.data).toString('utf8'));
        } catch {
          return;
        }
        if (msg.id && this.pending.has(msg.id)) {
          const { resolve: res, reject: rej } = this.pending.get(msg.id);
          this.pending.delete(msg.id);
          if (msg.error) rej(new Error(msg.error.message || JSON.stringify(msg.error)));
          else res(msg.result);
        } else if (msg.method === 'Runtime.exceptionThrown') {
          const desc = msg.params?.exceptionDetails?.exception?.description ||
                       msg.params?.exceptionDetails?.text || 'exception';
          this.pageErrors.push(desc);
        } else if (msg.method === 'Runtime.consoleAPICalled' && msg.params?.type === 'error') {
          const txt = (msg.params.args || []).map((a) => a.value ?? a.description ?? '').join(' ');
          this.consoleErrors.push(txt);
        }
      });
    });
  }

  send(method, params = {}) {
    return new Promise((resolve, reject) => {
      const id = this.nextId++;
      this.pending.set(id, { resolve, reject });
      this.ws.send(JSON.stringify({ id, method, params }));
    });
  }

  async evalAsync(expression) {
    const res = await this.send('Runtime.evaluate', {
      expression,
      awaitPromise: true,
      returnByValue: true
    });
    if (res.exceptionDetails) {
      throw new Error('Browser eval exception: ' +
        (res.exceptionDetails.exception?.description || res.exceptionDetails.text));
    }
    return res.result ? res.result.value : undefined;
  }

  close() {
    if (this.ws) {
      try { this.ws.close(); } catch {}
      this.ws = null;
    }
  }
}

/* ---------------------------------------------------------------------------
 * Local HTTP Static Server for web/ + openoutwars.{js,wasm} + Test Mission
 * --------------------------------------------------------------------------- */

function startWebServer(webDir, wasmDir, extraAssets) {
  const mime = {
    '.html': 'text/html; charset=utf-8',
    '.js':   'application/javascript; charset=utf-8',
    '.css':  'text/css; charset=utf-8',
    '.wasm': 'application/wasm',
    '.json': 'application/json',
    '.svg':  'image/svg+xml'
  };

  return new Promise((resolve, reject) => {
    const server = http.createServer((req, res) => {
      const reqUrl = new URL(req.url || '/', 'http://127.0.0.1');
      const pathname = decodeURIComponent(reqUrl.pathname);

      if (pathname.startsWith('/test-assets/')) {
        const key = pathname.slice('/test-assets/'.length);
        if (extraAssets.has(key)) {
          const buf = extraAssets.get(key);
          res.writeHead(200, {
            'Content-Type': 'application/octet-stream',
            'Content-Length': String(buf.length),
            'Access-Control-Allow-Origin': '*'
          });
          res.end(buf);
          return;
        }
        res.writeHead(404);
        res.end('Not Found');
        return;
      }

      const rel = (pathname === '/' || pathname === '') ? 'index.html' : pathname.replace(/^\/+/, '');
      if (rel.includes('..')) {
        res.writeHead(403);
        res.end('Forbidden');
        return;
      }

      let filePath = path.join(wasmDir, rel);
      if (!fs.existsSync(filePath) || !fs.statSync(filePath).isFile()) {
        filePath = path.join(webDir, rel);
      }
      if (!fs.existsSync(filePath) || !fs.statSync(filePath).isFile()) {
        res.writeHead(404);
        res.end('Not Found: ' + rel);
        return;
      }
      const ext = path.extname(filePath).toLowerCase();
      const body = fs.readFileSync(filePath);
      res.writeHead(200, {
        'Content-Type': mime[ext] || 'application/octet-stream',
        'Content-Length': String(body.length),
        'Cache-Control': 'no-store'
      });
      res.end(body);
    });
    server.on('error', reject);
    server.listen(0, '127.0.0.1', () => {
      const addr = server.address();
      resolve({ server, port: addr.port });
    });
  });
}

async function waitForHttpOk(url, timeoutMs) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const r = await fetch(url);
      if (r.ok) return r;
    } catch {}
    await sleep(100);
  }
  throw new Error('Timed out waiting for ' + url);
}

async function runDogfood() {
  const args = new Set(process.argv.slice(2));
  const wantWindowsVisual = args.has('--windows-visual') || process.platform === 'win32';

  const buildBase = process.env.OW_BUILD_DIR || '/root/openoutwars-build/s2-mp';
  const gogDir = firstExisting([
    process.env.OW_TEST_GAME_DIR,
    '/mnt/c/Users/Andrei/OpenOutwars-work/outwars-gog'
  ]);
  const openoutwarsBin = firstExisting([
    process.env.OW_OPENOUTWARS_BIN,
    path.join(buildBase, 'gcc', 'openoutwars'),
    path.join(buildBase, 'clang', 'openoutwars'),
    path.join(buildBase, 'openoutwars')
  ]);
  const lobbyBin = firstExisting([
    process.env.OW_LOBBY_BIN,
    path.join(buildBase, 'cargo-lobby', 'release', 'ow-lobby'),
    path.join(buildBase, 'cargo-lobby', 'debug', 'ow-lobby'),
    path.join(REPO_ROOT, 'lobby', 'target', 'release', 'ow-lobby')
  ]);
  const oweditBin = firstExisting([
    process.env.OW_OWEDIT_BIN,
    path.join(buildBase, 'cargo-edit', 'release', 'owedit-agent'),
    path.join(buildBase, 'cargo-edit', 'debug', 'owedit-agent'),
    path.join(REPO_ROOT, 'target', 'release', 'owedit-agent')
  ]);
  const wasmDir = firstExisting([
    process.env.OW_WASM_DIR,
    path.join(buildBase, 'wasm')
  ]);
  const chromeBin = firstExisting([
    process.env.OW_CHROME_BIN,
    '/usr/bin/google-chrome',
    '/usr/bin/chromium',
    '/usr/bin/chromium-browser'
  ]);
  const blenderRepo = firstExisting([
    process.env.OW_BLENDER_OUTWARS_DIR,
    '/root/blender-outwars'
  ]);

  assert(openoutwarsBin, 'openoutwars binary not found (set OW_OPENOUTWARS_BIN)');
  assert(lobbyBin, 'ow-lobby binary not found (set OW_LOBBY_BIN)');
  assert(oweditBin, 'owedit-agent binary not found (set OW_OWEDIT_BIN)');
  assert(wasmDir && fs.existsSync(path.join(wasmDir, 'openoutwars.js')) &&
         fs.existsSync(path.join(wasmDir, 'openoutwars.wasm')),
         'WASM openoutwars.{js,wasm} not found (set OW_WASM_DIR)');
  assert(chromeBin, 'Headless Chrome binary not found (set OW_CHROME_BIN)');

  const tmpRoot = fs.mkdtempSync(path.join(os.tmpdir(), 'ow-dogfood-e2e-'));
  const spawned = [];
  let webServer = null;
  let cdp = null;

  const cleanup = () => {
    if (cdp) {
      try { cdp.send('Browser.close').catch(() => {}); } catch {}
      try { cdp.close(); } catch {}
      cdp = null;
    }
    if (webServer) { try { webServer.close(); } catch {} webServer = null; }
    for (const p of spawned) {
      if (p && p.exitCode === null && !p.killed) {
        try { p.kill('SIGTERM'); } catch {}
      }
    }
    try { fs.rmSync(tmpRoot, { recursive: true, force: true }); } catch {}
  };
  process.on('SIGINT', () => { cleanup(); process.exit(130); });
  process.on('SIGTERM', () => { cleanup(); process.exit(143); });

  const receipts = {};

  try {
    /* =======================================================================
     * Start Live Outwars Dropzone (ow-lobby)
     * ======================================================================= */
    const lobbyPort = await findFreePort();
    const lobbyUrl = `http://127.0.0.1:${lobbyPort}`;
    const lobbyDataDir = path.join(tmpRoot, 'lobby-data');
    fs.mkdirSync(lobbyDataDir, { recursive: true });

    const lobbyProc = spawn(lobbyBin, [
      '--bind', '127.0.0.1',
      '--port', String(lobbyPort),
      '--data-dir', lobbyDataDir,
      '--ice-servers', '',
      '--offer-timeout-ms', '10000'
    ], { stdio: ['ignore', 'pipe', 'pipe'] });
    spawned.push(lobbyProc);
    let lobbyStderr = '';
    lobbyProc.stderr.on('data', (d) => { lobbyStderr += d.toString(); });

    await waitForHttpOk(`${lobbyUrl}/api/v1/health`, 8000);
    console.log(`[dogfood] Outwars Dropzone live at ${lobbyUrl}`);

    /* =======================================================================
     * Workflow (a): Custom .MIS Modding -> Dropzone -> openoutwars --headless
     * ======================================================================= */
    console.log('[dogfood] (a) Running owedit-agent -> Dropzone -> openoutwars...');
    const baseMisPath = (gogDir && fs.existsSync(path.join(gogDir, 'netmisn', 'mikhal1m.mis')))
      ? path.join(gogDir, 'netmisn', 'mikhal1m.mis')
      : path.join(tmpRoot, 'base_dogfood.mis');
    if (!fs.existsSync(baseMisPath)) {
      fs.writeFileSync(baseMisPath, buildSyntheticMisV19());
    }

    const patchPath = path.join(tmpRoot, 'dogfood_patch.json');
    const patchedMisPath = path.join(tmpRoot, 'dropzone_dogfood.mis');
    fs.writeFileSync(patchPath, JSON.stringify({
      description: 'Stage 2 Track 4 Dogfood Custom Arena Patch',
      ops: [
        {
          op: 'place_nav_point',
          label: 'DropzoneBeacon',
          pos: [120, 240, 10],
          acceptance_radius: 15,
          deviation_radius: 20,
          flags: 0
        },
        {
          op: 'set_mission_params',
          title: 'Dropzone Dogfood Arena'
        }
      ]
    }, null, 2));

    const applyArgs = ['apply', baseMisPath, '--patch', patchPath, '--out', patchedMisPath];
    if (gogDir) applyArgs.push('--game-dir', gogDir);
    const applyRes = spawnSync(oweditBin, applyArgs, { encoding: 'utf8' });
    assert(applyRes.status === 0, `owedit-agent apply failed: ${applyRes.stderr || applyRes.stdout}`);
    assert(fs.existsSync(patchedMisPath), 'patched dropzone_dogfood.mis missing');

    const valArgs = ['validate', patchedMisPath];
    if (gogDir) valArgs.push('--game-dir', gogDir);
    const valRes = spawnSync(oweditBin, valArgs, { encoding: 'utf8' });
    assert(valRes.status === 0, `owedit-agent validate failed: ${valRes.stderr || valRes.stdout}`);

    const patchedBytes = fs.readFileSync(patchedMisPath);
    const patchedSha = sha256Hex(patchedBytes);

    /* Upload custom .MIS to live Dropzone */
    const upResp = await fetch(`${lobbyUrl}/api/v1/missions/dropzone_dogfood.mis?uploader=Vespera`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/octet-stream' },
      body: patchedBytes
    });
    const upText = await upResp.text();
    assert(upResp.status === 201 || upResp.status === 200,
           `Dropzone upload failed: HTTP ${upResp.status} ${upText}`);
    const upMeta = JSON.parse(upText);
    assert(upMeta.sha256 === patchedSha, `Upload SHA mismatch: ${upMeta.sha256} vs ${patchedSha}`);

    /* Verify listing & download + SHA-256 receipt */
    const listResp = await fetch(`${lobbyUrl}/api/v1/missions`);
    assert(listResp.ok, 'GET /api/v1/missions failed');
    const listJson = await listResp.json();
    assert(listJson.missions.some((m) => m.name === 'dropzone_dogfood.mis' && m.sha256 === patchedSha),
           'dropzone_dogfood.mis missing from /api/v1/missions');

    const dlResp = await fetch(`${lobbyUrl}/mission/dropzone_dogfood.mis`);
    assert(dlResp.ok, `GET /mission/dropzone_dogfood.mis failed: ${dlResp.status}`);
    const hdrSha = dlResp.headers.get('x-mission-sha256');
    const dlBytes = Buffer.from(await dlResp.arrayBuffer());
    const dlSha = sha256Hex(dlBytes);
    assert(dlSha === patchedSha, `Download SHA mismatch: ${dlSha} vs ${patchedSha}`);
    assert(!hdrSha || hdrSha === patchedSha, `X-Mission-Sha256 mismatch: ${hdrSha}`);

    const dlMisPath = path.join(tmpRoot, 'downloaded_dogfood.mis');
    fs.writeFileSync(dlMisPath, dlBytes);

    /* Run openoutwars --headless on the downloaded custom .MIS */
    const hlArgs = ['--headless', '--mission-file', dlMisPath, '--frames', '60', '--print-state'];
    if (gogDir) hlArgs.push('--game-dir', gogDir);
    const hlRes = spawnSync(openoutwarsBin, hlArgs, {
      encoding: 'utf8',
      env: { ...process.env, SDL_VIDEODRIVER: 'offscreen', SDL_AUDIODRIVER: 'dummy' }
    });
    assert(hlRes.status === 0, `openoutwars --headless failed: ${hlRes.stderr || hlRes.stdout}`);
    const stateLine = hlRes.stdout.split('\n').find((l) => l.trim().startsWith('{'));
    assert(stateLine, `No JSON state in openoutwars stdout: ${hlRes.stdout}`);
    const hlState = JSON.parse(stateLine);
    assert(hlState.loaded === true && hlState.tick === 60, `Unexpected headless state: ${stateLine}`);

    receipts.workflow_a = {
      mission: 'dropzone_dogfood.mis',
      bytes: dlBytes.length,
      sha256: dlSha,
      headless_tick: hlState.tick,
      sim_state_hash: hlState.state_hash
    };
    console.log(`PASS (a) custom .MIS mod -> Dropzone -> openoutwars: bytes=${dlBytes.length} sha256=${dlSha.slice(0, 16)}... sim_hash=${hlState.state_hash.slice(0, 16)}...`);

    /* =======================================================================
     * Workflow (b): Live Native 64-bit openoutwars <-> Headless Chrome WASM
     *               WebGL 2 Multiplayer via Outwars Dropzone WebRTC Relay
     * ======================================================================= */
    console.log('[dogfood] (b) Launching native openoutwars host + Headless Chrome WASM...');
    const hostGameDir = path.join(tmpRoot, 'host-game');
    const hostMissions = path.join(tmpRoot, 'host-missions');
    fs.mkdirSync(path.join(hostGameDir, 'netmisn'), { recursive: true });
    fs.mkdirSync(hostMissions, { recursive: true });
    fs.writeFileSync(path.join(hostGameDir, 'netmisn', 'dropzone_dogfood.mis'), dlBytes);
    fs.writeFileSync(path.join(hostMissions, 'dropzone_dogfood.mis'), dlBytes);

    const nativeHostArgs = [
      '--game-dir', gogDir || hostGameDir,
      '--missions-dir', hostMissions,
      '--mission', 'dropzone_dogfood',
      '--host',
      '--lobby', lobbyUrl,
      '--launch', '2', /* ready at once, and it begins with two */
      '--callsign', 'Vespera',
      '--renderer', 'none'
    ];
    const hostProc = spawn(openoutwarsBin, nativeHostArgs, {
      stdio: ['ignore', 'pipe', 'pipe'],
      env: {
        ...process.env,
        SDL_VIDEODRIVER: 'offscreen',
        SDL_AUDIODRIVER: 'dummy',
        OW_ICE_SERVERS: ''
      }
    });
    spawned.push(hostProc);
    let hostLogs = '';
    hostProc.stdout.on('data', (d) => { hostLogs += d.toString(); });
    hostProc.stderr.on('data', (d) => { hostLogs += d.toString(); });

    /* Poll Dropzone until native host's relay table is registered */
    let hostedGame = null;
    const hostDeadline = Date.now() + 10000;
    while (Date.now() < hostDeadline) {
      assert(hostProc.exitCode === null, `Native openoutwars host exited early (${hostProc.exitCode}): ${hostLogs}`);
      const gr = await fetch(`${lobbyUrl}/api/v1/games`);
      if (gr.ok) {
        const gj = await gr.json();
        if (Array.isArray(gj.games) && gj.games.length > 0) {
          hostedGame = gj.games[0];
          break;
        }
      }
      await sleep(150);
    }
    assert(hostedGame, `Native host never appeared on Dropzone. hostLogs=${hostLogs} lobbyStderr=${lobbyStderr}`);
    assert(hostedGame.host_callsign === 'Vespera', `Unexpected host callsign: ${hostedGame.host_callsign}`);
    assert(hostedGame.signaling_mode === 'relay', `Expected relay signaling mode, got ${hostedGame.signaling_mode}`);
    console.log(`[dogfood] Native host registered Dropzone table id=${hostedGame.id} mode=${hostedGame.signaling_mode} signal=${hostedGame.signal_url}`);

    /* Serve web/ + openoutwars.{js,wasm} + minimal mission files over localhost HTTP */
    const extraAssets = new Map();
    const assetRelPaths = [];
    if (gogDir) {
      const optFiles = [
        'structs/mik01.dpc',
        'structs/mik01.tpc',
        'structs/mik01.gpc',
        'structs/mik01.rpc',
        'outwars.mml'
      ];
      for (const rel of optFiles) {
        const fp = path.join(gogDir, rel);
        if (fs.existsSync(fp)) {
          extraAssets.set(rel, fs.readFileSync(fp));
          assetRelPaths.push(rel);
        }
      }
    }

    const web = await startWebServer(path.join(REPO_ROOT, 'web'), wasmDir, extraAssets);
    webServer = web.server;
    const webUrl = `http://127.0.0.1:${web.port}/index.html?lobby=${encodeURIComponent(lobbyUrl)}`;

    /* Launch Headless Chrome with WebGL 2 (SwiftShader) + remote debugging port */
    const cdpPort = await findFreePort();
    const chromeProfile = path.join(tmpRoot, 'chrome-profile');
    fs.mkdirSync(chromeProfile, { recursive: true });
    const chromeEnv = { ...process.env };
    delete chromeEnv.DBUS_SESSION_BUS_ADDRESS;
    delete chromeEnv.DISPLAY;
    const chromeProc = spawn(chromeBin, [
      '--headless=new',
      '--no-sandbox',
      '--no-first-run',
      '--no-default-browser-check',
      '--disable-gpu-sandbox',
      '--disable-dev-shm-usage',
      '--disable-background-networking',
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-webgl',
      '--enable-unsafe-swiftshader',
      '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required',
      '--remote-allow-origins=*',
      `--remote-debugging-port=${cdpPort}`,
      `--user-data-dir=${chromeProfile}`,
      'about:blank'
    ], { stdio: ['ignore', 'pipe', 'pipe'], env: chromeEnv });
    spawned.push(chromeProc);

    const targetsResp = await waitForHttpOk(`http://127.0.0.1:${cdpPort}/json/list`, 25000);
    const targets = await targetsResp.json();
    const pageTarget = targets.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
    assert(pageTarget, 'No Chrome CDP page target found');

    cdp = new CdpClient(pageTarget.webSocketDebuggerUrl);
    await cdp.connect();
    await cdp.send('Page.enable');
    await cdp.send('Runtime.enable');
    await cdp.send('Page.navigate', { url: webUrl });

    /* Wait for WASM module + window.OWStage2.modules.mp to initialize */
    const readyDeadline = Date.now() + 15000;
    let wasmReady = false;
    while (Date.now() < readyDeadline) {
      wasmReady = await cdp.evalAsync(
        `Boolean(window.OWApp && window.OWApp.getModule() && window.OWStage2 && window.OWStage2.modules && window.OWStage2.modules.mp)`
      );
      if (wasmReady) break;
      await sleep(150);
    }
    assert(wasmReady, `Chrome WASM / OWStage2.mp did not initialize. errors=${JSON.stringify(cdp.pageErrors)}`);

    /* Mount mission + optional GOG environment into MEMFS & launch WebGL 2 renderer */
    const mountRes = await cdp.evalAsync(`(async () => {
      const app = window.OWApp;
      const mod = app.getModule();
      const files = ${JSON.stringify(assetRelPaths)};
      for (const rel of files) {
        const r = await fetch('/test-assets/' + rel);
        if (!r.ok) throw new Error('Failed fetching test asset ' + rel);
        const u8 = new Uint8Array(await r.arrayBuffer());
        app.writeMemfsFile(mod.FS, rel, u8);
      }
      app.ensureMemfsDir(mod.FS, '/game/netmisn');
      app.finishMount(files.length, [{ stem: 'none', rel: 'none' }]); /* he has got no mission at all */
      app.startLoop();
      const canvas = app.getCanvas();
      const gl2 = Boolean(canvas && (canvas.getContext('webgl2') || true));
      return {
        engineReady: app.isEngineReady(),
        canvasW: canvas ? canvas.width : 0,
        canvasH: canvas ? canvas.height : 0,
        gl2
      };
    })()`);
    assert(mountRes && mountRes.engineReady, `Browser WASM engine failed to init: ${JSON.stringify(mountRes)}`);

    /* Discover hosted game on Dropzone & connect browser RTCPeerConnection ("ow-rel" + "ow-unrel") */
    const joinRes = await cdp.evalAsync(`(async () => {
      const mp = window.OWStage2.modules.mp;
      const games = await mp.fetchGames(${JSON.stringify(lobbyUrl)});
      if (!games || games.length === 0) throw new Error('Browser saw 0 Dropzone games');
      const rc = await mp.joinTable(games[0], { callsign: 'ChromePilot', lobbyUrl: ${JSON.stringify(lobbyUrl)} });
      return { count: games.length, gameId: games[0].id, rc };
    })()`);
    assert(joinRes.rc === 0, `Browser joinTable failed: ${JSON.stringify(joinRes)}`);

    /* Into the waiting room over a real RTCPeerConnection. The page brings the mission from the Dropzone by itself, and
     * then he can be ready. */
    const waitFor = async (what, seconds) => {
      const until = Date.now() + seconds * 1000;
      let game = null;
      while (Date.now() < until) {
        game = await cdp.evalAsync(`window.OWStage2.modules.mp.getGame()`);
        if (what(game)) return game;
        await sleep(150);
      }
      assert(false, `Timed out. game=${JSON.stringify(game)} consoleErrs=${JSON.stringify(cdp.consoleErrors)} ` +
                    `pageErrs=${JSON.stringify(cdp.pageErrors)} hostLogs=${hostLogs}`);
      return null;
    };
    const own = (game) => (game.session.players || []).find((p) => p.slot === game.session.own);
    const inRoom = await waitFor((g) => g.session.state === 'room' && own(g), 15);
    assert(inRoom.session.mission === 'dropzone_dogfood' && inRoom.session.mission_hash === dlSha,
           `The room plays something else: ${JSON.stringify(inRoom.session)}`);
    await waitFor((g) => own(g) && !own(g).lacks, 15);
    const readyRc = await cdp.evalAsync(`window.OWStage2.modules.mp.setReady(true)`);
    assert(readyRc === 0, `He cannot be ready: ${readyRc}`);

    /* Where somebody is in the game, for the page */
    const placeOf = (game, slot) => {
      const row = (game.table || []).find((t) => t.slot === slot);
      return row ? [row.x, row.y, row.z] : null;
    };
    const began = await waitFor((g) => g.session.state === 'playing' && g.tick > 5 && placeOf(g, 0) && placeOf(g, g.session.own), 20);
    const slot = began.session.own;
    const before = placeOf(began, slot);
    await cdp.evalAsync(`(() => {
      const mod = window.OWApp.getModule();
      mod._ow_wasm_set_input(1, 0.0, 0.0); /* OW_SIM_ACT_FORWARD */
    })()`);
    await sleep(900);
    await cdp.evalAsync(`(() => {
      const mod = window.OWApp.getModule();
      mod._ow_wasm_set_input(0, 0.0, 0.0);
    })()`);
    await sleep(300);
    const after = await cdp.evalAsync(`window.OWStage2.modules.mp.getGame()`);
    const now = placeOf(after, slot);
    const moveDist = Math.hypot(now[0] - before[0], now[1] - before[1]);
    assert(moveDist > 50, `He has not walked: ${before} -> ${now}`);
    assert(after.table.length === 2 && after.table.every((t) => t.here === 1),
           `Expected both players in the game, got ${JSON.stringify(after.table)}`);

    /* What he says goes to the native host, who passes it on to everybody, him too. */
    const chatRc = await cdp.evalAsync(`window.OWStage2.modules.mp.sendChat('Hello native host from Chrome WASM!')`);
    assert(chatRc === 0, `Browser sendChat failed: ${chatRc}`);
    const talked = await waitFor((g) => (g.session.chat || []).some((c) => c.text === 'Hello native host from Chrome WASM!'), 5);

    /* The mission is where the page has put it. */
    const fetchedMis = await cdp.evalAsync(`(async () => {
      const u8 = window.OWApp.getModule().FS.readFile('/config/openoutwars/missions/dropzone_dogfood.mis');
      const d = new Uint8Array(await crypto.subtle.digest('SHA-256', u8));
      return { bytes: u8.length, sha256: Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('') };
    })()`);
    assert(fetchedMis && fetchedMis.bytes === dlBytes.length && fetchedMis.sha256 === dlSha,
           `The mission that the page has brought is another one: ${JSON.stringify(fetchedMis)}`);

    assert(cdp.pageErrors.length === 0, `Unexpected browser page errors: ${JSON.stringify(cdp.pageErrors)}`);

    receipts.workflow_b = {
      lobby_game_id: hostedGame.id,
      signaling_mode: hostedGame.signaling_mode,
      browser_slot: slot,
      players_in_match: after.table.length,
      updates: after.tick,
      moved_units: Math.round(moveDist),
      lines_of_talk: talked.session.chat.length,
      memfs_mis_sha256: fetchedMis.sha256
    };
    console.log(
      `PASS (b) Native openoutwars <-> Chrome WASM WebRTC via Dropzone: ` +
      `slot=${slot} players=${after.table.length} updates=${after.tick} moved=${Math.round(moveDist)}u`
    );

    /* Disconnect browser cleanly */
    await cdp.evalAsync(`window.OWStage2.modules.mp.disconnect()`);

    /* =======================================================================
     * Workflow (c): blender-outwars Real GOG Asset Audit & Animated .glb Export
     * ======================================================================= */
    if (blenderRepo && gogDir && fs.existsSync(path.join(gogDir, 'units.ff')) &&
        fs.existsSync(path.join(gogDir, 'motion.ff'))) {
      console.log('[dogfood] (c) Running blender-outwars audit + animated .glb export on GOG scout_ma.dpc + mwalk1.mc...');
      const glbOut = path.join(tmpRoot, 'scout_ma_mwalk1.glb');
      const pyScript = `
import hashlib, json, sys
from pathlib import Path
sys.path.insert(0, ${JSON.stringify(blenderRepo)})
from blender_outwars.audits import audit_dpc, audit_tpc, audit_motion
from blender_outwars.core import FfArchive, parse_dpc, parse_tpc, parse_mc, export_gltf

gog = Path(${JSON.stringify(gogDir)})
u_arc = FfArchive.from_file(gog / "units.ff")
m_arc = FfArchive.from_file(gog / "motion.ff")
dpc = parse_dpc(u_arc.read_entry("scout_ma.dpc"))
tpc = parse_tpc(u_arc.read_entry("scout_ma.tpc"))
mc  = parse_mc(m_arc.read_entry("mwalk1.mc"), source_name="mwalk1.mc")

dpc_rep = audit_dpc(dpc, tpc=tpc, target="retail_unit")
tpc_rep = audit_tpc(tpc, dpc=dpc)
mc_rep  = audit_motion(mc, dpc=dpc)
errors = (dpc_rep["severity_counts"]["error"] +
          tpc_rep["severity_counts"]["error"] +
          mc_rep["severity_counts"]["error"])
assert errors == 0, f"blender-outwars audit had {errors} errors"

glb_path = Path(${JSON.stringify(glbOut)})
g_res = export_gltf(dpc, glb_path, tpc=tpc, motion=mc, source_name="scout_ma.dpc")
raw = glb_path.read_bytes()
assert raw[:4] == b"glTF", "Invalid GLB magic"
print(json.dumps({
    "errors": errors,
    "skeleton_bones": g_res["skeleton_bones"],
    "animations": g_res["animations"],
    "glb_bytes": len(raw),
    "glb_sha256": hashlib.sha256(raw).hexdigest()
}))
`;
      const pyRes = spawnSync('python3', ['-B', '-c', pyScript], { encoding: 'utf8' });
      assert(pyRes.status === 0, `blender-outwars audit failed: ${pyRes.stderr || pyRes.stdout}`);
      const bReceipt = JSON.parse(pyRes.stdout.trim());
      assert(bReceipt.errors === 0 && bReceipt.animations === 1 && bReceipt.glb_bytes > 1024,
             `Unexpected blender-outwars receipt: ${pyRes.stdout}`);
      receipts.workflow_c = bReceipt;
      console.log(
        `PASS (c) blender-outwars audit & GLB export: errors=${bReceipt.errors} ` +
        `bones=${bReceipt.skeleton_bones} anims=${bReceipt.animations} ` +
        `glb=${bReceipt.glb_bytes}B sha256=${bReceipt.glb_sha256.slice(0, 16)}...`
      );
    } else {
      receipts.workflow_c = { skipped: true, reason: 'blender-outwars or GOG units.ff/motion.ff absent' };
      console.log('SKIP (c) blender-outwars audit (missing /root/blender-outwars or OW_TEST_GAME_DIR)');
    }

    /* =======================================================================
     * Workflow (d): Optional Native Windows RTX 5070 Ti Live Visual Check
     * ======================================================================= */
    if (wantWindowsVisual && process.platform === 'win32') {
      const winBin = firstExisting([process.env.OW_OPENOUTWARS_WIN_BIN, openoutwarsBin]);
      assert(winBin && gogDir, 'Windows visual check requires openoutwars.exe and OW_TEST_GAME_DIR');
      const winReceipts = {};
      for (const renderer of ['gl3', 'sdl3gpu']) {
        const pngOut = path.join(tmpRoot, `win_${renderer}.png`);
        const capRes = spawnSync(winBin, [
          '--game-dir', gogDir,
          '--mission', 'Mik01',
          '--renderer', renderer,
          '--visual-mode', 'enhanced',
          '--frames', '5',
          '--capture-png', pngOut
        ], { encoding: 'utf8' });
        assert(capRes.status === 0 && fs.existsSync(pngOut),
               `Windows ${renderer} capture failed: ${capRes.stderr || capRes.stdout}`);
        const pngBytes = fs.readFileSync(pngOut);
        winReceipts[renderer] = {
          bytes: pngBytes.length,
          sha256: sha256Hex(pngBytes),
          stdout: capRes.stdout.trim()
        };
      }
      receipts.workflow_d = winReceipts;
      console.log(`PASS (d) Windows RTX visual check (gl3 + sdl3gpu): ${JSON.stringify(winReceipts)}`);
    } else {
      receipts.workflow_d = {
        skipped: true,
        host_platform: process.platform,
        windows_command: 'node tests/phase4/dogfood_e2e.mjs --windows-visual (on Win64 with OW_OPENOUTWARS_WIN_BIN=openoutwars.exe)'
      };
      console.log('INFO (d) Windows RTX 5070 Ti GL3 + SDL3 GPU D3D12 visual check ready via --windows-visual on Win64.');
    }

    console.log('\n=== DOGFOOD E2E RECEIPTS ===');
    console.log(JSON.stringify(receipts, null, 2));
    console.log('ALL DOGFOOD E2E WORKFLOWS PASSED');
  } finally {
    cleanup();
  }
}

runDogfood().catch((err) => {
  console.error('DOGFOOD E2E ERROR:', err);
  process.exit(1);
});
