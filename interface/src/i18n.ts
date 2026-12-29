/** Texte der Weboberfläche. Sie stehen in locales/*.json, der Browser bestimmt die Sprache. */

import locales from 'virtual:locales';
import type german from '../../locales/de.json';

export type TextKey = keyof (typeof german)['web'];

/** Erste Sprache des Browsers, die diese Firmware enthält, sonst Englisch */
function chooseLanguage(): string {
  for (const wanted of navigator.languages) {
    const code = wanted.toLowerCase().split('-')[0];
    const known = code === 'nb' || code === 'nn' ? 'no' : code;
    if (known in locales) return known;
  }
  return 'en' in locales ? 'en' : Object.keys(locales)[0];
}

export const language = chooseLanguage();
const texts = locales[language];

/** Text zur Kennung, {0} und {1} werden ersetzt. */
export function t(key: TextKey, ...values: (string | number)[]): string {
  return values.reduce<string>((text, value, i) => text.replace(`{${i}}`, String(value)), texts[key]);
}

export function errorText(error: unknown): string {
  const key = `error_${error instanceof Error ? error.message : ''}`;
  return key in texts ? texts[key as TextKey] : t('error_unknown');
}

/** Zahl in der Schreibweise der Sprache, "–" wenn der Wert fehlt */
export function number(value: number | undefined, unit: string, digits = 1): string {
  if (value === undefined) return '–';
  return `${value.toLocaleString(language, { minimumFractionDigits: digits, maximumFractionDigits: digits })} ${unit}`;
}
