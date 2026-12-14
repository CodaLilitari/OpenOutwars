/* OpenOutwars Phase 4 Browser Frontend (WebAssembly + WebGL 2 + WebRTC).
 *
 * Strictly zero bundled game data: mounts the player's own Outwars install
 * locally into Emscripten MEMFS via File System Access API or <input webkitdirectory>.
 */
(function () {
  'use strict';

  const OW_ACT_FORWARD        = 1 << 0;
  const OW_ACT_BACK           = 1 << 1;
  const OW_ACT_STRAFE_LEFT    = 1 << 2;
  const OW_ACT_STRAFE_RIGHT   = 1 << 3;
  const OW_ACT_TURN_LEFT      = 1 << 4;
  const OW_ACT_TURN_RIGHT     = 1 << 5;
  const OW_ACT_JUMP           = 1 << 6;
  const OW_ACT_FIRE_PRIMARY   = 1 << 8;
  const OW_ACT_FIRE_SECONDARY = 1 << 9;
  const OW_ACT_CAMERA_TOGGLE  = 1 << 10;
  const OW_ACT_USE            = 1 << 11;
  const OW_ACT_GLIDER         = 1 << 12;
  const OW_ACT_RELOAD         = 1 << 13;
  const OW_ACT_WEAP_NEXT      = 1 << 14;
  const OW_ACT_WEAP_PREV      = 1 << 15;
  const OW_ACT_USE_SWITCH     = 1 << 16;
  const OW_ACT_REMOTE_DET     = 1 << 17;

  let mod = null;
  let engineReady = false;
  let audioMuted = false;
  let audioCtx = null;
  let heldActions = 0;
  let mouseDx = 0;
  let mouseDy = 0;
  let telemetryTimer = null;

  const elCanvas       = document.getElementById('canvas');
  const elPickDir      = document.getElementById('btn-pick-dir');
  const elFallbackDir  = document.getElementById('input-dir-fallback');
  const elMountStatus  = document.getElementById('mount-status');
  const elMissionSel   = document.getElementById('select-mission');
  const elVisualSel    = document.getElementById('select-visual-mode');
  const elLaunchBtn    = document.getElementById('btn-launch');
  const elAudioBtn     = document.getElementById('btn-audio');
  const elSignalUrl    = document.getElementById('input-signal-url');
  const elCallsign     = document.getElementById('input-callsign');
  const elPassword     = document.getElementById('input-password');
  const elNetConnect   = document.getElementById('btn-net-connect');
  const elNetLeave     = document.getElementById('btn-net-disconnect');
  const elNetStatus    = document.getElementById('net-status');
  const elTelemetry    = document.getElementById('telemetry');
  const elUpdateBanner = document.getElementById('ow-update-banner');

  function ensureMemfsDir(FS, fullPath) {
    const parts = fullPath.split('/').filter(Boolean);
    let cur = '';
    for (const p of parts) {
      cur += '/' + p;
      try {
        FS.mkdir(cur);
      } catch (e) {
        /* directory exists */
      }
    }
  }

  function writeMemfsFile(FS, relPath, uint8) {
    const clean = relPath.replace(/\\/g, '/').replace(/^\/+/, '');
    const full = '/game/' + clean;
    const slash = full.lastIndexOf('/');
    if (slash > 0) {
      ensureMemfsDir(FS, full.slice(0, slash));
    }
    try { FS.unlink(full); } catch (e) {}
    FS.writeFile(full, uint8);
  }

  function isWantedGameFile(relLower) {
    return (
      relLower.endsWith('.mis') ||
      relLower.endsWith('.dpc') ||
      relLower.endsWith('.tpc') ||
      relLower.endsWith('.gpc') ||
      relLower.endsWith('.rpc') ||
      relLower.endsWith('.mml') ||
      relLower.endsWith('.ff')  ||
      relLower.endsWith('.spt') ||
      relLower.endsWith('.fnt') ||
      relLower.endsWith('.txt') ||
      relLower.endsWith('.gry') ||
      relLower.endsWith('.cmp') ||
      relLower.endsWith('.pcx')
    );
  }

  async function ingestFromDirectoryHandle(dirHandle) {
    const FS = mod.FS;
    ensureMemfsDir(FS, '/game');
    const missions = [];
    let fileCount = 0;

    async function walk(handle, prefix) {
      for await (const [name, entry] of handle.entries()) {
        const rel = prefix ? (prefix + '/' + name) : name;
        const lower = rel.toLowerCase();
        if (entry.kind === 'directory') {
          if (lower === '__redist' || lower === '__support' || lower === 'app' || lower === 'movies') {
            continue;
          }
          await walk(entry, rel);
        } else if (entry.kind === 'file' && isWantedGameFile(lower)) {
          const file = await entry.getFile();
          const buf = new Uint8Array(await file.arrayBuffer());
          writeMemfsFile(FS, rel, buf);
          fileCount++;
          if (lower.endsWith('.mis')) {
            const stem = name.replace(/\.mis$/i, '');
            missions.push({ stem, rel });
          }
        }
      }
    }

    elMountStatus.textContent = 'Reading local Outwars files into MEMFS…';
    await walk(dirHandle, '');
    finishMount(fileCount, missions);
  }

  async function ingestFromFileList(fileList) {
    const FS = mod.FS;
    ensureMemfsDir(FS, '/game');
    const missions = [];
    let fileCount = 0;
    elMountStatus.textContent = 'Reading selected Outwars files into MEMFS…';

    for (const file of fileList) {
      const webkitRel = file.webkitRelativePath || file.name;
      const parts = webkitRel.split('/');
      const rel = (parts.length > 1) ? parts.slice(1).join('/') : webkitRel;
      const lower = rel.toLowerCase();
      if (!isWantedGameFile(lower)) continue;
      const buf = new Uint8Array(await file.arrayBuffer());
      writeMemfsFile(FS, rel, buf);
      fileCount++;
      if (lower.endsWith('.mis')) {
        const stem = file.name.replace(/\.mis$/i, '');
        missions.push({ stem, rel });
      }
    }
    finishMount(fileCount, missions);
  }

  function selectedVisualMode() {
    const parsed = parseInt(elVisualSel.value, 10);
    return Number.isNaN(parsed) ? 1 : parsed;
  }

  function finishMount(fileCount, missions) {
    missions.sort((a, b) => a.stem.localeCompare(b.stem));
    elMissionSel.replaceChildren();
    for (const m of missions) {
      const opt = document.createElement('option');
      opt.value = m.rel;
      opt.textContent = `${m.stem} (${m.rel})`;
      if (m.stem.toLowerCase() === 'mik01') opt.selected = true;
      elMissionSel.appendChild(opt);
    }
    elMissionSel.disabled = missions.length === 0;
    elLaunchBtn.disabled  = missions.length === 0;
    elNetConnect.disabled = missions.length === 0;
    elMountStatus.textContent = `Mounted ${fileCount} files (${missions.length} missions) in local MEMFS.`;

    const mode = selectedVisualMode();
    const w = (mode === 2) ? 1280 : 640;
    const h = (mode === 2) ? 720 : 480;
    elCanvas.width = w;
    elCanvas.height = h;
    const rc = mod.ccall('ow_wasm_init', 'number',
      ['string', 'number', 'number', 'number', 'number'],
      ['/game', 0, mode, w, h]);
    if (rc !== 0) {
      /* Fallback to headless sim if WebGL 2 context is unavailable */
      mod.ccall('ow_wasm_init', 'number',
        ['string', 'number', 'number', 'number', 'number'],
        ['/game', 1, mode, w, h]);
      elTelemetry.textContent = 'WebGL 2 unavailable — running deterministic simulation mode.';
    } else {
      elTelemetry.textContent = 'WebGL 2 renderer initialized. Pick a mission and click Launch.';
    }
    engineReady = true;
  }

  function launchSelectedMission() {
    if (!engineReady || !elMissionSel.value) return;
    const rel = elMissionSel.value;
    const rc = mod.ccall('ow_wasm_load_mission', 'number', ['string', 'number'], [rel, 42]);
    if (rc !== 0) {
      elTelemetry.textContent = `Failed to load mission ${rel}.`;
      return;
    }
    applyVisualMode();
    mod._ow_wasm_start_main_loop();
    if (!telemetryTimer) {
      telemetryTimer = setInterval(pollTelemetry, 200);
    }
    elCanvas.focus();
  }

  function applyVisualMode() {
    if (!engineReady) return;
    const mode = selectedVisualMode();
    const w = (mode === 2) ? 1280 : 640;
    const h = (mode === 2) ? 720 : 480;
    elCanvas.width = w;
    elCanvas.height = h;
    elCanvas.style.imageRendering = (mode === 2) ? 'auto' : 'pixelated';
    mod._ow_wasm_set_visual_mode(mode, w, h);
  }

  function pushInputToWasm() {
    if (!engineReady) return;
    mod._ow_wasm_set_input(heldActions, mouseDx, mouseDy);
    mouseDx = 0;
    mouseDy = 0;
  }

  function pollTelemetry() {
    if (!engineReady) return;
    const ptr = mod._ow_wasm_read_state_json();
    const raw = mod.UTF8ToString(ptr);
    try {
      const st = JSON.parse(raw);
      const p = st.player || { pos: [0, 0, 0], angles: [0, 0, 0], hp: 0, armor: 0 };
      const resLabel = st.mission_result === 4 ? 'VICTORY' : (st.mission_result === 5 ? 'FAILED' : 'ACTIVE');
      elTelemetry.textContent =
        `MISSION: ${st.mission} [${resLabel}] | TICK: ${st.tick} | ` +
        `POS: (${p.pos[0]}, ${p.pos[1]}, ${p.pos[2]}) | YAW: ${p.angles[0]}° | ` +
        `HP: ${p.hp} AR: ${p.armor} | HASH: ${(st.state_hash || '').slice(0, 12)}`;
      dispatchStage2Hook('onTelemetry', st);
    } catch (e) {
      /* ignore */
    }
    if (mod._ow_wasm_net_is_connected()) {
      elNetStatus.textContent = 'Connected via WebRTC DataChannels (ow-rel / ow-unrel)';
      elNetLeave.disabled = false;
    }
  }

  function keyToAction(code) {
    switch (code) {
      case 'KeyW': case 'ArrowUp':    return OW_ACT_FORWARD;
      case 'KeyS': case 'ArrowDown':  return OW_ACT_BACK;
      case 'KeyA':                    return OW_ACT_STRAFE_LEFT;
      case 'KeyD':                    return OW_ACT_STRAFE_RIGHT;
      case 'ArrowLeft':               return OW_ACT_TURN_LEFT;
      case 'ArrowRight':              return OW_ACT_TURN_RIGHT;
      case 'Space':                   return OW_ACT_JUMP;
      case 'ControlLeft':             return OW_ACT_FIRE_PRIMARY;
      case 'KeyC':                    return OW_ACT_CAMERA_TOGGLE;
      case 'KeyG':                    return OW_ACT_GLIDER;
      case 'KeyR':                    return OW_ACT_RELOAD;
      case 'KeyE': case 'BracketRight': return OW_ACT_WEAP_NEXT;
      case 'KeyQ': case 'BracketLeft':  return OW_ACT_WEAP_PREV;
      case 'KeyF':                    return OW_ACT_USE_SWITCH;
      case 'KeyX':                    return OW_ACT_REMOTE_DET;
      default: return 0;
    }
  }

  window.addEventListener('keydown', (ev) => {
    if (document.activeElement && ['INPUT', 'SELECT', 'TEXTAREA'].includes(document.activeElement.tagName)) return;
    if (ev.code === 'F1') { ev.preventDefault(); elVisualSel.value = '0'; applyVisualMode(); return; }
    if (ev.code === 'F2') { ev.preventDefault(); elVisualSel.value = '1'; applyVisualMode(); return; }
    if (ev.code === 'F3') { ev.preventDefault(); elVisualSel.value = '2'; applyVisualMode(); return; }
    if (engineReady && ev.code >= 'Digit1' && ev.code <= 'Digit6' && typeof mod._ow_wasm_select_weapon === 'function') {
      mod._ow_wasm_select_weapon(parseInt(ev.code.slice(5), 10) - 1);
      return;
    }
    const bit = keyToAction(ev.code);
    if (bit) {
      ev.preventDefault();
      heldActions |= bit;
      pushInputToWasm();
    }
  });

  window.addEventListener('keyup', (ev) => {
    const bit = keyToAction(ev.code);
    if (bit) {
      heldActions &= ~bit;
      pushInputToWasm();
    }
  });

  function clearHeldInputs() {
    heldActions = 0;
    mouseDx = 0;
    mouseDy = 0;
    pushInputToWasm();
  }

  elCanvas.addEventListener('click', () => {
    if (elCanvas.requestPointerLock) {
      elCanvas.requestPointerLock();
    }
  });

  elCanvas.addEventListener('contextmenu', (ev) => {
    ev.preventDefault();
  });

  window.addEventListener('blur', clearHeldInputs);
  document.addEventListener('pointerlockchange', () => {
    if (document.pointerLockElement !== elCanvas) {
      clearHeldInputs();
    }
  });

  document.addEventListener('mousemove', (ev) => {
    if (document.pointerLockElement === elCanvas) {
      mouseDx += ev.movementX;
      mouseDy += ev.movementY;
      pushInputToWasm();
    }
  });

  elCanvas.addEventListener('mousedown', (ev) => {
    if (document.pointerLockElement !== elCanvas) return;
    if (ev.button === 0) heldActions |= OW_ACT_FIRE_PRIMARY;
    if (ev.button === 2) heldActions |= OW_ACT_FIRE_SECONDARY;
    pushInputToWasm();
  });

  elCanvas.addEventListener('mouseup', (ev) => {
    if (ev.button === 0) heldActions &= ~OW_ACT_FIRE_PRIMARY;
    if (ev.button === 2) heldActions &= ~OW_ACT_FIRE_SECONDARY;
    pushInputToWasm();
  });

  elPickDir.addEventListener('click', async () => {
    if (!mod) return;
    if (window.showDirectoryPicker) {
      try {
        const handle = await window.showDirectoryPicker({ mode: 'read' });
        await ingestFromDirectoryHandle(handle);
      } catch (e) {
        if (e.name !== 'AbortError') elMountStatus.textContent = 'Folder open failed: ' + e.message;
      }
    } else {
      elFallbackDir.click();
    }
  });

  elFallbackDir.addEventListener('change', async (ev) => {
    if (ev.target.files && ev.target.files.length > 0) {
      await ingestFromFileList(ev.target.files);
    }
  });

  elVisualSel.addEventListener('change', applyVisualMode);
  elLaunchBtn.addEventListener('click', launchSelectedMission);

  elAudioBtn.addEventListener('click', () => {
    audioMuted = !audioMuted;
    elAudioBtn.textContent = audioMuted ? 'Audio: OFF' : 'Audio: ON';
    elAudioBtn.setAttribute('aria-pressed', audioMuted ? 'false' : 'true');
    if (!audioMuted && !audioCtx && (window.AudioContext || window.webkitAudioContext)) {
      const AC = window.AudioContext || window.webkitAudioContext;
      audioCtx = new AC();
    }
    if (audioCtx) {
      if (audioMuted) audioCtx.suspend(); else audioCtx.resume();
    }
    if (engineReady) {
      mod._ow_wasm_set_audio_muted(audioMuted ? 1 : 0);
    }
  });

  elNetConnect.addEventListener('click', () => {
    if (!engineReady) return;
    const url = elSignalUrl.value.trim();
    const callsign = elCallsign.value.trim() || 'Vespera';
    const password = elPassword.value;
    if (!url) {
      elNetStatus.textContent = 'Enter a signaling URL (e.g. http://127.0.0.1:27916).';
      return;
    }
    elNetStatus.textContent = `Negotiating WebRTC SDP/ICE with ${url}…`;
    const rc = mod.ccall('ow_wasm_net_connect', 'number',
      ['string', 'string', 'string'], [url, callsign, password]);
    if (rc === 0) {
      elNetLeave.disabled = false;
    } else {
      elNetStatus.textContent = `WebRTC connect returned ${rc}`;
    }
  });

  elNetLeave.addEventListener('click', () => {
    if (!engineReady) return;
    mod._ow_wasm_net_disconnect();
    elNetLeave.disabled = true;
    elNetStatus.textContent = 'Disconnected.';
  });

  function dispatchStage2Hook(hookName, arg) {
    if (!window.OWStage2 || !window.OWStage2.modules) return;
    for (const key of Object.keys(window.OWStage2.modules)) {
      const m = window.OWStage2.modules[key];
      if (m && typeof m[hookName] === 'function') {
        try {
          m[hookName](arg, mod, window.OWApp);
        } catch (e) {
          console.error(`OWStage2[${key}].${hookName} error:`, e);
        }
      }
    }
  }

  function mountIsoMemfs(isoMemfsPath, missions) {
    if (!mod) return -1;
    const mode = selectedVisualMode();
    const w = (mode === 2) ? 1280 : 640;
    const h = (mode === 2) ? 720 : 480;
    elCanvas.width = w;
    elCanvas.height = h;
    let rc = mod.ccall('ow_wasm_init', 'number',
      ['string', 'number', 'number', 'number', 'number'],
      ['', 0, mode, w, h]);
    if (rc !== 0) {
      rc = mod.ccall('ow_wasm_init', 'number',
        ['string', 'number', 'number', 'number', 'number'],
        ['', 1, mode, w, h]);
    }
    if (rc !== 0) return rc;
    rc = mod.ccall('ow_wasm_mount_iso', 'number', ['string'], [isoMemfsPath]);
    if (rc !== 0) return rc;
    engineReady = true;
    if (Array.isArray(missions) && missions.length > 0) {
      missions.sort((a, b) => a.stem.localeCompare(b.stem));
      elMissionSel.replaceChildren();
      for (const m of missions) {
        const opt = document.createElement('option');
        opt.value = m.rel;
        opt.textContent = `${m.stem} (${m.rel})`;
        if (m.stem.toLowerCase() === 'mik01') opt.selected = true;
        elMissionSel.appendChild(opt);
      }
      elMissionSel.disabled = false;
      elLaunchBtn.disabled  = false;
      elNetConnect.disabled = false;
    }
    dispatchStage2Hook('onAssetsMounted', { kind: 'iso', path: isoMemfsPath });
    return 0;
  }

  window.OWApp = {
    getModule: () => mod,
    isEngineReady: () => engineReady,
    getCanvas: () => elCanvas,
    getAudioContext: () => audioCtx,
    isAudioMuted: () => audioMuted,
    ensureMemfsDir,
    writeMemfsFile,
    isWantedGameFile,
    finishMount: (fileCount, missions) => {
      finishMount(fileCount, missions);
      dispatchStage2Hook('onAssetsMounted', { kind: 'dir', fileCount, missions });
    },
    mountIsoMemfs,
    launchSelectedMission,
    setMountStatus: (txt) => { elMountStatus.textContent = txt; },
    setNetStatus: (txt) => { elNetStatus.textContent = txt; },
    setTelemetry: (txt) => { elTelemetry.textContent = txt; },
    slots: {
      asset: document.getElementById('ow-stage2-asset-slot'),
      shell: document.getElementById('ow-stage2-shell-slot'),
      mp:    document.getElementById('ow-stage2-mp-slot')
    },
    _onModuleRegistered: (name, api) => {
      if (api && typeof api.init === 'function') {
        try { api.init(window.OWApp); } catch (e) { console.error(`OWStage2[${name}].init:`, e); }
      }
      if (mod && api && typeof api.onWasmReady === 'function') {
        try { api.onWasmReady(mod, window.OWApp); } catch (e) { console.error(`OWStage2[${name}].onWasmReady:`, e); }
      }
    }
  };

  if (window.OWStage2 && window.OWStage2.modules) {
    for (const name of Object.keys(window.OWStage2.modules)) {
      window.OWApp._onModuleRegistered(name, window.OWStage2.modules[name]);
    }
  }

  async function checkForBrowserUpdates() {
    if (!mod || !elUpdateBanner || typeof mod.ccall !== 'function') return;
    if (typeof mod._ow_wasm_updater_evaluate_release_json !== 'function') return;
    try {
      if (window.localStorage && window.localStorage.getItem('ow_no_update_check') === '1') {
        return;
      }
    } catch (e) {
      /* ignore storage errors */
    }
    try {
      const resp = await fetch('https://api.github.com/repos/CodaLilitari/OpenOutwars/releases/latest', {
        method: 'GET',
        headers: { Accept: 'application/vnd.github+json' }
      });
      if (!resp.ok) return;
      const bodyText = await resp.text();
      if (!bodyText || bodyText.length > 524288) return;
      const raw = mod.ccall('ow_wasm_updater_evaluate_release_json', 'string',
        ['string', 'number'], [bodyText, 0]);
      const info = JSON.parse(raw);
      if (!info || !info.ok || !info.available) return;
      if (typeof info.html_url !== 'string' || !info.html_url.startsWith('https://github.com/')) return;
      let parsedHtmlUrl;
      try {
        parsedHtmlUrl = new URL(info.html_url);
      } catch (e) {
        return;
      }
      if (parsedHtmlUrl.origin !== 'https://github.com') return;

      elUpdateBanner.replaceChildren();
      const msg = document.createElement('span');
      msg.textContent = `OpenOutwars ${info.tag} is available (running v${info.current}).`;
      const actions = document.createElement('div');
      actions.className = 'ow-btn-row';

      const link = document.createElement('a');
      link.className = 'ow-btn ow-btn-primary';
      link.href = info.html_url;
      link.target = '_blank';
      link.rel = 'noopener noreferrer';
      link.textContent = 'View Release on GitHub';

      const laterBtn = document.createElement('button');
      laterBtn.type = 'button';
      laterBtn.className = 'ow-btn ow-btn-secondary';
      laterBtn.textContent = 'Later';
      laterBtn.addEventListener('click', () => {
        elUpdateBanner.hidden = true;
      });

      const disableBtn = document.createElement('button');
      disableBtn.type = 'button';
      disableBtn.className = 'ow-btn ow-btn-secondary';
      disableBtn.textContent = 'Disable Update Checks';
      disableBtn.addEventListener('click', () => {
        try {
          if (window.localStorage) window.localStorage.setItem('ow_no_update_check', '1');
        } catch (e) { /* ignore */ }
        elUpdateBanner.hidden = true;
      });

      actions.appendChild(link);
      actions.appendChild(laterBtn);
      actions.appendChild(disableBtn);
      elUpdateBanner.appendChild(msg);
      elUpdateBanner.appendChild(actions);
      elUpdateBanner.hidden = false;
    } catch (e) {
      /* Offline or API unavailable — fail silently without interrupting play */
    }
  }

  /* Boot modularized Emscripten runtime */
  if (typeof createOpenOutwars === 'function') {
    createOpenOutwars({ canvas: elCanvas }).then((instance) => {
      mod = instance;
      elTelemetry.textContent = 'WASM module ready. Open your local Outwars directory to begin.';
      dispatchStage2Hook('onWasmReady', mod);
      checkForBrowserUpdates();
    }).catch((err) => {
      elTelemetry.textContent = 'WASM load error: ' + err;
    });
  } else {
    elTelemetry.textContent = 'openoutwars.js not found — build cmake/Module4Wasm.cmake and copy into web/.';
  }
})();
