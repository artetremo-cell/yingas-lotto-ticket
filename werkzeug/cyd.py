#!/usr/bin/env python3
"""CYD (BTC-Miner) über USB fernsteuern (nur Python-Standardbibliothek + Pillow).

  cyd.py dienst                 hält die Schnittstelle offen (im Hintergrund starten), Ausgaben -> cyd.log
  cyd.py bild [datei.png]       Bildschirmfoto holen
  cyd.py tipp X Y [X Y ...]     auf den Bildschirm tippen (mehrere nacheinander)
  cyd.py zieh X Y DX DY         ziehen (scrollen)
  cyd.py befehl "info"          beliebigen Befehl schicken, Antwort zeigen
  cyd.py stopp                  Dienst beenden (z. B. vor dem Hochladen)
"""
import os, sys, termios, time, select, socket

PORT = os.environ.get("CYD_PORT", "/dev/ttyUSB0")
HIER = os.path.dirname(os.path.abspath(__file__))
SOCK = os.path.join(HIER, ".cyd.sock")
LOG = os.path.join(HIER, "cyd.log")


def oeffnen():
    fd = os.open(PORT, os.O_RDWR | os.O_NOCTTY)
    a = termios.tcgetattr(fd)
    a[0] = 0; a[1] = 0; a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL; a[3] = 0
    a[4] = a[5] = termios.B115200
    a[6][termios.VMIN] = 0; a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, a)
    return fd


def dienst():
    if os.path.exists(SOCK): os.unlink(SOCK)
    fd = oeffnen()
    log = open(LOG, "ab", buffering=0)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); srv.bind(SOCK); srv.listen(2)
    puf = b""
    while True:
        r, _, _ = select.select([fd, srv], [], [], 0.2)
        if fd in r:
            d = os.read(fd, 8192)
            if d: log.write(d)
        if srv in r:
            c, _ = srv.accept()
            befehl = c.recv(1024).decode().strip()
            if befehl == "stopp":
                c.sendall(b"ok\n"); c.close(); break
            termios.tcflush(fd, termios.TCIFLUSH)
            os.write(fd, (befehl + "\n").encode())
            antwort = b""; ende = time.time() + (15 if befehl == "bild" else float(os.environ.get("CYD_WARTE", "0.6")))
            while time.time() < ende:
                rr, _, _ = select.select([fd], [], [], 0.05)
                if rr:
                    d = os.read(fd, 65536); antwort += d
                    if befehl == "bild" and antwort.rstrip().endswith(b"ENDE"): break
            if befehl != "bild": log.write(antwort)
            c.sendall(antwort); c.close()
    os.unlink(SOCK)


def senden(befehl):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); s.connect(SOCK); s.sendall(befehl.encode())
    d = b""
    while True:
        x = s.recv(65536)
        if not x: break
        d += x
    return d


def bild(ziel):
    from PIL import Image
    d = senden("bild")
    i = d.find(b"BILD565 ")
    kopf = d[i:d.index(b"\n", i)].split(); w, h = int(kopf[1]), int(kopf[2])
    p = d.index(b"\n", i) + 1
    px = d[p:p + w * h * 2]
    if len(px) < w * h * 2: print("unvollständig", len(px)); return 1
    rgb = bytearray()
    for k in range(0, len(px), 2):
        v = (px[k] << 8) | px[k + 1]          # ILI9341 liefert RGB565 big-endian
        rgb += bytes(((v >> 8) & 0xF8, (v >> 3) & 0xFC, (v << 3) & 0xF8))
    Image.frombytes("RGB", (w, h), bytes(rgb)).resize((w * 2, h * 2), Image.NEAREST).save(ziel)
    print(ziel)

def main():
    a = sys.argv[1:]
    if not a: print(__doc__); return 1
    if a[0] == "dienst": dienst()
    elif a[0] == "bild": return bild(a[1] if len(a) > 1 else "cyd.png")
    elif a[0] == "tipp":
        for i in range(1, len(a), 2):
            sys.stdout.write(senden(f"tipp {a[i]} {a[i+1]}").decode(errors="replace")); time.sleep(0.35)
    elif a[0] == "zieh": sys.stdout.write(senden("zieh " + " ".join(a[1:5])).decode(errors="replace")); time.sleep(0.7)
    elif a[0] == "befehl": sys.stdout.write(senden(a[1]).decode(errors="replace"))
    elif a[0] == "stopp":
        if os.path.exists(SOCK):
            try: senden("stopp")
            except OSError: os.unlink(SOCK)
    else: print(__doc__)


if __name__ == "__main__":
    sys.exit(main() or 0)
