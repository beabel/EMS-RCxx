"""Liest das echte EMS-ESP Gateway aus, ohne etwas zu ändern.

Aufruf:  py gateway_auslesen.py            liest aus, zeigt den Bericht und speichert ihn in letzter_lauf.log
         py gateway_auslesen.py --pfade    zeigt nur, was abgefragt werden kann, ohne Verbindung

Braucht nur Python ab 3.9. Adresse und API-Key stehen in der .env in diesem Ordner.

Schreibschutz: Es gibt nur GET und nur die Pfade aus ERLAUBT. Das ist nötig, weil EMS-ESP auch über GET
Befehle ausführt, zum Beispiel /api/system/restart. Weiterleitungen werden nicht verfolgt.
Adresse und API-Key erscheinen nie in der Ausgabe, auch nicht bei Fehlern.
"""

import http.client
import json
import re
import sys
import time
from pathlib import Path

ORDNER = Path(__file__).resolve().parent
SYSTEM = "/api/system/info"
GERAETE = ("boiler", "thermostat", "mixer", "solar", "heatpump", "heatsource", "water", "ventilation", "pool")
KREISE = (*(f"hc{n}" for n in range(1, 9)), "dhw", *(f"dhw{n}" for n in range(1, 10)))
ERLAUBT = frozenset([
    SYSTEM,
    *(f"/api/{g}/{liste}" for g in GERAETE for liste in ("entities", "values")),
    *(f"/api/{g}/{k}/entities" for g in GERAETE for k in KREISE),
])

PAUSE = 2.0  # Sekunden zwischen zwei Abfragen
ZEITLIMIT = 20
MAX_ANTWORT = 4 * 1024 * 1024

URLAUB = re.compile(r"holiday|vacation|absent|away|urlaub|abwesen", re.IGNORECASE)
KREIS = re.compile(r"(hc[1-8]|dhw\d*)[./]", re.IGNORECASE)


class Abbruch(Exception):
    """Fehler mit einer Meldung, die keine Zugangsdaten enthält."""


def lies_zugang(datei):
    if not datei.is_file():
        if datei.with_name(datei.name + ".txt").is_file():
            raise Abbruch("Die Datei heißt .env.txt. Bitte in .env umbenennen.")
        raise Abbruch("Die .env fehlt. Bitte .env.example nach .env kopieren und ausfüllen.")
    try:
        text = datei.read_text(encoding="utf-8-sig")
    except (OSError, UnicodeError):
        raise Abbruch("Die .env ist nicht lesbar. Bitte als UTF-8 speichern.") from None
    werte = {}
    for zeile in text.splitlines():
        name, gleich, wert = zeile.strip().partition("=")
        if gleich and not name.startswith("#"):
            werte[name.strip()] = wert.strip().strip("\"'")
    host = re.sub(r"^http://", "", werte.get("GATEWAY_HOST", ""), flags=re.IGNORECASE).rstrip("/")
    key = werte.get("GATEWAY_API_KEY", "")
    if not host or not key:
        raise Abbruch("In der .env fehlt GATEWAY_HOST oder GATEWAY_API_KEY.")
    if not re.fullmatch(r"[A-Za-z0-9.-]+(:\d{1,5})?", host):
        raise Abbruch("GATEWAY_HOST ist ungültig. Erwartet wird nur die IP-Adresse oder der Hostname.")
    if not re.fullmatch(r"[\x21-\x7e]+", key):
        raise Abbruch("GATEWAY_API_KEY enthält ungültige Zeichen.")
    return host, key


class Gateway:
    def __init__(self, host, key, pause=PAUSE):
        self._host, self._key, self._pause = host, key, pause
        self._zuletzt = None

    def _abfrage(self, pfad):
        # Einzige Stelle, an der etwas ins Netz geht. Die Prüfung steht deshalb direkt davor.
        if pfad not in ERLAUBT:
            raise Abbruch("Schreibschutz: Dieser Pfad ist nicht freigegeben, es wurde nichts gesendet.")
        if self._zuletzt is not None:
            time.sleep(max(0.0, self._zuletzt + self._pause - time.monotonic()))
        verbindung = http.client.HTTPConnection(self._host, timeout=ZEITLIMIT)
        try:
            verbindung.request("GET", pfad, headers={"Authorization": f"Bearer {self._key}"})
            antwort = verbindung.getresponse()
            return antwort.status, antwort.read(MAX_ANTWORT + 1)
        except (OSError, http.client.HTTPException, ValueError):
            raise Abbruch("Das Gateway antwortet nicht. Stimmt GATEWAY_HOST und ist es eingeschaltet?") from None
        finally:
            verbindung.close()
            self._zuletzt = time.monotonic()

    def lies(self, pfad):
        status, inhalt = self._abfrage(pfad)
        if status == 429:  # Gateway ist gerade beschäftigt: genau ein weiterer Versuch
            time.sleep(self._pause * 2)
            status, inhalt = self._abfrage(pfad)
        if status in (401, 403):
            raise Abbruch("Das Gateway lehnt den API-Key ab.")
        if status != 200:
            raise Abbruch(f"Das Gateway antwortet auf {pfad} mit Status {status}.")
        try:
            if len(inhalt) > MAX_ANTWORT:
                raise ValueError
            daten = json.loads(inhalt)
            if not isinstance(daten, dict):
                raise ValueError
        except ValueError:
            raise Abbruch(f"Die Antwort auf {pfad} ist kein lesbares JSON.") from None
        return daten


def lies_werte(gateway, typ, mehrere):
    """Alle Werte eines Gerätetyps, benannt wie im Gateway, zum Beispiel "hc1.seltemp"."""
    daten = gateway.lies(f"/api/{typ}/entities")
    if mehrere:
        # /entities liefert nur das erste Gerät eines Typs. /values nennt die Kreise aller Geräte,
        # die fehlenden werden einzeln geholt.
        da = {t.group(1).lower() for t in map(KREIS.match, daten) if t}
        for kreis, werte in gateway.lies(f"/api/{typ}/values").items():
            if isinstance(werte, dict) and kreis in KREISE and kreis not in da:
                for name, e in gateway.lies(f"/api/{typ}/{kreis}/entities").items():
                    daten[f"{kreis}.{name}"] = e
    return daten


def beschreibe(name, e):
    wert = e.get("value")
    text = "-" if wert is None or wert == "" else str(wert)
    if e.get("uom") and text != "-":
        text += f" {e['uom']}"
    zeile = f"  {name}: {text}  ({e.get('fullname', name)})"
    if e.get("writeable"):
        if isinstance(e.get("enum"), list):
            zeile += f"  Auswahl: {', '.join(map(str, e['enum']))}"
        elif e.get("min") is not None and e.get("max") is not None:
            zeile += f"  Bereich: {e['min']} bis {e['max']}"
        else:
            zeile += f"  Typ: {e.get('type', '?')}"
    return zeile


def bericht(gateway):
    """Fragt das Gateway ab und liefert den Bericht als Zeilen."""
    info = gateway.lies(SYSTEM)
    geraete = info.get("devices")
    if not isinstance(geraete, list):
        raise Abbruch("Diese Firmware ist zu alt, nötig ist 3.7 oder neuer.")
    geraete = [g for g in geraete if isinstance(g, dict)]
    # Nur einzelne Felder übernehmen: system/info enthält auch Netzwerkname, Adressen und MQTT-Daten.
    system, einst, bus = ({} if not isinstance(info.get(k), dict) else info[k] for k in ("system", "settings", "bus"))
    zeilen = [
        "== Gateway ==",
        f"  Firmware: {system.get('version', '?')}",
        f"  Nur-Lese-Modus: {einst.get('readonlyMode', '?')}",
        f"  Bus: {bus.get('busStatus', '?')}, Protokoll {bus.get('busProtocol', '?')}",
        "",
        "== Geräte am Bus ==",
    ]
    for g in geraete:
        zeilen.append(f"  {g.get('type', '?')}: {g.get('name', '?')}  (Adresse {g.get('deviceID', '?')}, "
                      f"Produkt {g.get('productID', '?')}, Version {g.get('version', '?')})")

    vorhanden = [g.get("type") for g in geraete]
    urlaub = []
    for typ in (t for t in GERAETE if t in vorhanden):
        try:
            daten = lies_werte(gateway, typ, vorhanden.count(typ) > 1)
        except Abbruch as fehler:  # ein Gerät ohne Werte soll den Rest nicht verhindern
            zeilen += ["", f"== {typ} ==", f"  {fehler}"]
            continue
        gruppen = {}
        for name, e in daten.items():
            if isinstance(e, dict):
                treffer = KREIS.match(name)
                gruppen.setdefault(treffer.group(1).lower() if treffer else "", []).append((name, e))
                if URLAUB.search(f"{name} {e.get('fullname', '')}"):
                    urlaub.append((typ, name, e))
        for kreis in sorted(gruppen):
            werte = gruppen[kreis]
            aenderbar = [w for w in werte if w[1].get("writeable")]
            zeilen += ["", f"== {typ} {kreis or 'allgemein'}: {len(werte)} Werte, davon {len(aenderbar)} änderbar =="]
            for titel, liste in (("änderbar", aenderbar), ("nur lesbar", [w for w in werte if not w[1].get("writeable")])):
                if liste:
                    zeilen.append(f" {titel}:")
                    zeilen += [beschreibe(n, e) for n, e in liste]

    zeilen += ["", "== Urlaub und Abwesenheit =="]
    zeilen += [f"  {typ}{beschreibe(n, e)}  [{'änderbar' if e.get('writeable') else 'nur lesbar'}]" for typ, n, e in urlaub]
    if not urlaub:
        zeilen.append("  Das Gateway meldet dafür keine Werte.")
    return zeilen


def bereinige(text, geheim):
    for wert in geheim:
        text = text.replace(wert, "***")
    return text


def main(argumente):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if argumente == ["--pfade"]:
        print("\n".join(["Nur GET, höchstens diese Pfade (abgefragt wird nur, was die Anlage hat):", *sorted(ERLAUBT)]))
        return 0
    if argumente:
        print("Unbekannter Aufruf. Möglich ist nur --pfade.")
        return 2
    try:
        host, key = lies_zugang(ORDNER / ".env")
        text = bereinige("\n".join(bericht(Gateway(host, key))), (key, host, host.split(":")[0]))
    except Abbruch as fehler:
        print(f"Abgebrochen: {fehler}")
        return 1
    except Exception as fehler:  # kein Traceback, er könnte Zugangsdaten zeigen
        print(f"Abgebrochen: Unerwarteter Fehler ({type(fehler).__name__}).")
        return 1
    print(text)
    (ORDNER / "letzter_lauf.log").write_text(text + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
