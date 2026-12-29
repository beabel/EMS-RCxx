"""Prüft gateway_auslesen.py gegen ein nachgebautes Gateway auf diesem PC, ohne die echte .env.

Aufruf:  py -m unittest test_gateway_auslesen
"""

import json
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

import gateway_auslesen as ga

KEY = "geheimer-testkey-123"
INFO = {
    "system": {"version": "3.10.0"},
    "network": {"ssid": "MeinNetz", "hostname": "ems"},
    "settings": {"readonlyMode": False},
    "bus": {"busStatus": "connected"},
    "devices": [{"type": "thermostat", "name": "RC35", "deviceID": "0x10", "productID": 86},
                {"type": "gateway", "name": "KM200"},
                {"type": "solar", "name": "SM10"}],
}
THERMOSTAT = {
    "hc1.seltemp": {"fullname": "gewählte Temperatur", "value": 21, "uom": "°C", "type": "number", "min": 5, "max": 30, "writeable": True},
    "hc2.mode": {"fullname": "Modus", "value": "auto", "type": "enum", "enum": ["night", "auto"], "writeable": True},
    "hc1.holidays": {"fullname": "Feiertage", "value": "", "type": "string", "writeable": True},
    "errorcode": {"fullname": "Fehler", "value": KEY, "type": "string", "writeable": False},
}


class TestAuslesen(unittest.TestCase):
    def setUp(self):
        self.anfragen = []
        self.antworten = {ga.SYSTEM: (200, INFO), "/api/thermostat/entities": (200, THERMOSTAT)}
        test = self

        class Handler(BaseHTTPRequestHandler):
            def antworte(self):
                test.anfragen.append((self.command, self.path))
                status, daten = test.antworten.get(self.path, (404, {}))
                if self.headers.get("Authorization") != f"Bearer {KEY}":
                    status = 401
                self.send_response(status)
                if status == 302:
                    self.send_header("Location", "/api/system/restart")
                self.end_headers()
                self.wfile.write(json.dumps(daten).encode())

            do_GET = do_POST = do_PUT = do_DELETE = antworte

            def log_message(self, *args):
                pass

        self.server = HTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.host = f"127.0.0.1:{self.server.server_port}"

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()

    def gateway(self, key=KEY):
        return ga.Gateway(self.host, key, pause=0)

    def test_bericht_nur_mit_erlaubten_abfragen(self):
        text = "\n".join(ga.bericht(self.gateway()))
        self.assertEqual(self.anfragen, [("GET", ga.SYSTEM), ("GET", "/api/thermostat/entities"), ("GET", "/api/solar/entities")])
        for erwartet in ("3.10.0", "RC35", "thermostat hc1: 2 Werte, davon 2 änderbar", "Bereich: 5 bis 30", "night, auto", "hc1.holidays"):
            self.assertIn(erwartet, text)
        self.assertNotIn("MeinNetz", text)
        self.assertNotIn(KEY, ga.bereinige(text, (KEY, self.host)))

    def test_mehrere_geraete_eines_typs(self):
        info = dict(INFO, devices=[{"type": "mixer"}, {"type": "mixer"}])
        wert = {"fullname": "Pumpe", "value": 1, "writeable": False}
        self.antworten = {ga.SYSTEM: (200, info), "/api/mixer/entities": (200, {"hc1.pumpstatus": wert}),
                          "/api/mixer/values": (200, {"hc1": {"pumpstatus": 1}, "hc2": {"pumpstatus": 1}, "../x": {}}),
                          "/api/mixer/hc2/entities": (200, {"pumpstatus": wert})}
        text = "\n".join(ga.bericht(self.gateway()))
        self.assertIn("hc1.pumpstatus", text)
        self.assertIn("hc2.pumpstatus", text)
        self.assertEqual([p for _, p in self.anfragen], list(self.antworten))

    def test_gefaehrliche_pfade_gehen_nicht_ins_netz(self):
        for pfad in ("/api/system/restart", "/api/system/format", "/api?device=thermostat&cmd=mode&data=0", "/api/custom/test_x",
                     "/api/thermostat/seltemp", "/api/thermostat/hc1/seltemp/21", "/api/thermostat/entities?data=1",
                     "/api/system/info/", "/api/Thermostat/entities", "/api/thermostat/../system/restart", "", "/"):
            with self.assertRaises(ga.Abbruch):
                self.gateway().lies(pfad)
        self.assertEqual(self.anfragen, [])

    def test_weiterleitung_wird_nicht_verfolgt(self):
        self.antworten[ga.SYSTEM] = (302, {})
        with self.assertRaises(ga.Abbruch):
            self.gateway().lies(ga.SYSTEM)
        self.assertEqual(self.anfragen, [("GET", ga.SYSTEM)])

    def test_beschaeftigt_nur_ein_neuer_versuch(self):
        self.antworten[ga.SYSTEM] = (429, {})
        with self.assertRaises(ga.Abbruch):
            self.gateway().lies(ga.SYSTEM)
        self.assertEqual(len(self.anfragen), 2)

    def test_fehler_verraten_keine_zugangsdaten(self):
        falsch = "falscher-key-987"
        faelle = [lambda: self.gateway(falsch).lies(ga.SYSTEM), lambda: ga.Gateway("127.0.0.1:1", falsch, 0).lies(ga.SYSTEM)]
        for fall in faelle:
            with self.assertRaises(ga.Abbruch) as f:
                fall()
            self.assertNotIn(falsch, str(f.exception))
            self.assertNotIn("127.0.0.1", str(f.exception))

    def test_env(self):
        with tempfile.TemporaryDirectory() as ordner:
            datei = Path(ordner) / ".env"
            with self.assertRaises(ga.Abbruch):
                ga.lies_zugang(datei)
            datei.write_text('\ufeff# Kommentar\nGATEWAY_HOST = http://10.0.0.5/\nGATEWAY_API_KEY="a=b"\n', encoding="utf-8")
            self.assertEqual(ga.lies_zugang(datei), ("10.0.0.5", "a=b"))
            for host in ("10.0.0.5/api/system/restart", "user@10.0.0.5", ""):
                datei.write_text(f"GATEWAY_HOST={host}\nGATEWAY_API_KEY=x\n", encoding="utf-8")
                with self.assertRaises(ga.Abbruch):
                    ga.lies_zugang(datei)


if __name__ == "__main__":
    unittest.main()
