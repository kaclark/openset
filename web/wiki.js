const byId = id => document.getElementById(id);
const params = new URLSearchParams(location.search);
const pageId = params.get('page');

async function api(action, options) {
  const response = await fetch('/api/harness', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({action, ...options})
  });
  if (!response.ok) throw new Error('The OpenSet server is unavailable.');
  const data = await response.json();
  if (!data.ok) throw new Error(data.error || 'Could not open the wiki.');
  byId('connection').classList.add('live');
  byId('connection').querySelector('span').textContent = 'Live';
  return data;
}

// Pandoc output is untrusted. Parse it in an inert template and construct
// fresh text, structural and MathML nodes. Only allow internal links that
// match a stored relationship on this page.
const destinations = new Map();
function internalLink(page) {
  if (!/^[a-f0-9]{32}$/.test(page.id)) throw new Error('Invalid wiki link.');
  const a = document.createElement('a');
  a.href = '/wiki.html?page=' + page.id;
  a.title = page.title;
  return a;
}
const htmlTags = new Set('p h1 h2 h3 h4 h5 h6 b i strong em u del s ul ol li dl dt dd blockquote hr br pre code sup sub span table thead tbody tr th td caption'.split(' '));
const mathTags = new Set('math semantics mrow mi mn mo mtext msub msup msubsup mfrac msqrt mroot munder mover munderover mtable mtr mtd mspace mstyle menclose mpadded mphantom mmultiscripts mprescripts none'.split(' '));
const mathAttrs = ['display', 'mathvariant', 'stretchy', 'fence', 'separator', 'accent', 'accentunder', 'notation', 'largeop', 'movablelimits', 'displaystyle', 'scriptlevel', 'columnalign'];

// Map Pandoc's token classes to our palette. Never copy attributes, IDs or
// anchors from a published code block, including Pandoc's line permalinks.
const tokenKinds = new Map();
for (const [kind, classes] of Object.entries({
  keyword: 'kw cf', type: 'dt bu cl', directive: 'pp im ex at', string: 'st ss vs ch sc',
  number: 'dv bn fl cn', comment: 'co do an cv in', function: 'fu', operator: 'op',
  variable: 'va', warning: 'al er wa'
})) {
  for (const name of classes.split(' ')) tokenKinds.set(name, kind);
}

function highlightBlock(code, source, language) {
  const text = source.textContent;
  if (language === 'openset') {
    code.innerHTML = window.highlightTypst(text, false);
    return;
  }
  if (language === 'mizar' || language === 'miz') {
    code.innerHTML = text.split('\n').map(window.highlightMizarLine).join('\n');
    return;
  }
  const walker = document.createTreeWalker(source, NodeFilter.SHOW_TEXT);
  let offset = 0;
  for (let node = walker.nextNode(); node; node = walker.nextNode()) {
    let value = node.data;
    offset += value.length;
    let kind = tokenKinds.get(node.parentElement.className);
    // Pandoc leaves C function names unclassified before an opening paren.
    if (!kind && (language === 'c' || language === 'cpp') && text[offset] === '(') {
      const name = /\b[A-Za-z_]\w*$/.exec(value);
      if (name) {
        code.append(value.slice(0, name.index));
        value = name[0];
        kind = 'function';
      }
    }
    if (!kind) { code.append(value); continue; }
    const span = document.createElement('span');
    span.className = 'syntax-' + kind;
    span.textContent = value;
    code.append(span);
  }
}

// Ask the same Typst worker as the terminal for a raster image. Never
// insert graph labels, links or SVG from an article as browser markup.
function graphFigure(dot) {
  const figure = document.createElement('figure');
  figure.className = 'wiki-graph';
  figure.textContent = 'Drawing graph…';
  const name = /^\s*(?:strict\s+)?(?:di)?graph\s+"([^"\n]+)"/i.exec(dot)?.[1];
  async function draw() {
    try {
      const {png} = await api('graph', {dot});
      const image = new Image();
      image.alt = name || 'Graph diagram';
      image.src = 'data:image/png;base64,' + png;
      await image.decode();
      figure.replaceChildren(image);
    } catch {
      figure.textContent = 'Could not render the graph.';
    }
  }
  if ('IntersectionObserver' in window) {
    const observer = new IntersectionObserver(entries => {
      if (!entries.some(entry => entry.isIntersecting)) return;
      observer.disconnect();
      draw();
    }, {rootMargin: '600px'});
    observer.observe(figure);
  } else draw();
  return figure;
}

function codeBlock(node) {
  const source = node.querySelector('code') || node;
  const language = [...source.classList, ...node.classList].find(name =>
    name !== 'sourceCode' && /^[a-z][a-z0-9.+_-]{0,31}$/i.test(name))?.toLowerCase() || 'text';
  if (language === 'dot' || language === 'graphviz') return graphFigure(source.textContent);
  const figure = document.createElement('figure');
  figure.className = 'wiki-code';
  const caption = document.createElement('figcaption');
  caption.textContent = language === 'cpp' ? 'C++' : language;
  const pre = document.createElement('pre');
  const code = document.createElement('code');
  highlightBlock(code, source, language);
  pre.append(code);
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = 'Copy';
  button.addEventListener('click', async () => {
    try {
      await navigator.clipboard.writeText(code.textContent);
      button.textContent = 'Copied';
    } catch {
      window.getSelection().selectAllChildren(code);
      button.textContent = 'Selected';
    }
    setTimeout(() => { button.textContent = 'Copy'; }, 1800);
  });
  caption.append(button);
  figure.append(caption, pre);
  return figure;
}

function appendContent(parent, source) {
  for (const node of source.childNodes) {
    if (node.nodeType === Node.TEXT_NODE) { parent.append(node.data); continue; }
    if (node.nodeType !== Node.ELEMENT_NODE) continue;
    const tag = node.localName;
    if (tag === 'pre') { parent.append(codeBlock(node)); continue; }
    let next;
    if (htmlTags.has(tag)) next = document.createElement(tag);
    else if (mathTags.has(tag)) {
      next = document.createElementNS('http://www.w3.org/1998/Math/MathML', tag);
      for (const attr of mathAttrs) if (node.hasAttribute(attr)) next.setAttribute(attr, node.getAttribute(attr));
      if (tag === 'mspace' && /^[0-9.]+em$/.test(node.getAttribute('width'))) next.setAttribute('width', node.getAttribute('width'));
    } else if (tag === 'a' && destinations.has(node.getAttribute('href'))) {
      next = internalLink(destinations.get(node.getAttribute('href')));
      next.className = 'wiki-term';
    } else if (tag === 'a' || tag === 'div') {
      appendContent(parent, node);
      continue;
    } else continue;
    appendContent(next, node);
    parent.append(next);
  }
}

function date(seconds) {
  return new Date(seconds * 1000).toLocaleDateString(undefined, {year:'numeric', month:'short', day:'numeric'});
}

function markdownDownload(link, entry) {
  link.download = 'openset-' + entry.id + '.md';
  link.href = URL.createObjectURL(new Blob([entry.markdown], {type:'text/markdown;charset=utf-8'}));
}

function renderAnswer(parent, entry) {
  if (entry.html) {
    const template = document.createElement('template');
    template.innerHTML = entry.html;
    appendContent(parent, template.content);
  }
  if (!parent.textContent.trim()) {
    const download = document.createElement('a');
    download.textContent = 'Download Markdown';
    markdownDownload(download, entry);
    parent.append('This answer could not be rendered. ', download);
  }
}

function relatedPages(id, pages) {
  const nav = byId(id);
  for (const page of pages) {
    const link = internalLink(page);
    link.textContent = page.title;
    nav.append(link);
    nav.hidden = false;
  }
}

function setupSidebar() {
  const reader = byId('reader');
  const button = byId('contents');
  const panel = byId('sidebarContents');
  const narrow = matchMedia('(max-width: 860px)');
  const key = 'openset-wiki-sidebar';
  let desktopOpen = true;
  try { desktopOpen = localStorage.getItem(key) !== 'closed'; } catch {}

  function show(open) {
    button.setAttribute('aria-expanded', String(open));
    button.title = open ? 'Collapse sidebar' : 'Expand sidebar';
    panel.hidden = !open;
    reader.classList.toggle('sidebar-collapsed', !open);
  }
  button.addEventListener('click', () => {
    const open = panel.hidden;
    if (narrow.matches) return show(open);
    // Reflow can move the current paragraph by many screens in a long article.
    const article = reader.querySelector('article').getBoundingClientRect();
    let block;
    if (article.top < 0) {
      const x = article.left + article.width / 2;
      for (let y = 32; !block && y < 160; y += 24) {
        block = document.elementFromPoint(x, y)?.closest('article :is(h1,h2,h3,p,li,figure,table,blockquote)');
      }
    }
    const top = block?.getBoundingClientRect().top;
    show(open);
    if (block) window.scrollBy(0, block.getBoundingClientRect().top - top);
    desktopOpen = open;
    try { localStorage.setItem(key, open ? 'open' : 'closed'); } catch {}
  });
  byId('outline').addEventListener('click', event => {
    if (narrow.matches && event.target.closest('a')) show(false);
  });
  const resize = () => show(!narrow.matches && desktopOpen);
  narrow.addEventListener('change', resize);
  resize();
}

async function readPage() {
  const page = await api('wiki_get', {id: pageId, format: 'web'});
  document.title = page.title + ' · OpenSet Wiki';
  byId('title').textContent = page.title;
  byId('date').textContent = 'OpenSet Wiki  /  ' + date(page.created);
  byId('question').textContent = page.question;
  for (const target of page.links || []) destinations.set(target.path, target);
  relatedPages('outlinks', destinations.values());
  relatedPages('backlinks', page.backlinks || []);
  markdownDownload(byId('download'), page);
  const answer = byId('answer');
  renderAnswer(answer, page);
  for (const entry of page.followups || []) {
    const section = document.createElement('section');
    section.className = 'followup';
    section.id = 'reply-' + entry.id;
    const item = document.createElement('li');
    const jump = document.createElement('a');
    jump.textContent = entry.question;
    jump.href = '#' + section.id;
    item.append(jump);
    byId('questions').append(item);
    byId('questions').hidden = false;
    const heading = document.createElement('h2');
    heading.textContent = entry.question;
    const body = document.createElement('div');
    renderAnswer(body, entry);
    section.append(heading, body);
    answer.append(section);
  }
  const headings = answer.querySelectorAll(answer.querySelectorAll('h1').length > 1 ? 'h1' : 'h1,h2,h3');
  setupSidebar();
  headings.forEach((heading, i) => {
    heading.id = 'section-' + (i + 1);
    const anchor = document.createElement('a');
    anchor.href = '#' + heading.id;
    anchor.textContent = heading.textContent;
    byId('outline').append(anchor);
  });
  byId('reader').hidden = false;
  if (/^#(section-\d+|reply-[a-f0-9]{32})$/.test(location.hash)) byId(location.hash.slice(1))?.scrollIntoView();
}

async function index() {
  const query = (params.get('q') || '').trim();
  byId('search').elements.q.value = query;
  const {pages} = await api('wiki_list', query ? {query} : {});
  byId('library').hidden = false;
  if (!pages.length) byId('pages').textContent = query ? 'No pages found.' : 'No published pages yet.';
  for (const page of pages) {
    const link = document.createElement('a');
    link.href = '/wiki.html?page=' + encodeURIComponent(page.id);
    const title = document.createElement('strong');
    title.textContent = page.title;
    const when = document.createElement('span');
    when.textContent = date(page.created);
    link.append(title, when);
    byId('pages').append(link);
  }
}

(pageId ? readPage() : index()).then(() => { byId('status').hidden = true; }).catch(error => {
  byId('status').textContent = error.message + ' ';
  const back = document.createElement('a');
  back.href = '/wiki.html';
  back.textContent = 'Wiki index';
  byId('status').append(back);
});
