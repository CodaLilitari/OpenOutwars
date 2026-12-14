/* OpenOutwars Stage 2: Browser WebAudio Spatial SFX Bridge, Shell & HUD Controls.
 *
 * Registers cleanly on window.OWStage2.register('render_shell', ...).
 * Strictly zero innerHTML, zero external CDNs, zero bundled game assets.
 */
(function () {
  'use strict';

  const DIK = {
    ESCAPE: 0x01,
    TAB:    0x0F,
    RETURN: 0x1C,
    SPACE:  0x39,
    UP:     0xC8,
    DOWN:   0xD0,
    LEFT:   0xCB,
    RIGHT:  0xCD,
    BACK:   0x0E
  };

  let app = null;
  let mod = null;
  let localAudioCtx = null;
  let noiseBuffer = null;
  let pollHandle = null;
  let musicAudio = null;
  let activeMusicTrack = 0;
  let activeWeaponSlot = 0;
  let chatBarVisible = false;
  let lastShellActive = false;

  let elToolbar = null;
  let elPauseBtn = null;
  let elSuitSel = null;
  let elWeaponBadge = null;
  let elAudioMeter = null;
  let elChatWrap = null;
  let elChatInput = null;
  let elChatSend = null;

  function getAudioContext() {
    if (app && typeof app.isAudioMuted === 'function' && app.isAudioMuted()) {
      return null;
    }
    if (app && typeof app.getAudioContext === 'function') {
      const shared = app.getAudioContext();
      if (shared) {
        if (shared.state === 'suspended') {
          shared.resume().catch(() => {});
        }
        return shared;
      }
    }
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return null;
    if (!localAudioCtx) {
      try {
        localAudioCtx = new AC();
      } catch (e) {
        return null;
      }
    }
    if (localAudioCtx.state === 'suspended') {
      localAudioCtx.resume().catch(() => {});
    }
    return localAudioCtx;
  }

  function ensureNoiseBuffer(ctx) {
    if (noiseBuffer && noiseBuffer.sampleRate === ctx.sampleRate) {
      return noiseBuffer;
    }
    const len = Math.floor(ctx.sampleRate * 0.5);
    const buf = ctx.createBuffer(1, len, ctx.sampleRate);
    const ch = buf.getChannelData(0);
    for (let i = 0; i < len; i++) {
      ch[i] = Math.random() * 2.0 - 1.0;
    }
    noiseBuffer = buf;
    return buf;
  }

  function makeSpatialChain(ctx, ev, baseGain) {
    const gain = ctx.createGain();
    let atten = 1.0;
    if (ev.positional && typeof ev.dist === 'number' && ev.dist > 400) {
      atten = Math.max(0.08, Math.min(1.0, 2600.0 / (ev.dist + 1800.0)));
    }
    const volPct = (typeof ev.vol === 'number' && ev.vol > 0) ? (ev.vol / 100.0) : 1.0;
    const peak = Math.max(0.01, Math.min(0.65, baseGain * volPct * atten));
    gain.gain.setValueAtTime(peak, ctx.currentTime);

    if (typeof ctx.createStereoPanner === 'function') {
      const panner = ctx.createStereoPanner();
      const p = (typeof ev.pan === 'number') ? Math.max(-1.0, Math.min(1.0, ev.pan)) : 0.0;
      panner.pan.setValueAtTime(p, ctx.currentTime);
      gain.connect(panner);
      panner.connect(ctx.destination);
    } else {
      gain.connect(ctx.destination);
    }
    return { gain, peak };
  }

  function playTone(ctx, ev, type, fStart, fEnd, dur, baseGain) {
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const { gain, peak } = makeSpatialChain(ctx, ev, baseGain);
    osc.type = type;
    osc.frequency.setValueAtTime(fStart, now);
    if (fEnd !== fStart) {
      osc.frequency.exponentialRampToValueAtTime(Math.max(24, fEnd), now + dur);
    }
    gain.gain.setValueAtTime(peak, now);
    gain.gain.exponentialRampToValueAtTime(0.0008, now + dur);
    osc.connect(gain);
    osc.start(now);
    osc.stop(now + dur + 0.01);
  }

  function playNoise(ctx, ev, filterType, freq, dur, baseGain) {
    const now = ctx.currentTime;
    const src = ctx.createBufferSource();
    src.buffer = ensureNoiseBuffer(ctx);
    const flt = ctx.createBiquadFilter();
    flt.type = filterType;
    flt.frequency.setValueAtTime(freq, now);
    const { gain, peak } = makeSpatialChain(ctx, ev, baseGain);
    gain.gain.setValueAtTime(peak, now);
    gain.gain.exponentialRampToValueAtTime(0.0008, now + dur);
    src.connect(flt);
    flt.connect(gain);
    src.start(now);
    src.stop(now + dur + 0.01);
  }

  function tryPlayMemfsMusicTrack(trackNum) {
    if (!mod || !mod.FS || trackNum < 2 || trackNum > 31) return;
    if (trackNum === activeMusicTrack && musicAudio && !musicAudio.paused) return;
    const padded = String(trackNum).padStart(2, '0');
    const paths = [
      `/game/music/Track${padded}.ogg`,
      `/game/music/track${padded}.ogg`
    ];
    let bytes = null;
    for (const p of paths) {
      try {
        bytes = mod.FS.readFile(p);
        break;
      } catch (e) {
        /* track not mounted in MEMFS */
      }
    }
    if (!bytes) return;
    if (musicAudio) {
      musicAudio.pause();
      if (musicAudio._owUrl) {
        URL.revokeObjectURL(musicAudio._owUrl);
      }
    }
    const blob = new Blob([bytes], { type: 'audio/ogg' });
    const url = URL.createObjectURL(blob);
    const el = new Audio(url);
    el.loop = true;
    el.volume = 0.35;
    el._owUrl = url;
    activeMusicTrack = trackNum;
    musicAudio = el;
    if (!(app && app.isAudioMuted && app.isAudioMuted())) {
      el.play().catch(() => {});
    }
  }

  function playWebAudioEvent(ev) {
    if (!ev || !ev.kind) return;
    if (ev.kind === 'music') {
      tryPlayMemfsMusicTrack(ev.track | 0);
      return;
    }
    const ctx = getAudioContext();
    if (!ctx) return;

    switch (ev.kind) {
      case 'weapon': {
        const wid = ev.param | 0;
        if (wid === 0 || wid === 17) {
          /* Pulse Rifle / Plasma Cannon crisp laser pulse */
          playTone(ctx, ev, 'sawtooth', wid === 17 ? 880 : 1240, 180, 0.11, 0.22);
        } else if (wid === 2 || wid === 3 || wid === 5 || wid === 13 || wid === 18) {
          /* Grenade / Rocket / Missile launch thump */
          playTone(ctx, ev, 'triangle', 220, 58, 0.18, 0.28);
          playNoise(ctx, ev, 'bandpass', 640, 0.14, 0.20);
        } else if (wid === 16) {
          /* Flamethrower hiss */
          playNoise(ctx, ev, 'bandpass', 920, 0.12, 0.16);
        } else {
          /* Auto-rifle / Flechette ballistic burst */
          playNoise(ctx, ev, 'highpass', 1200, 0.06, 0.20);
          playTone(ctx, ev, 'square', 320, 95, 0.06, 0.14);
        }
        break;
      }
      case 'explosion':
        playNoise(ctx, ev, 'lowpass', 380, 0.42, 0.38);
        playTone(ctx, ev, 'sine', 125, 28, 0.38, 0.34);
        break;
      case 'hurt':
        playTone(ctx, ev, 'sawtooth', 260, 88, 0.14, 0.25);
        break;
      case 'fall':
        playTone(ctx, ev, 'triangle', 150, 42, 0.18, 0.30);
        playNoise(ctx, ev, 'lowpass', 420, 0.12, 0.22);
        break;
      case 'jetpack':
        playNoise(ctx, ev, 'bandpass', 460, 0.18, 0.14);
        break;
      case 'glider':
        if (ev.param) {
          /* Stall warning beep (0x80) */
          playTone(ctx, ev, 'square', 980, 740, 0.12, 0.18);
        } else {
          playNoise(ctx, ev, 'highpass', 1400, 0.22, 0.08);
        }
        break;
      case 'pickup':
        playTone(ctx, ev, 'sine', 520, 880, 0.14, 0.20);
        break;
      case 'flag':
        playTone(ctx, ev, 'triangle', 440, 660, 0.20, 0.24);
        break;
      case 'ui':
        playTone(ctx, ev, 'triangle', 760, 520, 0.05, 0.14);
        break;
      case 'mission':
        playTone(ctx, ev, 'sine', 640, 960, 0.09, 0.14);
        break;
      default:
        break;
    }
  }

  function drainAndPlayAudio() {
    if (!mod || !app || !app.isEngineReady || !app.isEngineReady()) return;
    if (typeof mod._ow_wasm_drain_audio_events_json !== 'function') return;
    try {
      const ptr = mod._ow_wasm_drain_audio_events_json();
      const raw = mod.UTF8ToString(ptr);
      if (!raw || raw === '[]') return;
      const list = JSON.parse(raw);
      if (Array.isArray(list) && list.length > 0) {
        for (const ev of list) {
          playWebAudioEvent(ev);
        }
        if (elAudioMeter) {
          const last = list[list.length - 1];
          elAudioMeter.textContent = `SFX: ${last.kind}`;
        }
      }
    } catch (e) {
      /* ignore transient JSON parse issues */
    }
  }

  function queryShellState() {
    if (!mod || !app || !app.isEngineReady || !app.isEngineReady()) return null;
    if (typeof mod._ow_wasm_shell_get_state_json !== 'function') return null;
    try {
      const ptr = mod._ow_wasm_shell_get_state_json();
      return JSON.parse(mod.UTF8ToString(ptr));
    } catch (e) {
      return null;
    }
  }

  function toggleChatBar(show) {
    chatBarVisible = (typeof show === 'boolean') ? show : !chatBarVisible;
    if (elChatWrap) {
      elChatWrap.style.display = chatBarVisible ? 'flex' : 'none';
    }
    if (chatBarVisible && elChatInput) {
      if (document.pointerLockElement && document.exitPointerLock) {
        document.exitPointerLock();
      }
      elChatInput.focus();
    }
  }

  function submitChatMessage() {
    if (!elChatInput || !mod) return;
    const txt = elChatInput.value.trim();
    elChatInput.value = '';
    toggleChatBar(false);
    if (!txt) return;
    if (typeof mod.ccall === 'function' && typeof mod._ow_wasm_mp_send_chat === 'function') {
      mod.ccall('ow_wasm_mp_send_chat', 'number', ['string'], [txt]);
    }
  }

  function buildToolbarUi(slot) {
    if (!slot || elToolbar) return;

    const bar = document.createElement('div');
    bar.className = 'ow-s2-hud-bar';
    bar.style.display = 'flex';
    bar.style.flexWrap = 'wrap';
    bar.style.alignItems = 'center';
    bar.style.gap = '6px';
    bar.style.padding = '6px 8px';
    bar.style.marginTop = '6px';
    bar.style.background = 'rgba(10, 18, 22, 0.88)';
    bar.style.border = '1px solid #2b5046';
    bar.style.borderRadius = '4px';
    bar.style.fontSize = '12px';
    bar.style.color = '#c8f0d8';

    elPauseBtn = document.createElement('button');
    elPauseBtn.type = 'button';
    elPauseBtn.className = 'ow-btn ow-btn-secondary';
    elPauseBtn.textContent = 'Menu / Pause (Esc)';
    elPauseBtn.addEventListener('click', () => {
      if (!mod || typeof mod._ow_wasm_shell_send_key !== 'function') return;
      mod._ow_wasm_shell_send_key(DIK.ESCAPE, 1);
    });
    bar.appendChild(elPauseBtn);

    elSuitSel = document.createElement('select');
    elSuitSel.setAttribute('aria-label', 'Marine Suit');
    const suits = [
      ['0', 'IA-4 Infantry'],
      ['1', 'PA-9 Scout'],
      ['2', 'PA-11 Combat'],
      ['3', 'PAX-15 Assault'],
      ['4', 'PAX-21 Dreadnaut']
    ];
    for (const [val, label] of suits) {
      const opt = document.createElement('option');
      opt.value = val;
      opt.textContent = label;
      if (val === '1') opt.selected = true;
      elSuitSel.appendChild(opt);
    }
    elSuitSel.addEventListener('change', () => {
      if (!mod || typeof mod._ow_wasm_set_suit !== 'function') return;
      mod._ow_wasm_set_suit(parseInt(elSuitSel.value, 10) || 0, 0);
    });
    bar.appendChild(elSuitSel);

    elWeaponBadge = document.createElement('span');
    elWeaponBadge.textContent = 'SLOT 1';
    elWeaponBadge.style.padding = '2px 6px';
    elWeaponBadge.style.border = '1px solid #3c6e5c';
    elWeaponBadge.style.borderRadius = '3px';
    bar.appendChild(elWeaponBadge);

    const chatBtn = document.createElement('button');
    chatBtn.type = 'button';
    chatBtn.className = 'ow-btn ow-btn-secondary';
    chatBtn.textContent = 'Chat (T)';
    chatBtn.addEventListener('click', () => toggleChatBar());
    bar.appendChild(chatBtn);

    elAudioMeter = document.createElement('span');
    elAudioMeter.textContent = 'WebAudio: Ready';
    elAudioMeter.style.marginLeft = 'auto';
    elAudioMeter.style.opacity = '0.85';
    bar.appendChild(elAudioMeter);

    elChatWrap = document.createElement('div');
    elChatWrap.style.display = 'none';
    elChatWrap.style.width = '100%';
    elChatWrap.style.gap = '6px';
    elChatWrap.style.marginTop = '4px';

    elChatInput = document.createElement('input');
    elChatInput.type = 'text';
    elChatInput.maxLength = 160;
    elChatInput.placeholder = 'Type team/global message and press Enter…';
    elChatInput.style.flex = '1';
    elChatInput.addEventListener('keydown', (ev) => {
      if (ev.code === 'Enter') {
        ev.preventDefault();
        submitChatMessage();
      } else if (ev.code === 'Escape') {
        ev.preventDefault();
        toggleChatBar(false);
      }
    });
    elChatWrap.appendChild(elChatInput);

    elChatSend = document.createElement('button');
    elChatSend.type = 'button';
    elChatSend.className = 'ow-btn ow-btn-primary';
    elChatSend.textContent = 'Send';
    elChatSend.addEventListener('click', submitChatMessage);
    elChatWrap.appendChild(elChatSend);

    bar.appendChild(elChatWrap);
    slot.appendChild(bar);
    elToolbar = bar;
  }

  function installInputBindings() {
    window.addEventListener('keydown', (ev) => {
      if (!mod || !app || !app.isEngineReady || !app.isEngineReady()) return;
      if (document.activeElement && ['INPUT', 'SELECT', 'TEXTAREA'].includes(document.activeElement.tagName)) {
        return;
      }

      /* Ensure WebAudio unlocks cleanly on first key interaction */
      getAudioContext();

      if (ev.code === 'Escape') {
        if (document.pointerLockElement && document.exitPointerLock) {
          document.exitPointerLock();
        }
        if (typeof mod._ow_wasm_shell_send_key === 'function') {
          ev.preventDefault();
          mod._ow_wasm_shell_send_key(DIK.ESCAPE, 1);
        }
        return;
      }

      if (ev.code === 'Tab') {
        if (typeof mod._ow_wasm_shell_send_key === 'function') {
          ev.preventDefault();
          mod._ow_wasm_shell_send_key(DIK.TAB, 1);
        }
        return;
      }

      if (ev.code === 'KeyT' && !lastShellActive) {
        ev.preventDefault();
        toggleChatBar(true);
        return;
      }

      if (lastShellActive && typeof mod._ow_wasm_shell_send_key === 'function') {
        let dik = 0;
        if (ev.code === 'ArrowUp')    dik = DIK.UP;
        else if (ev.code === 'ArrowDown')  dik = DIK.DOWN;
        else if (ev.code === 'ArrowLeft')  dik = DIK.LEFT;
        else if (ev.code === 'ArrowRight') dik = DIK.RIGHT;
        else if (ev.code === 'Enter')      dik = DIK.RETURN;
        else if (ev.code === 'Space')      dik = DIK.SPACE;
        else if (ev.code === 'Backspace')  dik = DIK.BACK;
        if (dik) {
          ev.preventDefault();
          mod._ow_wasm_shell_send_key(dik, 1);
        }
      }
    });

    const canvas = (app && typeof app.getCanvas === 'function') ? app.getCanvas() : document.getElementById('canvas');
    if (canvas) {
      canvas.addEventListener('wheel', (ev) => {
        if (!mod || !app || !app.isEngineReady || !app.isEngineReady()) return;
        if (lastShellActive) return;
        ev.preventDefault();
        const dir = ev.deltaY > 0 ? 1 : -1;
        activeWeaponSlot = (activeWeaponSlot + dir + 6) % 6;
        if (typeof mod._ow_wasm_select_weapon === 'function') {
          mod._ow_wasm_select_weapon(activeWeaponSlot);
        }
        if (elWeaponBadge) {
          elWeaponBadge.textContent = `SLOT ${activeWeaponSlot + 1}`;
        }
      }, { passive: false });

      canvas.addEventListener('mousemove', (ev) => {
        if (!mod || !lastShellActive || document.pointerLockElement === canvas) return;
        if (typeof mod._ow_wasm_shell_send_pointer !== 'function') return;
        const rect = canvas.getBoundingClientRect();
        if (rect.width <= 0 || rect.height <= 0) return;
        const x = Math.round(((ev.clientX - rect.left) / rect.width) * canvas.width);
        const y = Math.round(((ev.clientY - rect.top) / rect.height) * canvas.height);
        mod._ow_wasm_shell_send_pointer(x, y, -1, 0);
      });

      canvas.addEventListener('mousedown', (ev) => {
        getAudioContext();
        if (!mod || !lastShellActive || document.pointerLockElement === canvas) return;
        if (typeof mod._ow_wasm_shell_send_pointer !== 'function') return;
        const rect = canvas.getBoundingClientRect();
        if (rect.width <= 0 || rect.height <= 0) return;
        const x = Math.round(((ev.clientX - rect.left) / rect.width) * canvas.width);
        const y = Math.round(((ev.clientY - rect.top) / rect.height) * canvas.height);
        mod._ow_wasm_shell_send_pointer(x, y, ev.button, 1);
      });
    }
  }

  const moduleApi = {
    init(owApp) {
      app = owApp;
      if (owApp && owApp.slots && owApp.slots.shell) {
        buildToolbarUi(owApp.slots.shell);
      }
      installInputBindings();
      if (!pollHandle) {
        pollHandle = setInterval(() => {
          drainAndPlayAudio();
          const st = queryShellState();
          if (st) {
            lastShellActive = Boolean(st.active && st.screen !== 'in_game');
            if (elPauseBtn) {
              elPauseBtn.textContent = lastShellActive ? `Resume (${st.screen})` : 'Menu / Pause (Esc)';
            }
          }
          if (musicAudio && app && app.isAudioMuted) {
            if (app.isAudioMuted() && !musicAudio.paused) musicAudio.pause();
            else if (!app.isAudioMuted() && musicAudio.paused) musicAudio.play().catch(() => {});
          }
        }, 50);
      }
    },

    onWasmReady(wasmMod, owApp) {
      mod = wasmMod;
      if (owApp) app = owApp;
    },

    onAssetsMounted() {
      activeMusicTrack = 0;
    },

    onTelemetry(st) {
      drainAndPlayAudio();
      if (st && st.player) {
        if (typeof st.player.active_weapon_slot === 'number') {
          activeWeaponSlot = st.player.active_weapon_slot;
          if (elWeaponBadge) {
            elWeaponBadge.textContent = `SLOT ${activeWeaponSlot + 1}`;
          }
        }
        if (elSuitSel && typeof st.player.suit_class === 'number') {
          const val = String(st.player.suit_class);
          if (elSuitSel.value !== val && document.activeElement !== elSuitSel) {
            elSuitSel.value = val;
          }
        }
      }
    }
  };

  if (typeof window !== 'undefined' && window.OWStage2 && typeof window.OWStage2.register === 'function') {
    window.OWStage2.register('render_shell', moduleApi);
  }
})();
