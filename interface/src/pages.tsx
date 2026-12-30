/** Übersicht, Sensor, Heizkurve und Gerät */
import { useState } from 'react';

import { api } from './api';
import { Card, Check, Field, Form, Notice, Row, Select } from './components';
import { LinkState, type PageProps } from './Connection';
import { FirmwareCard } from './Firmware';
import { number, t } from './i18n';

export function StatusPage({ status, settings }: PageProps) {
  const { home, system, network } = status;
  const degree = system?.fahrenheit ? '°F' : '°C';
  return (
    <>
      {status.link !== 'online' && <LinkState status={status} />}
      {home?.fault && (
        <Notice kind="warn">
          {t('fault')}: {home.fault}
        </Notice>
      )}
      {home && (
        <Card title={settings.circuitNames?.[status.circuit - 1] || t('circuitName', status.circuit)}>
          <div className="values">
            <div className="main">
              <span>{t('room')}</span>
              <b>{number(home.room, degree)}</b>
            </div>
            <div>
              <span>{t('target')}</span>
              <b>{number(home.target, degree)}</b>
            </div>
            <div>
              <span>{t('outdoor')}</span>
              <b>{number(home.outdoor, degree)}</b>
            </div>
            <div>
              <span>{t('hotWater')}</span>
              <b>{number(home.hotWater, degree)}</b>
            </div>
          </div>
          <dl>
            <Row label={t('mode')}>{home.mode || t('unknown')}</Row>
            {status.sensor.temperature !== undefined && (
              <Row label={t('sensor')}>{t(`use_${status.sensor.use}`, status.sensor.profile || 'RC')}</Row>
            )}
            <Row label={t('heating')}>{home.heating ? t('heatingYes') : t('heatingNo')}</Row>
          </dl>
        </Card>
      )}
      {system && (
        <Card title={t('system')}>
          <dl>
            <Row label={t('master')}>{system.master || t('unknown')}</Row>
            <Row label={t('devices')}>{system.devices.map((device) => device.name).join(', ')}</Row>
            <Row label={t('gatewayVersion')}>{system.version}</Row>
          </dl>
        </Card>
      )}
      <Card title={t('connection')}>
        <dl>
          <Row label={t('wifi')}>{network.ssid || '–'}</Row>
          <Row label={t('address')}>{network.ip || '–'}</Row>
          {network.connected && <Row label={t('signal')}>{network.rssi} dBm</Row>}
          {network.connected && (
            <Row label={t('timeServer')}>{network.timeAnswered ? network.timeServer : t('timeServerWait', network.timeServer)}</Row>
          )}
        </dl>
      </Card>
    </>
  );
}

/** Werte von app::SensorType. DHT11 und DHT22 unterscheidet der Treiber selbst. */
const SENSOR_NONE = 0;
const SENSOR_DHT11 = 1;
const SENSOR_DHT22 = 2;
const SENSOR_AUTO = 6;

export function SensorPage({ status, settings, save }: PageProps) {
  const [type, setType] = useState(settings.sensor === SENSOR_DHT11 ? SENSOR_DHT22 : settings.sensor);
  const [pin, setPin] = useState(settings.sensorDataPin);
  const [temperature, setTemperature] = useState(String(settings.temperatureOffset));
  const [humidity, setHumidity] = useState(String(settings.humidityOffset));
  const { sensor } = status;
  return (
    <>
      <Notice kind={sensor.health === 'ok' ? 'good' : sensor.health === 'off' ? 'info' : 'warn'}>
        {t(`health_${sensor.health}`)}
        {sensor.health === 'ok' && sensor.model && ` (${sensor.model})`}
      </Notice>
      {sensor.health === 'ok' && (
        <Card>
          <div className="values">
            <div className="main">
              <span>{t('temperature')}</span>
              <b>{number(sensor.temperature, '°C')}</b>
            </div>
            <div>
              <span>{t('humidity')}</span>
              <b>{number(sensor.humidity, '%', 0)}</b>
            </div>
          </div>
        </Card>
      )}
      {sensor.health !== 'off' && (
        <Card title={t('sensorUse')}>
          <p className="lead">{t(`use_${sensor.use}`, sensor.profile || 'RC')}</p>
          <p className="muted">{t('sensorUseHint')}</p>
        </Card>
      )}
      <Card title={t('sensor')}>
        <Form
          submit={t('save')}
          onSubmit={() =>
            save({
              sensor: type,
              sensorDataPin: pin,
              temperatureOffset: Number(temperature),
              humidityOffset: Number(humidity)
            })
          }
        >
          <Select
            label={t('sensorType')}
            value={type}
            onChange={(value) => setType(Number(value))}
            options={[
              [SENSOR_AUTO, t('sensorAuto')],
              [SENSOR_DHT22, 'DHT11 / DHT22 / AM2302'],
              [3, 'DS18B20'],
              [4, 'SHT3x'],
              [5, 'BME280 / BMP280'],
              [SENSOR_NONE, t('sensorNone')]
            ]}
          />
          {type !== SENSOR_NONE && (
            <>
              <Select
                label={t('sensorPin')}
                value={pin}
                onChange={(value) => setPin(Number(value))}
                options={[[-1, t('pinAuto')], ...settings.sensorPins.map((p): [number, string] => [p, `GPIO ${p}`])]}
              />
              <Field
                label={t('temperatureOffset')}
                hint={t('offsetHint')}
                type="number"
                step="0.1"
                min={-5}
                max={5}
                required
                value={temperature}
                onChange={setTemperature}
              />
              <Field
                label={t('humidityOffset')}
                type="number"
                step="1"
                min={-20}
                max={20}
                required
                value={humidity}
                onChange={setHumidity}
              />
            </>
          )}
        </Form>
      </Card>
    </>
  );
}

export function CurvePage({ status }: PageProps) {
  const { curve } = status;
  const unit = curve?.value === 'offset' ? 'K' : '°C';
  return (
    <Card title={t('curveTitle')}>
      <p className="muted">{t('curveIntro')}</p>
      {!curve && <p>{t('curveNone')}</p>}
      {curve && (
        <>
          {curve.reason !== 'none' && <Notice kind="warn">{t(`reason_${curve.reason}`)}</Notice>}
          <p className="lead">{t(`curve_${curve.status}`)}</p>
          {curve.proposed !== undefined && curve.value !== 'none' && (
            <div className="values">
              <div>
                <span>
                  {t(curve.value === 'offset' ? 'curveOffset' : 'curveDesign')}, {t('now')}
                </span>
                <b>{number(curve.current, unit, 0)}</b>
              </div>
              <div className="main">
                <span>{t('proposal')}</span>
                <b>{number(curve.proposed, unit, 0)}</b>
              </div>
              {curve.offset !== undefined && (
                <div>
                  <span>{t('curveOffset')}</span>
                  <b>{number(curve.offset, 'K', 0)}</b>
                </div>
              )}
            </div>
          )}
          <p className="muted">{t('curveNights', curve.nights, curve.minNights)}</p>
        </>
      )}
    </Card>
  );
}

function DisplayForm({ settings, save }: PageProps) {
  const [level, setLevel] = useState(settings.menuLevel);
  const [brightness, setBrightness] = useState(String(settings.brightness));
  const [screenOff, setScreenOff] = useState(String(settings.screenOffMinutes));
  const [standby, setStandby] = useState(settings.standbyBrightness);
  const [flipped, setFlipped] = useState(settings.flipped);
  const [zone, setZone] = useState(settings.timezone);
  const [timeServer, setTimeServer] = useState(settings.timeServer);
  const [pin, setPin] = useState('');

  const standbyLevels = [0, 5, 10, 20, 40]; // wie im Menü des Displays
  if (!standbyLevels.includes(settings.standbyBrightness)) standbyLevels.push(settings.standbyBrightness);

  const zones: [string, string][] = [
    ['CET-1CEST,M3.5.0,M10.5.0/3', t('tzCentral')],
    ['GMT0BST,M3.5.0/1,M10.5.0', t('tzWest')],
    ['EET-2EEST,M3.5.0/3,M10.5.0/4', t('tzEast')],
    ['<+03>-3', t('tzTurkey')]
  ];
  if (!zones.some(([value]) => value === settings.timezone)) zones.push([settings.timezone, settings.timezone]);

  return (
    <Form
      submit={t('save')}
      onSubmit={async () => {
        await save({
          menuLevel: level,
          brightness: Number(brightness),
          screenOffMinutes: Number(screenOff),
          standbyBrightness: standby,
          flipped,
          timezone: zone,
          timeServer: timeServer.trim(),
          pin
        });
        setPin('');
      }}
    >
      <Select
        label={t('menuLevel')}
        value={level}
        onChange={(value) => setLevel(Number(value))}
        options={[
          [0, t('level0')],
          [1, t('level1')],
          [2, t('level2')]
        ]}
      />
      <Field
        label={t('pin')}
        type="password"
        inputMode="numeric"
        autoComplete="off"
        pattern="[0-9]{4}"
        maxLength={4}
        value={pin}
        onChange={setPin}
        placeholder={settings.pinSet ? t('secretSet') : ''}
      />
      {settings.pinSet && (
        <button type="button" className="plain" onClick={() => void save({ pin: null }).catch(() => undefined)}>
          {t('pinDelete')}
        </button>
      )}
      <Field label={t('brightness')} type="number" min={10} max={100} required value={brightness} onChange={setBrightness} />
      <Field label={t('screenOff')} type="number" min={0} max={60} required value={screenOff} onChange={setScreenOff} />
      <Select
        label={t('standby')}
        value={standby}
        onChange={(value) => setStandby(Number(value))}
        options={standbyLevels.map((percent) => [percent, percent ? t('standbyClock', percent) : t('standbyOff')])}
      />
      <Check label={t('flipScreen')} checked={flipped} onChange={() => setFlipped(!flipped)} />
      <Select label={t('timezone')} value={zone} onChange={setZone} options={zones} />
      <Field
        label={t('timeServer')}
        hint={t('timeServerHint')}
        value={timeServer}
        onChange={setTimeServer}
        maxLength={63}
        inputMode="url"
        placeholder={t('timeServerAuto')}
      />
    </Form>
  );
}

function PasswordForm({ onChanged }: { onChanged: () => void }) {
  const [current, setCurrent] = useState('');
  const [password, setPassword] = useState('');
  const [repeat, setRepeat] = useState('');
  return (
    <Form
      submit={t('save')}
      onSubmit={async () => {
        if (password !== repeat) throw new Error(t('passwordMismatch'));
        await api.changePassword(current, password);
        setCurrent('');
        setPassword('');
        setRepeat('');
        onChanged();
      }}
    >
      <p className="muted">{t('httpHint')}</p>
      <Field label={t('currentPassword')} type="password" autoComplete="current-password" required value={current} onChange={setCurrent} />
      <Field
        label={t('newPassword')}
        type="password"
        autoComplete="new-password"
        minLength={8}
        maxLength={64}
        required
        value={password}
        onChange={setPassword}
      />
      <Field label={t('repeatPassword')} type="password" autoComplete="new-password" required value={repeat} onChange={setRepeat} />
    </Form>
  );
}

export function DevicePage(props: PageProps & { onPasswordChanged: () => void }) {
  const { status } = props;
  return (
    <>
      <Card title={t('display')}>
        <DisplayForm {...props} />
      </Card>
      <Card title={t('webPassword')}>
        <PasswordForm onChanged={props.onPasswordChanged} />
      </Card>
      <FirmwareCard status={status} />
      <Card title={t('restart')}>
        <Form submit={t('restart')} done={t('restarting')} onSubmit={api.restart}>
          {null}
        </Form>
      </Card>
    </>
  );
}
