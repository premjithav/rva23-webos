// RV64GC WebOS offline cache (same-origin only).
// Version by cache name; bump when assets change incompatibly.
const CACHE = 'rv64gc-v2';
const PRECACHE = [
  './linux-console.html',
  './vm-worker.js',
  './rva23-vm.js',
  './rva23-vm.wasm',
  './assets/fw-shim.elf',
  './assets/Image',
  './assets/initramfs.cpio.gz',
  './assets/virt.dtb',
  './assets/virt-800.dtb',
  './vendor/xterm.css',
];
self.addEventListener('install', (event) => {
  event.waitUntil(
    caches.open(CACHE).then((cache) => cache.addAll(PRECACHE)).then(() => self.skipWaiting())
  );
});
self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches.keys()
      .then((keys) => Promise.all(keys.filter((k) => k !== CACHE).map((k) => caches.delete(k))))
      .then(() => self.clients.claim())
  );
});
self.addEventListener('fetch', (event) => {
  const { request } = event;
  if (request.method !== 'GET' || !request.url.startsWith(self.location.origin)) return;
  event.respondWith(
    caches.open(CACHE).then(async (cache) => {
      const cached = await cache.match(request);
      if (cached) return cached;
      const res = await fetch(request);
      if (res.ok) cache.put(request, res.clone());
      return res;
    })
  );
});
