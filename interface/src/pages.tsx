/** Übersicht, Sensor, Heizkurve und Gerät */
import { useState } from 'react';

import { api, type Overview, type Settings, type Status } from './api';
import { Card, Check, Columns, Field, Form, Notice, Row, Select } from './components';
import { LinkState, type PageProps } from './Connection';
import { FirmwareCard } from './Firmware';
import { number, t } from './i18n';

function Value({ label, main, children }: { label: string; main?: boolean; children: string }) {
  return (
    <div className={main ? 'main' : undefined}>
      <span>{label}</span>
      <b>{children}</b>
    </div>
  );
}

const yesNo = (value: boolean) => t(value ? 'heatingYes' : 'heatingNo');

function SensorRow({ sensor }: Pick<Status, 'sensor'>) {
  return sensor.temperature === undefined ? null : <Row label={t('sensor')}>{t(`use_${sensor.use}`, sensor.profile || 'RC')}</Row>;
}

/** Meldet der Heizkreis des Displays keine Raumtemperatur, zählt wie am Display der eigene Sensor. Er misst in °C. */
function roomValue(room: number | undefined, { sensor, system }: Status) {
  if (room !== undefined || sensor.temperature === undefined) return room;
  return system?.fahrenheit ? sensor.temperature * 1.8 + 32 : sensor.temperature;
}

/** Unter 5 °C heißt: Der Regler heizt den Kreis gerade nicht, wie auf dem Display */
function targetValue(target: number | undefined, degree: string) {
  return target !== undefined && target < (degree === '°F' ? 41 : 5) ? t('level_off') : number(target, degree);
}

/** Displays für die ganze Anlage: alle Heizkreise und Anlagenteile, die nicht abgewählt sind */
function PlantOverview({ overview, status, settings, degree }: { overview: Overview; status: Status; settings: Settings; degree: string }) {
  const { circuits, hotWater, generator, solar } = overview;
  return (
    <>
      <div className="cards">
        {circuits.map((circuit) => {
          const own = circuit.id === status.circuit;
          const humidity = circuit.humidity ?? (own ? status.sensor.humidity : undefined);
          return (
            <Card key={circuit.id} title={circuitTitle(settings, circuit.id)}>
              <div className="values">
                <Value main label={t('room')}>
                  {number(own ? roomValue(circuit.room, status) : circuit.room, degree)}
                </Value>
                <Value label={t('target')}>{targetValue(circuit.target, degree)}</Value>
                {humidity !== undefined && <Value label={t('humidity')}>{number(humidity, '%', 0)}</Value>}
              </div>
              <dl>
                <Row label={t('mode')}>{circuit.mode || t('unknown')}</Row>
                {circuit.vacation && <Row label={t('vacation')}>{yesNo(true)}</Row>}
                {own && <SensorRow sensor={status.sensor} />}
              </dl>
            </Card>
          );
        })}
      </div>
      <div className="cards">
        {hotWater && (
          <Card title={t('hotWater')}>
            <div className="values">
              <Value main label={t('now')}>
                {number(hotWater.current, degree)}
              </Value>
              <Value label={t('target')}>{number(hotWater.target, degree)}</Value>
            </div>
            <dl>
              <Row label={t('heating')}>{yesNo(hotWater.heating)}</Row>
            </dl>
          </Card>
        )}
        {generator && (
          <Card title={t('part_8')}>
            <div className="values">
              <Value main label={t('flow')}>
                {number(generator.flow, degree)}
              </Value>
              {generator.pressure !== undefined && <Value label={t('pressure')}>{number(generator.pressure, 'bar')}</Value>}
            </div>
            <dl>
              <Row label={t('heating')}>{yesNo(generator.heating)}</Row>
            </dl>
          </Card>
        )}
        {solar && (
          <Card title={t('part_16')}>
            <div className="values">
              <Value main label={t('collector')}>
                {number(solar.collector, degree)}
              </Value>
              {solar.today !== undefined && <Value label={t('solarToday')}>{number(solar.today / 1000, 'kWh')}</Value>}
            </div>
          </Card>
        )}
      </div>
    </>
  );
}

export const circuitTitle = (settings: Settings, hc: number) => settings.circuitNames?.[hc - 1] || t('circuitName', hc);

export function StatusPage({ status, settings }: PageProps) {
  const { home, overview, system, network } = status;
  const degree = system?.fahrenheit ? '°F' : '°C';
  const fault = (overview ?? home)?.fault;
  return (
    <>
      {status.link !== 'online' && <LinkState status={status} />}
      {fault && (
        <Notice kind="warn">
          {t('fault')}: {fault}
        </Notice>
      )}
      {overview && <PlantOverview overview={overview} status={status} settings={settings} degree={degree} />}
      <div className="cards">
        {home && !overview && (
          <Card title={circuitTitle(settings, status.circuit)}>
            <div className="values">
              <Value main label={t('room')}>
                {number(roomValue(home.room, status), degree)}
              </Value>
              <Value label={t('target')}>{targetValue(home.target, degree)}</Value>
              <Value label={t('outdoor')}>{number(home.outdoor, degree)}</Value>
              <Value label={t('hotWater')}>{number(home.hotWater, degree)}</Value>
            </div>
            <dl>
              <Row label={t('mode')}>{home.mode || t('unknown')}</Row>
              <SensorRow sensor={status.sensor} />
              {home.heating !== undefined ? <Row label={t('heating')}>{yesNo(home.heating)}</Row> : <Row label={t('sourceHeating')}>{yesNo(home.source ?? false)}</Row>}
            </dl>
          </Card>
        )}
        {system && (
          <Card title={t('system')}>
            <dl>
              {overview && <Row label={t('outdoor')}>{number(overview.outdoor, degree)}</Row>}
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
      </div>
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
    <Columns>
      <>
        <Notice kind={sensor.health === 'ok' ? 'good' : sensor.health === 'off' ? 'info' : 'warn'}>
          {t(`health_${sensor.health}`)}
          {sensor.health === 'ok' && sensor.model && ` (${sensor.model})`}
        </Notice>
        {sensor.health === 'ok' && (
          <Card>
            <div className="values">
              <Value main label={t('temperature')}>
                {number(sensor.temperature, '°C')}
              </Value>
              <Value label={t('humidity')}>{number(sensor.humidity, '%', 0)}</Value>
            </div>
          </Card>
        )}
        {sensor.health !== 'off' && (
          <Card title={t('sensorUse')}>
            <p className="lead">{t(`use_${sensor.use}`, sensor.profile || 'RC')}</p>
            <p className="muted">{t('sensorUseHint')}</p>
          </Card>
        )}
      </>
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
    </Columns>
  );
}

export function CurvePage({ status }: PageProps) {
  const { curve } = status;
  const unit = curve?.value === 'offset' ? 'K' : '°C';
  return (
    <Columns>
      <Card title={t('curveTitle')}>
        <p className="muted">{t('curveIntro')}</p>
        {!curve && <p>{t('curveNone')}</p>}
      </Card>
      {curve && (
        <Card>
          {curve.reason !== 'none' && <Notice kind="warn">{t(`reason_${curve.reason}`)}</Notice>}
          <p className="lead">{t(`curve_${curve.status}`)}</p>
          {curve.proposed !== undefined && curve.value !== 'none' && (
            <div className="values">
              <Value label={`${t(curve.value === 'offset' ? 'curveOffset' : 'curveDesign')}, ${t('now')}`}>{number(curve.current, unit, 0)}</Value>
              <Value main label={t('proposal')}>
                {number(curve.proposed, unit, 0)}
              </Value>
              {curve.offset !== undefined && <Value label={t('curveOffset')}>{number(curve.offset, 'K', 0)}</Value>}
            </div>
          )}
          <p className="muted">{t('curveNights', curve.nights, curve.minNights)}</p>
        </Card>
      )}
    </Columns>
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
        hint={level === 3 ? t('level3Hint') : undefined}
        value={level}
        onChange={(value) => setLevel(Number(value))}
        options={[
          [3, t('level3')],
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
    <Columns>
      <>
        <Card title={t('display')}>
          <DisplayForm {...props} />
        </Card>
        <Card title={t('webPassword')}>
          <PasswordForm onChanged={props.onPasswordChanged} />
        </Card>
      </>
      <>
        <FirmwareCard status={status} />
        <Card title={t('restart')}>
          <Form submit={t('restart')} done={t('restarting')} onSubmit={api.restart}>
            {null}
          </Form>
        </Card>
      </>
    </Columns>
  );
}
