"""Update vorbereiten: firmware.bin + signierte stand.txt nach ../freigabe/<version>/ legen.

  python3 freigeben.py [--firmware datei] [--ziel ordner] [--basis url]
Danach beide Dateien als GitHub-Freigabe v<version> hochladen (stand.txt der neuesten Freigabe holen sich die Geraete).
"""
import argparse, hashlib, os, re, shutil, subprocess
HIER = os.path.dirname(os.path.abspath(__file__)); OBEN = os.path.join(HIER, "..")
# Pfad zum privaten Schluessel: Umgebungsvariable LOTTO_KEY oder Datei werkzeug/schluesselpfad.txt (nicht im Repo)
_p = os.path.join(HIER, "schluesselpfad.txt")
KEY = os.path.expanduser(os.environ.get("LOTTO_KEY") or (open(_p).read().strip() if os.path.exists(_p) else ""))
if not os.path.exists(KEY): raise SystemExit("Schluessel nicht gefunden (LOTTO_KEY oder werkzeug/schluesselpfad.txt)")
a = argparse.ArgumentParser(); a.add_argument("--firmware", default=OBEN + "/.pio/build/ESP32-2432S028R/firmware.bin")
a.add_argument("--kopf", default=OBEN + "/src/ticket_version.h"); a.add_argument("--ziel"); a.add_argument("--basis"); a = a.parse_args()
k = open(a.kopf).read(); w = lambda n: re.search(r'#define %s\s+"?([^"\s]+)' % n, k).group(1)
v, b, p = w("TICKET_VERSION"), int(w("TICKET_BUILD")), w("TICKET_PRODUKT")
x = [int(i) for i in v.split(".")]; assert b == x[0] * 10000 + x[1] * 100 + x[2], "TICKET_BUILD passt nicht zur Version"
d = open(a.firmware, "rb").read(); assert len(d) <= 0x1E0000 and d[0] == 0xE9, "Firmware zu gross/ungueltig"
assert ("v" + v).encode() in d, "Firmware ist nicht mit dieser Version gebaut"
ziel = a.ziel or os.path.join(HIER, "..", "freigabe", v); os.makedirs(ziel, exist_ok=True)
basis = a.basis or "https://github.com/artetremo-cell/yingas-lotto-ticket/releases/download/v" + v
z = "YLT1 %s %d %d %s %s/firmware.bin" % (p, b, len(d), hashlib.sha256(d).hexdigest(), basis)
sig = subprocess.run(["openssl", "dgst", "-sha256", "-sign", KEY], input=z.encode(), stdout=subprocess.PIPE, check=True).stdout
shutil.copy(a.firmware, ziel + "/firmware.bin"); open(ziel + "/stand.txt", "w").write(z + "\n" + sig.hex() + "\n"); print(ziel, z)
# Komplettdatei fuer neue Geraete (alles in einem, ab Adresse 0)
import glob
teile = {0x1000: "bootloader.bin", 0x8000: "partitions.bin", 0x10000: "firmware.bin"}; bau = os.path.dirname(a.firmware)
if all(os.path.exists(os.path.join(bau, t)) for t in teile.values()):
    k = bytearray(b"\xff" * (0x10000 + len(d)))
    for adr, t in teile.items(): x = open(os.path.join(bau, t), "rb").read(); k[adr:adr + len(x)] = x
    app0 = glob.glob(os.path.expanduser("~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"))
    if app0: x = open(app0[0], "rb").read(); k[0xE000:0xE000 + len(x)] = x
    open(ziel + "/yingas-lotto-ticket-komplett.bin", "wb").write(k)
