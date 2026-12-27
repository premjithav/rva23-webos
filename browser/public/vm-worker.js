import initVm from './rva23-vm.js';

let Module = null;
let running = false;
let timer = null;
let txBufPtr = 0;
let bootStartMs = 0;
let lastFbMs = 0;
let idleDelay = 0;
let prevFb = null;
let lastWfi = 0;
let snapKey = null;
let silentTicks = 0;
const FB_OFFSET = 0x03C00000;
let FB_W = 640, FB_H = 480, FB_BYTES = 640 * 480 * 4; // set from cfg at start (DTB must match)

function heapU8() {
  return new Uint8Array(Module.wasmMemory.buffer);
}

function loadAssetToVm(bytes, paddr) {
  const ptr = Module._vm_alloc(bytes.length);
  heapU8().set(bytes, ptr);
  const lo = Number(BigInt(paddr) & 0xffffffffn);
  const hi = Number((BigInt(paddr) >> 32n) & 0xffffffffn);
  const rc = Module._vm_load_raw(ptr, bytes.length, lo, hi);
  Module._vm_free(ptr);
  if (rc !== 0) throw new Error(`Failed loading asset at 0x${paddr.toString(16)}`);
}

function idbOpen() {
  return new Promise((resolve, reject) => {
    const req = indexedDB.open('rva23-webos', 1);
    req.onupgradeneeded = () => { req.result.createObjectStore('snapshots'); };
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}
async function idbGet(key) {
  const db = await idbOpen();
  return new Promise((resolve, reject) => {
    const tx = db.transaction('snapshots', 'readonly');
    const req = tx.objectStore('snapshots').get(key);
    req.onsuccess = () => resolve(req.result || null);
    req.onerror = () => reject(req.error);
  });
}
async function idbPut(key, blob) {
  const db = await idbOpen();
  return new Promise((resolve, reject) => {
    const tx = db.transaction('snapshots', 'readwrite');
    tx.objectStore('snapshots').put(blob, key);
    tx.oncomplete = () => resolve();
    tx.onerror = () => reject(tx.error);
  });
}
async function assetKey(parts) {
  let total = 0;
  for (const p of parts) total += p.length;
  const all = new Uint8Array(total);
  let off = 0;
  for (const p of parts) { all.set(p, off); off += p.length; }
  const digest = await crypto.subtle.digest('SHA-256', all);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('').slice(0, 32);
}

async function fetchBytes(url, label) {
  const res = await fetch(url);
  if (!res.ok) throw new Error(`Fetch ${url}: ${res.status}`);
  const total = Number(res.headers.get('content-length') || 0);
  if (!res.body || !total) return new Uint8Array(await res.arrayBuffer());
  const reader = res.body.getReader();
  const chunks = [];
  let received = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    chunks.push(value);
    received += value.length;
    postMessage({ type: 'progress', label, pct: Math.min(100, Math.round(received / total * 100)) });
  }
  const out = new Uint8Array(received);
  let off = 0;
  for (const c of chunks) { out.set(c, off); off += c.length; }
  return out;
}

async function startVm(cfg) {
  running = false;
  prevFb = null;
  if (timer) { clearTimeout(timer); timer = null; }

  postMessage({ type: 'status', text: 'initializing WASM core…' });
  if (!Module) {
    Module = await initVm();
    txBufPtr = Module._vm_alloc(8192);
  }

  FB_W = cfg.fbWidth || 640; FB_H = cfg.fbHeight || 480; FB_BYTES = FB_W * FB_H * 4;
  const ramMb = cfg.ramMb || 64;
  if (Module._vm_init(ramMb) !== 0) throw new Error('vm_init failed');

  postMessage({ type: 'status', text: 'fetching RISC-V Linux images…' });
  const bios = await fetchBytes(cfg.biosUrl, 'firmware');
  const kernel = await fetchBytes(cfg.kernelUrl, 'kernel');
  const initrd = await fetchBytes(cfg.initrdUrl, 'initramfs');
  const dtb = await fetchBytes(cfg.dtbUrl, 'device tree');

  snapKey = await assetKey([bios, kernel, initrd, dtb]).catch(() => null);
  let restored = false;
  if (snapKey) {
    try {
      const snap = await idbGet(snapKey);
      if (snap) {
        const bytes = new Uint8Array(await snap.arrayBuffer());
        const ptr = Module._vm_alloc(bytes.length);
        heapU8().set(bytes, ptr);
        const rc = Module._vm_restore_snapshot(ptr, bytes.length);
        Module._vm_free(ptr);
        restored = rc === 0;
      }
    } catch { restored = false; }
  }
  if (restored) {
    postMessage({ type: 'status', text: 'restoring saved snapshot…' });
    bootStartMs = performance.now();
    lastWfi = 0;
    running = true;
    postMessage({ type: 'started', totalBytes: bios.length + kernel.length + initrd.length + dtb.length, restored: true, fbW: FB_W, fbH: FB_H });
    tick();
    return;
  }

  if (bios[0] === 0x7f && bios[1] === 0x45 && bios[2] === 0x4c && bios[3] === 0x46) {
    const ptr = Module._vm_alloc(bios.length);
    heapU8().set(bios, ptr);
    const rc = Module._vm_load_elf(ptr, bios.length);
    Module._vm_free(ptr);
    if (rc !== 0) throw new Error('vm_load_elf failed');
  } else {
    loadAssetToVm(bios, 0x80000000n);
    Module._vm_set_boot_regs(0x80000000, 0, 0x83800000, 0);
  }

  loadAssetToVm(kernel, 0x80200000n);
  loadAssetToVm(initrd, 0x82000000n);
  loadAssetToVm(dtb, 0x83800000n);

  bootStartMs = performance.now();
  lastWfi = 0;
  running = true;
  postMessage({ type: 'started', totalBytes: bios.length + kernel.length + initrd.length + dtb.length, fbW: FB_W, fbH: FB_H });
  tick();
}

function sendDirtyFb(src) {
  // Compare 32-bit words row by row; transfer only changed row bands.
  const words = new Uint32Array(src.buffer, src.byteOffset, FB_BYTES / 4);
  let y0 = -1, y1 = -1;
  if (!prevFb) {
    y0 = 0; y1 = FB_H - 1;
  } else {
    const prevWords = new Uint32Array(prevFb.buffer);
    for (let y = 0; y < FB_H; y++) {
      const rowOff = y * FB_W;
      let dirty = false;
      for (let x = 0; x < FB_W; x++) {
        if (words[rowOff + x] !== prevWords[rowOff + x]) { dirty = true; break; }
      }
      if (dirty) { if (y0 < 0) y0 = y; y1 = y; }
    }
    if (y0 < 0) return false;
  }
  const slice = src.slice(y0 * FB_W * 4, (y1 + 1) * FB_W * 4);
  for (let i = 3; i < slice.length; i += 4) slice[i] = 255;
  if (!prevFb) prevFb = new Uint8Array(FB_BYTES);
  prevFb.set(src);
  postMessage({ type: 'fb', y: y0, h: y1 - y0 + 1, data: slice }, [slice.buffer]);
  return true;
}

let inputKick = false;
let booted = false;
function tick() {
  if (!running) return;
  // When backed off (idle), run only a small batch per wake-up so the
  // guest's WFI time-fast-forward loop can't burn a full core; any
  // input or output activity restores full-size batches immediately.
  const budget = idleDelay >= 50 ? 50000 : 300000;
  const steps = Module._vm_step(budget);
  const n = Module._vm_uart_tx(txBufPtr, 8192);
  const wfiNow = Module._vm_wfi_count ? Module._vm_wfi_count() : 0;
  const wfiDelta = wfiNow - lastWfi;
  lastWfi = wfiNow;
  // Busy = pre-prompt boot, any I/O (tx/input), or fewer than 20
  // consecutive silent batches. Framebuffer-only changes (fbcon cursor
  // blink) do NOT count: an idle desktop must be allowed to back off.
  // (Guest WFI counts proved unreliable as an idle signal here.)
  if (n > 0 || inputKick) silentTicks = 0; else silentTicks++;
  let activity = !booted || n > 0 || inputKick || silentTicks < 20;
  inputKick = false;
  if (n > 0) {
    const slice = heapU8().slice(txBufPtr, txBufPtr + n);
    postMessage({ type: 'tx', data: slice }, [slice.buffer]);
  }
  const now = performance.now();
  if (now - lastFbMs >= 50) {
    lastFbMs = now;
    const fbPtr = Module._vm_ram_ptr(FB_OFFSET);
    if (fbPtr) sendDirtyFb(heapU8().subarray(fbPtr, fbPtr + FB_BYTES)); // fb changes alone don't count as busy (fbcon blink)
    // (activity for backoff is I/O-based, not step count: an idle guest
    // still executes full batches spinning through WFI fast-forwards)
  }

  const instret = Module._vm_instret();
  const elapsed = (now - bootStartMs) / 1000;
  const mips = elapsed > 0 ? (instret / 1e6 / elapsed) : 0;
  postMessage({ type: 'stats', instret, elapsed, mips, halted: Module._vm_is_halted() !== 0, idleDelay, booted, wfiDelta });

  if (Module._vm_is_halted() || steps === 0) {
    running = false;
    postMessage({ type: 'halted' });
    return;
  }
  // Adaptive idle backoff: guest WFI fast-forwards virtual time, so an
  // idle guest would otherwise spin at full speed waiting for timers.
  // Sleep longer between batches when nothing happened; any input
  // message wakes the loop immediately (see onmessage below).
  idleDelay = activity ? 0 : Math.min(50, (idleDelay || 5) + 5);
  timer = setTimeout(tick, idleDelay);
}

function wake() {
  if (timer && idleDelay > 0) {
    clearTimeout(timer);
    idleDelay = 0;
    tick();
  }
}

self.onmessage = async (ev) => {
  const msg = ev.data;
  try {
    if (msg.type === 'start') {
      await startVm(msg.config);
    } else if (msg.type === 'booted') {
      booted = true;
    } else if (msg.type === 'rx' && Module) {
      const bytes = msg.data;
      for (let i = 0; i < bytes.length; i++) Module._vm_uart_rx(bytes[i]);
      inputKick = true;
      wake();
    } else if (msg.type === 'input' && Module) {
      for (const e of msg.events) Module._vm_input_event(e[0], e[1], e[2]);
      inputKick = true;
      wake();
    } else if (msg.type === 'snapshot' && Module && snapKey) {
      try {
        const size = Module._vm_snapshot_size();
        const ptr = Module._vm_alloc(size);
        const n = Module._vm_snapshot_write(ptr);
        const bytes = heapU8().slice(ptr, ptr + n);
        Module._vm_free(ptr);
        await idbPut(snapKey, new Blob([bytes]));
        postMessage({ type: 'snapshot-done', ok: true, bytes: n });
      } catch (err) {
        postMessage({ type: 'snapshot-done', ok: false, message: String(err) });
      }
    } else if (msg.type === 'stop') {
      running = false;
      if (timer) { clearTimeout(timer); timer = null; }
      postMessage({ type: 'status', text: 'stopped' });
    }
  } catch (err) {
    running = false;
    postMessage({ type: 'error', message: err.message || String(err) });
  }
};
