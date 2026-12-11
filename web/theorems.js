const gallery = document.getElementById('theorems');
const count = document.getElementById('theoremCount');
const connection = document.getElementById('connection');
let proofWorker;
let proofRequest = 0;
const proofPending = new Map();
let localProofReady = Promise.resolve(false);

function workerProof(mode, source) {
  return new Promise((resolve, reject) => {
    if (!proofWorker) { reject(new Error('WebAssembly worker unavailable')); return; }
    const id = ++proofRequest;
    proofPending.set(id, {resolve, reject});
    proofWorker.postMessage({id, mode, source});
  });
}

if (window.Worker && window.WebAssembly) {
  try {
    proofWorker = new Worker('/engine-worker.js');
    proofWorker.addEventListener('message', event => {
      const task = proofPending.get(event.data.id);
      if (!task) return;
      proofPending.delete(event.data.id);
      task.resolve(event.data);
    });
    proofWorker.addEventListener('error', event => {
      for (const task of proofPending.values()) task.reject(new Error(event.message || 'WebAssembly worker failed'));
      proofPending.clear();
      proofWorker?.terminate(); proofWorker = null;
    });
    localProofReady = workerProof('probe', '').then(result => result.ok).catch(() => false);
  } catch { proofWorker = null; }
}

async function proveSource(source) {
  if (await localProofReady && proofWorker) return workerProof('prove', source);
  const response = await fetch('/api/prove', {
    method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source})
  });
  return response.json();
}

async function checkConnection() {
  try {
    const response = await fetch('/api/health', {cache: 'no-store'});
    if (!response.ok) throw new Error('Health check failed');
    connection.classList.add('live');
    connection.querySelector('span').textContent = 'Live';
  } catch {
    connection.classList.remove('live');
    connection.querySelector('span').textContent = 'Offline';
  }
}

function transcriptLines(pre, lines) {
  lines.forEach((line, index) => {
    if (index) pre.append(document.createTextNode('\n'));
    const span = document.createElement('span');
    span.textContent = line;
    if (/^\s*witness:/.test(line)) span.className = 'proof-verified';
    else if (/^\s*counterexample:/.test(line)) span.className = 'proof-failed';
    pre.append(span);
  });
}

function claimCard(block, item, index) {
  const lines = block.trim().split('\n');
  const heading = lines.shift() || '';
  const claim = lines.shift() || '';
  const verdict = lines.pop() || '';
  const proved = verdict === 'VERDICT PROVED';
  const external = verdict === 'VERDICT EXTERNAL';
  const passed = proved || verdict === 'VERDICT VERIFIED';
  const article = document.createElement('article');
  article.className = 'theorem-card';

  const top = document.createElement('div');
  top.className = 'theorem-card-top';
  const origin = document.createElement('span');
  origin.textContent = `${String(index + 1).padStart(2, '0')} / ${item.slug}.typ`;
  const badge = document.createElement('span');
  badge.className = `theorem-badge ${external ? 'external' : passed ? 'verified' : 'failed'}`;
  badge.textContent = external ? 'MIZAR SOURCE' : passed ? (proved ? 'PROVED' : 'VERIFIED') : 'FAILED';
  top.append(origin, badge);

  const title = document.createElement('h2');
  title.textContent = heading.replace(/^THEOREM /, '').replace(/^ASSERTION /, 'Assertion ').replace(/^STEP /, 'Step ').replace(/^CITATION /, '');
  const expression = document.createElement('pre');
  expression.className = 'theorem-claim';
  expression.textContent = claim.replace(/^CLAIM /, '');
  const evidence = document.createElement('pre');
  evidence.className = 'theorem-evidence';
  transcriptLines(evidence, lines);
  const open = document.createElement('a');
  open.className = 'example-open';
  open.href = `/?example=${encodeURIComponent(item.slug)}`;
  open.textContent = 'OPEN IN EDITOR ↗';
  article.append(top, title, expression, evidence, open);
  return article;
}

async function loadTheorems() {
  try {
    const response = await fetch('/api/examples');
    if (!response.ok) throw new Error('Could not load examples');
    const catalog = await response.json();
    if (!Array.isArray(catalog)) throw new Error('Invalid example catalog');
    const results = await Promise.all(catalog.map(async item => {
      if (!/^[a-z]+$/.test(item.slug)) throw new Error('Invalid example name');
      const sourceResponse = await fetch(`/api/examples/${item.slug}`);
      if (!sourceResponse.ok) throw new Error(`Could not load ${item.slug}`);
      const source = await sourceResponse.text();
      const proof = await proveSource(source);
      if (!proof.output || !/^\s*(?:THEOREM|ASSERTION|STEP|CITATION)\b/m.test(proof.output))
        throw new Error(`Could not check ${item.slug}: ${proof.output || 'empty response'}`);
      return {item, blocks: proof.output.trim().split(/\n\s*\n/).filter(Boolean)};
    }));
    let index = 0;
    const cards = results.flatMap(({item, blocks}) => blocks.map(block => claimCard(block, item, index++)));
    gallery.replaceChildren(...cards);
    const verified = cards.filter(card => card.querySelector('.theorem-badge.verified')?.textContent === 'VERIFIED').length;
    const proved = cards.filter(card => card.querySelector('.theorem-badge.verified')?.textContent === 'PROVED').length;
    const external = cards.filter(card => card.querySelector('.theorem-badge.external')).length;
    count.textContent = `${verified} VERIFIED · ${proved} PROVED · ${external} MIZAR SOURCES`;
  } catch (error) {
    count.textContent = 'CHECK UNAVAILABLE';
    gallery.textContent = error.message;
    gallery.classList.add('example-error');
  }
}

loadTheorems();
localProofReady.then(ready => {
  if (ready) {
    connection.classList.add('live');
    connection.querySelector('span').textContent = 'Local WASM';
  } else checkConnection();
});

const libraryCount = document.getElementById('libraryCount');
const libraryResults = document.getElementById('libraryResults');
const libraryForm = document.getElementById('librarySearch');

function libraryCard(item) {
  const card = document.createElement('article');
  card.className = 'theorem-card';
  const top = document.createElement('div');
  top.className = 'theorem-card-top';
  const origin = document.createElement('span');
  origin.textContent = `${item.id} · ${item.article.toLowerCase()}.miz:${item.line}`;
  const badge = document.createElement('span');
  badge.className = 'theorem-badge external';
  badge.textContent = 'MIZAR SOURCE';
  top.append(origin, badge);
  const title = document.createElement('h2');
  title.textContent = item.title;
  const claim = document.createElement('pre');
  claim.className = 'theorem-claim';
  claim.textContent = item.statement;
  const actions = document.createElement('div');
  actions.className = 'library-actions';
  const view = document.createElement('a');
  view.href = `https://mizar.uwb.edu.pl/version/8.1.15_5.106.1517/html/${item.article.toLowerCase()}.html#T${item.id.split(':')[1]}`;
  view.target = '_blank';
  view.rel = 'noopener noreferrer';
  view.textContent = 'VIEW SOURCE ↗';
  const copy = document.createElement('button');
  copy.type = 'button';
  copy.textContent = 'COPY #CITE';
  copy.addEventListener('click', async () => {
    try { await navigator.clipboard.writeText(`#cite MIZAR:${item.id}`); copy.textContent = 'COPIED'; }
    catch { copy.textContent = `#cite MIZAR:${item.id}`; }
  });
  actions.append(view, copy);
  card.append(top, title, claim, actions);
  return card;
}

libraryForm.addEventListener('submit', async event => {
  event.preventDefault();
  const query = document.getElementById('libraryQuery').value.trim();
  if (!query) return;
  libraryResults.textContent = 'SEARCHING…';
  try {
    const response = await fetch('/api/library/search', {method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({query})});
    if (!response.ok) throw new Error('Library search failed');
    const items = await response.json();
    libraryResults.replaceChildren(...items.map(libraryCard));
    if (!items.length) libraryResults.textContent = 'NO MATCHES';
  } catch (error) { libraryResults.textContent = error.message; }
});

fetch('/api/library/stats').then(response => response.json()).then(stats => {
  libraryCount.textContent = `${Number(stats.article_count).toLocaleString()} ARTICLES · ${Number(stats.theorem_count).toLocaleString()} THEOREMS`;
}).catch(() => { libraryCount.textContent = 'LIBRARY UNAVAILABLE'; });
