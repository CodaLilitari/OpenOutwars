/* OpenOutwars Stage 2: Browser Outwars Dropzone Client & Live OWP2 Multiplayer UI.
 *
 * Registers cleanly via window.OWStage2.register('mp', api).
 * Strictly DOM-only construction (createElement / textContent), zero external CDNs, zero bundled game data.
 *
 * Capabilities:
 *   - Live Outwars Dropzone room & game table browser (GET /api/v1/rooms, /api/v1/games)
 *   - One-click Join Table -> browser RTCPeerConnection ("ow-rel" / "ow-unrel")
 *     bridging straight to native 64-bit openoutwars OWP2 hosts
 *   - Custom .MIS fetch from Dropzone (/api/v1/missions, /mission/<name>)
 *     validated (v1.8/v1.9 header + <=256 KB) & written to MEMFS /game/netmisn/<name>
 *   - Live OWP2 in-match player roster & real-time chat overlay
 */
(function () {
  'use strict';

  const MAX_MIS_BYTES = 256 * 1024;
  const MIS_HDR_V18 = '\x14Mission Builder v1.8';
  const MIS_HDR_V19 = '\x14Mission Builder v1.9';
  const STOCK_RETAIL_MISSIONS = new Set([
    'anub1m.mis', 'anub2m.mis', 'anub3m.mis', 'dead1m.mis', 'dead2m.mis',
    'mikhal1m.mis', 'oasis1m.mis', 'oasis6m.mis', 'rag2m.mis', 'rag3m.mis', 'rag4m.mis',
    'anub01.mis', 'anub02.mis', 'anub03.mis', 'anub04.mis', 'anub05.mis',
    'dead01.mis', 'dead02.mis', 'dead03.mis', 'dead04.mis', 'ia01.mis',
    'jug01.mis', 'jug02.mis', 'jug03.mis', 'mik01.mis',
    'oasis1.mis', 'oasis2.mis', 'oasis3.mis', 'oasis4.mis',
    'oasis5.mis', 'oasis6.mis', 'oasis7.mis',
    'rag01.mis', 'rag02.mis', 'rag03.mis', 'rag04.mis', 'rag05.mis', 'rag06.mis'
  ]);
  const DOS_RESERVED_RE = /^(con|prn|aux|nul|com[1-9]|lpt[1-9])$/i;

  let appRef = null;
  let modRef = null;
  let uiMounted = false;
  let currentLobbyUrl = '';
  let currentRoomId = '';
  let cachedGames = [];
  let cachedMissions = [];

  /* DOM refs created strictly via createElement / textContent */
  let elLobbyInput = null;
  let elRoomSelect = null;
  let elGamesList = null;
  let elMissionsList = null;
  let elRosterList = null;
  let elChatLog = null;
  let elChatInput = null;
  let elDropzoneStatus = null;

  function trimTrailingSlashes(url) {
    let s = String(url || '').trim();
    while (s.endsWith('/')) {
      s = s.slice(0, -1);
    }
    return s;
  }

  function sanitizeMisFilename(rawName) {
    const base = String(rawName || '').trim();
    if (!base || base.length > 120) return null;
    if (base.startsWith('.') || base.includes('/') || base.includes('\\') ||
        base.includes('..') || base.includes(':') || /[\x00-\x20\x7f*?"<>|%#&;'@]/.test(base)) {
      return null;
    }
    const clean = base.toLowerCase().endsWith('.mis') ? base : (base + '.mis');
    if (clean.length < 5 || clean.length > 120) return null;
    const firstDot = clean.indexOf('.');
    const stem = (firstDot >= 0 ? clean.slice(0, firstDot) : clean).replace(/[ .]+$/, '');
    if (!stem || DOS_RESERVED_RE.test(stem)) return null;
    if (STOCK_RETAIL_MISSIONS.has(clean.toLowerCase())) return null;
    return clean;
  }

  function validateMisBytes(u8) {
    if (!(u8 instanceof Uint8Array) || u8.length < 21 || u8.length > MAX_MIS_BYTES) {
      return false;
    }
    let hdr = '';
    for (let i = 0; i < 21; i++) {
      hdr += String.fromCharCode(u8[i]);
    }
    let isV19 = false;
    if (hdr === MIS_HDR_V19) isV19 = true;
    else if (hdr !== MIS_HDR_V18) return false;

    /* Structural validation matching ow_mis_parse (src/standalone/ow_formats.c) */
    const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
    let pos = 21;
    const take = (n) => {
      if (n < 0 || pos + n > u8.length) return false;
      pos += n;
      return true;
    };
    const skipPstr = () => {
      if (pos + 1 > u8.length) return false;
      const n = u8[pos++];
      return take(n);
    };
    const readI32 = () => {
      if (pos + 4 > u8.length) return null;
      const v = dv.getInt32(pos, true);
      pos += 4;
      return v;
    };

    if (!skipPstr() || !take(4) || !skipPstr() || !take(49) || !skipPstr() || !take(18)) return false;

    let cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 10000) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(2)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 10000) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(2)) return false; }

    if (!take(112) || !skipPstr()) return false;
    if (isV19) {
      for (let i = 1; i < 4; i++) { if (!skipPstr()) return false; }
      if (!take(32)) return false;
    }
    if (!take(16) || !skipPstr() || !take(12)) return false;
    for (let i = 0; i < 5; i++) { if (!skipPstr()) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 256) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(4)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 256) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(4)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 256) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(20)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 1000) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(24)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 1000) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !take(21)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 1000) return false;
    for (let i = 0; i < cnt; i++) { if (!skipPstr() || !skipPstr() || !take(34)) return false; }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 1000) return false;
    for (let i = 0; i < cnt; i++) {
      if (!skipPstr() || !take(8) || !skipPstr() || !take(43)) return false;
      const norders = readI32();
      if (norders === null || norders < 0 || norders > 64) return false;
      if (!take(norders * 48)) return false;
    }

    cnt = readI32();
    if (cnt === null || cnt < 0 || cnt > 256) return false;
    if (!take(cnt * 24)) return false;
    return true;
  }

  async function sha256Hex(uint8) {
    if (typeof crypto !== 'undefined' && crypto.subtle && crypto.subtle.digest) {
      const digest = await crypto.subtle.digest('SHA-256', uint8);
      const arr = new Uint8Array(digest);
      let out = '';
      for (let i = 0; i < arr.length; i++) {
        out += arr[i].toString(16).padStart(2, '0');
      }
      return out;
    }
    return '';
  }

  function getCallsignValue() {
    const el = document.getElementById('input-callsign');
    const v = el ? el.value.trim() : '';
    return v || 'Vespera';
  }

  function getPasswordValue() {
    const el = document.getElementById('input-password');
    return el ? el.value : '';
  }

  function setStatusText(msg) {
    if (elDropzoneStatus) {
      elDropzoneStatus.textContent = msg;
    }
  }

  async function fetchRooms(lobbyUrl) {
    const base = trimTrailingSlashes(lobbyUrl || currentLobbyUrl);
    if (!base) throw new Error('Dropzone URL is required');
    const resp = await fetch(base + '/api/v1/rooms', { redirect: 'error' });
    if (!resp.ok) throw new Error('GET /api/v1/rooms failed: HTTP ' + resp.status);
    const data = await resp.json();
    return Array.isArray(data.rooms) ? data.rooms : [];
  }

  async function fetchGames(lobbyUrl, roomId) {
    const base = trimTrailingSlashes(lobbyUrl || currentLobbyUrl);
    if (!base) throw new Error('Dropzone URL is required');
    const q = roomId ? ('?room=' + encodeURIComponent(roomId)) : '';
    const resp = await fetch(base + '/api/v1/games' + q, { redirect: 'error' });
    if (!resp.ok) throw new Error('GET /api/v1/games failed: HTTP ' + resp.status);
    const data = await resp.json();
    cachedGames = Array.isArray(data.games) ? data.games : [];
    return cachedGames;
  }

  async function fetchMissions(lobbyUrl) {
    const base = trimTrailingSlashes(lobbyUrl || currentLobbyUrl);
    if (!base) throw new Error('Dropzone URL is required');
    const resp = await fetch(base + '/api/v1/missions', { redirect: 'error' });
    if (!resp.ok) throw new Error('GET /api/v1/missions failed: HTTP ' + resp.status);
    const data = await resp.json();
    cachedMissions = Array.isArray(data.missions) ? data.missions : [];
    return cachedMissions;
  }

  async function fetchAndMountMission(lobbyUrl, missionName, autoLoad, expectedSha256) {
    const base = trimTrailingSlashes(lobbyUrl || currentLobbyUrl);
    const clean = sanitizeMisFilename(missionName);
    if (!base) throw new Error('Dropzone URL is required');
    if (!clean) throw new Error('Invalid or forbidden custom mission filename: ' + missionName);
    if (!modRef || !modRef.FS) throw new Error('WASM module not ready');

    let baseUrl;
    try {
      baseUrl = new URL(base);
    } catch (e) {
      throw new Error('Invalid Dropzone URL: ' + base);
    }
    if ((baseUrl.protocol !== 'http:' && baseUrl.protocol !== 'https:') ||
        baseUrl.username || baseUrl.password) {
      throw new Error('Dropzone URL must be http(s) without credentials');
    }

    const url = baseUrl.origin + '/mission/' + encodeURIComponent(clean);
    const resp = await fetch(url, { redirect: 'error' });
    if (!resp.ok) throw new Error('GET /mission/' + clean + ' failed: HTTP ' + resp.status);
    const buf = new Uint8Array(await resp.arrayBuffer());
    if (!validateMisBytes(buf)) {
      throw new Error('Downloaded mission failed Outwars .MIS v1.8/v1.9 structural validation');
    }

    const digest = await sha256Hex(buf);
    const wantSha = String(expectedSha256 || resp.headers.get('x-mission-sha256') || '').trim().toLowerCase();
    if (wantSha) {
      if (!/^[0-9a-f]{64}$/.test(wantSha) || !digest || digest !== wantSha) {
        throw new Error('Downloaded mission SHA-256 mismatch (expected ' + wantSha + ', got ' + digest + ')');
      }
    }

    const relPath = 'netmisn/' + clean;
    if (appRef && typeof appRef.writeMemfsFile === 'function') {
      appRef.writeMemfsFile(modRef.FS, relPath, buf);
    } else {
      try { modRef.FS.mkdir('/game'); } catch (e) {}
      try { modRef.FS.mkdir('/game/netmisn'); } catch (e) {}
      modRef.FS.writeFile('/game/' + relPath, buf);
    }

    const memfsPath = '/game/' + relPath;
    if (autoLoad && appRef && appRef.isEngineReady && appRef.isEngineReady() &&
        typeof modRef.ccall === 'function') {
      const stem = clean.replace(/\.mis$/i, '');
      modRef.ccall('ow_wasm_mp_load_net_mission', 'number',
        ['string', 'string', 'number'], [memfsPath, stem, 1]);
    }
    setStatusText('Fetched ' + clean + ' (' + buf.length + ' B) into MEMFS ' + memfsPath);
    return { name: clean, path: memfsPath, bytes: buf.length, sha256: digest };
  }

  async function joinTable(gameOrUrl, opts) {
    if (!modRef) throw new Error('WASM module not ready');
    if (appRef && typeof appRef.isEngineReady === 'function' && !appRef.isEngineReady()) {
      throw new Error('Mount local Outwars assets before joining a multiplayer table');
    }

    const options = opts || {};
    const lobbyBase = trimTrailingSlashes(options.lobbyUrl || currentLobbyUrl);
    let signalUrl = '';
    let customMisName = '';
    let customMisSha = '';

    if (typeof gameOrUrl === 'string') {
      signalUrl = gameOrUrl.trim();
    } else if (gameOrUrl && typeof gameOrUrl === 'object') {
      signalUrl = String(gameOrUrl.signal_url || '').trim();
      if (gameOrUrl.custom_mission && gameOrUrl.custom_mission.name) {
        customMisName = String(gameOrUrl.custom_mission.name);
        if (gameOrUrl.custom_mission.sha256) {
          customMisSha = String(gameOrUrl.custom_mission.sha256);
        }
      }
    }
    if (!signalUrl) throw new Error('Missing game signal_url');

    if (customMisName && lobbyBase) {
      try {
        await fetchAndMountMission(lobbyBase, customMisName, true, customMisSha);
      } catch (err) {
        setStatusText('Custom mission fetch warning: ' + err.message);
      }
    }

    const callsign = String(options.callsign || getCallsignValue());
    const password = String(options.password !== undefined ? options.password : getPasswordValue());

    const elSig = document.getElementById('input-signal-url');
    if (elSig) elSig.value = signalUrl;

    setStatusText('Connecting WebRTC ("ow-rel" / "ow-unrel") to ' + signalUrl + '…');
    if (appRef && typeof appRef.setNetStatus === 'function') {
      appRef.setNetStatus('Negotiating Dropzone WebRTC SDP/ICE with ' + signalUrl + '…');
    }

    let rc = -1;
    if (typeof modRef._ow_wasm_mp_connect_dropzone === 'function') {
      rc = modRef.ccall('ow_wasm_mp_connect_dropzone', 'number',
        ['string', 'string', 'string', 'string'],
        [signalUrl, callsign, password, lobbyBase]);
    } else {
      rc = modRef.ccall('ow_wasm_net_connect', 'number',
        ['string', 'string', 'string'],
        [signalUrl, callsign, password]);
    }

    if (rc === 0) {
      if (typeof modRef._ow_wasm_start_main_loop === 'function') {
        modRef._ow_wasm_start_main_loop();
      }
      const elLeave = document.getElementById('btn-net-disconnect');
      if (elLeave) elLeave.disabled = false;
      setStatusText('WebRTC SDP/ICE negotiating with Dropzone table…');
    } else {
      setStatusText('Join failed (code ' + rc + ')');
    }
    return rc;
  }

  function disconnect() {
    if (!modRef) return;
    if (typeof modRef._ow_wasm_mp_disconnect === 'function') {
      modRef._ow_wasm_mp_disconnect();
    } else if (typeof modRef._ow_wasm_net_disconnect === 'function') {
      modRef._ow_wasm_net_disconnect();
    }
    setStatusText('Disconnected from multiplayer session.');
  }

  function sendChat(text) {
    const clean = String(text || '').trim();
    if (!clean || !modRef || typeof modRef.ccall !== 'function') return -1;
    return modRef.ccall('ow_wasm_mp_send_chat', 'number', ['string'], [clean]);
  }

  function getStatus() {
    if (!modRef) return { role: 'offline', connected: false, welcomed: false, slot: 0 };
    try {
      const fn = (typeof modRef._ow_wasm_mp_get_stats_json === 'function')
        ? modRef._ow_wasm_mp_get_stats_json
        : modRef._ow_wasm_mp_status_json;
      if (typeof fn !== 'function') return { role: 'offline', connected: false, welcomed: false, slot: 0 };
      return JSON.parse(modRef.UTF8ToString(fn()));
    } catch (e) {
      return { role: 'offline', connected: false, welcomed: false, slot: 0 };
    }
  }

  function getRoster() {
    if (!modRef || typeof modRef._ow_wasm_mp_get_roster_json !== 'function') {
      return { local_slot: 0, mp_mode: 0, team_scores: [0, 0], players: [], ctf_flags: [] };
    }
    try {
      return JSON.parse(modRef.UTF8ToString(modRef._ow_wasm_mp_get_roster_json()));
    } catch (e) {
      return { local_slot: 0, mp_mode: 0, team_scores: [0, 0], players: [], ctf_flags: [] };
    }
  }

  function getChat() {
    if (!modRef || typeof modRef._ow_wasm_mp_get_chat_json !== 'function') {
      return [];
    }
    try {
      return JSON.parse(modRef.UTF8ToString(modRef._ow_wasm_mp_get_chat_json()));
    } catch (e) {
      return [];
    }
  }

  /* -------------------------------------------------------------------------
   * DOM UI Builders (Strictly createElement + textContent)
   * ------------------------------------------------------------------------- */

  function renderGamesList(games) {
    if (!elGamesList) return;
    elGamesList.replaceChildren();
    if (!games || games.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'ow-hint';
      empty.textContent = 'No active Dropzone tables in this room.';
      elGamesList.appendChild(empty);
      return;
    }
    for (const g of games) {
      const row = document.createElement('div');
      row.style.display = 'flex';
      row.style.justifyContent = 'space-between';
      row.style.alignItems = 'center';
      row.style.gap = '6px';
      row.style.padding = '4px 0';
      row.style.borderBottom = '1px solid rgba(255,255,255,0.08)';

      const meta = document.createElement('div');
      const title = document.createElement('div');
      title.style.fontWeight = '600';
      title.textContent = (g.has_password ? '[LOCK] ' : '') + (g.name || 'Table') +
        ' (' + (g.cur_players || 1) + '/' + (g.max_players || 8) + ')';
      const sub = document.createElement('div');
      sub.style.fontSize = '11px';
      sub.style.opacity = '0.8';
      sub.textContent = (g.mission || '?') + ' • ' + (g.mode || 'FFA') +
        ' • Host: ' + (g.host_callsign || 'Host');
      meta.appendChild(title);
      meta.appendChild(sub);

      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'ow-btn ow-btn-primary';
      btn.textContent = 'Join Table';
      btn.addEventListener('click', () => {
        joinTable(g).catch((err) => setStatusText('Join error: ' + err.message));
      });

      row.appendChild(meta);
      row.appendChild(btn);
      elGamesList.appendChild(row);
    }
  }

  function renderMissionsList(missions) {
    if (!elMissionsList) return;
    elMissionsList.replaceChildren();
    if (!missions || missions.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'ow-hint';
      empty.textContent = 'No custom .MIS files uploaded to Dropzone.';
      elMissionsList.appendChild(empty);
      return;
    }
    for (const m of missions) {
      const row = document.createElement('div');
      row.style.display = 'flex';
      row.style.justifyContent = 'space-between';
      row.style.alignItems = 'center';
      row.style.gap = '6px';
      row.style.padding = '3px 0';

      const info = document.createElement('span');
      info.style.fontSize = '11px';
      info.textContent = (m.name || '') + ' (' + (m.version || '') + ', ' +
        String(m.sha256 || '').slice(0, 8) + ')';

      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'ow-btn ow-btn-secondary';
      btn.textContent = 'Fetch .MIS';
      btn.addEventListener('click', () => {
        fetchAndMountMission(currentLobbyUrl, m.name, true, m.sha256 || '')
          .catch((err) => setStatusText('Fetch error: ' + err.message));
      });

      row.appendChild(info);
      row.appendChild(btn);
      elMissionsList.appendChild(row);
    }
  }

  function renderLiveRosterAndChat() {
    if (!modRef || !uiMounted) return;
    const st = getStatus();
    const roster = getRoster();
    const chat = getChat();

    if (elRosterList) {
      elRosterList.replaceChildren();
      const hdr = document.createElement('div');
      hdr.style.fontSize = '11px';
      hdr.style.opacity = '0.85';
      hdr.textContent = 'OWP2: ' + st.role +
        (st.welcomed ? (' (slot ' + st.slot + ', rx=' + (st.snapshots_rx || 0) + ')') : '');
      elRosterList.appendChild(hdr);

      if (Array.isArray(roster.players)) {
        for (const p of roster.players) {
          const line = document.createElement('div');
          line.style.fontSize = '11px';
          line.textContent = '#' + p.slot + ' ' + (p.callsign || 'Pilot') +
            ' | HP:' + p.hp + ' AR:' + p.armor + ' SCR:' + p.score;
          elRosterList.appendChild(line);
        }
      }
    }

    if (elChatLog && Array.isArray(chat)) {
      elChatLog.replaceChildren();
      const recent = chat.slice(-8);
      for (const c of recent) {
        const line = document.createElement('div');
        line.style.fontSize = '11px';
        line.textContent = '[' + (c.sender || ('Slot ' + c.slot)) + '] ' + (c.text || '');
        elChatLog.appendChild(line);
      }
    }
  }

  async function refreshDropzone() {
    currentLobbyUrl = trimTrailingSlashes(elLobbyInput ? elLobbyInput.value : currentLobbyUrl);
    if (!currentLobbyUrl) {
      setStatusText('Enter a Dropzone URL (e.g. http://127.0.0.1:27920).');
      return;
    }
    setStatusText('Refreshing Dropzone rooms, tables & custom missions…');
    try {
      const rooms = await fetchRooms(currentLobbyUrl);
      if (elRoomSelect) {
        const prev = elRoomSelect.value || currentRoomId;
        elRoomSelect.replaceChildren();
        const optAll = document.createElement('option');
        optAll.value = '';
        optAll.textContent = 'All Rooms';
        elRoomSelect.appendChild(optAll);
        for (const r of rooms) {
          const opt = document.createElement('option');
          opt.value = r.id;
          opt.textContent = r.name + ' (' + (r.game_count || 0) + ' tables)';
          if (r.id === prev) opt.selected = true;
          elRoomSelect.appendChild(opt);
        }
      }
      currentRoomId = elRoomSelect ? elRoomSelect.value : '';
      const [games, missions] = await Promise.all([
        fetchGames(currentLobbyUrl, currentRoomId),
        fetchMissions(currentLobbyUrl)
      ]);
      renderGamesList(games);
      renderMissionsList(missions);
      setStatusText('Dropzone online: ' + rooms.length + ' rooms, ' +
        games.length + ' tables, ' + missions.length + ' custom .MIS.');
    } catch (err) {
      setStatusText('Dropzone unreachable: ' + err.message);
    }
  }

  function mountUi(app) {
    if (uiMounted || !app || !app.slots || !app.slots.mp) return;
    uiMounted = true;

    const params = new URLSearchParams(window.location.search || '');
    const paramLobby = params.get('lobby') || '';
    currentLobbyUrl = trimTrailingSlashes(paramLobby);

    const root = document.createElement('div');
    root.style.marginTop = '10px';
    root.style.paddingTop = '8px';
    root.style.borderTop = '1px solid rgba(255,255,255,0.12)';

    const h3 = document.createElement('h3');
    h3.style.margin = '0 0 6px 0';
    h3.style.fontSize = '13px';
    h3.textContent = 'Outwars Dropzone Lobby';
    root.appendChild(h3);

    const urlField = document.createElement('label');
    urlField.className = 'ow-field';
    const urlLbl = document.createElement('span');
    urlLbl.textContent = 'Dropzone URL';
    elLobbyInput = document.createElement('input');
    elLobbyInput.id = 'input-dropzone-url';
    elLobbyInput.type = 'text';
    elLobbyInput.placeholder = 'http://127.0.0.1:27920';
    elLobbyInput.value = currentLobbyUrl;
    urlField.appendChild(urlLbl);
    urlField.appendChild(elLobbyInput);
    root.appendChild(urlField);

    const roomRow = document.createElement('div');
    roomRow.className = 'ow-btn-row';
    elRoomSelect = document.createElement('select');
    elRoomSelect.id = 'select-dropzone-room';
    const optDefault = document.createElement('option');
    optDefault.value = '';
    optDefault.textContent = 'All Rooms';
    elRoomSelect.appendChild(optDefault);
    elRoomSelect.addEventListener('change', () => {
      currentRoomId = elRoomSelect.value;
      if (currentLobbyUrl) {
        fetchGames(currentLobbyUrl, currentRoomId)
          .then(renderGamesList)
          .catch((e) => setStatusText('Filter error: ' + e.message));
      }
    });

    const btnRefresh = document.createElement('button');
    btnRefresh.id = 'btn-dropzone-refresh';
    btnRefresh.type = 'button';
    btnRefresh.className = 'ow-btn ow-btn-secondary';
    btnRefresh.textContent = 'Refresh';
    btnRefresh.addEventListener('click', refreshDropzone);

    roomRow.appendChild(elRoomSelect);
    roomRow.appendChild(btnRefresh);
    root.appendChild(roomRow);

    elDropzoneStatus = document.createElement('div');
    elDropzoneStatus.id = 'dropzone-status';
    elDropzoneStatus.className = 'ow-status';
    elDropzoneStatus.textContent = currentLobbyUrl
      ? ('Dropzone configured: ' + currentLobbyUrl)
      : 'Enter a Dropzone server URL and click Refresh.';
    root.appendChild(elDropzoneStatus);

    elGamesList = document.createElement('div');
    elGamesList.id = 'dropzone-games';
    elGamesList.style.marginTop = '6px';
    root.appendChild(elGamesList);

    elMissionsList = document.createElement('div');
    elMissionsList.id = 'dropzone-missions';
    elMissionsList.style.marginTop = '6px';
    root.appendChild(elMissionsList);

    elRosterList = document.createElement('div');
    elRosterList.id = 'mp-roster';
    elRosterList.style.marginTop = '8px';
    root.appendChild(elRosterList);

    elChatLog = document.createElement('div');
    elChatLog.id = 'mp-chat-log';
    elChatLog.style.marginTop = '6px';
    elChatLog.style.maxHeight = '96px';
    elChatLog.style.overflowY = 'auto';
    root.appendChild(elChatLog);

    const chatForm = document.createElement('div');
    chatForm.className = 'ow-btn-row';
    chatForm.style.marginTop = '4px';
    elChatInput = document.createElement('input');
    elChatInput.id = 'input-mp-chat';
    elChatInput.type = 'text';
    elChatInput.placeholder = 'Match chat…';
    elChatInput.maxLength = 190;
    const btnSendChat = document.createElement('button');
    btnSendChat.id = 'btn-mp-chat-send';
    btnSendChat.type = 'button';
    btnSendChat.className = 'ow-btn ow-btn-secondary';
    btnSendChat.textContent = 'Send';
    const submitChat = () => {
      const txt = elChatInput.value.trim();
      if (!txt) return;
      if (sendChat(txt) === 0) {
        elChatInput.value = '';
        renderLiveRosterAndChat();
      }
    };
    btnSendChat.addEventListener('click', submitChat);
    elChatInput.addEventListener('keydown', (ev) => {
      if (ev.key === 'Enter') {
        ev.preventDefault();
        submitChat();
      }
    });
    chatForm.appendChild(elChatInput);
    chatForm.appendChild(btnSendChat);
    root.appendChild(chatForm);

    app.slots.mp.replaceChildren(root);

    if (currentLobbyUrl) {
      refreshDropzone();
    }
  }

  const api = {
    init: (app) => {
      appRef = app;
      mountUi(app);
    },
    onWasmReady: (mod, app) => {
      modRef = mod;
      if (app) appRef = app;
      mountUi(appRef);
      renderLiveRosterAndChat();
    },
    onTelemetry: () => {
      renderLiveRosterAndChat();
    },
    refreshDropzone,
    fetchRooms,
    fetchGames,
    fetchMissions,
    fetchAndMountMission,
    joinTable,
    disconnect,
    sendChat,
    getStatus,
    getRoster,
    getChat
  };

  if (window.OWStage2 && typeof window.OWStage2.register === 'function') {
    window.OWStage2.register('mp', api);
  }
})();
