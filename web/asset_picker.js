/* OpenOutwars Stage 2: Browser Retail Asset Picker (Folder, ISO/BIN, ZIP).
 *
 * Registers cleanly on window.OWStage2 ("assets") using pure DOM APIs and zero
 * external CDNs. Supports:
 *   1. Retail CD ISO 9660 / Joliet .iso or raw 2352-byte .bin mounted directly
 *      in WASM memory via ow_vfs_mount_iso_memory (zero disk/MEMFS extraction).
 *   2. .zip archive extracted in-browser into MEMFS /game using pure-C11
 *      ow_zip_extract (handles nested top-level folders automatically).
 *   3. Drag-and-drop onto the asset dropzone for .iso/.bin/.zip files.
 */
(function () {
  'use strict';

  let appApi = null;
  let wasmMod = null;
  let elIsoInput = null;
  let elZipInput = null;
  let elIsoBtn = null;
  let elZipBtn = null;
  let elDropZone = null;
  let elDetail = null;

  function setDetail(text) {
    if (elDetail) {
      elDetail.textContent = text;
    }
  }

  function setBusy(busy) {
    if (elIsoBtn) elIsoBtn.disabled = busy || !wasmMod;
    if (elZipBtn) elZipBtn.disabled = busy || !wasmMod;
  }

  function populateMissionsFromVfs() {
    if (!wasmMod || typeof wasmMod._ow_wasm_list_missions_json !== 'function') {
      return [];
    }
    const ptr = wasmMod._ow_wasm_list_missions_json();
    const raw = wasmMod.UTF8ToString(ptr);
    try {
      const parsed = JSON.parse(raw);
      return Array.isArray(parsed) ? parsed : [];
    } catch (e) {
      return [];
    }
  }

  function readAssetsInfo() {
    if (!wasmMod || typeof wasmMod._ow_wasm_assets_info_json !== 'function') {
      return null;
    }
    const ptr = wasmMod._ow_wasm_assets_info_json();
    const raw = wasmMod.UTF8ToString(ptr);
    try {
      return JSON.parse(raw);
    } catch (e) {
      return null;
    }
  }

  function applyMissionListToDom(missions) {
    const elMissionSel = document.getElementById('select-mission');
    const elLaunchBtn  = document.getElementById('btn-launch');
    const elNetConnect = document.getElementById('btn-net-connect');
    if (!elMissionSel) return;

    missions.sort((a, b) => a.stem.localeCompare(b.stem));
    elMissionSel.replaceChildren();
    for (const m of missions) {
      const opt = document.createElement('option');
      opt.value = m.rel;
      opt.textContent = m.stem + ' (' + m.rel + ')';
      if (m.stem.toLowerCase() === 'mik01') {
        opt.selected = true;
      }
      elMissionSel.appendChild(opt);
    }
    const hasMissions = missions.length > 0;
    elMissionSel.disabled = !hasMissions;
    if (elLaunchBtn) elLaunchBtn.disabled = !hasMissions;
    if (elNetConnect) elNetConnect.disabled = !hasMissions;
  }

  function scanMemfsMissions(FS, rootDir) {
    const missions = [];
    let fileCount = 0;

    function walk(dir, prefix) {
      let names;
      try {
        names = FS.readdir(dir);
      } catch (e) {
        return;
      }
      for (const name of names) {
        if (name === '.' || name === '..') continue;
        const full = dir + '/' + name;
        const rel = prefix ? (prefix + '/' + name) : name;
        let st;
        try {
          st = FS.stat(full);
        } catch (e) {
          continue;
        }
        if (FS.isDir(st.mode)) {
          walk(full, rel);
        } else {
          fileCount++;
          if (name.toLowerCase().endsWith('.mis')) {
            missions.push({ stem: name.replace(/\.mis$/i, ''), rel: rel });
          }
        }
      }
    }

    walk(rootDir, '');
    return { fileCount: fileCount, missions: missions };
  }

  function clearMemfsDir(FS, dirPath) {
    try {
      const entries = FS.readdir(dirPath);
      for (const name of entries) {
        if (name === '.' || name === '..') continue;
        const full = dirPath + '/' + name;
        const st = FS.stat(full);
        if (FS.isDir(st.mode)) {
          clearMemfsDir(FS, full);
          FS.rmdir(full);
        } else {
          FS.unlink(full);
        }
      }
    } catch (e) {
      /* directory does not exist yet */
    }
  }

  async function mountIsoFile(file) {
    if (!wasmMod || !file) return;
    setBusy(true);
    try {
      const mb = (file.size / (1024 * 1024)).toFixed(1);
      if (appApi) appApi.setMountStatus('Reading ' + file.name + ' (' + mb + ' MiB) into WASM memory…');
      setDetail('Mounting ISO 9660 / Joliet image directly in memory (zero extraction)…');

      const bytes = new Uint8Array(await file.arrayBuffer());

      if (typeof wasmMod._ow_wasm_alloc_iso_buffer === 'function' &&
          typeof wasmMod._ow_wasm_mount_iso_buffer === 'function') {
        /* Bootstrap OWApp engine state (sets engineReady=true & WebGL 2 context)
         * via an empty /game dir, then swap VFS directly to zero-copy ISO memory. */
        if (appApi) {
          appApi.ensureMemfsDir(wasmMod.FS, '/game');
          appApi.finishMount(0, []);
        } else {
          wasmMod.ccall('ow_wasm_init', 'number',
            ['string', 'number', 'number', 'number', 'number'],
            ['', 1, 1, 640, 480]);
        }
        const ptr = wasmMod._ow_wasm_alloc_iso_buffer(bytes.length);
        if (!ptr) {
          throw new Error('WASM heap allocation failed for ' + mb + ' MiB ISO.');
        }
        if (wasmMod.HEAPU8) {
          wasmMod.HEAPU8.set(bytes, ptr);
        } else if (typeof wasmMod._ow_wasm_write_iso_chunk === 'function') {
          const CHUNK = 262144;
          for (let off = 0; off < bytes.length; off += CHUNK) {
            const end = Math.min(off + CHUNK, bytes.length);
            const slice = bytes.subarray(off, end);
            const wrc = wasmMod.ccall('ow_wasm_write_iso_chunk', 'number',
              ['array', 'number', 'number'], [slice, off, slice.length]);
            if (wrc !== 0) {
              throw new Error('WASM ISO buffer write failed at offset ' + off);
            }
          }
        } else {
          throw new Error('No WASM memory transfer bridge available.');
        }
        const mrc = wasmMod._ow_wasm_mount_iso_buffer(bytes.length);
        if (mrc !== 0) {
          throw new Error('ISO 9660 / Joliet parse failed (' + mrc + '). Verify this is a valid Outwars .iso/.bin.');
        }
      } else {
        /* Fallback via MEMFS path if staged buffer export is absent. */
        const isoPath = '/tmp_outwars.iso';
        try { wasmMod.FS.unlink(isoPath); } catch (e) {}
        wasmMod.FS.writeFile(isoPath, bytes);
        if (appApi && typeof appApi.mountIsoMemfs === 'function') {
          const mrc = appApi.mountIsoMemfs(isoPath, []);
          if (mrc !== 0) throw new Error('ow_wasm_mount_iso failed (' + mrc + ')');
        }
      }

      const missions = populateMissionsFromVfs();
      const info = readAssetsInfo();
      applyMissionListToDom(missions);

      if (appApi) {
        appApi.setMountStatus(
          'Mounted CD image ' + file.name + ' in memory (' + missions.length + ' missions).'
        );
        appApi.setTelemetry(
          info && info.valid
            ? 'ISO 9660 VFS active: ' + info.summary + '. Select a mission and click Launch.'
            : 'ISO mounted (' + missions.length + ' missions found). Check that required Outwars files are present.'
        );
      }
      setDetail(info ? info.summary : ('Loaded ' + missions.length + ' missions from ' + file.name));
    } catch (err) {
      if (appApi) appApi.setMountStatus('ISO mount failed: ' + err.message);
      setDetail('Error: ' + err.message);
    } finally {
      setBusy(false);
    }
  }

  async function importZipFile(file) {
    if (!wasmMod || !file) return;
    setBusy(true);
    const tmpZip = '/tmp_upload.zip';
    try {
      const mb = (file.size / (1024 * 1024)).toFixed(1);
      if (appApi) appApi.setMountStatus('Extracting ' + file.name + ' (' + mb + ' MiB) into MEMFS /game…');
      setDetail('Running pure-C11 RFC 1951 ZIP extractor (security + CRC-32 verified)…');

      const FS = wasmMod.FS;
      if (appApi) appApi.ensureMemfsDir(FS, '/game');
      clearMemfsDir(FS, '/game');

      const bytes = new Uint8Array(await file.arrayBuffer());
      try { FS.unlink(tmpZip); } catch (e) {}
      FS.writeFile(tmpZip, bytes);

      let extracted = -1;
      if (typeof wasmMod._ow_wasm_import_archive_file === 'function') {
        extracted = wasmMod.ccall('ow_wasm_import_archive_file', 'number',
          ['string', 'string'], [tmpZip, '/game']);
      } else {
        extracted = wasmMod.ccall('ow_wasm_import_zip', 'number',
          ['string', 'string'], [tmpZip, '/game']);
      }

      try { FS.unlink(tmpZip); } catch (e) {}

      if (extracted < 0) {
        if (extracted === -8) {
          throw new Error('ZIP archive blocked by security guard (path traversal, symlink, or size limit).');
        }
        if (extracted === -3) {
          throw new Error('ZIP extracted, but required Outwars files (misn/, structs/ or units.ff) were not found.');
        }
        throw new Error('ZIP extraction failed (code ' + extracted + ').');
      }

      const scanned = scanMemfsMissions(FS, '/game');
      if (appApi && typeof appApi.finishMount === 'function') {
        appApi.finishMount(scanned.fileCount || extracted, scanned.missions);
      } else {
        wasmMod.ccall('ow_wasm_init', 'number',
          ['string', 'number', 'number', 'number', 'number'],
          ['/game', 0, 1, 640, 480]);
        applyMissionListToDom(scanned.missions);
      }

      const info = readAssetsInfo();
      if (appApi) {
        appApi.setMountStatus(
          'Extracted ' + extracted + ' files (' + scanned.missions.length + ' missions) from ' + file.name + '.'
        );
        if (info && info.valid) {
          appApi.setTelemetry('ZIP imported into /game: ' + info.summary + '. Pick a mission and click Launch.');
        }
      }
      setDetail(info ? info.summary : ('Extracted ' + extracted + ' files from ' + file.name));
    } catch (err) {
      try { wasmMod.FS.unlink(tmpZip); } catch (e) {}
      if (appApi) appApi.setMountStatus('ZIP import failed: ' + err.message);
      setDetail('Error: ' + err.message);
    } finally {
      setBusy(false);
    }
  }

  async function handlePickedFile(file) {
    if (!file) return;
    const lower = file.name.toLowerCase();
    if (lower.endsWith('.iso') || lower.endsWith('.bin')) {
      await mountIsoFile(file);
    } else if (lower.endsWith('.zip')) {
      await importZipFile(file);
    } else if (lower.endsWith('.exe')) {
      const msg =
        'GOG / Retail .exe installers cannot execute inside a browser sandbox. ' +
        'Extract locally with `openoutwars --import-assets "' + file.name + '"` or `innoextract`, ' +
        'then open the extracted folder, a .zip archive, or a retail .iso/.bin CD image.';
      if (appApi) appApi.setMountStatus(msg);
      setDetail(msg);
    } else {
      const msg = 'Unsupported file "' + file.name + '". Choose an Outwars folder, .iso/.bin CD image, or .zip archive.';
      if (appApi) appApi.setMountStatus(msg);
      setDetail(msg);
    }
  }

  function buildUi(slot) {
    if (!slot) return;
    slot.replaceChildren();

    const wrap = document.createElement('div');
    wrap.className = 'ow-asset-picker';
    wrap.style.marginTop = '10px';
    wrap.style.display = 'flex';
    wrap.style.flexDirection = 'column';
    wrap.style.gap = '8px';

    const btnRow = document.createElement('div');
    btnRow.className = 'ow-btn-row';

    elIsoBtn = document.createElement('button');
    elIsoBtn.type = 'button';
    elIsoBtn.id = 'btn-pick-iso';
    elIsoBtn.className = 'ow-btn ow-btn-secondary';
    elIsoBtn.textContent = 'Mount CD Image (.iso / .bin)';
    elIsoBtn.disabled = !wasmMod;

    elZipBtn = document.createElement('button');
    elZipBtn.type = 'button';
    elZipBtn.id = 'btn-pick-zip';
    elZipBtn.className = 'ow-btn ow-btn-secondary';
    elZipBtn.textContent = 'Import Archive (.zip)';
    elZipBtn.disabled = !wasmMod;

    elIsoInput = document.createElement('input');
    elIsoInput.type = 'file';
    elIsoInput.id = 'input-iso-file';
    elIsoInput.accept = '.iso,.bin';
    elIsoInput.hidden = true;

    elZipInput = document.createElement('input');
    elZipInput.type = 'file';
    elZipInput.id = 'input-zip-file';
    elZipInput.accept = '.zip';
    elZipInput.hidden = true;

    elIsoBtn.addEventListener('click', () => {
      if (elIsoInput) elIsoInput.click();
    });
    elZipBtn.addEventListener('click', () => {
      if (elZipInput) elZipInput.click();
    });

    elIsoInput.addEventListener('change', async (ev) => {
      if (ev.target.files && ev.target.files[0]) {
        await mountIsoFile(ev.target.files[0]);
        ev.target.value = '';
      }
    });

    elZipInput.addEventListener('change', async (ev) => {
      if (ev.target.files && ev.target.files[0]) {
        await importZipFile(ev.target.files[0]);
        ev.target.value = '';
      }
    });

    btnRow.appendChild(elIsoBtn);
    btnRow.appendChild(elZipBtn);
    btnRow.appendChild(elIsoInput);
    btnRow.appendChild(elZipInput);

    elDropZone = document.createElement('div');
    elDropZone.id = 'ow-asset-dropzone';
    elDropZone.textContent = 'Or drop a retail Outwars .iso / .bin / .zip here (processed 100% locally in-browser).';
    elDropZone.style.border = '1px dashed rgba(120, 210, 150, 0.45)';
    elDropZone.style.borderRadius = '6px';
    elDropZone.style.padding = '8px 10px';
    elDropZone.style.fontSize = '12px';
    elDropZone.style.opacity = '0.9';

    elDropZone.addEventListener('dragover', (ev) => {
      ev.preventDefault();
      elDropZone.style.borderColor = '#64f0a8';
    });
    elDropZone.addEventListener('dragleave', () => {
      elDropZone.style.borderColor = 'rgba(120, 210, 150, 0.45)';
    });
    elDropZone.addEventListener('drop', async (ev) => {
      ev.preventDefault();
      elDropZone.style.borderColor = 'rgba(120, 210, 150, 0.45)';
      if (!wasmMod) return;
      const files = ev.dataTransfer && ev.dataTransfer.files;
      if (files && files.length > 0) {
        await handlePickedFile(files[0]);
      }
    });

    elDetail = document.createElement('div');
    elDetail.id = 'ow-asset-detail';
    elDetail.className = 'ow-status';
    elDetail.textContent = 'Supports installed folder, retail ISO 9660/Joliet .iso/.bin, or .zip.';

    wrap.appendChild(btnRow);
    wrap.appendChild(elDropZone);
    wrap.appendChild(elDetail);
    slot.appendChild(wrap);
  }

  const assetsModule = {
    init: function (app) {
      appApi = app;
      if (app && app.slots && app.slots.asset) {
        buildUi(app.slots.asset);
      }
    },
    onWasmReady: function (mod, app) {
      wasmMod = mod;
      if (app) appApi = app;
      setBusy(false);
    },
    onAssetsMounted: function () {
      const info = readAssetsInfo();
      if (info && info.summary) {
        setDetail(info.summary);
      }
    },
    mountIsoFile: mountIsoFile,
    importZipFile: importZipFile
  };

  if (typeof window !== 'undefined' && window.OWStage2 && typeof window.OWStage2.register === 'function') {
    window.OWStage2.register('assets', assetsModule);
  }
})();
