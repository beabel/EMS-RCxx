import { useCallback, useEffect, useRef, useState } from 'react';

import { api, ApiError, type Session, type Settings, type SettingsChange, type Status } from './api';
import { Card, Check, Donate, Field, Form, Notice } from './components';
import { ConnectionPage, Setup } from './Connection';
import { t, type TextKey } from './i18n';
import { CurvePage, DevicePage, SensorPage, StatusPage } from './pages';
import { ProgramsPage } from './Programs';

const POLL_MS = 3000;

const tabs = ['status', 'programs', 'connection', 'sensor', 'curve', 'device'] as const;
type Tab = (typeof tabs)[number];
const tabText: Record<Tab, TextKey> = {
  status: 'tabStatus',
  programs: 'tabPrograms',
  connection: 'tabConnection',
  sensor: 'tabSensor',
  curve: 'tabCurve',
  device: 'tabDevice'
};

function currentTab(): Tab {
  const name = location.hash.slice(1) as Tab;
  return tabs.includes(name) ? name : 'status';
}

function Login({ session, signedOut, onDone }: { session: Session; signedOut: boolean; onDone: () => void }) {
  const [password, setPassword] = useState('');
  const [stay, setStay] = useState(false);
  return (
    <main className="narrow">
      <h1>EMS-RCxx</h1>
      {signedOut && <Notice>{t('signedOut')}</Notice>}
      <Card title={t('loginTitle')}>
        <Form
          submit={t('login')}
          done=""
          onSubmit={async () => {
            await api.login(session.ownPassword ? password : password.trim(), stay);
            onDone();
          }}
        >
          <Field
            label={session.ownPassword ? t('password') : t('code')}
            hint={session.ownPassword ? t('loginOwn') : t('loginCode')}
            type={session.ownPassword ? 'password' : 'text'}
            autoComplete={session.ownPassword ? 'current-password' : 'off'}
            required
            value={password}
            onChange={setPassword}
          />
          <Check label={t('stay')} checked={stay} onChange={() => setStay(!stay)} />
        </Form>
      </Card>
    </main>
  );
}

export function App() {
  const [session, setSession] = useState<Session>();
  const [status, setStatus] = useState<Status>();
  const [settings, setSettings] = useState<Settings>();
  const [offline, setOffline] = useState(false);
  const [restarting, setRestarting] = useState(false);
  const [starts, setStarts] = useState(0); // Neustarts, bei denen die Anmeldung erhalten blieb
  const uptime = useRef(0);
  const [tab, setTab] = useState(currentTab);

  const load = useCallback(async () => {
    try {
      const next = await api.session();
      if (next.loggedIn) {
        setSettings(await api.settings());
        setStatus(await api.status());
      }
      setSession(next);
      if (!next.loggedIn) setRestarting(false); // der Neustart ist durch
      setOffline(false);
    } catch {
      setOffline(true);
    }
  }, []);

  useEffect(() => {
    const onHash = () => setTab(currentTab());
    addEventListener('hashchange', onHash);
    return () => removeEventListener('hashchange', onHash);
  }, []);

  // Nächste Abfrage erst nach der Antwort, damit sich beim schwachen WLAN nichts staut
  useEffect(() => {
    void load();
    let timer: ReturnType<typeof setTimeout>;
    let stopped = false;
    const poll = async () => {
      if (!document.hidden) {
        try {
          const next = await api.status();
          if (next.uptime < uptime.current) {
            await load(); // neu gestartet, die Einstellungen können jetzt andere sein
            setRestarting(false);
            setStarts((count) => count + 1);
          }
          uptime.current = next.uptime;
          setStatus(next);
          setOffline(false);
        } catch (error) {
          // Abgemeldet oder nach einem Neustart: neu laden. load() setzt auch "offline".
          if (error instanceof ApiError) await load();
        }
      }
      if (!stopped) timer = setTimeout(poll, POLL_MS);
    };
    timer = setTimeout(poll, POLL_MS);
    return () => {
      stopped = true;
      clearTimeout(timer);
    };
  }, [load]);

  const save = async (change: SettingsChange) => {
    await api.save(change);
    // Das Display startet neu, wenn die Simulation beginnt oder endet, auch durch die Adresse eines Gateways.
    if (settings) {
      const sameHost = (change.gatewayHost ?? settings.gatewayHost) === settings.gatewayHost;
      setRestarting((change.simulation ?? (settings.simulation && sameHost)) !== settings.simulation);
    }
    await load();
  };

  if (!session) return <main className="narrow">{offline ? <Notice kind="warn">{t('offlineBanner')}</Notice> : <p>{t('loading')}</p>}</main>;
  if (!session.loggedIn || !status || !settings)
    return <Login session={session} signedOut={!session.loggedIn && !!settings} onDone={() => void load()} />;
  if (restarting)
    return (
      <main className="narrow">
        <Notice kind="good">{t('updateRestart')}</Notice>
      </main>
    );

  const page = { status, settings, save };
  // Die Simulation braucht keine Einrichtung, dort soll alles erreichbar sein.
  const needsSetup =
    !settings.simulation && (!settings.wifiSsid || !settings.gatewayHost || !(settings.wholePlant ? settings.viewChosen : settings.circuit));
  const banners = (
    <>
      {offline && <Notice kind="warn">{t('offlineBanner')}</Notice>}
      {status.network.accessPoint && status.network.connected && (
        <Notice>
          {t('movedBanner')} <a href={`http://${status.network.ip}/`}>http://{status.network.ip}/</a>
        </Notice>
      )}
    </>
  );

  if (needsSetup) {
    return (
      <main>
        {banners}
        <Setup {...page} />
      </main>
    );
  }
  return (
    <>
      <nav>
        <strong>EMS-RCxx</strong>
        <div>
          {tabs.map((name) => (
            <a key={name} href={`#${name}`} aria-current={name === tab ? 'page' : undefined}>
              {t(tabText[name])}
            </a>
          ))}
        </div>
        <button
          type="button"
          className="plain"
          onClick={() => {
            setSettings(undefined);
            void api.logout().finally(load);
          }}
        >
          {t('logout')}
        </button>
      </nav>
      <main className="wide" key={starts}>
        {banners}
        {status.writeLock && <Notice>{t('lockBanner')}</Notice>}
        {!session.ownPassword && tab !== 'device' && (
          <Notice kind="warn">
            {t('codeBanner')} <a href="#device">{t('codeBannerLink')}</a>
          </Notice>
        )}
        {tab === 'status' && <StatusPage {...page} />}
        {tab === 'programs' && <ProgramsPage {...page} />}
        {tab === 'connection' && <ConnectionPage {...page} />}
        {tab === 'sensor' && <SensorPage {...page} />}
        {tab === 'curve' && <CurvePage {...page} />}
        {tab === 'device' && <DevicePage {...page} onPasswordChanged={() => void load()} />}
        <Donate />
      </main>
    </>
  );
}
