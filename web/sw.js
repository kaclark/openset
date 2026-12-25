const CACHE = 'openset-shell-v21';
const SHELL = [
  '/', '/index.html', '/wiki.html', '/wiki.js', '/wiki.css', '/examples.html', '/theorems.html', '/agents.html',
  '/style.css', '/theme.js', '/pwa.js', '/app.js', '/examples.js', '/agents.js', '/agent-demos.json',
  '/agent-demos/squares-plan.typ', '/agent-demos/squares-build.typ', '/agent-demos/squares-check.typ',
  '/agent-demos/relations-data.typ', '/agent-demos/relations-query.typ', '/agent-demos/relations-check.typ',
  '/agent-demos/citations-source.typ', '/agent-demos/citations-proof.typ', '/agent-demos/citations-report.typ',
  '/theorems.js', '/highlight.js', '/mizar-highlight.js', '/engine-worker.js', '/settyp-wasm.js', '/settyp-wasm.wasm', '/favicon.svg', '/favicon-dark.svg',
  '/manifest.json', '/icon-192.png', '/icon-512.png',
  '/api/examples', '/api/examples/sets', '/api/examples/proofs',
  '/api/examples/binary', '/api/examples/lambert', '/api/examples/prune',
  '/api/examples/symbolic', '/api/examples/maxflow', '/api/examples/ford', '/api/examples/deduction', '/api/examples/mizar', '/api/examples/lists',
  '/api/examples/algebra', '/api/examples/logic', '/api/examples/joins',
  '/api/examples/relational', '/api/library/theorem/XBOOLE_1:1'
];

self.addEventListener('install', event => {
  event.waitUntil(caches.open(CACHE).then(cache => cache.addAll(SHELL)).then(() => self.skipWaiting()));
});

self.addEventListener('activate', event => {
  event.waitUntil(Promise.all([
    caches.keys().then(keys => Promise.all(keys.filter(key => key.startsWith('openset-shell-') && key !== CACHE).map(key => caches.delete(key)))),
    self.clients.claim()
  ]));
});

self.addEventListener('fetch', event => {
  const request = event.request;
  if (request.method !== 'GET') return;
  const url = new URL(request.url);
  if (url.origin !== self.location.origin) return;
  if (url.pathname.startsWith('/api/') && !url.pathname.startsWith('/api/examples') && !url.pathname.startsWith('/api/library/theorem/')) return;
  if (url.pathname === '/ws') return;
  event.respondWith(fetch(request).then(response => {
    if (response.ok && (request.mode === 'navigate' || SHELL.includes(url.pathname))) {
      const copy = response.clone();
      event.waitUntil(caches.open(CACHE).then(cache => cache.put(request, copy)));
    }
    return response;
  }).catch(async () => (await caches.match(request)) ||
    (request.mode === 'navigate' ? caches.match('/') : Response.error())));
});
