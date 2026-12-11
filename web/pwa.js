(() => {
  if ('serviceWorker' in navigator && window.isSecureContext) {
    window.addEventListener('load', () => navigator.serviceWorker.register('/sw.js').catch(() => {}));
  }

  let installPrompt;
  window.addEventListener('beforeinstallprompt', event => {
    event.preventDefault();
    installPrompt = event;
    document.getElementById('installRow').hidden = false;
  });
  window.addEventListener('appinstalled', () => {
    installPrompt = null;
    document.getElementById('installRow').hidden = true;
  });
  document.addEventListener('DOMContentLoaded', () => {
    document.getElementById('installApp').addEventListener('click', async () => {
      if (!installPrompt) return;
      const prompt = installPrompt;
      installPrompt = null;
      document.getElementById('installRow').hidden = true;
      await prompt.prompt();
    });
  });
})();
