// Source highlighting for Mizar articles. This is lexical highlighting, not parsing.
(() => {
  const keywords = new Set(`environ vocabularies notations constructors registrations requirements
    definitions equalities expansions theorems schemes begin theorem proof end definition
    registration cluster coherence existence uniqueness correctness scheme reserve let assume
    thus hence then now per cases suppose take consider set reconsider defpred deffunc
    provided for being st holds by from ex not or implies iff where means equals
    func pred mode attr synonym antonym notation reduce identify redefine
    canceled qua thesis contradiction hereby given such that of is are in c= misses
    be entails if otherwise proof end`.split(/\s+/));
  const pattern = /::[^\n]*|"(?:[^"]|"")*"|\b[A-Z][A-Z0-9_]*:(?:def\s*)?\d+\b|\b[A-Za-z_][A-Za-z_0-9]*\b|\b\d+\b|[&=<>+*\/\\|{}()[\],;:.\-]/g;
  const escape = text => text.replace(/[&<>"']/g, char => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
  })[char]);

  function line(source) {
    let html = '';
    let cursor = 0;
    for (const match of source.matchAll(pattern)) {
      const token = match[0];
      html += escape(source.slice(cursor, match.index));
      let kind = '';
      if (token.startsWith('::')) kind = 'comment';
      else if (token.startsWith('"')) kind = 'string';
      else if (/^[A-Z][A-Z0-9_]*:/.test(token)) kind = 'reference';
      else if (keywords.has(token)) kind = 'keyword';
      else if (/^\d/.test(token)) kind = 'number';
      else if (/^[&=<>+*\/\\|{}()[\],;:.\-]$/.test(token)) kind = 'operator';
      html += kind ? `<span class="mizar-${kind}">${escape(token)}</span>` : escape(token);
      cursor = match.index + token.length;
    }
    return html + escape(source.slice(cursor));
  }

  window.highlightMizarLine = line;
  window.highlightMizar = (source, activeLine = 0) => source.split('\n').map((text, index) => {
    const number = index + 1;
    return `<span class="mizar-line${number === activeLine ? ' current' : ''}" data-line="${number}"><span class="mizar-line-no" aria-hidden="true">${number}</span>${line(text)}</span>`;
  }).join('');
})();
