// Live-Demo: startet das Display als WebAssembly und verbindet es mit der Weboberfläche im Rahmen daneben.
(() => {
  const STAND = new URL(document.currentScript.src).search; // "?v=…" beim Veröffentlichen, siehe mark_files in scripts/build_demo.py
  const TEXTS = {
    de: {
      title: 'Live-Demo',
      version: 'Version',
      intro: 'Hier läuft die Oberfläche von EMS-RCxx im Browser. Gezeigt wird der neueste Entwicklungsstand, er kann der fertigen Version voraus sein. Die Heizung dahinter ist simuliert, alle Werte sind erfunden. Was du eingibst, bleibt in diesem Fenster und ist nach dem Neuladen weg.',
      display: 'Display',
      plant: 'Heizungsanlage',
      wifi: 'WLAN',
      wifiStates: ['guter Empfang', 'schwacher Empfang', 'getrennt'],
      offline: 'Gateway getrennt',
      sensor: 'Raumsensor angeschlossen',
      reset: 'Neu starten',
      setup: 'Ersteinrichtung zeigen',
      deviceTitle: 'Display',
      deviceHint: 'Mit Maus oder Finger bedienen wie den Touchscreen. In der Ersteinrichtung gilt jedes WLAN-Passwort ab 8 Zeichen und jeder API-Key, bitte keine echten.',
      minimalHint: 'Unter „Mehr“ > „Menü-Tiefe“ gibt es „Minimal“, zum Beispiel für vermietete Räume. Ab dann lässt sich das Display nur noch in der Weboberfläche zurückstellen: hier auf der Seite unter „Gerät“ > „Umfang der Menüs am Display“.',
      connectionHint: 'WLAN-Symbol und „EMS“ (das Gateway) zeigen die Verbindung: beim 5-Zoll-Display unten links, beim 2,8-Zoll-Display oben rechts auf der Startseite. Probiere es oben mit „WLAN“ und „Gateway getrennt“ aus.',
      sensorHint: 'Der Raumsensor zeigt zuerst nur an. Unter „Mehr“ > „Raumsensor“ kannst du ihn auch für die Heizung nutzen, bei der ersten Anlage am besten in Heizkreis 3, dort misst sonst niemand.',
      licenses: 'Lizenzen',
      webTitle: 'Weboberfläche',
      view: 'Ansicht der Weboberfläche',
      viewPc: 'PC',
      viewPhone: 'Handy',
      webHint: 'So erscheint dasselbe Display im Browser. Änderungen wirken auf beiden Seiten. Zum erneuten Anmelden:',
      loading: 'Die Demo wird geladen …',
      failed: 'Die Demo lässt sich nicht starten. Sie braucht einen aktuellen Browser mit WebAssembly.',
      living: 'Werte ändern sich mit der Zeit',
      fixed: 'Feste Werte',
      displays: { '320x240': '2,8 Zoll, ein Heizkreis', '800x480': '5 Zoll, ganze Anlage' },
      plants: {
        '-1': 'Gasheizung mit RC310, drei Heizkreise',
        1: 'Gasheizung mit RC35',
        2: 'Wärmepumpe mit UI800',
        3: 'Junkers FW120, ohne Warmwasser',
        4: 'RC310 in °F, Gateway auf Englisch',
        5: 'Gasheizung mit CW100',
        6: 'RC310 mit vier Heizkreisen und Solar',
        7: 'Wärmepumpe mit UI800 und Solar'
      }
    },
    en: {
      title: 'live demo',
      version: 'Version',
      intro: 'This is the EMS-RCxx interface running in your browser. It shows the latest development build, which may be ahead of the released version. The heating system behind it is simulated and all values are made up. Whatever you enter stays in this window and is gone after a reload.',
      display: 'Display',
      plant: 'Heating system',
      wifi: 'WiFi',
      wifiStates: ['good signal', 'weak signal', 'disconnected'],
      offline: 'Gateway disconnected',
      sensor: 'Room sensor connected',
      reset: 'Restart',
      setup: 'Show first-time setup',
      deviceTitle: 'Display',
      deviceHint: 'Use your mouse or finger like on the touchscreen. The first-time setup accepts any Wi-Fi password with 8 or more characters and any API key, please do not use real ones.',
      minimalHint: '“More” > “Menu level” offers “Minimal”, for example for rented rooms. From then on you can only change the display back in the web interface: on this page under “Device” > “Menu depth on the display”.',
      connectionHint: 'The WiFi symbol and "EMS" (the gateway) show the connection: at the bottom left on the 5 inch display, at the top right of the home page on the 2.8 inch display. Try it with "WiFi" and "Gateway disconnected" above.',
      sensorHint: 'At first the room sensor only displays its values. Under “More” > “Room sensor” you can also use it for the heating. With the first system, heating circuit 3 works best because nothing else measures there.',
      licenses: 'Licenses',
      webTitle: 'Web interface',
      view: 'View of the web interface',
      viewPc: 'Desktop',
      viewPhone: 'Phone',
      webHint: 'The same display as seen in a browser. Changes take effect on both sides. To log in again:',
      loading: 'Loading the demo …',
      failed: 'The demo cannot start. It needs a current browser with WebAssembly.',
      living: 'Values change over time',
      fixed: 'Fixed values',
      displays: { '320x240': '2.8 inch, one heating circuit', '800x480': '5 inch, whole system' },
      plants: {
        '-1': 'Gas boiler with RC310, three heating circuits',
        1: 'Gas boiler with RC35',
        2: 'Heat pump with UI800',
        3: 'Junkers FW120, no hot water',
        4: 'RC310 in °F, gateway in English',
        5: 'Gas boiler with CW100',
        6: 'RC310 with four heating circuits and solar',
        7: 'Heat pump with UI800 and solar'
      }
    }
  };
  const LOST = '2'; // Auswahl "WLAN getrennt", siehe demo_wifi
  const LIVING = -1; // lebendige Anlage aus der Firmware, alle anderen siehe lib_standalone/simulator/plants.h
  const PLANTS = { '320x240': [1, 2, 3, 5, 4], '800x480': [6, 7, 1, 3, 5, 4] };

  const $ = (id) => document.getElementById(id);
  const wanted = new URLSearchParams(location.search).get('lang') ?? navigator.language.slice(0, 2);
  const language = wanted === 'de' ? 'de' : 'en';
  const text = TEXTS[language];
  const canvas = $('screen');
  const context = canvas.getContext('2d');
  let current; // laufendes Display
  let starts = 0;
  let flipped = false; // Bild um 180° gedreht, die Berührung muss folgen

  // --- Display ---

  function loadScript(size) {
    return new Promise((resolve, reject) => {
      const script = document.createElement('script');
      script.src = `build/display_${size}.js${STAND}`;
      script.onload = () => {
        script.remove();
        resolve(window.createDisplay);
      };
      script.onerror = reject;
      document.head.append(script);
    });
  }
  const factories = {};

  function settingsOf(module) {
    const at = module._demo_settings();
    return module.HEAPU8.slice(at, at + module._demo_settings_size());
  }

  /** Startet ein Display. Mit "saved" behält es seine Einstellungen, wie nach einem Neustart. */
  async function start({ fresh = false, saved } = {}) {
    const number = ++starts;
    const size = $('display').value;
    current = undefined;
    $('message').textContent = text.loading;
    $('message').hidden = false;
    try {
      const create = await (factories[size] ??= loadScript(size));
      const module = await create({
        onBrightness: (percent) => {
          canvas.style.filter = `brightness(${percent ? 0.4 + percent * 0.006 : 0})`;
        },
        onFlip: (value) => {
          flipped = Boolean(value);
          canvas.style.rotate = flipped ? '180deg' : '';
        },
        onRestart: () => {
          if (current === display) void start({ saved: settingsOf(module) });
        }
      });
      if (number !== starts) return; // inzwischen wurde etwas anderes gewählt
      const display = { module, cookie: '', width: module._demo_width(), height: module._demo_height() };
      let settings = 0;
      if (saved) {
        settings = module._malloc(saved.length);
        module.HEAPU8.set(saved, settings);
      }
      module.ccall('demo_start', null, ['number', 'number', 'number', 'string', 'number'], [Number($('plant').value), Number($('sensor').checked), Number(fresh), language, settings]);
      if (settings) module._free(settings);
      module._demo_offline(Number($('offline').checked));
      module._demo_wifi(Number($('wifi').value));
      canvas.width = display.width;
      canvas.height = display.height;
      canvas.className = display.width < 400 ? 'small' : '';
      current = display;

      const code = module.ccall('demo_setup_code', 'string', [], []);
      request(display, { post: true, path: '/api/login', body: JSON.stringify({ password: code }) });
      $('code').textContent = code;
      $('web').src = `build/web.html${STAND || '?'}&lang=${language}&start=${number}`;
      $('version').textContent = `${text.version} ${module.ccall('demo_version', 'string', [], [])}`;
      $('message').hidden = true;
    } catch (error) {
      console.error(error);
      if (number === starts) $('message').textContent = text.failed;
    }
  }

  function draw() {
    if (current?.module._demo_step() && current) {
      const { module, width, height } = current;
      const at = module._demo_pixels();
      context.putImageData(new ImageData(new Uint8ClampedArray(module.HEAPU8.buffer, at, width * height * 4), width, height), 0, 0);
    }
    $('minimal').classList.toggle('active', Boolean(current?.module._demo_minimal()));
    requestAnimationFrame(draw);
  }

  function touch(event, down) {
    if (!current) return;
    const area = canvas.getBoundingClientRect();
    const turn = (part) => (flipped ? 1 - part : part);
    const x = Math.floor(turn((event.clientX - area.left) / area.width) * current.width);
    const y = Math.floor(turn((event.clientY - area.top) / area.height) * current.height);
    current.module._demo_touch(Math.max(0, Math.min(x, current.width - 1)), Math.max(0, Math.min(y, current.height - 1)), Number(down));
  }
  canvas.addEventListener('pointerdown', (event) => {
    if (event.button !== 0) return;
    canvas.setPointerCapture(event.pointerId);
    touch(event, true);
  });
  canvas.addEventListener('pointermove', (event) => {
    if (event.buttons & 1) touch(event, true);
  });
  for (const name of ['pointerup', 'pointercancel']) canvas.addEventListener(name, (event) => touch(event, false));

  // --- Weboberfläche ---

  function request(display, { post, path, body }) {
    const answer = display.module.ccall('demo_request', 'string', ['number', 'string', 'string', 'string'], [Number(post), path, display.cookie, body]);
    const [status, cookie, ...rest] = answer.split('\n');
    if (cookie) display.cookie = cookie.split(';')[0];
    return { status: Number(status), body: rest.join('\n') };
  }

  function upload({ module, cookie }, { upload: data, md5 }) {
    const at = module._malloc(data.byteLength);
    module.HEAPU8.set(new Uint8Array(data), at);
    const error = module.ccall('demo_upload', 'string', ['string', 'string', 'number', 'number'], [cookie, md5, at, data.byteLength]);
    module._free(at);
    return { status: error ? 400 : 200, body: JSON.stringify(error ? { error } : {}) };
  }

  addEventListener('message', (event) => {
    if (event.source !== $('web').contentWindow || event.data?.demo !== 'request' || !current) return;
    if ($('wifi').value === LOST) { // ohne WLAN erreicht der Browser auch das Display nicht
      event.source.postMessage({ demo: 'answer', id: event.data.id, status: 0, body: '' }, '*');
      return;
    }
    const answer = event.data.upload ? upload(current, event.data) : request(current, event.data);
    event.source.postMessage({ demo: 'answer', id: event.data.id, ...answer }, '*');
  });

  // --- Seite ---

  function fillPlants() {
    const group = (label, ids) => {
      const element = document.createElement('optgroup');
      element.label = label;
      element.append(...ids.map((id) => new Option(text.plants[id], id)));
      return element;
    };
    $('plant').replaceChildren(group(text.living, [LIVING]), group(text.fixed, PLANTS[$('display').value]));
  }

  document.documentElement.lang = language;
  document.title = `EMS-RCxx ${text.title}`;
  for (const element of document.querySelectorAll('[data-text]')) element.textContent = text[element.dataset.text];
  document.querySelector(`nav a[lang=${language}]`).setAttribute('aria-current', 'page');
  $('licenses').href = `https://github.com/beabel/EMS-RCxx/blob/main/THIRD_PARTY_LICENSES${language === 'de' ? '' : '.en'}.md`;
  $('web').title = text.webTitle;
  canvas.setAttribute('aria-label', text.deviceTitle);
  $('display').replaceChildren(...Object.entries(text.displays).map(([size, name]) => new Option(name, size)));
  $('display').value = '800x480';
  $('wifi').replaceChildren(...text.wifiStates.map((name, state) => new Option(name, state)));
  fillPlants();

  $('display').addEventListener('change', () => {
    fillPlants();
    void start();
  });
  $('plant').addEventListener('change', () => void start());
  $('offline').addEventListener('change', () => current?.module._demo_offline(Number($('offline').checked)));
  $('wifi').addEventListener('change', () => current?.module._demo_wifi(Number($('wifi').value)));
  // An- und Abstecken bemerkt das Display erst nach etwa einer Minute. Ein Neustart zeigt es gleich.
  $('sensor').addEventListener('change', () => void start({ saved: current && settingsOf(current.module) }));
  $('view').addEventListener('change', (event) => document.body.classList.toggle('phone', event.target.value === 'phone'));
  $('reset').addEventListener('click', () => void start());
  $('setup').addEventListener('click', () => void start({ fresh: true }));
  void start();
  requestAnimationFrame(draw);
})();
