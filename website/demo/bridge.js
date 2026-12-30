// Läuft in der Weboberfläche der Demo vor ihrem eigenen Code und leitet Anfragen an das simulierte Display weiter.
(() => {
  const waiting = new Map();
  let next = 0;

  function ask(message, transfer = []) {
    return new Promise((resolve) => {
      waiting.set(++next, resolve);
      parent.postMessage({ demo: 'request', id: next, ...message }, '*', transfer);
    });
  }

  addEventListener('message', (event) => {
    if (event.source !== parent || event.data?.demo !== 'answer') return;
    waiting.get(event.data.id)?.(event.data);
    waiting.delete(event.data.id);
  });

  const language = new URLSearchParams(location.search).get('lang');
  if (language) Object.defineProperty(navigator, 'languages', { value: [language] });

  window.fetch = async (path, options = {}) => {
    const answer = await ask({ post: options.method === 'POST', path: String(path), body: options.body ?? '' });
    return new Response(answer.body, { status: answer.status });
  };

  // Nur zum Hochladen einer Firmware benutzt
  window.XMLHttpRequest = class {
    upload = {};
    headers = {};
    open() {}
    setRequestHeader(name, value) {
      this.headers[name] = value;
    }
    async send(file) {
      const data = await file.arrayBuffer();
      const answer = await ask({ upload: data, md5: this.headers['X-MD5'] ?? '' }, [data]);
      this.status = answer.status;
      this.responseText = answer.body;
      this.onload();
    }
  };
})();
