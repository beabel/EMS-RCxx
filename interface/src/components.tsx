/** Bausteine, die mehrere Seiten benutzen */
import { useId, useState, type FormEvent, type InputHTMLAttributes, type ReactNode } from 'react';

import { ApiError } from './api';
import { errorText, t } from './i18n';

export function Card({ title, children }: { title?: string; children: ReactNode }) {
  return (
    <section className="card">
      {title && <h2>{title}</h2>}
      {children}
    </section>
  );
}

/** Zwei Spalten in breiten Fenstern, sonst untereinander */
export function Columns({ children }: { children: [ReactNode, ReactNode] }) {
  return (
    <div className="columns">
      <div className="stack">{children[0]}</div>
      <div className="stack">{children[1]}</div>
    </div>
  );
}

export function Notice({ kind = 'info', children }: { kind?: 'info' | 'warn' | 'good'; children: ReactNode }) {
  return (
    <div className={`notice ${kind}`} role="status">
      {children}
    </div>
  );
}

const donations = [
  ['Buy Me a Coffee', 'https://buymeacoffee.com/kunigunde'],
  ['PayPal', 'https://paypal.me/pleissa'],
  ['thanks.dev', 'https://thanks.dev/u/gh/beabel']
];

/** Spendenlinks am Seitenende. Nur Links, damit die Seite nichts von fremden Servern lädt. */
export function Donate() {
  return (
    <footer>
      <p>{t('donate')}</p>
      <div className="actions">
        {donations.map(([name, url]) => (
          <a key={name} className="button" href={url} target="_blank" rel="noreferrer">
            <svg viewBox="0 0 24 24" width="16" height="16" fill="currentColor" aria-hidden="true">
              <path d="M12 21 3.6 12.6a5.4 5.4 0 0 1 7.6-7.6l.8.8.8-.8a5.4 5.4 0 0 1 7.6 7.6Z" />
            </svg>
            {name}
          </a>
        ))}
      </div>
    </footer>
  );
}

/** Zeile aus Bezeichnung und Wert */
export function Row({ label, children }: { label: string; children: ReactNode }) {
  return (
    <div className="row">
      <dt>{label}</dt>
      <dd>{children}</dd>
    </div>
  );
}

type FieldProps = Omit<InputHTMLAttributes<HTMLInputElement>, 'onChange' | 'value'> & {
  label: string;
  hint?: string;
  value: string;
  onChange: (value: string) => void;
};

export function Field({ label, hint, onChange, ...input }: FieldProps) {
  const id = useId();
  return (
    <div className="field">
      <label htmlFor={id}>{label}</label>
      <input
        id={id}
        autoCapitalize="none"
        autoCorrect="off"
        spellCheck={false}
        aria-describedby={hint && `${id}-hint`}
        {...input}
        onInput={(event) => onChange(event.currentTarget.value)}
      />
      {hint && <small id={`${id}-hint`}>{hint}</small>}
    </div>
  );
}

interface CheckProps {
  label: string;
  checked: boolean;
  onChange: () => void;
}

export function Check({ label, checked, onChange }: CheckProps) {
  return (
    <label className="check">
      <input type="checkbox" checked={checked} onChange={onChange} /> {label}
    </label>
  );
}

interface SelectProps {
  label: string;
  hint?: string;
  value: string | number;
  options: [string | number, string][];
  onChange: (value: string) => void;
}

export function Select({ label, hint, value, options, onChange }: SelectProps) {
  const id = useId();
  return (
    <div className="field">
      <label htmlFor={id}>{label}</label>
      <select id={id} aria-describedby={hint && `${id}-hint`} value={value} onChange={(event) => onChange(event.currentTarget.value)}>
        {options.map(([key, text]) => (
          <option key={key} value={key}>
            {text}
          </option>
        ))}
      </select>
      {hint && <small id={`${id}-hint`}>{hint}</small>}
    </div>
  );
}

interface FormProps {
  children: ReactNode;
  submit: string;
  done?: string;
  disabled?: boolean;
  /** Wirft ApiError oder Error mit fertigem Text */
  onSubmit: () => Promise<unknown>;
}

/** Formular mit Sperre während des Speicherns und Rückmeldung daneben */
export function Form({ children, submit, done = t('saved'), disabled, onSubmit }: FormProps) {
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState<{ good: boolean; text: string }>();

  async function send(event: FormEvent) {
    event.preventDefault();
    setBusy(true);
    setResult(undefined);
    try {
      await onSubmit();
      setResult({ good: true, text: done });
    } catch (error) {
      setResult({ good: false, text: error instanceof ApiError ? errorText(error) : (error as Error).message });
    }
    setBusy(false);
  }

  return (
    <form onSubmit={send} onInput={() => setResult(undefined)}>
      {children}
      <div className="actions">
        <button type="submit" disabled={busy || disabled}>
          {submit}
        </button>
        {result && (
          <span className={result.good ? 'good' : 'bad'} role={result.good ? 'status' : 'alert'}>
            {result.text}
          </span>
        )}
      </div>
    </form>
  );
}
