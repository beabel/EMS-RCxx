/** WLAN, Gateway und Heizkreis. Dieselben Formulare dienen der Einrichtung und der Seite "Verbindung". */
import { useEffect, useState } from 'react';

import { api, type Networks, type Settings, type SettingsChange, type Status } from './api';
import { Card, Check, Columns, Field, Form, Notice, Select } from './components';
import { FirmwareCard } from './Firmware';
import { t } from './i18n';

/** Bits wie ui::Part im Display */
const PARTS = [1, 2, 4, 8, 16, 32] as const;

export interface PageProps {
  status: Status;
  settings: Settings;
  save: (change: SettingsChange) => Promise<void>;
}

function WifiForm({ settings, save }: PageProps) {
  const [ssid, setSsid] = useState(settings.wifiSsid);
  const [password, setPassword] = useState('');
  const [open, setOpen] = useState(false);
  const [found, setFound] = useState<Networks>();

  // Solange gesucht wird, das Ergebnis jede Sekunde abholen
  useEffect(() => {
    if (!found?.scanning) return;
    const timer = setTimeout(() => api.networks().then(setFound, () => setFound({ ...found })), 1000);
    return () => clearTimeout(timer);
  }, [found]);

  const keepsPassword = settings.wifiPasswordSet && ssid === settings.wifiSsid;
  return (
    <Form
      submit={t('save')}
      onSubmit={async () => {
        await save({ wifiSsid: ssid, wifiPassword: open ? null : password });
        setPassword('');
      }}
    >
      <button
        type="button"
        className="plain"
        disabled={found?.scanning}
        onClick={() => api.scan().then(() => setFound({ scanning: true, networks: [] }), () => setFound(undefined))}
      >
        {found?.scanning ? t('scanning') : t('scan')}
      </button>
      {!!found?.networks.length && (
        <ul className="networks">
          {found.networks.map((network) => (
            <li key={network.ssid}>
              <button
                type="button"
                aria-pressed={network.ssid === ssid}
                onClick={() => {
                  setSsid(network.ssid);
                  setOpen(!network.secured);
                }}
              >
                <span>{network.ssid}</span>
                <small>
                  {network.secured ? t('secured') : t('open')}, {network.rssi} dBm
                </small>
              </button>
            </li>
          ))}
        </ul>
      )}
      <Field label={t('wifiName')} hint={t('wifiHint')} value={ssid} onChange={setSsid} maxLength={32} required />
      {!open && (
        <Field
          label={t('wifiPassword')}
          type="password"
          autoComplete="off"
          value={password}
          onChange={setPassword}
          minLength={8}
          maxLength={64}
          required={!keepsPassword}
          placeholder={keepsPassword ? t('secretSet') : ''}
        />
      )}
      <label className="check">
        <input type="checkbox" checked={open} onChange={(event) => setOpen(event.currentTarget.checked)} /> {t('wifiOpen')}
      </label>
    </Form>
  );
}

function GatewayForm({ status, settings, save }: PageProps) {
  const [host, setHost] = useState(settings.gatewayHost);
  const [key, setKey] = useState('');
  const sameHost = host === settings.gatewayHost;
  const keepsKey = settings.gatewayKeySet && sameHost;
  // Die Antwort direkt nach dem Speichern kann noch vom alten Gateway stammen, erst die nächste Abfrage zählt.
  const [stale, setStale] = useState<number>();
  useEffect(() => setStale((left) => left && left - 1), [status]);
  return (
    <Form
      submit={t('save')}
      onSubmit={async () => {
        setStale(2);
        try {
          await save({ gatewayHost: host.trim(), gatewayKey: key.trim() });
        } catch (error) {
          setStale(undefined);
          throw error;
        }
        setKey('');
      }}
    >
      <p className="muted">{t('simulationHint')}</p>
      <button type="button" className="plain" onClick={() => void save({ simulation: !settings.simulation }).catch(() => undefined)}>
        {settings.simulation ? t('simulationEnd') : t('simulationStart')}
      </button>
      <Field label={t('gatewayHost')} hint={t('gatewayHostHint')} value={host} onChange={setHost} maxLength={63} required inputMode="url" />
      <Field
        label={t('gatewayKey')}
        hint={settings.gatewayKeySet && !sameHost ? t('gatewayKeyAgain') : t('gatewayKeyHint')}
        type="password"
        autoComplete="off"
        value={key}
        onChange={setKey}
        maxLength={192}
        required={!keepsKey}
        placeholder={keepsKey ? t('secretSet') : ''}
      />
      {stale !== undefined && <LinkState status={status} checking={stale > 0} />}
    </Form>
  );
}

function CircuitForm({ status, settings, save }: PageProps) {
  const [circuit, setCircuit] = useState(settings.circuit);
  const circuits = status.system?.circuits;
  if (!circuits) return <p className="muted">{t('circuitWait')}</p>;
  return (
    <Form submit={t('save')} disabled={!circuits.includes(circuit)} onSubmit={() => save({ circuit })}>
      <Select
        label={t('circuitHint')}
        value={circuit}
        onChange={(value) => setCircuit(Number(value))}
        options={[
          ...(circuits.includes(circuit) ? [] : ([[circuit, t('choose')]] as [number, string][])),
          ...circuits.map((hc): [number, string] => [hc, t('circuitName', hc)])
        ]}
      />
    </Form>
  );
}

const nameBytes = (name: string) => new TextEncoder().encode(name).length;

/** Displays für die ganze Anlage: was zu sehen ist, eigene Namen und der Raum des Displays */
function ViewForm({ status, settings, save }: PageProps) {
  const [hiddenCircuits, setHiddenCircuits] = useState(settings.hiddenCircuits ?? 0);
  const [hiddenParts, setHiddenParts] = useState(settings.hiddenParts ?? 0);
  const [names, setNames] = useState(settings.circuitNames ?? []);
  const [room, setRoom] = useState(settings.circuit);
  if (!status.system) return <p className="muted">{t('circuitWait')}</p>;
  const { circuits, parts = 0 } = status.system;
  const title = (hc: number) => names[hc - 1]?.trim() || t('circuitName', hc);
  return (
    <Form
      submit={t('save')}
      onSubmit={() => save({ hiddenCircuits, hiddenParts, circuitNames: names.map((name) => name.trim()), circuit: room })}
    >
      <p className="muted">{t('viewHint')}</p>
      <div>
        {circuits.map((hc) => (
          <Check key={hc} label={title(hc)} checked={!((hiddenCircuits >> (hc - 1)) & 1)} onChange={() => setHiddenCircuits(hiddenCircuits ^ (1 << (hc - 1)))} />
        ))}
        {PARTS.filter((part) => parts & part).map((part) => (
          <Check key={`part${part}`} label={t(`part_${part}`)} checked={!(hiddenParts & part)} onChange={() => setHiddenParts(hiddenParts ^ part)} />
        ))}
      </div>
      {circuits.map((hc, index) => (
        <Field
          key={hc}
          label={t('ownName', t('circuitName', hc))}
          hint={index === 0 ? t('ownNameHint') : undefined}
          autoCapitalize="sentences"
          value={names[hc - 1] ?? ''}
          onChange={(name) => setNames(names.map((old, i) => (i === hc - 1 && nameBytes(name) <= 16 ? name : old)))}
        />
      ))}
      <Select
        label={t('location')}
        hint={t('locationHint')}
        value={room}
        onChange={(value) => setRoom(Number(value))}
        options={[[0, t('locationNone')], ...circuits.map((hc): [number, string] => [hc, title(hc)])]}
      />
    </Form>
  );
}

export function LinkState({ status, checking = false }: { status: Status; checking?: boolean }) {
  // Das WLAN steht schon, dann wartet das Display nur noch auf das Gateway.
  if (checking || (status.link === 'wifiConnecting' && status.network.connected)) return <Notice>{t('link_checking')}</Notice>;
  const kind = status.link === 'online' ? 'good' : status.link === 'notConfigured' || status.link === 'wifiConnecting' ? 'info' : 'warn';
  return <Notice kind={kind}>{t(`link_${status.link}`)}</Notice>;
}

export function ConnectionPage(props: PageProps) {
  return (
    <>
      <LinkState status={props.status} />
      <Columns>
        <>
          <Card title={t('wifi')}>
            <WifiForm {...props} />
          </Card>
          <Card title={t('gateway')}>
            <GatewayForm {...props} />
          </Card>
        </>
        <Card title={t(props.settings.wholePlant ? 'view' : 'circuit')}>
          {props.settings.wholePlant ? <ViewForm {...props} /> : <CircuitForm {...props} />}
        </Card>
      </Columns>
    </>
  );
}

/** Geführte Einrichtung: Offen ist immer der erste Schritt, der noch fehlt oder nicht klappt. */
export function Setup(props: PageProps) {
  const { status, settings } = props;
  const [chosen, setChosen] = useState<number>();

  const gatewayFailed = ['gatewayUnreachable', 'unauthorized', 'unsupportedFirmware'].includes(status.link);
  const missing = !settings.wifiSsid || status.link === 'wifiFailed' ? 0 : !settings.gatewayHost || gatewayFailed ? 1 : 2;
  // Nach dem Speichern geht es von selbst weiter
  useEffect(() => setChosen(undefined), [settings, missing]);
  const current = chosen ?? missing;

  const steps = [
    { title: t('wifi'), value: settings.wifiSsid, form: <WifiForm {...props} /> },
    { title: t('gateway'), value: settings.gatewayHost, form: <GatewayForm {...props} /> },
    settings.wholePlant
      ? { title: t('view'), value: '', form: <ViewForm {...props} /> }
      : { title: t('circuit'), value: '', form: <CircuitForm {...props} /> }
  ];
  return (
    <>
      <h1>{t('setupTitle')}</h1>
      <p className="muted">{t('setupIntro')}</p>
      {settings.wifiSsid && status.link !== 'notConfigured' && <LinkState status={status} />}
      <ol className="steps">
        {steps.map((step, index) => (
          <li key={step.title} className={index === current ? 'card current' : 'card'}>
            <header>
              <span className="count">{index + 1}</span>
              <h2>{step.title}</h2>
              {index !== current && index <= missing && (
                <>
                  <span className="muted">{step.value}</span>
                  <button type="button" className="plain" onClick={() => setChosen(index)}>
                    {t('edit')}
                  </button>
                </>
              )}
            </header>
            {index === current && step.form}
          </li>
        ))}
      </ol>
      <FirmwareCard status={status} />
    </>
  );
}
