(() => {
  "use strict";

  const state = {
    callsign: loadCallsign(),
    activeRoom: "drop-bay-alpha",
    config: null,
    rooms: [],
    players: [],
    games: [],
    missions: [],
    chat: [],
    lastChatSeq: 0,
    ws: null,
    wsMode: "connecting",
    wsReconnectTimer: null,
    pollTimer: null,
    httpPlayerId: null,
    httpPlayerRoom: null,
    hostedTokens: new Map(), // game_id -> host_token
  };

  const els = {
    statPilots: document.getElementById("stat-pilots"),
    statGames: document.getElementById("stat-games"),
    statMissions: document.getElementById("stat-missions"),
    connPill: document.getElementById("conn-pill"),
    callsignForm: document.getElementById("callsign-form"),
    callsignInput: document.getElementById("callsign-input"),
    roomList: document.getElementById("room-list"),
    rosterCount: document.getElementById("roster-count"),
    rosterList: document.getElementById("roster-list"),
    missionList: document.getElementById("mission-list"),
    activeRoomTitle: document.getElementById("active-room-title"),
    activeRoomTopic: document.getElementById("active-room-topic"),
    filterMode: document.getElementById("filter-mode"),
    filterQuery: document.getElementById("filter-query"),
    filterOpen: document.getElementById("filter-open"),
    filterAllRooms: document.getElementById("filter-all-rooms"),
    tablesGrid: document.getElementById("tables-grid"),
    chatLog: document.getElementById("chat-log"),
    chatForm: document.getElementById("chat-form"),
    chatInput: document.getElementById("chat-input"),
    btnOpenHost: document.getElementById("btn-open-host"),
    btnOpenUpload: document.getElementById("btn-open-upload"),
    btnRefresh: document.getElementById("btn-refresh"),
    hostModal: document.getElementById("host-modal"),
    hostForm: document.getElementById("host-form"),
    hostName: document.getElementById("host-name"),
    hostRoom: document.getElementById("host-room"),
    hostMode: document.getElementById("host-mode"),
    hostMission: document.getElementById("host-mission"),
    hostMaxPlayers: document.getElementById("host-max-players"),
    hostPassword: document.getElementById("host-password"),
    hostSignalMode: document.getElementById("host-signal-mode"),
    hostDirectWrap: document.getElementById("host-direct-url-wrap"),
    hostDirectUrl: document.getElementById("host-direct-url"),
    hostIceServers: document.getElementById("host-ice-servers"),
    uploadModal: document.getElementById("upload-modal"),
    uploadForm: document.getElementById("upload-form"),
    uploadFile: document.getElementById("upload-file"),
    uploadName: document.getElementById("upload-name"),
    uploadReceipt: document.getElementById("upload-receipt"),
    toast: document.getElementById("toast"),
  };

  function loadCallsign() {
    try {
      const saved = window.localStorage.getItem("ow_dropzone_callsign");
      if (saved && saved.trim().length > 0) return saved.trim().slice(0, 32);
    } catch (_) {}
    const suffix = Math.floor(1000 + Math.random() * 9000);
    return `Trooper-${suffix}`;
  }

  function saveCallsign(name) {
    state.callsign = name;
    try {
      window.localStorage.setItem("ow_dropzone_callsign", name);
    } catch (_) {}
  }

  let toastTimer = null;
  function showToast(msg) {
    els.toast.textContent = msg;
    els.toast.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => els.toast.classList.add("hidden"), 3400);
  }

  function setConnMode(mode, label) {
    state.wsMode = mode;
    els.connPill.dataset.mode = mode;
    els.connPill.textContent = label;
  }

  async function apiJson(url, opts = {}) {
    const res = await fetch(url, opts);
    if (res.status === 204) return null;
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      throw new Error(data.error || `HTTP ${res.status}`);
    }
    return data;
  }

  function formatTime(ms) {
    const d = new Date(ms || Date.now());
    const hh = String(d.getHours()).padStart(2, "0");
    const mm = String(d.getMinutes()).padStart(2, "0");
    const ss = String(d.getSeconds()).padStart(2, "0");
    return `${hh}:${mm}:${ss}`;
  }

  async function copyText(text, label) {
    try {
      await navigator.clipboard.writeText(text);
      showToast(`Copied ${label}`);
    } catch (_) {
      window.prompt(`Copy ${label}:`, text);
    }
  }

  /* ---- Rendering ---- */

  function renderTelemetry() {
    const totalPilots = state.rooms.reduce((acc, r) => acc + (r.player_count || 0), 0);
    const totalGames = state.rooms.reduce((acc, r) => acc + (r.game_count || 0), 0);
    els.statPilots.textContent = String(totalPilots);
    els.statGames.textContent = String(totalGames);
    els.statMissions.textContent = String(state.missions.length);
  }

  function renderRooms() {
    els.roomList.textContent = "";
    for (const r of state.rooms) {
      const li = document.createElement("li");
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "dz-room-btn" + (r.id === state.activeRoom ? " active" : "");
      btn.addEventListener("click", () => switchRoom(r.id));

      const nameSpan = document.createElement("span");
      nameSpan.className = "dz-room-name";
      nameSpan.textContent = r.name;

      const badges = document.createElement("span");
      badges.className = "dz-room-badges";

      const pBadge = document.createElement("span");
      pBadge.className = "dz-badge-pilots";
      pBadge.title = "Pilots online";
      pBadge.textContent = `${r.player_count}P`;

      const gBadge = document.createElement("span");
      gBadge.className = "dz-badge-games";
      gBadge.title = "Active tables";
      gBadge.textContent = `${r.game_count}G`;

      badges.append(pBadge, gBadge);
      btn.append(nameSpan, badges);
      li.append(btn);
      els.roomList.append(li);

      if (r.id === state.activeRoom) {
        els.activeRoomTitle.textContent = r.name.toUpperCase();
        els.activeRoomTopic.textContent = r.topic;
      }
    }
    renderTelemetry();
  }

  function renderRoster() {
    els.rosterCount.textContent = String(state.players.length);
    els.rosterList.textContent = "";
    if (state.players.length === 0) {
      const li = document.createElement("li");
      li.className = "dz-roster-item";
      li.textContent = "No pilots in bay";
      els.rosterList.append(li);
      return;
    }
    for (const p of state.players) {
      const li = document.createElement("li");
      li.className = "dz-roster-item";

      const left = document.createElement("span");
      const dot = document.createElement("span");
      dot.className = "dz-roster-dot";
      const label = document.createElement("span");
      label.textContent = p.callsign;
      if (p.callsign.toLowerCase() === state.callsign.toLowerCase()) {
        label.className = "dz-roster-self";
      }
      left.append(dot, label);

      const tag = document.createElement("span");
      tag.className = "dz-tag";
      tag.textContent = p.via_ws ? "WS" : "HTTP";

      li.append(left, tag);
      els.rosterList.append(li);
    }
  }

  function renderMissions() {
    els.missionList.textContent = "";
    if (state.missions.length === 0) {
      const li = document.createElement("li");
      li.className = "dz-mission-item";
      li.textContent = "No custom .MIS files uploaded yet.";
      els.missionList.append(li);
    } else {
      for (const m of state.missions) {
        const li = document.createElement("li");
        li.className = "dz-mission-item";

        const top = document.createElement("div");
        top.className = "dz-mission-top";

        const link = document.createElement("a");
        link.className = "dz-mission-name";
        link.href = m.url;
        link.textContent = m.name;
        link.title = `Download ${m.name} (SHA-256: ${m.sha256})`;

        const ver = document.createElement("span");
        ver.className = "dz-tag";
        ver.textContent = m.version;

        top.append(link, ver);

        const meta = document.createElement("div");
        meta.className = "dz-mission-meta";
        const kb = (m.size_bytes / 1024).toFixed(1);
        const info = document.createElement("span");
        info.textContent = `${kb} KB · ${m.sha256.slice(0, 12)}…`;

        const copyBtn = document.createElement("button");
        copyBtn.type = "button";
        copyBtn.className = "dz-btn dz-btn-xs";
        copyBtn.textContent = "SHA";
        copyBtn.title = `Copy full SHA-256 for ${m.name}`;
        copyBtn.addEventListener("click", () => copyText(m.sha256, `${m.name} SHA-256`));

        meta.append(info, copyBtn);
        li.append(top, meta);
        els.missionList.append(li);
      }
    }
    populateMissionSelect();
    renderTelemetry();
  }

  function renderTables() {
    const modeFilter = els.filterMode.value;
    const qFilter = els.filterQuery.value.trim().toLowerCase();
    const openOnly = els.filterOpen.checked;

    const visible = state.games.filter((g) => {
      if (!els.filterAllRooms.checked && g.room_id !== state.activeRoom) return false;
      if (modeFilter && g.mode.toLowerCase() !== modeFilter.toLowerCase()) return false;
      if (openOnly && (g.status !== "open" || g.cur_players >= g.max_players)) return false;
      if (qFilter) {
        const hay = `${g.name} ${g.host_callsign} ${g.mission} ${g.mode}`.toLowerCase();
        if (!hay.includes(qFilter)) return false;
      }
      return true;
    });

    els.tablesGrid.textContent = "";
    if (visible.length === 0) {
      const empty = document.createElement("div");
      empty.className = "dz-empty";
      empty.textContent = "No active game tables match your filters. Click + HOST GAME TABLE to open a launch bay.";
      els.tablesGrid.append(empty);
      return;
    }

    for (const g of visible) {
      const card = document.createElement("article");
      const isFull = g.cur_players >= g.max_players || g.status === "full";
      card.className = "dz-table-card" + (isFull ? " is-full" : "");

      const head = document.createElement("div");
      head.className = "dz-table-head";

      const num = document.createElement("span");
      num.className = "dz-table-num";
      num.textContent = `TBL #${String(g.table_number).padStart(2, "0")}`;

      const title = document.createElement("h3");
      title.className = "dz-table-title";
      title.textContent = g.name;

      head.append(num, title);

      const flags = document.createElement("div");
      flags.className = "dz-table-flags";

      const modeChip = document.createElement("span");
      modeChip.className = "dz-chip dz-chip-mode";
      modeChip.textContent = g.mode;
      flags.append(modeChip);

      const sigChip = document.createElement("span");
      sigChip.className = "dz-chip";
      sigChip.textContent = g.signaling_mode === "direct" ? "DIRECT" : "RELAY";
      flags.append(sigChip);

      if (g.has_password) {
        const lockChip = document.createElement("span");
        lockChip.className = "dz-chip dz-chip-lock";
        lockChip.textContent = "LOCKED";
        flags.append(lockChip);
      }
      if (g.custom_mission) {
        const cmChip = document.createElement("span");
        cmChip.className = "dz-chip";
        cmChip.title = `Custom .MIS SHA-256: ${g.custom_mission.sha256}`;
        cmChip.textContent = "CUSTOM .MIS";
        flags.append(cmChip);
      }

      const meta = document.createElement("div");
      meta.className = "dz-table-meta";

      const hostMission = document.createElement("div");
      hostMission.append("Host: ");
      const hostStrong = document.createElement("strong");
      hostStrong.textContent = g.host_callsign;
      hostMission.append(hostStrong, " · Map: ");
      const mapStrong = document.createElement("strong");
      mapStrong.textContent = g.mission;
      hostMission.append(mapStrong);

      const slots = document.createElement("div");
      slots.className = "dz-slots";
      for (let i = 0; i < g.max_players; i++) {
        const pip = document.createElement("span");
        pip.className = "dz-pip" + (i < g.cur_players ? " filled" : "");
        slots.append(pip);
      }
      const slotText = document.createElement("span");
      slotText.textContent = ` ${g.cur_players}/${g.max_players}`;
      slots.append(slotText);

      meta.append(hostMission, slots);

      const actions = document.createElement("div");
      actions.className = "dz-table-card-actions";

      const btnWasm = document.createElement("a");
      btnWasm.className = "dz-btn dz-btn-sm dz-btn-accent";
      btnWasm.href = g.wasm_join_url;
      btnWasm.textContent = "JOIN (BROWSER)";
      btnWasm.title = `Open browser WebAssembly client for ${g.name}`;

      const btnSignal = document.createElement("button");
      btnSignal.type = "button";
      btnSignal.className = "dz-btn dz-btn-sm";
      btnSignal.textContent = "COPY SIGNAL URL";
      btnSignal.title = `Copy Phase 3 OW_NET_SIGNAL=${g.signal_url}`;
      btnSignal.addEventListener("click", () => copyText(g.signal_url, "OW_NET_SIGNAL URL"));

      const btnUri = document.createElement("button");
      btnUri.type = "button";
      btnUri.className = "dz-btn dz-btn-sm";
      btnUri.textContent = "JOIN URI";
      btnUri.addEventListener("click", () => copyText(g.join_uri, "openoutwars:// join URI"));

      actions.append(btnWasm, btnSignal, btnUri);

      if (g.custom_mission) {
        const dl = document.createElement("a");
        dl.className = "dz-btn dz-btn-sm";
        dl.href = g.custom_mission.url;
        dl.textContent = "GET .MIS";
        actions.append(dl);
      }

      if (state.hostedTokens.has(g.id)) {
        const closeBtn = document.createElement("button");
        closeBtn.type = "button";
        closeBtn.className = "dz-btn dz-btn-sm dz-btn-danger";
        closeBtn.textContent = "CLOSE TABLE";
        closeBtn.addEventListener("click", () => closeHostedGame(g.id));
        actions.append(closeBtn);
      }

      card.append(head, flags, meta, actions);
      els.tablesGrid.append(card);
    }
  }

  function appendChatLine(msg) {
    if (msg.seq && msg.seq <= state.lastChatSeq) return;
    if (msg.seq) state.lastChatSeq = msg.seq;
    state.chat.push(msg);

    const div = document.createElement("div");
    div.className = `dz-chat-line kind-${msg.kind || "chat"}`;

    const ts = document.createElement("span");
    ts.className = "dz-chat-ts";
    ts.textContent = `[${formatTime(msg.timestamp_ms)}]`;

    const sender = document.createElement("span");
    sender.className = "dz-chat-sender";
    sender.textContent = msg.kind === "action" ? `* ${msg.sender}` : `<${msg.sender}>`;

    const body = document.createElement("span");
    body.textContent = msg.text;

    div.append(ts, sender, body);
    els.chatLog.append(div);
    els.chatLog.scrollTop = els.chatLog.scrollHeight;
  }

  function resetChat(messages) {
    state.chat = [];
    state.lastChatSeq = 0;
    els.chatLog.textContent = "";
    for (const m of messages) {
      appendChatLine(m);
    }
  }

  function populateConfigSelects() {
    if (!state.config) return;
    els.filterMode.textContent = "";
    const allOpt = document.createElement("option");
    allOpt.value = "";
    allOpt.textContent = "All Modes";
    els.filterMode.append(allOpt);

    els.hostMode.textContent = "";
    for (const mode of state.config.game_modes) {
      const o1 = document.createElement("option");
      o1.value = mode;
      o1.textContent = mode;
      els.filterMode.append(o1);

      const o2 = document.createElement("option");
      o2.value = mode;
      o2.textContent = mode;
      els.hostMode.append(o2);
    }
    els.hostIceServers.value = (state.config.default_ice_servers || []).join(", ");
    const directOpt = els.hostSignalMode.querySelector('option[value="direct"]');
    if (directOpt) {
      const enabled = Boolean(state.config.allow_direct_signaling);
      directOpt.disabled = !enabled;
      directOpt.hidden = !enabled;
      if (!enabled && els.hostSignalMode.value === "direct") {
        els.hostSignalMode.value = "relay";
        els.hostDirectWrap.classList.add("hidden");
      }
    }
    populateMissionSelect();
  }

  function populateRoomSelect() {
    els.hostRoom.textContent = "";
    for (const r of state.rooms) {
      const opt = document.createElement("option");
      opt.value = r.id;
      opt.textContent = r.name;
      if (r.id === state.activeRoom) opt.selected = true;
      els.hostRoom.append(opt);
    }
  }

  function populateMissionSelect() {
    const prev = els.hostMission.value;
    els.hostMission.textContent = "";
    if (state.missions.length > 0) {
      const grpCustom = document.createElement("optgroup");
      grpCustom.label = "Uploaded Custom Missions (.MIS)";
      for (const m of state.missions) {
        const opt = document.createElement("option");
        opt.value = m.name;
        opt.textContent = `${m.name} (${m.version}, ${(m.size_bytes / 1024).toFixed(1)} KB)`;
        grpCustom.append(opt);
      }
      els.hostMission.append(grpCustom);
    }
    const grpClassic = document.createElement("optgroup");
    grpClassic.label = "Classic Outwars Network Arenas";
    for (const name of (state.config?.classic_missions || ["anub1m.mis"])) {
      const opt = document.createElement("option");
      opt.value = name;
      opt.textContent = name;
      grpClassic.append(opt);
    }
    els.hostMission.append(grpClassic);
    if (prev) els.hostMission.value = prev;
  }

  /* ---- Data Sync & WebSocket / HTTP Polling Fallback ---- */

  async function refreshRoomsAndGames() {
    const [roomsData, gamesData, missionsData] = await Promise.all([
      apiJson("/api/v1/rooms"),
      apiJson("/api/v1/games"),
      apiJson("/api/v1/missions"),
    ]);
    state.rooms = roomsData.rooms || [];
    state.games = gamesData.games || [];
    state.missions = missionsData.missions || [];
    renderRooms();
    populateRoomSelect();
    renderMissions();
    renderTables();
  }

  function stopPolling() {
    if (state.pollTimer) {
      clearInterval(state.pollTimer);
      state.pollTimer = null;
    }
  }

  function leaveHttpPresence() {
    if (!state.httpPlayerId || !state.httpPlayerRoom) return;
    const pid = state.httpPlayerId;
    const rid = state.httpPlayerRoom;
    state.httpPlayerId = null;
    state.httpPlayerRoom = null;
    fetch(
      `/api/v1/rooms/${encodeURIComponent(rid)}/players/${encodeURIComponent(pid)}`,
      { method: "DELETE", keepalive: true }
    ).catch(() => {});
  }

  async function startHttpPollingFallback() {
    stopPolling();
    leaveHttpPresence();
    setConnMode("poll", "HTTP POLL");
    const targetRoom = state.activeRoom;
    try {
      const joined = await apiJson(`/api/v1/rooms/${encodeURIComponent(targetRoom)}/join`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ callsign: state.callsign }),
      });
      if (state.activeRoom === targetRoom && state.wsMode === "poll") {
        state.httpPlayerId = joined.player.player_id;
        state.httpPlayerRoom = targetRoom;
      } else {
        fetch(
          `/api/v1/rooms/${encodeURIComponent(targetRoom)}/players/${encodeURIComponent(joined.player.player_id)}`,
          { method: "DELETE", keepalive: true }
        ).catch(() => {});
      }
    } catch (_) {}

    const tick = async () => {
      try {
        const snap = await apiJson(
          `/api/v1/rooms/${encodeURIComponent(state.activeRoom)}/snapshot`
        );
        state.players = snap.players || [];
        renderRoster();
        for (const m of snap.recent_chat || []) {
          appendChatLine(m);
        }
        await refreshRoomsAndGames();
        if (state.httpPlayerId) {
          await apiJson(
            `/api/v1/rooms/${encodeURIComponent(state.activeRoom)}/players/${encodeURIComponent(state.httpPlayerId)}/heartbeat`,
            { method: "POST" }
          ).catch(() => {});
        }
      } catch (_) {}
    };
    await tick();
    state.pollTimer = setInterval(tick, 3000);
  }

  function connectRoomWs() {
    clearTimeout(state.wsReconnectTimer);
    if (state.ws) {
      try { state.ws.close(); } catch (_) {}
      state.ws = null;
    }
    setConnMode("connecting", "LINKING...");

    const proto = window.location.protocol === "https:" ? "wss:" : "ws:";
    const wsUrl = `${proto}//${window.location.host}/ws/rooms/${encodeURIComponent(state.activeRoom)}?callsign=${encodeURIComponent(state.callsign)}`;

    let ws;
    try {
      ws = new WebSocket(wsUrl);
    } catch (_) {
      startHttpPollingFallback();
      return;
    }
    state.ws = ws;

    ws.addEventListener("open", () => {
      stopPolling();
      leaveHttpPresence();
      setConnMode("ws", "WS LIVE");
    });

    ws.addEventListener("message", (ev) => {
      let msg;
      try {
        msg = JSON.parse(ev.data);
      } catch (_) {
        return;
      }
      switch (msg.event) {
        case "welcome":
          state.players = msg.players || [];
          state.missions = msg.missions || [];
          resetChat(msg.recent_chat || []);
          renderRoster();
          renderMissions();
          refreshRoomsAndGames().catch(() => {});
          break;
        case "chat":
          appendChatLine(msg.message);
          break;
        case "presence_join":
          state.players = state.players.filter((p) => p.player_id !== msg.player.player_id);
          state.players.push(msg.player);
          state.players.sort((a, b) => a.callsign.localeCompare(b.callsign));
          renderRoster();
          refreshRoomsAndGames().catch(() => {});
          break;
        case "presence_leave":
          state.players = state.players.filter((p) => p.player_id !== msg.player_id);
          renderRoster();
          refreshRoomsAndGames().catch(() => {});
          break;
        case "game_created":
        case "game_updated":
          state.games = state.games.filter((g) => g.id !== msg.game.id);
          state.games.push(msg.game);
          state.games.sort((a, b) => a.table_number - b.table_number);
          renderTables();
          refreshRoomsAndGames().catch(() => {});
          break;
        case "game_removed":
          state.games = state.games.filter((g) => g.id !== msg.game_id);
          renderTables();
          refreshRoomsAndGames().catch(() => {});
          break;
        case "mission_uploaded":
          state.missions = state.missions.filter(
            (m) => m.name.toLowerCase() !== msg.mission.name.toLowerCase()
          );
          state.missions.push(msg.mission);
          renderMissions();
          break;
        default:
          break;
      }
    });

    ws.addEventListener("close", () => {
      if (state.ws !== ws) return;
      state.ws = null;
      startHttpPollingFallback();
      state.wsReconnectTimer = setTimeout(connectRoomWs, 6000);
    });
  }

  function switchRoom(roomId) {
    if (roomId === state.activeRoom) return;
    stopPolling();
    leaveHttpPresence();
    state.activeRoom = roomId;
    state.lastChatSeq = 0;
    renderRooms();
    populateRoomSelect();
    connectRoomWs();
  }

  /* ---- Actions ---- */

  async function sendChat(raw) {
    const text = raw.trim();
    if (!text) return;
    if (text === "/clear") {
      els.chatLog.textContent = "";
      return;
    }
    if (text === "/help") {
      appendChatLine({
        seq: 0,
        sender: "Dropzone",
        kind: "system",
        timestamp_ms: Date.now(),
        text: "Commands: /me <action>, /clear, /help. Use + HOST GAME TABLE to advertise a match, or COPY SIGNAL URL for Phase 3 desktop OW_NET_SIGNAL.",
      });
      return;
    }
    let kind = "chat";
    let body = text;
    if (text.startsWith("/me ")) {
      kind = "action";
      body = text.slice(4).trim();
      if (!body) return;
    }

    if (state.ws && state.ws.readyState === WebSocket.OPEN) {
      state.ws.send(JSON.stringify({ cmd: kind === "action" ? "action" : "chat", text: body }));
    } else {
      await apiJson(`/api/v1/rooms/${encodeURIComponent(state.activeRoom)}/chat`, {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ callsign: state.callsign, text: body, kind }),
      });
    }
  }

  async function closeHostedGame(gameId) {
    const token = state.hostedTokens.get(gameId);
    if (!token) return;
    try {
      await apiJson(`/api/v1/games/${encodeURIComponent(gameId)}`, {
        method: "DELETE",
        headers: { "X-Host-Token": token },
      });
      state.hostedTokens.delete(gameId);
      showToast("Closed hosted table");
      await refreshRoomsAndGames();
    } catch (err) {
      showToast(`Close failed: ${err.message}`);
    }
  }

  function openModal(id) {
    document.getElementById(id).classList.remove("hidden");
  }

  function closeModal(id) {
    document.getElementById(id).classList.add("hidden");
  }

  /* ---- Event Wiring ---- */

  els.callsignInput.value = state.callsign;
  els.callsignForm.addEventListener("submit", (e) => {
    e.preventDefault();
    const next = els.callsignInput.value.trim();
    if (!next) return;
    saveCallsign(next);
    showToast(`Callsign set to ${next}`);
    connectRoomWs();
  });

  els.chatForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const val = els.chatInput.value;
    els.chatInput.value = "";
    try {
      await sendChat(val);
    } catch (err) {
      showToast(`Chat error: ${err.message}`);
    }
  });

  els.filterMode.addEventListener("change", renderTables);
  els.filterQuery.addEventListener("input", renderTables);
  els.filterOpen.addEventListener("change", renderTables);
  els.filterAllRooms.addEventListener("change", renderTables);
  els.btnRefresh.addEventListener("click", () => {
    refreshRoomsAndGames().then(() => showToast("Synced dropzone directory")).catch(() => {});
  });

  function resetHostForm() {
    els.hostForm.reset();
    els.hostDirectWrap.classList.add("hidden");
    els.hostDirectUrl.value = "";
    els.hostIceServers.value = (state.config?.default_ice_servers || []).join(", ");
    populateRoomSelect();
    populateMissionSelect();
  }

  els.btnOpenHost.addEventListener("click", () => {
    resetHostForm();
    openModal("host-modal");
    els.hostName.focus();
  });

  els.btnOpenUpload.addEventListener("click", () => {
    els.uploadReceipt.classList.add("hidden");
    els.uploadForm.reset();
    openModal("upload-modal");
  });

  els.hostSignalMode.addEventListener("change", () => {
    els.hostDirectWrap.classList.toggle("hidden", els.hostSignalMode.value !== "direct");
  });

  els.uploadFile.addEventListener("change", () => {
    const f = els.uploadFile.files?.[0];
    if (f && !els.uploadName.value.trim()) {
      els.uploadName.value = f.name;
    }
  });

  document.querySelectorAll("[data-close-modal]").forEach((btn) => {
    btn.addEventListener("click", () => closeModal(btn.dataset.closeModal));
  });

  els.hostForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const iceList = els.hostIceServers.value
      .split(/[,;]/)
      .map((s) => s.trim())
      .filter(Boolean);
    const missionVal = els.hostMission.value;
    const isUploadedCustom = state.missions.some(
      (m) => m.name.toLowerCase() === missionVal.toLowerCase()
    );
    const payload = {
      room_id: els.hostRoom.value || state.activeRoom,
      name: els.hostName.value.trim(),
      host_callsign: state.callsign,
      mission: missionVal,
      mode: els.hostMode.value,
      max_players: Number(els.hostMaxPlayers.value) || 4,
      password: els.hostPassword.value || undefined,
      signaling_mode: els.hostSignalMode.value,
      direct_signal_url:
        els.hostSignalMode.value === "direct" ? els.hostDirectUrl.value.trim() : undefined,
      ice_servers: iceList.length > 0 ? iceList : undefined,
      custom_mission: isUploadedCustom ? missionVal : undefined,
    };
    try {
      const created = await apiJson("/api/v1/games", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(payload),
      });
      state.hostedTokens.set(created.game.id, created.host_token);
      closeModal("host-modal");
      resetHostForm();
      showToast(`Table #${created.game.table_number} live! Signal URL ready.`);
      await refreshRoomsAndGames();
    } catch (err) {
      showToast(`Host failed: ${err.message}`);
    }
  });

  els.uploadForm.addEventListener("submit", async (e) => {
    e.preventDefault();
    const file = els.uploadFile.files?.[0];
    const targetName = els.uploadName.value.trim();
    if (!file || !targetName) return;
    try {
      const buf = await file.arrayBuffer();
      const meta = await apiJson(
        `/api/v1/missions/${encodeURIComponent(targetName)}?uploader=${encodeURIComponent(state.callsign)}`,
        {
          method: "POST",
          headers: { "Content-Type": "application/octet-stream" },
          body: buf,
        }
      );
      els.uploadReceipt.textContent = `VERIFIED ${meta.version} · ${meta.size_bytes} bytes · SHA-256: ${meta.sha256}`;
      els.uploadReceipt.classList.remove("hidden");
      showToast(`Uploaded ${meta.name}`);
      await refreshRoomsAndGames();
    } catch (err) {
      showToast(`Upload rejected: ${err.message}`);
    }
  });

  // Heartbeat locally hosted tables every 20s so they stay alive while browser tab is open.
  setInterval(() => {
    for (const [gameId, token] of state.hostedTokens.entries()) {
      apiJson(`/api/v1/games/${encodeURIComponent(gameId)}/heartbeat`, {
        method: "POST",
        headers: { "X-Host-Token": token },
      }).catch(() => state.hostedTokens.delete(gameId));
    }
  }, 20000);

  window.addEventListener("beforeunload", () => {
    leaveHttpPresence();
  });

  // Boot sequence
  (async function boot() {
    try {
      state.config = await apiJson("/api/v1/config");
      populateConfigSelects();
      await refreshRoomsAndGames();
      connectRoomWs();
    } catch (err) {
      showToast(`Boot error: ${err.message}`);
    }
  })();
})();
