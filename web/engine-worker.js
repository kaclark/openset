importScripts('/settyp-wasm.js');

let queue = Promise.resolve();
const binary = fetch('/settyp-wasm.wasm').then(response => {
  if (!response.ok) throw new Error('WebAssembly engine unavailable');
  return response.arrayBuffer();
});

async function citationData(source) {
  const ids = [...new Set([...source.matchAll(/^\s*#cite\s+MIZAR:([A-Z][A-Z0-9_]*:[1-9][0-9]*)\b/gm)].map(match => match[1]))];
  const rows = await Promise.all(ids.map(async id => {
    const url = `/api/library/theorem/${id}`;
    const cache = await caches.open('openset-citations-v1');
    let response;
    try {
      response = await fetch(url);
      if (response.ok) await cache.put(url, response.clone());
    } catch { response = await cache.match(url); }
    if (!response?.ok) throw new Error(`Mizar theorem unavailable: ${id}`);
    const theorem = await response.json();
    return `${theorem.id}\t${theorem.statement.replace(/[\t\r\n]/g, ' ')}\t${theorem.line}`;
  }));
  return rows.join('\n') + '\n';
}

async function execute({id, mode, source}) {
  const output = [];
  const started = performance.now();
  const module = await createOpenSet({
    wasmBinary: await binary,
    locateFile: file => `/${file}`,
    print: line => output.push(line),
    printErr: line => output.push(line)
  });
  if (mode === 'probe') { postMessage({id, ok: true}); return; }
  module.FS.writeFile('/source.typ', source);
  module.FS.writeFile('/mizar-citations.tsv', await citationData(source));
  const args = mode === 'prove' ? ['--prove', '/source.typ'] :
    mode === 'png' ? ['--png', '/source.typ', '/output.png'] :
    mode === 'typst' ? ['--export-typst', '/source.typ', '/output.typ'] : ['/source.typ'];
  let ok = true;
  try { const status = module.callMain(args); if (typeof status === 'number' && status !== 0) ok = false; }
  catch (error) {
    ok = false;
    if (error?.status !== undefined) { if (error.status === 0) ok = true; }
    else output.push(String(error));
  }
  const result = {id, ok, output: output.length ? `${output.join('\n')}\n` : '', ms: Math.round(performance.now() - started)};
  if (ok && mode === 'png') {
    const bytes = module.FS.readFile('/output.png');
    result.image = bytes.buffer;
    postMessage(result, [bytes.buffer]);
  } else {
    if (ok && mode === 'typst') result.output = module.FS.readFile('/output.typ', {encoding: 'utf8'});
    postMessage(result);
  }
}

self.addEventListener('message', event => {
  queue = queue.then(() => execute(event.data)).catch(error => {
    postMessage({id: event.data.id, ok: false, output: `${error.message || error}\n`, ms: 0});
  });
});
