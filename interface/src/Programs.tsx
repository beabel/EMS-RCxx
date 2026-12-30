/** Zeitprogramme: Heizzeiten von bis, für mehrere Tage zugleich. Umgerechnet und geprüft wird im Display. */
import { useEffect, useRef, useState } from 'react';

import { api, ApiError, type Period, type Program, type ProgramDay, type Programs, type Settings } from './api';
import { Card, Columns, Form, Notice, Select } from './components';
import { LinkState, type PageProps } from './Connection';
import { errorText, language, t, type TextKey } from './i18n';
import { circuitTitle } from './pages';

const DAY = 1440;
const HOT_WATER = 16;
const CIRCULATION = 17;
const week = [0, 1, 2, 3, 4, 5, 6];

const dayName = (day: number) => new Date(2024, 0, 1 + day).toLocaleDateString(language, { weekday: 'short' }); // der 1.1.2024 war ein Montag

/** "Mo–Fr", "Sa, So" */
function daysText(days: number): string {
  const parts: string[] = [];
  for (let day = 0; day < 7; day++) {
    let end = day;
    while (days & (1 << end) && end < 7) end++;
    if (end - day > 2) {
      parts.push(`${dayName(day)}–${dayName(end - 1)}`);
      day = end;
    } else if (end > day) {
      parts.push(dayName(day));
    }
  }
  return parts.join(', ');
}

function programTitle(id: number, settings: Settings): string {
  if (id === HOT_WATER) return t('hotWater');
  if (id === CIRCULATION) return t('part_2');
  return circuitTitle(settings, (id >> 1) + 1) + (id & 1 ? ' 2' : '');
}

/** Ab 1440 zählt der nächste Tag, 24:00 bleibt stehen. */
function clock(minutes: number): string {
  const shown = minutes > DAY ? minutes - DAY : minutes;
  return `${String(Math.floor(shown / 60)).padStart(2, '0')}:${String(shown % 60).padStart(2, '0')}`;
}

function levelText(level: string): string {
  const degrees = Number(level);
  if (!Number.isNaN(degrees)) return `${degrees.toLocaleString(language, { minimumFractionDigits: 1 })}°`;
  return ['comfort', 'eco', 'off', 'on'].includes(level) ? t(`level_${level}` as TextKey) : level;
}

function levelClass(level: string): string {
  if (level === 'comfort' || level === 'on' || /^T[2-4]$/.test(level) || Number(level) >= 20) return 'warm';
  return level === 'off' ? 'off' : 'cool';
}

const same = (a: unknown, b: unknown) => JSON.stringify(a) === JSON.stringify(b);
const groupOf = (days: ProgramDay[], day: number) => week.reduce((mask, i) => mask | (same(days[i], days[day]) ? 1 << i : 0), 0);
const lastEnd = (day: ProgramDay) => day.periods.at(-1)?.[1] ?? 0;

/** Was an einem Tag wann gilt. Eine Heizzeit vom Vortag darf bis in den Morgen reichen. */
function segments(days: ProgramDay[], day: number): Period[] {
  const out: Period[] = [];
  const today = days[day];
  const yesterday = days[(day + 6) % 7];
  const spill = lastEnd(yesterday) - DAY;
  let from = 0;
  let rest = today.periods.length && spill < 0 ? yesterday.rest : today.rest;
  const until = (end: number, level: string) => {
    if (end > from) out.push([from, end, level]);
    from = Math.max(from, end);
  };
  if (spill > 0) until(spill, yesterday.periods.at(-1)![2]);
  for (const [start, end, level] of today.periods) {
    until(start, rest);
    until(Math.min(end, DAY), level);
    rest = today.rest;
  }
  until(DAY, rest);
  return out;
}

/** So weit reicht die letzte Heizzeit des Vortags in die Tage in "mask" */
const morning = (days: ProgramDay[], mask: number) =>
  Math.max(0, ...week.filter((day) => mask & (1 << day)).map((day) => lastEnd(days[(day + 6) % 7]) - DAY));

/** Erlaubte Zeiten für Anfang oder Ende einer Heizzeit an allen Tagen in "mask" */
function range(days: ProgramDay[], mask: number, draft: ProgramDay, index: number, end: boolean, step: number): [number, number] {
  const [start, stop] = draft.periods[index];
  if (end) {
    const next = draft.periods[index + 1];
    const mornings = week.filter((day) => mask & (1 << day)).map((day) => DAY + (days[(day + 1) % 7].periods[0]?.[0] ?? DAY - step));
    return [start + step, next ? next[0] : Math.min(...mornings)];
  }
  return [index ? draft.periods[index - 1][1] : morning(days, mask), Math.min(stop, DAY) - step];
}

function times([low, high]: [number, number], step: number, current: number): [number, string][] {
  const out = new Set([current]);
  for (let time = Math.ceil(low / step) * step; time <= high; time += step) out.add(time);
  return [...out].sort((a, b) => a - b).map((time) => [time, clock(time)]);
}

/** Neue Heizzeit in der Mitte der größten Lücke, höchstens zwei Stunden. undefined: kein Platz */
function added(days: ProgramDay[], mask: number, draft: ProgramDay, program: Program): ProgramDay | undefined {
  const { step, absolute, levels, perDay } = program;
  const night = morning(days, mask);
  let best = { from: 0, size: 0, at: 0 };
  for (let at = 0; at <= draft.periods.length; at++) {
    const from = at ? draft.periods[at - 1][1] : night;
    const size = (draft.periods[at]?.[0] ?? DAY) - from;
    if (size > best.size) best = { from, size, at };
  }
  if (draft.periods.length >= perDay || best.size < 3 * step) return undefined;
  const length = Math.floor(Math.min(120, best.size - 2 * step) / step) * step;
  const start = draft.periods.length ? Math.ceil((best.from + (best.size - length) / 2) / step) * step : Math.max(360, Math.ceil(night / step) * step);
  const periods = [...draft.periods];
  periods.splice(best.at, 0, [start, start + length, levels.at(-1) ?? (absolute ? Math.min(30, Math.max(21, Number(draft.rest) + 2)).toFixed(1) : 'comfort')]);
  return { ...draft, periods };
}

interface BarProps {
  days: ProgramDay[];
  day: number;
  /** Heizzeiten mit Griffen, nur an gewählten Tagen */
  handles?: ProgramDay;
  onDrag: (index: number, end: boolean, minutes: number) => void;
}

/** Ein Tag als farbige Leiste */
function Bar({ days, day, handles, onDrag }: BarProps) {
  const percent = (minutes: number) => `${(Math.min(minutes, DAY) / DAY) * 100}%`;
  return (
    <div className="bar">
      {segments(days, day).map(([from, to, level]) => (
        <i key={from} className={levelClass(level)} style={{ left: percent(from), width: percent(to - from) }} />
      ))}
      {handles?.periods.flatMap(([start, end], index) =>
        [start, end].map((time, edge) =>
          time > DAY ? null : (
            <b
              key={`${index}.${edge}`}
              style={{ left: percent(time) }}
              onPointerDown={(event) => {
                event.preventDefault();
                event.currentTarget.setPointerCapture(event.pointerId);
              }}
              onPointerMove={(event) => {
                if (!event.currentTarget.hasPointerCapture(event.pointerId)) return;
                const box = event.currentTarget.parentElement!.getBoundingClientRect();
                onDrag(index, edge === 1, ((event.clientX - box.left) / box.width) * DAY);
              }}
            />
          )
        )
      )}
    </div>
  );
}

const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));

/** Fragt nach, bis das Display fertig ist */
async function settled(onState: (state: Programs) => void): Promise<Programs> {
  for (;;) {
    const state = await api.programs();
    onState(state);
    if (state.load !== 'loading' && state.save !== 'running') return state;
    await sleep(700);
  }
}

function Editor({ id, base, state, onState }: { id: number; base: Program & { days: ProgramDay[] }; state: Programs; onState: (state: Programs) => void }) {
  const today = (new Date().getDay() + 6) % 7;
  const [mask, setMask] = useState(() => groupOf(base.days, today));
  const [draft, setDraft] = useState(base.days[today]);

  const { step, absolute, levels, perDay, editable } = base;
  const days = base.days.map((day, i) => (mask & (1 << i) ? draft : day));
  const dirty = !same(days, base.days);
  const saving = state.id === id && state.save === 'running';
  const locked = !editable || saving;
  const noun = t(id === CIRCULATION ? 'runPeriod' : 'heatPeriod');
  const more = added(days, mask, draft, base);
  const degrees = absolute ? Array.from({ length: 51 }, (_, i) => (5 + i / 2).toFixed(1)) : [];

  const select = (day: number) => {
    setMask(groupOf(base.days, day));
    setDraft(base.days[day]);
  };
  // Ohne eigene Änderungen folgt die Anzeige dem Display.
  const before = useRef(base);
  useEffect(() => {
    const day = week.find((i) => mask & (1 << i))!;
    if (week.every((i) => !(mask & (1 << i)) || same(before.current.days[i], draft))) select(day);
    before.current = base;
  }, [base]);
  const change = (index: number, value: Period) => setDraft({ ...draft, periods: draft.periods.map((period, i) => (i === index ? value : period)) });
  const move = (index: number, end: boolean, minutes: number) => {
    const [low, high] = range(days, mask, draft, index, end, step);
    const time = Math.min(Math.max(Math.round(minutes / step) * step, Math.ceil(low / step) * step), high);
    const [start, stop, level] = draft.periods[index];
    if (time >= low && time !== (end ? stop : start)) change(index, end ? [start, time, level] : [time, stop, level]);
  };

  const save = async () => {
    // Inzwischen kann am Display ein anderes Programm offen oder dieses geändert sein.
    let now = await settled(() => {});
    if (now.id !== id || !now.program) {
      await api.openProgram(id);
      now = await settled(() => {});
    }
    if (now.id !== id || !now.program?.days || !same(now.program.days, base.days)) {
      onState(now);
      throw new ApiError('programChanged');
    }
    await api.saveProgram({ id, revision: now.revision, days: mask, day: draft });
    const result = await settled(onState);
    if (result.save === 'failed') {
      if (result.load === 'none') await api.openProgram(id); // was im Regler steht, ist unklar
      throw new ApiError(result.done ? 'programPartly' : result.error);
    }
  };

  const levelSelect = (label: string, value: string, options: string[], onChange: (level: string) => void) => (
    <select aria-label={label} value={value} disabled={locked} onChange={(event) => onChange(event.currentTarget.value)}>
      {(options.includes(value) ? options : [value, ...options]).map((level) => (
        <option key={level} value={level}>
          {levelText(level)}
        </option>
      ))}
    </select>
  );
  const warmFirst = absolute ? degrees : [...levels].reverse();
  const restLevels = absolute ? degrees : levels.length > 2 ? warmFirst.slice(1) : []; // die wärmste ist den Heizzeiten vorbehalten

  return (
    <Columns>
      <Card>
        <div className="week">
          {week.map((day) => (
            <div key={day} className={mask & (1 << day) ? 'chosen' : undefined}>
              <button type="button" className="plain" disabled={dirty || saving} title={dirty ? t('programFirst') : undefined} onClick={() => select(day)}>
                {dayName(day)}
              </button>
              <Bar days={days} day={day} handles={!locked && mask & (1 << day) ? draft : undefined} onDrag={move} />
            </div>
          ))}
          <div className="hours">
            <span />
            <small>
              {[0, 6, 12, 18, 24].map((hour) => (
                <span key={hour}>{hour}</span>
              ))}
            </small>
          </div>
        </div>
        <small>{t(editable ? 'programHint' : 'programReadOnly')}</small>
      </Card>
      <Card title={t('programApplies', daysText(mask))}>
        <Form submit={t('save')} disabled={!dirty || saving} onSubmit={save}>
          <div className="choice">
            {week.map((day) => (
              <button
                key={day}
                type="button"
                aria-pressed={!!(mask & (1 << day))}
                disabled={locked}
                onClick={() => setMask(mask ^ (1 << day) || mask)}
              >
                {dayName(day)}
              </button>
            ))}
          </div>
          {draft.periods.map(([start, end, level], index) => (
            <div key={index} className="period">
              {[start, end].map((time, edge) => (
                <select
                  key={edge}
                  aria-label={`${noun} ${index + 1}: ${t(edge ? 'programUntil' : 'programFrom')}`}
                  value={time}
                  disabled={locked}
                  onChange={(event) => {
                    const value = Number(event.currentTarget.value);
                    change(index, edge ? [start, value, level] : [value, end, level]);
                  }}
                >
                  {times(range(days, mask, draft, index, edge === 1, step), step, time).map(([value, text]) => (
                    <option key={value} value={value}>
                      {text}
                    </option>
                  ))}
                </select>
              ))}
              {warmFirst.length ? (
                levelSelect(`${noun} ${index + 1}`, level, warmFirst, (value) => change(index, [start, end, value]))
              ) : (
                <span>{levelText(level)}</span>
              )}
              <button
                type="button"
                className="plain"
                aria-label={`${t('remove')}: ${clock(start)}–${clock(end)}`}
                disabled={locked}
                onClick={() => setDraft({ ...draft, periods: draft.periods.filter((_, i) => i !== index) })}
              >
                <svg viewBox="0 0 24 24" width="20" height="20" fill="currentColor" aria-hidden="true">
                  <path d="M9 3h6l1 2h4v2H4V5h4zM6 9h12l-1 12H7z" />
                </svg>
              </button>
            </div>
          ))}
          <div className="actions">
            <button type="button" className="plain" disabled={locked || !more} onClick={() => more && setDraft(more)}>
              + {noun}
            </button>
            {perDay < 12 && <small>{t('programPerDay', draft.periods.length, perDay)}</small>}
          </div>
          <div className="period rest">
            <span>{t('programRest')}</span>
            {restLevels.length ? levelSelect(t('programRest'), draft.rest, restLevels, (rest) => setDraft({ ...draft, rest })) : <b>{levelText(draft.rest)}</b>}
          </div>
          {!absolute && !levels.length && <small>{t('programFixed')}</small>}
          {dirty && !saving && (
            <button type="button" className="plain" onClick={() => select(week.find((day) => mask & (1 << day))!)}>
              {t('programDiscard')}
            </button>
          )}
          {saving && (
            <p role="status">
              {t('programSaving')} {state.done} / {state.total}
            </p>
          )}
        </Form>
      </Card>
    </Columns>
  );
}

type Ready = { id: number; revision: number; program: Program };

export function ProgramsPage({ status, settings }: PageProps) {
  const [state, setState] = useState<Programs>();
  const [chosen, setChosen] = useState<number>();
  const [base, setBase] = useState<Ready>();
  const online = status.link === 'online';
  const list = state?.programs ?? [];
  const id = chosen !== undefined && list.includes(chosen) ? chosen : (list.find((entry) => entry === (status.circuit - 1) * 2) ?? list[0]);

  const take = (next: Programs) => {
    setState(next);
    if (next.program && next.load === 'ready' && next.save !== 'running') setBase({ id: next.id, revision: next.revision, program: next.program });
  };

  useEffect(() => {
    if (!online) return;
    let stopped = false;
    let timer: ReturnType<typeof setTimeout>;
    const poll = async () => {
      let wait = 4000;
      try {
        if (!document.hidden) {
          const next = await api.programs();
          if (stopped) return;
          take(next);
          const loaded = next.id === id && next.load !== 'none';
          if (id !== undefined && !loaded && next.save !== 'running' && base?.id !== id) await api.openProgram(id);
          if (id === undefined || !loaded || next.load === 'loading' || next.save === 'running') wait = 800;
        }
      } catch {
        // Die Seite zeigt schon oben, wenn das Display nicht erreichbar ist.
      }
      if (!stopped) timer = setTimeout(poll, wait);
    };
    void poll();
    return () => {
      stopped = true;
      clearTimeout(timer);
    };
  }, [online, id, base?.id === id]);

  if (!online) return <LinkState status={status} />;
  if (!state || id === undefined) return <Notice>{t(state ? 'programNone' : 'loading')}</Notice>;

  const ready = base?.id === id ? base : undefined;
  const failed = state.id === id && state.load === 'failed';
  return (
    <>
      <div className="narrowField">
        <Select
          label={t('program')}
          value={id}
          options={list.map((entry) => [entry, programTitle(entry, settings)])}
          onChange={(value) => setChosen(Number(value))}
        />
      </div>
      {ready ? (
        ready.program.days ? (
          <Editor key={id} id={id} base={ready.program as Program & { days: ProgramDay[] }} state={state} onState={take} />
        ) : (
          <Notice kind="warn">{t('programComplex')}</Notice>
        )
      ) : failed ? (
        <Notice kind="warn">
          {errorText(new ApiError(state.error))}
          <div className="actions">
            <button type="button" onClick={() => void api.openProgram(id)}>
              {t('updateCheck')}
            </button>
          </div>
        </Notice>
      ) : (
        <Notice>
          {t('programReading')}
          {state.id === id && state.total > 0 && ` ${state.done} / ${state.total}. ${t('programPoints')}`}
        </Notice>
      )}
    </>
  );
}
