/* test_page_net.mjs - the page's part in a network game (web/mp_client.js), without a browser and without the engine
 *
 * The page's DOM, the lobby and the engine are a few lines of our own here. What is tried is what the page does with
 * what the engine tells it: it brings the room's mission, once and only from the lobby through which one has come, it
 * shows who is there and what is said, and its buttons say what one has pressed. */
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');

class Element {
  constructor(tag) {
    this.tagName = tag.toUpperCase();
    this.style = {};
    this.children = [];
    this.listeners = {};
    this.value = '';
    this.disabled = false;
    this.text = '';
  }
  set textContent(t) { this.text = String(t); this.children = []; }
  get textContent() { return this.text + this.children.map((c) => c.textContent).join('\n'); }
  appendChild(c) { this.children.push(c); return c; }
  replaceChildren(...c) { this.children = c; this.text = ''; }
  addEventListener(name, f) { this.listeners[name] = f; }
  setAttribute() {}
  find(id) {
    if (this.id === id) return this;
    for (const c of this.children) {
      const f = c.find(id);
      if (f) return f;
    }
    return null;
  }
}

/* A small mission's file (tests/phase4/mission_file.h), for one player and with nothing in it */
function mission(title) {
  const out = [];
  const text = (s) => out.push(Buffer.from([s.length]), Buffer.from(s, 'ascii'));
  const zeros = (n) => out.push(Buffer.alloc(n));
  text('Mission Builder v1.9'); text(title); zeros(4); text(''); zeros(49); text(''); zeros(18);
  zeros(4); zeros(4);                    /* models, units */
  zeros(112); text('');
  for (let i = 0; i < 3; i++) text('');
  zeros(32); zeros(16); text(''); zeros(12);
  for (let i = 0; i < 5; i++) text('');
  for (let i = 0; i < 8; i++) zeros(4);  /* flags to pickups */
  return new Uint8Array(Buffer.concat(out));
}

const OURS = mission('Ours');
const HASH = crypto.createHash('sha256').update(OURS).digest('hex');
const files = new Map();
const asked = [];
const calls = [];
let served = OURS;
let game = {};
const slot = new Element('div');
const inputs = { 'input-callsign': new Element('input'), 'input-password': new Element('input'), 'input-signal-url': new Element('input') };
inputs['input-callsign'].value = 'Coda';

const engine = {
  FS: {
    mkdir(p) { if (files.has(p)) throw new Error('exists'); files.set(p, null); },
    writeFile(p, b) { assert.ok(files.has(path.posix.dirname(p)), 'its folder is there'); files.set(p, b); }
  },
  UTF8ToString: (p) => p,
  ccall(name, ret, types, args) { calls.push([name, ...args]); return 0; },
  _ow_wasm_net_json: () => JSON.stringify(game),
  _ow_wasm_net_disconnect: () => { calls.push(['leave']); },
  _ow_wasm_net_ready: (r) => { calls.push(['ready', r]); return 0; }
};

const status = [];
const app = {
  slots: { mp: slot },
  isEngineReady: () => true,
  startLoop: () => { calls.push(['loop']); },
  setNetStatus: (text, on) => { status.push([text, on]); }
};

const window = {
  location: { search: '' },
  OWStage2: { modules: {}, register(name, api) { this.modules[name] = api; } }
};
const context = vm.createContext({
  window, console, URL, URLSearchParams, Uint8Array, DataView, crypto: crypto.webcrypto, setTimeout,
  document: { createElement: (t) => new Element(t), getElementById: (id) => inputs[id] || null },
  fetch: async (url) => {
    asked.push(url);
    if (served === null) return { ok: false, status: 404 };
    return { ok: true, status: 200, headers: { get: () => null }, arrayBuffer: async () => served.buffer.slice(0) };
  }
});
vm.runInContext(fs.readFileSync(path.join(REPO, 'web', 'mp_client.js'), 'utf8'), context);
const mp = window.OWStage2.modules.mp;
const soon = () => new Promise((resolve) => setTimeout(resolve, 20));

function room(own, more) {
  return {
    session: {
      role: 'client', state: 'room', why: '', signal_url: 'http://lobby:27920/api/v1/games/7', own: 1, host: 0, on: 0,
      name: "Red's game", mission: 'ours', mission_url: 'ours.mis', mission_hash: HASH, mode_name: 'Free For All',
      players: [{ slot: 0, name: 'Red', ready: 1, lacks: 0 }, { slot: 1, name: 'Coda', ready: 0, lacks: 0, ...own }],
      chat: [{ n: 1, slot: -1, team: 0, name: '', text: 'Coda has come in.' }, { n: 2, slot: 0, team: 1, name: 'Red', text: 'Hello' }],
      ...more
    }
  };
}

mp.init(app);
mp.onWasmReady(engine, app);
assert.equal(mp.getSession().state, 'none', 'an engine that says nothing has no room');
assert.equal(slot.find('btn-mp-ready').disabled, true);

/* He goes to a game of the list, under his name. */
assert.equal(await mp.joinTable({ signal_url: ' http://lobby:27920/api/v1/games/7 ' }), 0);
assert.deepEqual(calls.splice(0), [['ow_wasm_net_connect', 'http://lobby:27920/api/v1/games/7', 'Coda', ''], ['loop']]);
await assert.rejects(mp.joinTable({}), /signal_url/);

/* The room plays what he has not got: it is fetched once, and is where the engine looks. */
game = room({ lacks: 1 });
mp.onTelemetry();
mp.onTelemetry();
await soon();
mp.onTelemetry();
assert.deepEqual(asked.splice(0), ['http://lobby:27920/mission/ours.mis']);
assert.deepEqual([...files.get('/config/openoutwars/missions/ours.mis')], [...OURS]);
assert.equal(slot.find('btn-mp-ready').disabled, true, 'nobody is ready without the mission');
assert.match(slot.find('mp-roster').textContent, /Red \(host\) \| ready\nCoda \| has not got the mission/);
assert.match(slot.find('mp-chat-log').textContent, /Coda has come in\.\nRed \(to the team\): Hello/);

/* Something else under that name is no use, and neither is a room that sends him elsewhere, or a broken file. */
files.delete('/config/openoutwars/missions/ours.mis');
served = mission('Not Ours');
game = room({ lacks: 1 }, { mission_hash: HASH.replace(/^./, (c) => (c === '0' ? '1' : '0')) });
mp.onTelemetry();
await soon();
assert.equal(files.has('/config/openoutwars/missions/ours.mis'), false);
assert.match(slot.find('dropzone-status').textContent, /cannot be had.*mismatch/);
asked.length = 0;
game = room({ lacks: 1 }, { mission_url: 'http://elsewhere/ours.mis', mission_hash: 'a'.repeat(64) });
mp.onTelemetry();
await soon();
assert.deepEqual(asked, [], 'nothing is fetched from elsewhere');
served = OURS.slice(0, 60);
game = room({ lacks: 1 }, { mission_hash: 'b'.repeat(64) });
mp.onTelemetry();
await soon();
assert.match(slot.find('dropzone-status').textContent, /validation/);
await assert.rejects(mp.fetchAndMountMission('http://lobby:27920', 'rag2m.mis', ''), /forbidden/, "not one of the game's own");
await assert.rejects(mp.fetchAndMountMission('http://lobby:27920', '../x.mis', ''), /forbidden/);

/* The buttons */
game = room({});
calls.length = 0;
mp.onTelemetry();
const ready = slot.find('btn-mp-ready');
assert.equal(ready.disabled, false);
ready.listeners.click();
game = room({ ready: 1 });
mp.onTelemetry();
assert.equal(ready.textContent, 'Not ready');
ready.listeners.click();
slot.find('input-mp-chat').value = '  I am here ';
slot.find('btn-mp-chat-send').listeners.click();
assert.deepEqual(calls.splice(0), [['ready', 1], ['ready', 0], ['ow_wasm_net_say', 'I am here', 0]]);
assert.equal(slot.find('input-mp-chat').value, '');

/* The game, and the end of it */
game = room({}, { state: 'playing' });
game.table = [{ slot: 0, points: 0, kills: 0 }, { slot: 1, points: 50, kills: 1 }];
mp.onTelemetry();
assert.match(slot.find('mp-roster').textContent, /Coda \| 50 points, 1 kills/);
game = { session: { role: 'offline', state: 'none', why: 'removed', players: [], chat: [] } };
mp.onTelemetry();
assert.deepEqual(status.map(([t, on]) => `${t} ${on}`),
  ['In the waiting room true', 'In the game true', 'The host has removed you. false']);
mp.disconnect();
assert.deepEqual(calls, [['leave']]);
console.log('PASS test_page_net');
