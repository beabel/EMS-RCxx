/** Ist Version a neuer als b? Eine Entwicklungsversion wie 0.2.0-dev.2 baut auf 0.2.0 auf und ist neuer als 0.2.0. */
export function isNewer(a: string, b: string): boolean {
  const parse = (version: string) => {
    const [main, ...rest] = version.split('-');
    const pre = rest.join('-').match(/\d+/g);
    return [...[0, 1, 2].map((i) => Number.parseInt(main.split('.')[i] ?? '0', 10) || 0), rest.length ? 1 : 0, ...(pre ?? []).map(Number)];
  };
  const x = parse(a);
  const y = parse(b);
  for (let i = 0; i < Math.max(x.length, y.length); i++) {
    const difference = (x[i] ?? 0) - (y[i] ?? 0);
    if (difference) return difference > 0;
  }
  return false;
}

/** Erste MD5-Summe aus dem Text, auch aus der Schreibweise von md5sum oder "MD5 (Datei) = Summe". Leer = keine. */
export function md5FromText(text: string): string {
  return text.match(/\b[0-9a-f]{32}\b/i)?.[0].toLowerCase() ?? '';
}
