"""Erzeugt die Bilder der Anleitung in website/: python scripts/build_guide_images.py

Vorher bauen: pio run -e simulator_320x240 -e simulator_800x480. Braucht Pillow. Alle Werte sind erfunden.
Die Bilder der Weboberfläche (web_*.png) stammen aus simulator_web und werden von Hand aufgenommen.
"""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SCRIPTS = ROOT / "lib_standalone/simulator/scripts"
NAMES = {"de": ("Erdgeschoss", "Obergeschoss", "Bad"), "en": ("Ground floor", "Upstairs", "Bathroom")}


def play(size, script, output, *options):
    program = ROOT / f".pio/build/simulator_{size}/program"
    result = subprocess.run([program, *options, "--script", script, "--out", output],
                            env={**os.environ, "SDL_VIDEODRIVER": "dummy"}, capture_output=True, text=True)
    if result.returncode:
        sys.exit(f"Fehler in {script}:\n{result.stdout}")


for language, names in NAMES.items():
    target = ROOT / "website" / language / "img"
    target.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        large = Path(folder) / "gross.txt"
        large.write_text("".join(f"name {i} {name}\n" for i, name in enumerate(names, 1))
                         + (SCRIPTS / "anleitung_gross.txt").read_text(encoding="utf-8"), encoding="utf-8")
        play("320x240", SCRIPTS / "anleitung.txt", folder, "--plant", "-1", "--lang", language)
        play("320x240", SCRIPTS / "anleitung_einrichtung.txt", folder, "--new", "--lang", language)
        play("320x240", SCRIPTS / "anleitung_extras.txt", folder, "--plant", "2", "--lang", language)
        play("320x240", SCRIPTS / "sprache.txt", folder, "--new")
        play("800x480", large, folder, "--plant", "-1", "--lang", language)
        for picture in Path(folder).glob("*.ppm"):
            if picture.stem not in ("sprache_einrichtung", "sprache_wechsel"):
                Image.open(picture).save(target / f"{picture.stem}.png", optimize=True)
    print(f"{language}: {len(list(target.glob('*.png')))} Bilder in {target.relative_to(ROOT)}")
