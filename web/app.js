const $ = id => document.getElementById(id);
const source = $('source');
const highlight = $('highlight');
const output = $('output');
const proofOutput = $('proofOutput');
const runButton = $('run');
const preview = $('preview');
const previewEmpty = $('previewEmpty');
const download = $('download');
const exportTypst = $('exportTypst');
const workspace = $('workspace');
const layoutToggle = $('layoutToggle');
let socket;
let busy = false;
let runVersion = 0;
let previewUrl = null;
let typstUrl = null;
let activeProgram = '';
let wasmWorker;
let wasmReady = false;
let wasmProbe = Promise.resolve(false);
let nextRequest = 0;
const pending = new Map();

function engineCall(mode, program) {
  return new Promise((resolve, reject) => {
    if (!wasmWorker) { reject(new Error('WebAssembly worker unavailable')); return; }
    const id = ++nextRequest;
    pending.set(id, {resolve, reject});
    wasmWorker.postMessage({id, mode, source: program});
  });
}

function startWasm() {
  if (!window.Worker || !window.WebAssembly) { connect(); return; }
  try { wasmWorker = new Worker('/engine-worker.js'); }
  catch { connect(); return; }
  wasmWorker.addEventListener('message', event => {
    const task = pending.get(event.data.id);
    if (!task) return;
    pending.delete(event.data.id);
    task.resolve(event.data);
  });
  wasmWorker.addEventListener('error', event => {
    for (const task of pending.values()) task.reject(new Error(event.message || 'WebAssembly worker failed'));
    pending.clear();
    wasmWorker?.terminate(); wasmWorker = null; wasmReady = false;
  });
  wasmProbe = engineCall('probe', '').then(result => {
    if (!result.ok) throw new Error(result.output || 'WebAssembly startup failed');
    wasmReady = true;
    connection('Local WASM', true);
    return true;
  }).catch(() => { connect(); return false; });
}

layoutToggle.addEventListener('click', () => {
  const expanded = workspace.classList.toggle('expanded');
  layoutToggle.textContent = expanded ? '←' : '→';
  layoutToggle.setAttribute('aria-pressed', String(expanded));
  layoutToggle.setAttribute('aria-label', expanded ? 'Restore side by side layout' : 'Expand editor');
  layoutToggle.title = expanded ? 'Restore side by side layout' : 'Expand editor';
});

function updateLines() {
  const count = source.value.split('\n').length;
  $('lines').textContent = Array.from({length: count}, (_, i) => i + 1).join('\n');
  highlight.innerHTML = window.highlightTypst(source.value);
  highlight.scrollTop = source.scrollTop;
  highlight.scrollLeft = source.scrollLeft;
  $('sourceMeta').textContent = `${count} lines · ${source.value.length} characters`;
}
source.addEventListener('input', updateLines);
source.addEventListener('input', () => {
  try { localStorage.setItem('openset-draft', source.value); } catch {}
});
source.addEventListener('scroll', () => {
  $('lines').scrollTop = source.scrollTop;
  highlight.scrollTop = source.scrollTop;
  highlight.scrollLeft = source.scrollLeft;
});
source.addEventListener('keydown', event => {
  if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') { event.preventDefault(); run(); }
  if (event.key === 'Tab') {
    event.preventDefault();
    const start = source.selectionStart;
    source.setRangeText('  ', start, source.selectionEnd, 'end');
    updateLines();
  }
});

function status(message, kind = '') {
  $('runStatus').textContent = message;
  $('runStatus').className = `run-status ${kind}`;
  $('resultFooter').hidden = !message;
}
function connection(message, live) {
  $('connection').querySelector('span').textContent = message;
  $('connection').classList.toggle('live', live);
}
function connect() {
  const protocol = location.protocol === 'https:' ? 'wss:' : 'ws:';
  socket = new WebSocket(`${protocol}//${location.host}/ws`);
  socket.addEventListener('open', () => connection('Live', true));
  socket.addEventListener('close', () => {
    connection('Offline fallback', false);
    if (busy) runHttp(activeProgram);
    setTimeout(connect, 1800);
  });
  socket.addEventListener('error', () => connection('Offline fallback', false));
  socket.addEventListener('message', event => {
    let message; try { message = JSON.parse(event.data); } catch { return; }
    if (message.type === 'running') { status('Evaluating…'); return; }
    if (message.type === 'activity' || message.type === 'ready') return;
    if (Object.hasOwn(message, 'ok')) finishRun(message);
  });
}

async function loadExample(name) {
  try {
    const response = await fetch(`/api/examples/${name}`);
    if (!response.ok) throw new Error('Could not load the example');
    source.value = await response.text();
    runVersion++;
    $('fileName').textContent = `${name}.typ`;
    updateLines();
    status('');
    preview.hidden = true;
    previewEmpty.hidden = false;
    previewEmpty.textContent = isProof(source.value) ? 'Run to check deductions on the server.' : 'Run the program to render a PNG.';
    download.classList.add('disabled');
    exportTypst.classList.add('disabled');
    output.textContent = 'Press RUN to execute the source.';
    output.classList.remove('error');
    proofOutput.textContent = 'Run the program to check claims.';
    proofOutput.classList.remove('error');
    $('proofTab').classList.remove('failed');
    setTab('text');
  } catch (error) { status(error.message, 'error'); }
}

function setTab(name) {
  const image = name === 'image';
  const proof = name === 'proof';
  $('textTab').classList.toggle('active', !image && !proof);
  $('proofTab').classList.toggle('active', proof);
  $('imageTab').classList.toggle('active', image);
  $('textTab').setAttribute('aria-selected', String(!image && !proof));
  $('proofTab').setAttribute('aria-selected', String(proof));
  $('imageTab').setAttribute('aria-selected', String(image));
  $('textPanel').hidden = image || proof;
  $('proofPanel').hidden = !proof;
  $('imagePanel').hidden = !image;
}
$('textTab').addEventListener('click', () => setTab('text'));
$('proofTab').addEventListener('click', () => setTab('proof'));
$('imageTab').addEventListener('click', () => setTab('image'));

function showProof(text) {
  proofOutput.replaceChildren();
  text.split('\n').forEach((line, index) => {
    if (index) proofOutput.append(document.createTextNode('\n'));
    const span = document.createElement('span');
    span.textContent = line;
    const reference = line.match(/^  via MIZAR:([A-Z0-9_]+:[1-9][0-9]*)$/);
    if (reference) {
      const link = document.createElement('a');
      link.textContent = line.trim();
      link.href = '/theorems.html?theorem=' + encodeURIComponent(reference[1]);
      link.target = '_blank';
      link.rel = 'noopener';
      span.replaceChildren('  ', link);
    }
    if (/^(THEOREM|LEMMA|ASSERTION|STEP|CITATION)\b/.test(line)) span.className = 'proof-heading';
    else if (/^VERDICT (VERIFIED|PROVED)$|^\s*witness:/.test(line)) span.className = 'proof-verified';
    else if (/^VERDICT (INHERITED|EXTERNAL)$/.test(line)) span.className = 'proof-external';
    else if (/^VERDICT FAILED$|^\s*counterexample:/.test(line)) span.className = 'proof-failed';
    else if (/^CLAIM\b/.test(line)) span.className = 'proof-claim';
    proofOutput.append(span);
  });
}

async function renderProof(program, version) {
  try {
    let proof;
    if (wasmReady) proof = await engineCall('prove', program);
    else {
      const response = await fetch('/api/prove', {
        method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source: program})
      });
      proof = await response.json();
    }
    if (version !== runVersion) return;
    showProof(proof.output?.trim() || 'No proof details returned.');
    proofOutput.classList.toggle('error', !proof.ok);
    $('proofTab').classList.toggle('failed', !proof.ok);
    if (!proof.ok && proofOutput.textContent.includes('counterexample:')) setTab('proof');
  } catch (error) {
    if (version === runVersion) {
      proofOutput.textContent = `Proof check unavailable: ${error.message}`;
      proofOutput.classList.add('error');
      $('proofTab').classList.add('failed');
    }
  }
}

async function renderImage(program, version) {
  try {
    let blob;
    if (wasmReady) {
      const result = await engineCall('png', program);
      if (!result.ok) throw new Error(result.output || 'Rendering failed');
      blob = new Blob([result.image], {type: 'image/png'});
    } else {
      const response = await fetch('/api/render', {
        method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source: program})
      });
      if (!response.ok) {
        const error = await response.json();
        throw new Error(error.output || 'Rendering failed');
      }
      blob = await response.blob();
    }
    if (version !== runVersion) return;
    if (previewUrl) URL.revokeObjectURL(previewUrl);
    previewUrl = URL.createObjectURL(blob);
    preview.src = previewUrl;
    preview.hidden = false;
    previewEmpty.hidden = true;
    download.href = previewUrl;
    download.classList.remove('disabled');
  } catch (error) {
    if (version === runVersion) {
      preview.hidden = true;
      previewEmpty.hidden = false;
      previewEmpty.textContent = `Preview unavailable: ${error.message}`;
    }
  }
}

async function renderTypst(program, version) {
  if (!/(^|\n)#step |(^|\n)#theorem [^\n]*\$[^\n]*\$ by /m.test(program)) return;
  try {
    let blob;
    if (wasmReady) {
      const result = await engineCall('typst', program);
      if (!result.ok) return;
      blob = new Blob([result.output], {type: 'text/plain'});
    } else {
      const response = await fetch('/api/export-typst', {
        method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source: program})
      });
      if (!response.ok) return;
      blob = await response.blob();
    }
    if (version !== runVersion) return;
    if (typstUrl) URL.revokeObjectURL(typstUrl);
    typstUrl = URL.createObjectURL(blob);
    exportTypst.href = typstUrl;
    exportTypst.classList.remove('disabled');
  } catch {}
}

function finishRun(result) {
  busy = false;
  runButton.disabled = false;
  const resultText = result.output?.trim() || (result.ok ? '(no printed output)' : 'Unknown error');
  if (result.ok) output.innerHTML = window.highlightTypst(resultText, false);
  else output.textContent = resultText;
  output.classList.toggle('error', !result.ok);
  status(result.ok ? 'RUN COMPLETE' : 'RUN FAILED', result.ok ? 'success' : 'error');
  $('elapsed').textContent = Number.isFinite(result.ms) ? `${result.ms} ms` : '—';
  if (isProof(activeProgram)) {
    showProof(resultText);
    proofOutput.classList.toggle('error', !result.ok);
    $('proofTab').classList.toggle('failed', !result.ok);
    previewEmpty.textContent = 'See the Proof tab for checked deductions.';
    setTab('proof');
    return;
  }
  if (/(^|\n)#step |(^|\n)#theorem [^\n]*\$[^\n]*\$ by /m.test(activeProgram)) setTab('proof');
  if (result.ok) { renderImage(activeProgram, runVersion); renderTypst(activeProgram, runVersion); }
  renderProof(activeProgram, runVersion);
}

const isProof = program => /^[ \t]*#proof[ \t]*(?:\r?\n|$)/.test(program);

async function runHttp(program) {
  try {
    const response = await fetch(isProof(program) ? '/api/prove' : '/api/eval', {
      method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source: program})
    });
    finishRun(await response.json());
  } catch (error) { finishRun({ok: false, output: navigator.onLine ? error.message : 'Engine unavailable while offline'}); }
}

async function run() {
  if (busy || !source.value.trim()) return;
  busy = true; runVersion++;
  runButton.disabled = true;
  status('RUNNING');
  output.classList.remove('error');
  output.textContent = 'Running…';
  proofOutput.textContent = 'Checking claims…';
  proofOutput.classList.remove('error');
  $('proofTab').classList.remove('failed');
  $('elapsed').textContent = '—';
  const program = source.value;
  activeProgram = program;
  preview.hidden = true;
  previewEmpty.hidden = false;
  previewEmpty.textContent = 'Rendering after evaluation…';
  download.classList.add('disabled');
  exportTypst.classList.add('disabled');
  if (isProof(program)) return runHttp(program);
  if (await wasmProbe) {
    try { finishRun(await engineCall('eval', program)); return; }
    catch { wasmReady = false; connect(); }
  }
  if (socket?.readyState === WebSocket.OPEN) {
    socket.send(JSON.stringify({source: program}));
  } else {
    runHttp(program);
  }
}
runButton.addEventListener('click', run);
$('copy').addEventListener('click', async () => {
  const current = $('proofTab').classList.contains('active') ? proofOutput : output;
  try { await navigator.clipboard.writeText(current.textContent); $('copy').textContent = 'Copied'; setTimeout(() => $('copy').textContent = 'Copy', 1200); }
  catch { $('copy').textContent = 'Unavailable'; }
});
startWasm();
const requestedExample = new URLSearchParams(location.search).get('example');
let savedDraft;
try { savedDraft = localStorage.getItem('openset-draft'); } catch {}
if (requestedExample && /^[a-z]+$/.test(requestedExample)) loadExample(requestedExample);
else if (savedDraft) {
  source.value = savedDraft;
  $('fileName').textContent = 'draft.typ';
  updateLines();
} else loadExample('sets');
