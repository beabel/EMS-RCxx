/** Texte der ausgewählten Sprachen, siehe vite.config.ts */
declare module 'virtual:locales' {
  import type german from '../../locales/de.json';

  const locales: Record<string, (typeof german)['web']>;
  export default locales;
}
