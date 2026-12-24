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
  if (!source.startsWith("#proof") && await localProofReady && proofWorker) return workerProof('prove', source);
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
  const inherited = verdict === 'VERDICT INHERITED';
  const external = inherited || verdict === 'VERDICT EXTERNAL';
  const passed = proved || verdict === 'VERDICT VERIFIED';
  const article = document.createElement('article');
  article.className = 'theorem-card';

  const top = document.createElement('div');
  top.className = 'theorem-card-top';
  const origin = document.createElement('span');
  origin.textContent = `${String(index + 1).padStart(2, '0')} / ${item.slug}.typ`;
  const badge = document.createElement('span');
  badge.className = `theorem-badge ${external ? 'external' : passed ? 'verified' : 'failed'}`;
  badge.textContent = inherited ? 'INHERITED' : external ? 'MIZAR SOURCE' : passed ? (proved ? 'PROVED' : 'VERIFIED') : 'FAILED';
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
      if (!navigator.onLine && source.startsWith("#proof")) return {item, blocks: []};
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
    const inherited = cards.filter(card => card.querySelector('.theorem-badge.external')?.textContent === 'INHERITED').length;
    const external = cards.filter(card => card.querySelector('.theorem-badge.external')).length - inherited;
    count.textContent = `${verified} VERIFIED · ${proved} PROVED · ${inherited} INHERITED · ${external} MIZAR SOURCES`;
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
const sourceDialog = document.getElementById('sourceDialog');
const sourceText = document.getElementById('sourceText');

async function showSource(article, line = 1, reference = article) {
  document.getElementById('sourceTitle').textContent = `${reference} · ${article.toLowerCase()}.miz:${line}`;
  const download = document.getElementById('sourceDownload');
  download.href = `/api/library/source/${article}`;
  download.download = `${article.toLowerCase()}.miz`;
  sourceText.textContent = 'LOADING SOURCE…';
  sourceDialog.showModal();
  try {
    const response = await fetch(download.href);
    if (!response.ok) throw new Error('Proof source unavailable');
    sourceText.innerHTML = window.highlightMizar(await response.text(), line);
    requestAnimationFrame(() => {
      const current = sourceText.querySelector('.mizar-line.current');
      if (current) sourceText.scrollTop = Math.max(0, current.offsetTop - sourceText.offsetTop - sourceText.clientHeight / 3);
    });
  } catch (error) { sourceText.textContent = error.message; }
}

const requestedTheorem = new URLSearchParams(location.search).get('theorem');
if (requestedTheorem && /^[A-Z][A-Z0-9_]*:[1-9][0-9]*$/.test(requestedTheorem)) {
  fetch('/api/library/theorem/' + requestedTheorem).then(response => {
    if (!response.ok) throw new Error('Theorem unavailable');
    return response.json();
  }).then(item => showSource(item.article, item.line, item.id))
    .catch(error => { libraryResults.textContent = error.message; });
}

document.getElementById('sourceClose').addEventListener('click', () => sourceDialog.close());

function libraryCard(item, fromSearch = false) {
  const card = document.createElement('article');
  card.className = 'mizar-result';
  const top = document.createElement('div');
  top.className = 'mizar-result-top';
  const title = document.createElement('strong');
  title.textContent = item.id;
  const origin = document.createElement('span');
  origin.textContent = `${item.article.toLowerCase()}.miz:${item.line}`;
  top.append(title, origin);
  const claim = document.createElement('pre');
  claim.className = 'mizar-result-claim';
  claim.innerHTML = window.highlightMizarLine(item.statement);
  const actions = document.createElement('div');
  actions.className = 'mizar-result-actions';
  const local = document.createElement('button');
  local.type = 'button';
  local.textContent = 'READ PROOF';
  local.addEventListener('click', () => showSource(item.article, item.line, item.id));
  const view = document.createElement('a');
  view.href = `https://mizar.uwb.edu.pl/version/8.1.15_5.106.1517/html/${item.article.toLowerCase()}.html#T${item.id.split(':')[1]}`;
  view.target = '_blank';
  view.rel = 'noopener noreferrer';
  view.textContent = 'ORIGINAL ↗';
  const article = document.createElement('button');
  article.type = 'button';
  article.textContent = 'ARTICLE';
  article.addEventListener('click', () => setBrowse(item.article, 0));
  const copy = document.createElement('button');
  copy.type = 'button';
  copy.textContent = 'COPY CITATION';
  copy.addEventListener('click', async () => {
    try { await navigator.clipboard.writeText(`#cite MIZAR:${item.id}`); copy.textContent = 'COPIED'; }
    catch { copy.textContent = `#cite MIZAR:${item.id}`; }
  });
  actions.append(local, view);
  if (fromSearch) actions.append(article);
  actions.append(copy);
  card.append(top, claim, actions);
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
    libraryResults.replaceChildren(...items.map(item => libraryCard(item, true)));
    if (!items.length) libraryResults.textContent = 'NO MATCHES';
  } catch (error) { libraryResults.textContent = error.message; }
});

let browseArticle = null;
let browsePage = 0;
let browseVersion = 0;
const listing = document.getElementById('articleListing');
const browseTitle = document.getElementById('browseTitle');
const browsePosition = document.getElementById('browsePosition');
const backButton = document.getElementById('articleBack');
const prevButton = document.getElementById('browsePrev');
const nextButton = document.getElementById('browseNext');

function articleEntry(item) {
  const row = document.createElement('div');
  row.className = 'article-entry';
  const open = document.createElement('button');
  open.className = 'article-entry-main';
  open.type = 'button';
  const name = document.createElement('strong');
  name.textContent = item.name;
  const title = document.createElement('span');
  title.textContent = item.title;
  open.append(name, title);
  open.addEventListener('click', () => setBrowse(item.name, 0));
  const total = document.createElement('span');
  total.className = 'article-entry-count';
  total.textContent = `${item.theorem_count} THEOREMS`;
  const source = document.createElement('button');
  source.className = 'article-source-button';
  source.type = 'button';
  source.textContent = 'SOURCE ↗';
  source.addEventListener('click', () => showSource(item.name));
  row.append(open, total, source);
  return row;
}

async function loadBrowse() {
  const version = ++browseVersion;
  listing.textContent = 'LOADING…';
  browseTitle.textContent = browseArticle || 'ARTICLES';
  backButton.hidden = !browseArticle;
  try {
    const request = {page: String(browsePage)};
    if (browseArticle) request.article = browseArticle;
    const response = await fetch('/api/library/browse', {
      method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify(request)
    });
    if (!response.ok) throw new Error('Could not browse Mizar library');
    const data = await response.json();
    if (version !== browseVersion) return;
    browseTitle.textContent = browseArticle ? `${browseArticle} · ${data.title}` : 'ARTICLES';
    listing.classList.toggle('mizar-result-list', Boolean(browseArticle));
    listing.classList.toggle('library-list', !browseArticle);
    listing.replaceChildren(...data.items.map(item => browseArticle ? libraryCard(item) : articleEntry(item)));
    const start = data.total ? browsePage * data.page_size + 1 : 0;
    const end = Math.min(data.total, (browsePage + 1) * data.page_size);
    browsePosition.textContent = `${start.toLocaleString()}–${end.toLocaleString()} OF ${Number(data.total).toLocaleString()} ${browseArticle ? 'THEOREMS' : 'ARTICLES'}`;
    prevButton.disabled = browsePage === 0;
    nextButton.disabled = end >= data.total;
  } catch (error) {
    if (version !== browseVersion) return;
    listing.textContent = error.message;
    browsePosition.textContent = 'UNAVAILABLE';
    prevButton.disabled = nextButton.disabled = true;
  }
}

function setBrowse(article, page, push = true) {
  browseArticle = article;
  browsePage = page;
  if (push) {
    const url = new URL(location.href);
    if (article) url.searchParams.set('article', article);
    else url.searchParams.delete('article');
    if (page) url.searchParams.set('page', String(page));
    else url.searchParams.delete('page');
    history.pushState(null, '', url);
  }
  loadBrowse();
  document.querySelector('.library-browser').scrollIntoView({block: 'start', behavior: 'smooth'});
}

backButton.addEventListener('click', () => setBrowse(null, 0));
prevButton.addEventListener('click', () => setBrowse(browseArticle, browsePage - 1));
nextButton.addEventListener('click', () => setBrowse(browseArticle, browsePage + 1));
window.addEventListener('popstate', () => {
  const params = new URLSearchParams(location.search);
  const article = params.get('article');
  const page = Number(params.get('page') || 0);
  setBrowse(article && /^[A-Z][A-Z0-9_]*$/.test(article) ? article : null,
    Number.isSafeInteger(page) && page >= 0 ? page : 0, false);
});
{
  const params = new URLSearchParams(location.search);
  const article = params.get('article');
  const page = Number(params.get('page') || 0);
  browseArticle = article && /^[A-Z][A-Z0-9_]*$/.test(article) ? article : null;
  browsePage = Number.isSafeInteger(page) && page >= 0 ? page : 0;
  loadBrowse();
}

fetch('/api/library/stats').then(response => response.json()).then(stats => {
  libraryCount.textContent = `${Number(stats.article_count).toLocaleString()} ARTICLES · ${Number(stats.theorem_count).toLocaleString()} THEOREMS`;
}).catch(() => { libraryCount.textContent = 'LIBRARY UNAVAILABLE'; });
