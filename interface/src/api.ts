/** Zugriff auf die Endpunkte des Displays, siehe src/web/web_api.h */

export type Link =
  | 'notConfigured'
  | 'wifiConnecting'
  | 'wifiFailed'
  | 'gatewayUnreachable'
  | 'unauthorized'
  | 'unsupportedFirmware'
  | 'online';

export interface Session {
  loggedIn: boolean;
  ownPassword: boolean;
}

export interface Curve {
  status:
    | 'collecting'
    | 'fits'
    | 'suggest'
    | 'unclear'
    | 'limitReached'
    | 'notAdjustable'
    | 'resting'
    | 'needsCold'
    | 'switchCurve';
  reason: 'none' | 'roomControlled' | 'otherControlMode' | 'heatingOff' | 'noCurveValues';
  value: 'none' | 'offset' | 'design';
  nights: number;
  minNights: number;
  current?: number;
  proposed?: number;
  offset?: number;
}

export interface Status {
  board: string;
  version: string;
  uptime: number;
  freeHeap: number;
  writeLock: boolean;
  localTime: number;
  circuit: number;
  link: Link;
  network: { ssid: string; connected: boolean; accessPoint: boolean; ip: string; rssi: number; timeServer: string; timeAnswered: boolean };
  sensor: { health: 'off' | 'notFound' | 'ok' | 'failed' | 'implausible'; model: string; temperature?: number; humidity?: number; use: 'display' | 'busy' | 'checking' | 'heating' | 'failed'; profile: string };
  system?: {
    version: string;
    writable: boolean;
    fahrenheit: boolean;
    master: string;
    devices: { type: string; name: string }[];
    circuits: number[];
    /** Vorhandene Teile der Anlage als Bits, nur auf Displays für die ganze Anlage. Bedeutung siehe ui::Part */
    parts?: number;
  };
  home?: { room?: number; target?: number; outdoor?: number; hotWater?: number; mode: string; fault: string; /** dieser Heizkreis */ heating?: boolean; /** der Wärmeerzeuger, wenn der Regler für den Heizkreis nichts meldet */ source?: boolean };
  overview?: Overview;
  curve?: Curve;
}

/** Ganze Anlage ohne das Abgewählte, nur auf Displays für die ganze Anlage */
export interface Overview {
  outdoor?: number;
  fault: string;
  circuits: { id: number; room?: number; target?: number; humidity?: number; mode: string; vacation: boolean }[];
  hotWater?: { current?: number; target?: number; heating: boolean };
  generator?: { flow?: number; pressure?: number; heating: boolean };
  /** today in Wh */
  solar?: { collector?: number; today?: number };
}

export interface Settings {
  wifiSsid: string;
  wifiPasswordSet: boolean;
  gatewayHost: string;
  gatewayKeySet: boolean;
  timezone: string;
  /** eigener Zeitserver, leer = automatisch */
  timeServer: string;
  circuit: number;
  sensor: number;
  sensorDataPin: number;
  sensorPins: number[];
  temperatureOffset: number;
  humidityOffset: number;
  menuLevel: number;
  pinSet: boolean;
  brightness: number;
  screenOffMinutes: number;
  /** nach dieser Zeit: 0 = Bildschirm aus, sonst Uhr und Temperatur mit so viel % */
  standbyBrightness: number;
  /** Bild und Touch um 180° gedreht */
  flipped: boolean;
  /** erfundene Anlage statt Gateway, wirkt nach einem Neustart des Displays */
  simulation: boolean;
  /** true auf Displays, die alle Heizkreise verwalten. Nur dort gibt es die folgenden Felder. */
  wholePlant: boolean;
  viewChosen?: boolean;
  hiddenCircuits?: number;
  hiddenParts?: number;
  circuitNames?: string[];
}

/** Geheime Felder: leer = unverändert, null = löschen */
export type SettingsChange = Partial<
  Omit<Settings, 'wifiPasswordSet' | 'gatewayKeySet' | 'pinSet' | 'sensorPins' | 'wholePlant' | 'viewChosen'> & {
    wifiPassword: string | null;
    gatewayKey: string | null;
    pin: string | null;
  }
>;

export interface Networks {
  scanning: boolean;
  networks: { ssid: string; rssi: number; secured: boolean }[];
}

export interface Release {
  version: string;
  date: string;
}

export interface UpdateState {
  installed: string;
  repository: string;
  phase: 'idle' | 'checking' | 'downloading' | 'restarting' | 'preparing';
  checked: boolean;
  percent: number;
  error: string;
  stable?: Release;
  dev?: Release;
}

/** Heizzeit: Anfang und Ende in Minuten, ab 1440 am nächsten Tag, und Stufe ("comfort") oder Temperatur ("21.5") */
export type Period = [number, number, string];

export interface ProgramDay {
  /** Stufe außerhalb der Heizzeiten */
  rest: string;
  periods: Period[];
}

export interface Program {
  editable: boolean;
  /** Raster in Minuten */
  step: number;
  absolute: boolean;
  perDay: number;
  /** kalt zuerst, leer bei Temperaturen und wenn der Regler die Stufen vorgibt */
  levels: string[];
  /** ab Montag, fehlt, wenn das Programm zu oft wechselt, um es darzustellen */
  days?: ProgramDay[];
}

export interface Programs {
  /** Gerade Nummern: Heizkreise ab 0, ungerade: deren zweites Programm, 16 Warmwasser, 17 Zirkulation */
  programs: number[];
  /** Das zuletzt geöffnete, auch am Display. Es ist immer nur eines im Speicher. */
  id: number;
  load: 'none' | 'loading' | 'ready' | 'failed';
  save: 'none' | 'running' | 'done' | 'failed';
  done: number;
  total: number;
  error: string;
  revision: number;
  program?: Program;
}

/** Fehlerkennung des Displays, "offline" = nicht erreichbar */
export class ApiError extends Error {
  constructor(readonly code: string) {
    super(code);
  }
}

async function call<T>(path: string, body?: object): Promise<T> {
  let response: Response;
  let answer: { error?: string };
  try {
    response = await fetch(path, {
      method: body ? 'POST' : 'GET',
      body: body && JSON.stringify(body),
      signal: AbortSignal.timeout(10_000)
    });
    answer = await response.json();
  } catch {
    throw new ApiError('offline');
  }
  if (!response.ok) throw new ApiError(answer.error ?? 'unknown');
  return answer as T;
}

export const api = {
  session: () => call<Session>('/api/session'),
  login: (password: string, stay: boolean) => call('/api/login', { password, stay }),
  logout: () => call('/api/logout', {}),
  changePassword: (current: string, password: string) => call('/api/password', { current, password }),
  status: () => call<Status>('/api/status'),
  settings: () => call<Settings>('/api/settings'),
  save: (change: SettingsChange) => call('/api/settings', change),
  networks: () => call<Networks>('/api/networks'),
  scan: () => call('/api/networks', {}),
  programs: () => call<Programs>('/api/programs'),
  openProgram: (id: number) => call('/api/programs/open', { id }),
  /** days: Bit 0 = Montag */
  saveProgram: (change: { id: number; revision: number; days: number; day: ProgramDay }) => call('/api/programs/save', change),
  update: () => call<UpdateState>('/api/update'),
  checkUpdate: (automatic = false) => call('/api/update/check', { automatic }),
  installUpdate: (channel: 'stable' | 'dev') => call('/api/update/install', { channel }),
  restart: () => call('/api/restart', {})
};

/** Überträgt eine Firmware-Datei. XMLHttpRequest, weil fetch keinen Fortschritt beim Senden meldet. */
export function uploadFirmware(file: File, md5: string, onProgress: (percent: number) => void): Promise<void> {
  return new Promise((resolve, reject) => {
    const request = new XMLHttpRequest();
    request.open('POST', '/api/firmware');
    if (md5) request.setRequestHeader('X-MD5', md5);
    request.upload.onprogress = (event) => onProgress(Math.round((event.loaded / event.total) * 100));
    request.onerror = () => reject(new ApiError('offline'));
    request.onload = () => {
      if (request.status === 200) return resolve();
      let code = 'unknown';
      try {
        code = JSON.parse(request.responseText).error;
      } catch {
        // keine lesbare Antwort, "unknown" genügt
      }
      reject(new ApiError(code));
    };
    request.send(file);
  });
}
