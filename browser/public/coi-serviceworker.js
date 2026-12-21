// Minimal cross-origin-isolation service worker.
// The QEMU-WASM pthread build needs SharedArrayBuffer, which browsers
// only expose in cross-origin-isolated contexts (COOP + COEP headers).
// Static hosts such as GitHub Pages cannot set response headers, so
// this worker adds them to same-origin responses itself.
self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', (event) => {
  event.waitUntil(self.clients.claim());
});
self.addEventListener('fetch', (event) => {
  const { request } = event;
  event.respondWith(
    fetch(request)
      .then((response) => {
        if (!response.headers.get('Cross-Origin-Opener-Policy')) {
          const headers = new Headers(response.headers);
          headers.set('Cross-Origin-Opener-Policy', 'same-origin');
          headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
          return new Response(response.body, {
            status: response.status,
            statusText: response.statusText,
            headers,
          });
        }
        return response;
      })
      .catch(() => fetch(request))
  );
});
