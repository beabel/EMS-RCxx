/** Firmware: Update aus den Releases auf GitHub oder eigene Datei, wahlweise mit MD5-Summe */
import { useCallback, useEffect, useState } from 'react';

import { api, uploadFirmware, type Release, type Status, type UpdateState } from './api';
import { Card, Form, Notice, Row } from './components';
import { errorText, number, t } from './i18n';
import { isNewer, md5FromText } from './version';

type Channel = 'stable' | 'dev';

function Progress({ percent, text }: { percent: number; text: string }) {
  return (
    <p role="status">
      <progress max={100} value={percent} /> {text}
    </p>
  );
}

function Online() {
  const [state, setState] = useState<UpdateState>();
  const [chosen, setChosen] = useState<Channel>();
  const [confirming, setConfirming] = useState(false);
  const [error, setError] = useState('');

  const refresh = useCallback(() => api.update().then(setState), []);
  const start = async (action: Promise<unknown>) => {
    setError('');
    try {
      await action;
    } catch (failure) {
      setError(errorText(failure));
    }
    await refresh().catch(() => undefined);
  };

  // Beim Öffnen der Seite einmal nachsehen, sonst fragt das Display nie von selbst im Internet.
  useEffect(() => {
    api.update().then(
      (first) => (first.checked || first.phase !== 'idle' ? setState(first) : void start(api.checkUpdate(true))),
      () => undefined
    );
  }, []);

  const phase = state?.phase;
  useEffect(() => {
    if (!state || phase === 'idle' || phase === 'restarting' || phase === 'preparing') return;
    // Neues Objekt, damit nach einem Fehler weiter gefragt wird
    const timer = setTimeout(() => refresh().catch(() => setState({ ...state })), 1000);
    return () => clearTimeout(timer);
  }, [state, phase, refresh]);

  if (!state || phase === 'checking') return <p className="muted">{t('updateChecking')}</p>;
  if (phase === 'preparing') return <Notice kind="good">{t('updatePrepare')}</Notice>;
  if (phase === 'restarting') return <Notice kind="good">{t('updateRestart')}</Notice>;
  if (phase === 'downloading') return <Progress percent={state.percent} text={t('firmwareRunning', state.percent)} />;

  const channel = chosen ?? (state.installed.includes('-') ? 'dev' : 'stable');
  const release: Release | undefined = state[channel];
  const newer = release && isNewer(release.version, state.installed);
  const failure = error || (state.error && errorText(new Error(state.error)));

  return (
    <div className="stack">
      <div className="choice" role="group" aria-label={t('channel')}>
        {(['stable', 'dev'] as const).map((name) => (
          <button
            key={name}
            type="button"
            aria-pressed={name === channel}
            onClick={() => {
              setChosen(name);
              setConfirming(false);
            }}
          >
            {t(name === 'stable' ? 'channelStable' : 'channelDev')}
          </button>
        ))}
      </div>
      {channel === 'dev' && <p className="muted">{t('channelDevHint')}</p>}
      {failure && <Notice kind="warn">{failure}</Notice>}
      {!release && !failure && <p>{t('updateNoneHere')}</p>}
      {release && (
        <p className="lead">
          {newer ? t('updateAvailable', release.version) : t(release.version === state.installed ? 'updateCurrent' : 'updateOlder', release.version)}{' '}
          <small>{t('updateDate', new Date(release.date).toLocaleDateString())}</small>
        </p>
      )}
      {confirming && release ? (
        <Notice>
          <p>{t('updateConfirm', release.version)}</p>
          <div className="actions">
            <button
              type="button"
              onClick={() => {
                setConfirming(false);
                void start(api.installUpdate(channel));
              }}
            >
              {t('install')}
            </button>
            <button type="button" className="plain" onClick={() => setConfirming(false)}>
              {t('cancel')}
            </button>
          </div>
        </Notice>
      ) : (
        <div className="actions">
          {release && (
            <button type="button" className={newer ? '' : 'plain'} onClick={() => setConfirming(true)}>
              {t(newer ? 'firmwareStart' : release.version === state.installed ? 'reinstall' : 'install')}
            </button>
          )}
          <button type="button" className="plain" onClick={() => void start(api.checkUpdate())}>
            {t('updateCheck')}
          </button>
          <a href={`https://github.com/${state.repository}/releases`} target="_blank" rel="noreferrer">
            {t('releaseNotes')}
          </a>
        </div>
      )}
    </div>
  );
}

function Upload({ board }: { board: string }) {
  const [bin, setBin] = useState<File>();
  const [md5, setMd5] = useState('');
  const [problem, setProblem] = useState('');
  const [percent, setPercent] = useState<number>();

  // Beide Dateien dürfen zusammen oder nacheinander kommen
  async function choose(files: FileList | null) {
    setProblem('');
    for (const file of Array.from(files ?? [])) {
      const name = file.name.toLowerCase();
      if (name.endsWith('.bin')) {
        setBin(file);
      } else if (name.endsWith('.md5') && file.size < 1000) {
        const sum = md5FromText(await file.text());
        setMd5(sum);
        if (!sum) setProblem(t('error_firmwareMd5File'));
      } else {
        setProblem(t('uploadWrongFile'));
      }
    }
  }

  return (
    <Form
      submit={t('install')}
      done={t('updateRestart')}
      disabled={!bin || !!problem}
      onSubmit={async () => {
        setPercent(0);
        try {
          await uploadFirmware(bin!, md5, setPercent);
        } finally {
          setPercent(undefined);
        }
      }}
    >
      <div className="field">
        <label htmlFor="firmware">{t('uploadTitle')}</label>
        <input
          id="firmware"
          className="drop"
          type="file"
          accept=".bin,.md5"
          multiple
          onChange={(event) => void choose(event.currentTarget.files)}
        />
        <small>{t('uploadHint', board)}</small>
      </div>
      {(bin || md5) && (
        <dl>
          <Row label={t('uploadBin')}>{bin ? bin.name : t('uploadMissing')}</Row>
          <Row label="MD5">{md5 || t('uploadNoMd5')}</Row>
        </dl>
      )}
      {problem && <Notice kind="warn">{problem}</Notice>}
      {percent !== undefined && <Progress percent={percent} text={t('firmwareRunning', percent)} />}
    </Form>
  );
}

export function FirmwareCard({ status }: { status: Status }) {
  const minutes = Math.floor(status.uptime / 60);
  return (
    <>
      <Card title={t('firmware')}>
        <dl>
          <Row label={t('installed')}>{status.version}</Row>
          <Row label={t('board')}>{status.board}</Row>
          <Row label={t('uptime')}>{t('hours', Math.floor(minutes / 60), minutes % 60)}</Row>
          <Row label={t('freeHeap')}>{number(status.freeHeap / 1024, 'KB', 0)}</Row>
        </dl>
        <Online />
        <p className="muted">{t('updateSafe')}</p>
      </Card>
      <Card title={t('uploadCard')}>
        <Upload board={status.board} />
      </Card>
    </>
  );
}
