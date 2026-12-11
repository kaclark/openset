const gallery = document.getElementById('examples');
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

async function loadGallery() {
  try {
    const response = await fetch('/api/examples');
    if (!response.ok) throw new Error('Could not load examples');
    const catalog = await response.json();
    if (!Array.isArray(catalog)) throw new Error('Invalid example catalog');

    const cards = await Promise.all(catalog.map(async (item, index) => {
      const slug = /^[a-z]+$/.test(item.slug) ? item.slug : '';
      const article = document.createElement('article');
      article.className = 'example-card';

      const top = document.createElement('div');
      top.className = 'example-card-top';
      const number = document.createElement('span');
      number.textContent = String(index + 1).padStart(2, '0');
      const category = document.createElement('span');
      category.textContent = item.category;
      top.append(number, category);

      const title = document.createElement('h2');
      title.textContent = item.title;
      const description = document.createElement('p');
      description.textContent = item.description;
      const code = document.createElement('pre');
      code.className = 'example-code';
      const source = await fetch(`/api/examples/${slug}`);
      if (!source.ok) throw new Error(`Could not load ${slug}`);
      code.innerHTML = window.highlightTypst(await source.text());

      const open = document.createElement('a');
      open.className = 'example-open';
      open.href = `/?example=${encodeURIComponent(slug)}`;
      open.textContent = 'OPEN IN EDITOR ↗';
      article.append(top, title, description, code, open);
      return article;
    }));
    gallery.replaceChildren(...cards);
  } catch (error) {
    gallery.textContent = error.message;
    gallery.classList.add('example-error');
  }
}

loadGallery();
checkConnection();
