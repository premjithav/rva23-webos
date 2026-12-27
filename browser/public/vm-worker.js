import initVm from './rva23-vm.js';

let Module = null;
let running = false;
let timer = null;
let txBufPtr = 0;
let bootStartMs = 0;
let lastFbMs = 0;
const FB_OFFSET = 0x03C00000;
const FB_BYTES = 640 * 480 * 4;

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

async function fetchBytes(url) {
  const res = await fetch(url);
  if (!res.ok) throw new Error(`Fetch ${url}: ${res.status}`);
  return new Uint8Array(await res.arrayBuffer());
}

async function startVm(cfg) {
  running = false;
  if (timer) { clearTimeout(timer); timer = null; }

  postMessage({ type: 'status', text: 'initializing WASM core…' });
  if (!Module) {
    Module = await initVm();
    txBufPtr = Module._vm_alloc(8192);
  }

  const ramMb = cfg.ramMb || 64;
  if (Module._vm_init(ramMb) !== 0) throw new Error('vm_init failed');

  postMessage({ type: 'status', text: 'fetching RISC-V Linux images…' });
  const [bios, kernel, initrd, dtb] = await Promise.all([
    fetchBytes(cfg.biosUrl),
    fetchBytes(cfg.kernelUrl),
    fetchBytes(cfg.initrdUrl),
    fetchBytes(cfg.dtbUrl),
  ]);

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
  running = true;
  postMessage({ type: 'started', totalBytes: bios.length + kernel.length + initrd.length + dtb.length });
  tick();
}

function tick() {
  if (!running) return;
  const steps = Module._vm_step(300000);
  const n = Module._vm_uart_tx(txBufPtr, 8192);
  if (n > 0) {
    const slice = heapU8().slice(txBufPtr, txBufPtr + n);
    postMessage({ type: 'tx', data: slice }, [slice.buffer]);
  }
  const now = performance.now();
  if (now - lastFbMs >= 50) {
    lastFbMs = now;
    const fbPtr = Module._vm_ram_ptr(FB_OFFSET);
    if (fbPtr) {
      const src = heapU8().subarray(fbPtr, fbPtr + FB_BYTES);
      const copy = new Uint8Array(FB_BYTES);
      copy.set(src);
      for (let i = 3; i < FB_BYTES; i += 4) copy[i] = 255;
      postMessage({ type: 'fb', data: copy }, [copy.buffer]);
    }
  }

  const instret = Module._vm_instret();
  const elapsed = (now - bootStartMs) / 1000;
  const mips = elapsed > 0 ? (instret / 1e6 / elapsed) : 0;
  postMessage({ type: 'stats', instret, elapsed, mips, halted: Module._vm_is_halted() !== 0 });

  if (Module._vm_is_halted() || steps === 0) {
    running = false;
    postMessage({ type: 'halted' });
    return;
  }
  timer = setTimeout(tick, 0);
}

self.onmessage = async (ev) => {
  const msg = ev.data;
  try {
    if (msg.type === 'start') {
      await startVm(msg.config);
    } else if (msg.type === 'rx' && Module) {
      const bytes = msg.data;
      for (let i = 0; i < bytes.length; i++) Module._vm_uart_rx(bytes[i]);
    } else if (msg.type === 'input' && Module) {
      for (const e of msg.events) Module._vm_input_event(e[0], e[1], e[2]);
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
