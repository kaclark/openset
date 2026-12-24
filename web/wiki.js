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
function appendContent(parent, source) {
  for (const node of source.childNodes) {
    if (node.nodeType === Node.TEXT_NODE) { parent.append(node.data); continue; }
    if (node.nodeType !== Node.ELEMENT_NODE) continue;
    const tag = node.localName;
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

function renderAnswer(parent, entry) {
  if (entry.html) {
    const template = document.createElement('template');
    template.innerHTML = entry.html;
    appendContent(parent, template.content);
  }
  if (!parent.textContent.trim()) {
    const pre = document.createElement('pre');
    pre.textContent = entry.markdown;
    parent.append(pre);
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

async function readPage() {
  const page = await api('wiki_get', {id: pageId, format: 'web'});
  document.title = page.title + ' · OpenSet Wiki';
  byId('title').textContent = page.title;
  byId('date').textContent = 'OpenSet Wiki  /  ' + date(page.created);
  byId('question').textContent = page.question;
  for (const target of page.links || []) destinations.set(target.path, target);
  relatedPages('outlinks', destinations.values());
  relatedPages('backlinks', page.backlinks || []);
  const download = byId('download');
  download.href = URL.createObjectURL(new Blob([page.markdown], {type:'text/markdown;charset=utf-8'}));
  download.download = 'openset-' + page.id + '.md';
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
  byId('contents').hidden = !headings.length;
  byId('contents').open = matchMedia('(min-width: 861px)').matches;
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
