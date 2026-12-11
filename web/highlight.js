// Small, dependency-free highlighter for the executable Typst subset.
(() => {
  const escape = value => value.replace(/[&<>"]/g, char => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'
  })[char]);
  const tokens = /\/\/[^\n]*|"(?:\\.|[^"\\])*"|#[A-Za-z_]\w*|\b(?:in|and|or|not|exists|forall)\b|\b\d+\b|[{}\[\](),:$|]|<=|>=|!=|[=<>%+*\/-]/g;
  window.highlightTypst = (source, trailingNewline = true) => {
    let html = '';
    let last = 0;
    for (const match of source.matchAll(tokens)) {
      const value = match[0];
      html += escape(source.slice(last, match.index));
      let kind = 'operator';
      if (value.startsWith('//')) kind = 'comment';
      else if (value.startsWith('"')) kind = 'string';
      else if (value.startsWith('#')) kind = 'directive';
      else if (/^\d/.test(value)) kind = 'number';
      else if (/^(in|and|or|not|exists|forall)$/.test(value)) kind = 'keyword';
      else if (/^[{}\[\](),:$|]$/.test(value)) kind = 'punctuation';
      html += `<span class="syntax-${kind}">${escape(value)}</span>`;
      last = match.index + value.length;
    }
    return html + escape(source.slice(last)) + (trailingNewline ? '\n' : '');
  };
})();
