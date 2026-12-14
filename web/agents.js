const $ = id => document.getElementById(id);
const source = $('agentSource');
const trace = $('agentTrace');
let demos = [];
let demo = null;
let turns = [];
let selected = 0;
let running = false;
let lastTrace = [];
let worker = null;
let wasmReady = false;
let sequence = 0;
const pending = new Map();

function connection(label, live) {
  $('connection').querySelector('span').textContent = label;
  $('connection').classList.toggle('live', live);
}

function workerCall(mode, program) {
  return new Promise((resolve, reject) => {
    if (!worker) { reject(new Error('WebAssembly worker unavailable')); return; }
    const id = ++sequence;
    pending.set(id, {resolve, reject});
    worker.postMessage({id, mode, source: program});
  });
}

const engineReady = (async () => {
  if (!window.Worker || !window.WebAssembly) { connection('HTTP fallback', false); return false; }
  try {
    worker = new Worker('/engine-worker.js');
    worker.addEventListener('message', event => {
      const task = pending.get(event.data.id);
      if (!task) return;
      pending.delete(event.data.id);
      task.resolve(event.data);
    });
    worker.addEventListener('error', event => {
      for (const task of pending.values()) task.reject(new Error(event.message || 'WebAssembly worker failed'));
      pending.clear();
      worker?.terminate(); worker = null; wasmReady = false;
    });
    const probe = await workerCall('probe', '');
    if (!probe.ok) throw new Error(probe.output || 'WebAssembly startup failed');
    wasmReady = true;
    connection('Local WASM', true);
    return true;
  } catch {
    connection('HTTP fallback', false);
    return false;
  }
})();

async function execute(mode, program) {
  await engineReady;
  if (wasmReady) {
    try { return await workerCall(mode, program); }
    catch { wasmReady = false; connection('HTTP fallback', false); }
  }
  const response = await fetch(mode === 'prove' ? '/api/prove' : '/api/eval', {
    method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source: program})
  });
  return response.json();
}

function updateEditor() {
  const lines = source.value.split('\n').length;
  $('agentLines').textContent = Array.from({length: lines}, (_, i) => i + 1).join('\n');
  $('agentHighlight').innerHTML = window.highlightTypst(source.value);
  $('turnMeta').textContent = `${turns[selected]?.agent || 'AGENT'} · ${lines} LINES`;
}

function storeDraft() {
  if (!demo) return;
  try { localStorage.setItem(`openset-agent-${demo.id}`, JSON.stringify(turns)); } catch {}
}

function renderTurns() {
  const buttons = turns.map((turn, index) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.role = 'tab';
    button.setAttribute('aria-selected', String(index === selected));
    button.className = `agent-turn${index === selected ? ' selected' : ''}`;
    const number = document.createElement('span');
    number.textContent = String(index + 1).padStart(2, '0');
    const name = document.createElement('strong');
    name.textContent = turn.agent;
    const verdict = document.createElement('small');
    verdict.textContent = lastTrace[index]?.ok ? 'PASS' : lastTrace[index] ? 'FAIL' : 'READY';
    button.append(number, name, verdict);
    button.addEventListener('click', () => selectTurn(index));
    return button;
  });
  $('turnList').replaceChildren(...buttons);
}

function selectTurn(index) {
  selected = index;
  source.value = turns[index].source;
  updateEditor();
  renderTurns();
}

source.addEventListener('input', () => {
  if (!turns[selected]) return;
  turns[selected].source = source.value;
  updateEditor();
  lastTrace = [];
  trace.replaceChildren();
  $('agentStatus').textContent = 'SOURCE CHANGED · RUN AGAIN';
  $('traceMeta').textContent = 'AWAITING RUN';
  renderTurns();
  storeDraft();
});
source.addEventListener('scroll', () => {
  $('agentLines').scrollTop = source.scrollTop;
  $('agentHighlight').scrollTop = source.scrollTop;
  $('agentHighlight').scrollLeft = source.scrollLeft;
});
source.addEventListener('keydown', event => {
  if ((event.ctrlKey || event.metaKey) && event.key === 'Enter') { event.preventDefault(); runAll(); }
  if (event.key === 'Tab') {
    event.preventDefault();
    source.setRangeText('  ', source.selectionStart, source.selectionEnd, 'end');
    source.dispatchEvent(new Event('input'));
  }
});

function unquote(line) {
  try { return JSON.parse(line); } catch { return line; }
}

function proofBlock(text) {
  const pre = document.createElement('pre');
  pre.className = 'agent-proof';
  text.trim().split('\n').forEach((line, index) => {
    if (index) pre.append(document.createTextNode('\n'));
    const span = document.createElement('span');
    span.textContent = line;
    if (/^(THEOREM|ASSERTION|STEP|CITATION)\b/.test(line)) span.className = 'proof-heading';
    else if (/^VERDICT (VERIFIED|PROVED)$/.test(line)) span.className = 'proof-verified';
    else if (/^VERDICT FAILED$/.test(line)) span.className = 'proof-failed';
    else if (/^VERDICT EXTERNAL$/.test(line)) span.className = 'proof-external';
    pre.append(span);
  });
  return pre;
}

function traceCard(turn, index, result) {
  const card = document.createElement('article');
  card.className = `agent-trace-card${result.ok ? '' : ' failed'}`;
  const heading = document.createElement('div');
  heading.className = 'agent-trace-heading';
  const name = document.createElement('strong');
  name.textContent = `${String(index + 1).padStart(2, '0')} / ${turn.agent}`;
  const verdict = document.createElement('span');
  verdict.textContent = result.ok ? 'CHECKED' : 'FAILED';
  heading.append(name, verdict);
  card.append(heading);
  const lines = result.output.trim().split('\n').filter(Boolean);
  const protocol = /#eval\s+\$\s*say\s*\$/.test(turn.source) && /#eval\s+\$\s*reason\s*\$/.test(turn.source);
  if (protocol && lines.length >= 2) {
    for (const [label, value] of [['SAY', lines.shift()], ['REASON', lines.shift()]]) {
      const row = document.createElement('p');
      row.className = 'agent-trace-line';
      const tag = document.createElement('span'); tag.textContent = label;
      const content = document.createElement('span'); content.textContent = unquote(value);
      row.append(tag, content); card.append(row);
    }
  }
  if (lines.length) {
    const label = document.createElement('div'); label.className = 'agent-trace-label'; label.textContent = 'WORK / RESULT';
    const work = document.createElement('pre'); work.className = 'agent-work-output';
    work.innerHTML = window.highlightTypst(lines.join('\n'), false);
    card.append(label, work);
  }
  if (result.proof.trim() && !result.proof.includes('No claims to verify.')) {
    const label = document.createElement('div'); label.className = 'agent-trace-label'; label.textContent = 'CHECKS';
    card.append(label, proofBlock(result.proof));
  }
  return card;
}

async function runAll() {
  if (running || !turns.length) return;
  running = true; $('runAgents').disabled = true;
  $('demoSelect').disabled = true; $('addTurn').disabled = true; $('resetDemo').disabled = true;
  $('agentStatus').textContent = 'RUNNING…';
  $('traceMeta').textContent = 'EVALUATING';
  trace.replaceChildren();
  lastTrace = [];
  let program = '', previousOutput = '', previousProof = '';
  try {
    for (const [index, turn] of turns.entries()) {
      program += `\n// ${turn.agent}\n${turn.source.trim()}\n`;
      const evaluated = await execute('eval', program);
      const checked = await execute('prove', program);
      const output = evaluated.output || '';
      const proof = checked.output || '';
      const newOutput = output.startsWith(previousOutput) ? output.slice(previousOutput.length) : output;
      const newProof = proof.startsWith(previousProof) ? proof.slice(previousProof.length) : proof;
      const result = {ok: Boolean(evaluated.ok && checked.ok), output: newOutput, proof: newProof,
        eval: evaluated, check: checked};
      lastTrace.push(result);
      trace.append(traceCard(turn, index, result));
      previousOutput = output; previousProof = proof;
      $('traceMeta').textContent = `${index + 1} / ${turns.length} TURNS`;
      if (!result.ok) break;
    }
    const passed = lastTrace.length === turns.length && lastTrace.every(item => item.ok);
    $('agentStatus').textContent = passed ? `${turns.length} TURNS CHECKED` : `STOPPED AT TURN ${lastTrace.length}`;
  } catch (error) {
    $('agentStatus').textContent = 'ENGINE UNAVAILABLE';
    trace.textContent = error.message;
  } finally {
    running = false; $('runAgents').disabled = false;
    $('demoSelect').disabled = false; $('addTurn').disabled = false; $('resetDemo').disabled = false;
    renderTurns();
  }
}

async function loadDemo(id, reset = false) {
  if (running) return;
  $('demoSelect').disabled = true;
  $('agentStatus').textContent = 'LOADING DEMO…';
  $('traceMeta').textContent = 'AWAITING RUN';
  trace.replaceChildren();
  try {
    demo = demos.find(item => item.id === id) || demos[0];
    $('demoSelect').value = demo.id;
    $('modelTask').value = demo.task;
    const originals = await Promise.all(demo.turns.map(async turn => {
      const response = await fetch(turn.file);
      if (!response.ok) throw new Error(`Cannot load ${turn.file}`);
      return {agent: turn.agent, source: await response.text()};
    }));
    let saved = null;
    if (reset) { try { localStorage.removeItem(`openset-agent-${demo.id}`); } catch {} }
    else { try { saved = JSON.parse(localStorage.getItem(`openset-agent-${demo.id}`)); } catch {} }
    turns = Array.isArray(saved) && saved.every(turn => typeof turn.agent === 'string' && typeof turn.source === 'string') ? saved : originals;
    lastTrace = [];
    selectTurn(0);
    await runAll();
  } finally { $('demoSelect').disabled = false; }
}

function download(name, value, type) {
  const url = URL.createObjectURL(new Blob([value], {type}));
  const anchor = document.createElement('a');
  anchor.href = url; anchor.download = name; anchor.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

$('demoSelect').addEventListener('change', event => loadDemo(event.target.value).catch(error => { $('agentStatus').textContent = error.message; }));
$('resetDemo').addEventListener('click', () => loadDemo(demo.id, true).catch(error => { $('agentStatus').textContent = error.message; }));
$('addTurn').addEventListener('click', () => {
  turns.push({agent: 'Your agent', source: '#let say = $ "I will make a new claim." $\n#let reason = $ "I can check it with the finite evaluator." $\n#eval $ say $\n#eval $ reason $\n'});
  lastTrace = []; trace.replaceChildren(); $('agentStatus').textContent = 'TURN ADDED · RUN AGAIN';
  selectTurn(turns.length - 1); storeDraft(); source.focus();
});
$('runAgents').addEventListener('click', runAll);
$('saveSource').addEventListener('click', () => download(`openset-agents-${demo.id}.typ`, turns.map(turn => `// ${turn.agent}\n${turn.source.trim()}\n`).join('\n'), 'text/plain'));
$('saveTrace').addEventListener('click', () => download(`openset-agents-${demo.id}-trace.json`, JSON.stringify({
  demo: demo.id, task: $('modelTask').value, turns: turns.map((turn, index) => ({...turn, result: lastTrace[index] || null}))
}, null, 2), 'application/json'));

async function checkModel() {
  try {
    const response = await fetch('/api/agents/model/status');
    if (!response.ok) throw new Error('Model status unavailable');
    const status = await response.json();
    $('modelStatus').textContent = status.enabled ? status.model.toUpperCase() : 'NOT CONFIGURED';
    $('askModel').disabled = !status.enabled;
    $('modelToken').disabled = !status.enabled;
    $('modelMessage').textContent = status.enabled ? 'Enter the access token and request a proposal.' : 'Set OPENSET_MODEL_URL, OPENSET_MODEL_NAME, and OPENSET_MODEL_ACCESS_TOKEN on the server to connect a model.';
  } catch { $('modelStatus').textContent = 'OFFLINE'; $('modelMessage').textContent = 'Model proposals need a server connection.'; }
}

$('askModel').addEventListener('click', async () => {
  if (running) return;
  const button = $('askModel');
  button.disabled = true;
  $('modelMessage').textContent = 'WAITING FOR MODEL…';
  try {
    const response = await fetch('/api/agents/model', {method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({
      token: $('modelToken').value, task: $('modelTask').value,
      context: turns.map(turn => `// ${turn.agent}\n${turn.source.trim()}`).join('\n\n').slice(-10000),
      feedback: lastTrace.map((result, index) => `${turns[index].agent}: ${result.ok ? 'passed' : 'failed'}\n${result.eval.output || ''}\n${result.check.output || ''}`).join('\n\n').slice(-8000)
    })});
    const result = await response.json();
    if (!result.ok) throw new Error(result.error || result.output || 'Model proposal failed');
    turns.push({agent: `Model: ${result.model}`, source: result.source});
    lastTrace = []; trace.replaceChildren(); $('agentStatus').textContent = 'MODEL PROPOSAL · RUN AGAIN';
    selectTurn(turns.length - 1); storeDraft();
    $('modelMessage').textContent = 'Proposal added. Review the source, then RUN ALL.';
  } catch (error) { $('modelMessage').textContent = error.message; }
  finally { button.disabled = false; }
});

fetch('/agent-demos.json').then(async response => {
  if (!response.ok) throw new Error('Agent demos unavailable');
  demos = await response.json();
  const options = demos.map(item => {
    const option = document.createElement('option'); option.value = item.id; option.textContent = item.title; return option;
  });
  $('demoSelect').replaceChildren(...options);
  await loadDemo(demos[0].id);
}).catch(error => { $('agentStatus').textContent = error.message; });
checkModel();
