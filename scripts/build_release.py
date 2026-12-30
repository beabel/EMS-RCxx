"""Legt die Dateien für einen Release aus den fertigen Builds bereit: python scripts/build_release.py

Vorher alle drei Boards bauen. Ergebnis in .pio/release/: je Board eine .bin mit .md5 für Updates, eine -full.bin
für die erste Installation per USB (ab Adresse 0x0, setzt die Einstellungen zurück), dazu firmware.json und licenses.zip.
firmware.json liest das Display, um Updates zu finden. Das Skript lädt nichts hoch.
"""

import datetime
import hashlib
import json
import os
import re
import shutil
import sys
import zipfile
from pathlib import Path

# PlatformIO-Umgebung -> Name des Boards wie in src/app/firmware_check.cpp
BOARDS = {
    "esp32-2432S028": "ESP32-2432S028",
    "esp32-8048S050C": "ESP32-8048S050C",
    "es3r50t": "ES3R50T",
}
# Wo der Bootloader liegt: beim ESP32 anders als beim ESP32-S3
BOOTLOADER = {"esp32-2432S028": 0x1000, "esp32-8048S050C": 0x0, "es3r50t": 0x0}
LICENSES = ["LICENSE", "THIRD_PARTY_LICENSES.md", "THIRD_PARTY_LICENSES.en.md", "licenses", "src/ui/fonts/OFL.txt"]


def full_image(folder, env, firmware):
    """Alles, was beim ersten Mal auf das Board gehört, in einer Datei. Lücken bleiben gelöscht (0xFF)."""
    core = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
    boot_app0 = core / "packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
    image = bytearray()
    for offset, data in (
        (BOOTLOADER[env], (folder / "bootloader.bin").read_bytes()),
        (0x8000, (folder / "partitions.bin").read_bytes()),
        (0xE000, boot_app0.read_bytes()),
        (0x10000, firmware),
    ):
        if len(image) > offset:
            sys.exit(f"Fehler: Teile für {env} überlappen bei 0x{offset:x}")
        image += b"\xff" * (offset - len(image)) + data
    return bytes(image)


def build(root, date):
    version = re.search(r'^#define APP_VERSION "([0-9A-Za-z.+-]+)"', (root / "src/version.h").read_text(encoding="utf-8"), re.M)[1]
    output = root / ".pio" / "release"
    shutil.rmtree(output, ignore_errors=True)
    output.mkdir(parents=True)
    files = {}
    for env, board in BOARDS.items():
        source = root / ".pio" / "build" / env / "firmware.bin"
        if not source.exists():
            sys.exit(f"Fehler: {source} fehlt, erst bauen mit: pio run -e {env}")
        data = source.read_bytes()
        # Schützt vor alten oder vertauschten Builds
        if f"<EMS-RCxx:{board}>".encode() not in data:
            sys.exit(f"Fehler: {source} ist keine Firmware für {board}")
        if version.encode() + b"\0" not in data:
            sys.exit(f"Fehler: {source} hat nicht die Version {version}, bitte neu bauen")
        name = f"EMS-RCxx-{version.replace('.', '_')}-{board}.bin"
        md5 = hashlib.md5(data).hexdigest()
        (output / name).write_bytes(data)
        (output / name).with_suffix(".md5").write_text(md5 + "\n", encoding="ascii")
        (output / name).with_name(Path(name).stem + "-full.bin").write_bytes(full_image(source.parent, env, data))
        files[board] = {"file": name, "size": len(data), "md5": md5}
    # Lizenztexte der verwendeten Bibliotheken gehören zu jeder weitergegebenen Firmware
    with zipfile.ZipFile(output / "licenses.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        for path in LICENSES:
            source = root / path
            if not source.exists():
                sys.exit(f"Fehler: {path} fehlt")
            for file in sorted(source.rglob("*")) if source.is_dir() else [source]:
                if file.is_file():
                    archive.write(file, file.relative_to(root))
    manifest = {"version": version, "date": date, "files": files}
    (output / "firmware.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return output, version


if __name__ == "__main__":
    folder, built = build(Path(__file__).resolve().parent.parent, datetime.date.today().isoformat())
    print(f"Version {built} liegt in {folder}")
    print('Tag für den Release: "dev" (Vorabversion)' if "-" in built else f'Tag für den Release: "v{built}"')
