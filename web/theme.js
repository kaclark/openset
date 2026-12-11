(() => {
  const key = 'openset-theme';
  let saved;
  try { saved = localStorage.getItem(key); } catch {}
  const systemDark = matchMedia('(prefers-color-scheme: dark)').matches;
  const initial = saved === 'dark' || saved === 'light' ? saved : (systemDark ? 'dark' : 'light');
  document.documentElement.dataset.theme = initial;
  const icon = document.querySelector('link[rel="icon"]');
  if (icon) icon.href = initial === 'dark' ? '/favicon-dark.svg' : '/favicon.svg';

  document.addEventListener('DOMContentLoaded', () => {
    const button = document.getElementById('themeToggle');
    const settingsButton = document.getElementById('settingsToggle');
    const settingsDialog = document.getElementById('settingsDialog');
    const closeButton = document.getElementById('settingsClose');
    settingsButton.addEventListener('click', () => {
      settingsDialog.showModal();
      settingsButton.setAttribute('aria-expanded', 'true');
    });
    settingsDialog.addEventListener('close', () => {
      settingsButton.setAttribute('aria-expanded', 'false');
      settingsButton.focus();
    });
    settingsDialog.addEventListener('click', event => {
      if (event.target !== settingsDialog) return;
      const bounds = settingsDialog.getBoundingClientRect();
      if (event.clientX < bounds.left || event.clientX > bounds.right ||
          event.clientY < bounds.top || event.clientY > bounds.bottom) settingsDialog.close();
    });
    closeButton.addEventListener('click', () => settingsDialog.close());
    if (!button) return;
    const update = () => {
      const dark = document.documentElement.dataset.theme === 'dark';
      button.textContent = dark ? 'LIGHT MODE' : 'DARK MODE';
      button.setAttribute('aria-pressed', String(dark));
      button.setAttribute('aria-label', dark ? 'Switch to light mode' : 'Switch to dark mode');
      button.title = dark ? 'Switch to light mode' : 'Switch to dark mode';
      document.querySelector('meta[name="theme-color"]').content = dark ? '#17130f' : '#f5f2ec';
      if (icon) icon.href = dark ? '/favicon-dark.svg' : '/favicon.svg';
    };
    update();
    button.addEventListener('click', () => {
      const dark = document.documentElement.dataset.theme === 'dark';
      document.documentElement.dataset.theme = dark ? 'light' : 'dark';
      try { localStorage.setItem(key, document.documentElement.dataset.theme); } catch {}
      update();
    });
  });
})();
