const gallery = document.getElementById('theorems');
const count = document.getElementById('theoremCount');
const connection = document.getElementById('connection');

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
  const passed = proved || verdict === 'VERDICT VERIFIED';
  const article = document.createElement('article');
  article.className = 'theorem-card';

  const top = document.createElement('div');
  top.className = 'theorem-card-top';
  const origin = document.createElement('span');
  origin.textContent = `${String(index + 1).padStart(2, '0')} / ${item.slug}.typ`;
  const badge = document.createElement('span');
  badge.className = `theorem-badge ${passed ? 'verified' : 'failed'}`;
  badge.textContent = passed ? (proved ? 'PROVED' : 'VERIFIED') : 'FAILED';
  top.append(origin, badge);

  const title = document.createElement('h2');
  title.textContent = heading.replace(/^THEOREM /, '').replace(/^ASSERTION /, 'Assertion ').replace(/^STEP /, 'Step ');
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
      const proofResponse = await fetch('/api/prove', {
        method: 'POST', headers: {'content-type': 'application/json'}, body: JSON.stringify({source})
      });
      const proof = await proofResponse.json();
      if (!proof.output || !/^\s*(?:THEOREM|ASSERTION|STEP)\b/m.test(proof.output))
        throw new Error(`Could not check ${item.slug}: ${proof.output || 'empty response'}`);
      return {item, blocks: proof.output.trim().split(/\n\s*\n/).filter(Boolean)};
    }));
    let index = 0;
    const cards = results.flatMap(({item, blocks}) => blocks.map(block => claimCard(block, item, index++)));
    gallery.replaceChildren(...cards);
    const verified = cards.filter(card => card.querySelector('.theorem-badge.verified')?.textContent === 'VERIFIED').length;
    const proved = cards.filter(card => card.querySelector('.theorem-badge.verified')?.textContent === 'PROVED').length;
    count.textContent = `${verified} VERIFIED · ${proved} PROVED`;
  } catch (error) {
    count.textContent = 'CHECK UNAVAILABLE';
    gallery.textContent = error.message;
    gallery.classList.add('example-error');
  }
}

loadTheorems();
checkConnection();
