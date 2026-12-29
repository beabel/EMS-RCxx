import { readdirSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { defineConfig, type Plugin } from 'vite';

/** Stellt die Texte aus locales/ bereit. LOCALES=de,en wählt Sprachen aus, sonst sind alle dabei. */
function localeTexts(): Plugin {
  const id = 'virtual:locales';
  const folder = fileURLToPath(new URL('../locales/', import.meta.url));
  return {
    name: 'locale-texts',
    resolveId: (source) => (source === id ? `\0${id}` : undefined),
    load(source) {
      if (source !== `\0${id}`) return;
      const all = readdirSync(folder).filter((name) => name.endsWith('.json')).map((name) => name.slice(0, -5));
      const texts = (process.env.LOCALES?.split(',') ?? all).map((code) => {
        this.addWatchFile(`${folder}${code}.json`);
        return [code, JSON.parse(readFileSync(`${folder}${code}.json`, 'utf8')).web];
      });
      return `export default ${JSON.stringify(Object.fromEntries(texts))}`;
    }
  };
}

/** Packt Skript und Stil in die HTML-Datei. Das Display liefert so eine einzige Datei aus. */
function singleFile(): Plugin {
  return {
    name: 'single-file',
    enforce: 'post',
    generateBundle(_, bundle) {
      const html = bundle['index.html'];
      if (html?.type !== 'asset') return;
      let page = String(html.source);
      let script = '';
      for (const [name, file] of Object.entries(bundle)) {
        if (name === 'index.html') continue;
        if (file.type === 'chunk') script += file.code;
        else page = page.replace('</head>', () => `<style>${String(file.source)}</style></head>`);
        delete bundle[name];
      }
      page = page.replace(/<script[^>]*src=[^>]*><\/script>|<link rel="stylesheet"[^>]*>/g, '');
      // "</script" im Code würde das Skript vorzeitig beenden.
      script = script.trim().replaceAll('</script', '<\\/script');
      html.source = page.replace('</body>', () => `<script type="module">${script}</script></body>`);
    }
  };
}

export default defineConfig({
  plugins: [localeTexts(), singleFile()],
  // Der Quellcode ist React. Im Bündel steckt Preact, das spart auf dem Display rund 45 KB Flash.
  resolve: {
    alias: {
      'react/jsx-runtime': 'preact/jsx-runtime',
      'react/jsx-dev-runtime': 'preact/jsx-runtime',
      'react-dom/client': 'preact/compat/client',
      react: 'preact/compat'
    }
  },
  build: { modulePreload: false, cssCodeSplit: false },
  // npm run dev spricht mit dem Simulator (pio run -e simulator_web).
  server: { proxy: { '/api': { target: 'http://localhost:8080', headers: { Origin: 'http://localhost:8080' }, changeOrigin: true } } }
});
