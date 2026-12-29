/* OpenOutwars Phase 4 Browser Frontend (WebAssembly + WebGL 2 + WebRTC).
 *
 * Strictly zero bundled game data: mounts the player's own Outwars install
 * locally into Emscripten MEMFS via File System Access API or <input webkitdirectory>.
 */
(function () {
  'use strict';

  /* The keys go to the game by their DirectInput codes. What each of them does
   * is decided there (ow_sim_resolve_actions), as in the other versions. */
  const KEY_DIK = {
    KeyW: 0x11, KeyA: 0x1E, KeyS: 0x1F, KeyD: 0x20,
    ArrowUp: 0xC8, ArrowDown: 0xD0, ArrowLeft: 0xCB, ArrowRight: 0xCD,
    End: 0xCF, PageDown: 0xD1, Insert: 0xD2, Delete: 0xD3,
    Space: 0x39, ShiftLeft: 0x2A, ShiftRight: 0x36, ControlLeft: 0x1D, ControlRight: 0x9D,
    KeyC: 0x2E, KeyE: 0x12, KeyF: 0x21, KeyG: 0x22, KeyH: 0x23, KeyQ: 0x10, KeyR: 0x13, KeyX: 0x2D,
    Comma: 0x33, Period: 0x34, Slash: 0x35, CapsLock: 0x3A,
    Digit1: 0x02, Digit2: 0x03, Digit3: 0x04, Digit4: 0x05, Digit5: 0x06, Digit6: 0x07,
    Digit7: 0x08, Digit8: 0x09, Digit9: 0x0A, Digit0: 0x0B, Minus: 0x0C, Equal: 0x0D,
    Enter: 0x1C, NumpadEnter: 0x9C, Backspace: 0x0E, NumpadMultiply: 0x37,
    Numpad1: 0x4F, Numpad2: 0x50, Numpad3: 0x51, Numpad4: 0x4B, Numpad5: 0x4C, Numpad6: 0x4D, Numpad8: 0x48
  };

  /* The views, and the key to aim without turning. They are the browser's own keys, to reload
   * the page for one, so the game has them only while the canvas has the mouse. */
  const PLAY_DIK = { F3: 0x3D, F4: 0x3E, F5: 0x3F, F6: 0x40, F7: 0x41, F8: 0x42, F9: 0x43, Tab: 0x0F };

  let mod = null;
  let engineReady = false;
  let audioMuted = false;
  let audioCtx = null;
  const heldKeys = new Set();
  let wheelGone = 0;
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
    startLoop();
    elCanvas.focus();
  }

  /* The engine runs, with a mission or with only its menus and the waiting room of a network game. */
  function startLoop() {
    if (!engineReady) return;
    mod._ow_wasm_start_main_loop();
    if (!telemetryTimer) {
      telemetryTimer = setInterval(pollTelemetry, 200);
    }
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
  }

  function setNetStatus(text, inGame) {
    elNetStatus.textContent = text;
    elNetLeave.disabled = !inGame;
  }

  /* What somebody writes into the engine's menus comes as letters, in his own layout. Returns whether they want it. */
  function writeText(ev) {
    const alt = (ev.ctrlKey || ev.metaKey || ev.altKey) && !ev.getModifierState('AltGraph');
    const text = ev.key === 'Backspace' && ev.repeat ? '\b' : ev.key;
    return engineReady && !alt && text.length === 1 && mod.ccall('ow_wasm_write', 'number', ['string'], [text]) !== 0;
  }

  function dikOf(code) {
    return KEY_DIK[code] || (document.pointerLockElement === elCanvas && PLAY_DIK[code]) || 0;
  }

  function setKey(code, down) {
    if (down) heldKeys.add(code); else heldKeys.delete(code);
    if (engineReady) mod._ow_wasm_set_key(KEY_DIK[code] || PLAY_DIK[code], down ? 1 : 0);
  }

  window.addEventListener('keydown', (ev) => {
    if (document.activeElement && ['INPUT', 'SELECT', 'TEXTAREA'].includes(document.activeElement.tagName)) return;
    if (ev.code === 'F10') {
      ev.preventDefault();
      if (!ev.repeat) {
        elVisualSel.selectedIndex = (elVisualSel.selectedIndex + 1) % elVisualSel.options.length;
        applyVisualMode();
      }
      return;
    }
    if (writeText(ev)) {
      ev.preventDefault();
      return;
    }
    if (dikOf(ev.code)) {
      ev.preventDefault();
      if (!heldKeys.has(ev.code)) setKey(ev.code, true);
    }
  });

  window.addEventListener('keyup', (ev) => {
    if (heldKeys.has(ev.code)) setKey(ev.code, false);
  });

  function clearHeldInputs() {
    for (const code of [...heldKeys]) setKey(code, false);
    if (engineReady) mod._ow_wasm_set_mouse(0, 0);
  }

  function menuIsOpen() {
    const st = JSON.parse(mod.UTF8ToString(mod._ow_wasm_shell_get_state_json()));
    return Boolean(st.active && st.screen !== 'in_game');
  }

  /* The game has the mouse from the first click on. A menu needs it to point. */
  elCanvas.addEventListener('click', () => {
    if (elCanvas.requestPointerLock && engineReady && !menuIsOpen()) {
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
    if (document.pointerLockElement === elCanvas && engineReady) {
      mod._ow_wasm_set_input(0, ev.movementX, ev.movementY);
    }
  });

  for (const type of ['mousedown', 'mouseup']) {
    elCanvas.addEventListener(type, (ev) => {
      if (document.pointerLockElement !== elCanvas || !engineReady) return;
      ev.preventDefault();
      mod._ow_wasm_set_mouse(ev.buttons, 0);
    });
  }

  /* A wheel sends one event for each of its notches, a touch pad many small ones. */
  elCanvas.addEventListener('wheel', (ev) => {
    if (document.pointerLockElement !== elCanvas || !engineReady) return;
    ev.preventDefault();
    wheelGone += ev.deltaMode === 0 ? ev.deltaY : Math.sign(ev.deltaY) * 100;
    if (Math.abs(wheelGone) >= 60) {
      mod._ow_wasm_set_mouse(ev.buttons, -Math.sign(wheelGone));
      wheelGone = 0;
    }
  }, { passive: false });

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
    const callsign = elCallsign.value.trim() || 'Pilot';
    const password = elPassword.value;
    if (!url) {
      elNetStatus.textContent = 'Enter a signaling URL (e.g. http://127.0.0.1:27916).';
      return;
    }
    const rc = mod.ccall('ow_wasm_net_connect', 'number',
      ['string', 'string', 'string'], [url, callsign, password]);
    if (rc === 0) {
      setNetStatus(`Going to ${url}…`, true);
      startLoop();
    } else {
      setNetStatus(`This does not work (code ${rc})`, false);
    }
  });

  elNetLeave.addEventListener('click', () => {
    if (!engineReady) return;
    mod._ow_wasm_net_disconnect();
    setNetStatus('Offline (local simulation)', false);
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
    startLoop,
    setNetStatus,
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
