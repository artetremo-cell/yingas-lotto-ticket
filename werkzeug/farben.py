"""Faerbt die NerdMiner-Bildschirme dunkel um (Wunsch: Gelb -> dunkles Blau, Hellblau -> sanftes Dunkelgrau,
Schrift hellgrau statt weiss). Schreibt *_dunkel.h neben die Originale, die Originale bleiben unveraendert.

  python3 farben.py            Header erzeugen + Vorschau nach /tmp/.../vorschau.png (Pfad 2. Argument)
"""
import colorsys, sys
from collections import deque
from bilder import lies, rgb, v565

MEDIA = "../src/media/"
DATEIEN = ["images_320_170.h", "images_bottom_320_70.h"]

BLAU = (24, 46, 92)        # statt Gelb (Flaeche)
BLAU_LOGO = (70, 105, 170)  # Gelb als Schrift/Logo auf Schwarz (sonst unlesbar)
GRAU = (52, 55, 60)        # statt Hellblau (Flaeche)
GRAU_LOGO = (150, 155, 160)  # Hellblau als Schrift/Logo auf Schwarz
TEXT = (170, 170, 170)     # Schrift hellgrau
HELL_FAKTOR = 170 / 255    # Weiss/Grau-Toene werden so abgedunkelt
ROT_FAKTOR = 0.6           # Rot (Global-/Preis-Bildschirm) nur abdunkeln
FLAECHE = 2500             # Farbfeld ab so vielen Pixeln = Flaeche, darunter = Schrift/Logo


def klasse(p):
    r, g, b = [x / 255 for x in p]
    h, s, v = colorsys.rgb_to_hsv(r, g, b)
    if s < 0.35 or v < 0.30: return None   # dunkle Pixel = Schwarz bzw. Schrift
    h *= 360
    if 30 <= h < 100: return "gelb"
    if 160 <= h < 215: return "cyan"
    if h < 20 or h >= 330: return "rot"
    return None


def komponenten(maske, w, hgt):
    """Zusammenhaengende Bereiche einer Maske -> (id je Pixel, Groesse je id)."""
    ids = [-1] * (w * hgt); groessen = []
    for start in range(w * hgt):
        if not maske[start] or ids[start] >= 0: continue
        n = len(groessen); ids[start] = n; q = deque([start]); g = 0
        while q:
            i = q.popleft(); g += 1; x, y = i % w, i // w
            for nx, ny in ((x+1, y), (x-1, y), (x, y+1), (x, y-1)):
                if 0 <= nx < w and 0 <= ny < hgt:
                    j = ny * w + nx
                    if maske[j] and ids[j] < 0: ids[j] = n; q.append(j)
        groessen.append(g)
    return ids, groessen


def mische(t, a, b): return tuple(int(round(t * x + (1 - t) * y)) for x, y in zip(a, b))


def umfaerben(werte, w=320):
    hgt = len(werte) // w
    px = [rgb(v) for v in werte]
    kl = [klasse(p) for p in px]
    val = [max(p) for p in px]
    # Farbflaechen gross oder klein (Logo/Schrift)?
    farbig = [k in ("gelb", "cyan") for k in kl]
    fid, fgr = komponenten(farbig, w, hgt)
    # Referenzhelligkeit je Klasse (fuer Schattierung)
    ref = {}
    for k in ("gelb", "cyan", "rot"):
        vs = sorted(val[i] for i in range(len(px)) if kl[i] == k)
        ref[k] = vs[int(len(vs) * 0.95)] if vs else 255
    # dunkle Schrift auf Farbflaeche: kleine dunkle Bereiche, deren Rand ueberwiegend Gelb/Cyan ist
    dunkel = [val[i] < 77 and kl[i] is None for i in range(len(px))]
    did, dgr = komponenten(dunkel, w, hgt)
    randfarbig = [0] * len(dgr); randalle = [0] * len(dgr); randgelb = [0] * len(dgr)
    for i in range(len(px)):
        if dunkel[i]: continue
        x, y = i % w, i // w
        gesehen = set()
        for nx, ny in ((x+1, y), (x-1, y), (x, y+1), (x, y-1)):
            if 0 <= nx < w and 0 <= ny < hgt:
                d = did[ny * w + nx]
                if d >= 0 and d not in gesehen:
                    gesehen.add(d); randalle[d] += 1
                    if kl[i] in ("gelb", "cyan") or val[i] < 200 and kl[i] is not None: randfarbig[d] += 1
                    if kl[i] == "gelb": randgelb[d] += 1
    textid = {d for d in range(len(dgr)) if dgr[d] < 1500 and randalle[d] and randfarbig[d] / randalle[d] > 0.6}
    istext = [did[i] in textid for i in range(len(px))]
    # Naehe zu dunkler Schrift (3 px) fuer Kanten- und Schein-Pixel; merkt sich die Flaechenfarbe drumherum
    nahtext = [None] * len(px)
    for i in range(len(px)):
        if istext[i]:
            d = did[i]; fl = BLAU if randgelb[d] * 2 > randfarbig[d] else GRAU
            x, y = i % w, i // w
            for dy in range(-3, 4):
                for dx in range(-3, 4):
                    if 0 <= x+dx < w and 0 <= y+dy < hgt: nahtext[(y+dy) * w + x+dx] = fl
    aus = []
    for i, p in enumerate(px):
        k = kl[i]
        if istext[i]:
            # ganz dunkle Pixel -> Schriftfarbe; schwach gefaerbte Kante -> Uebergang
            aus.append(TEXT)
        elif nahtext[i] and k is None:
            # weisser Schein/Kante um dunkle Schrift: hell -> Flaechenfarbe, dunkel -> Schriftfarbe
            t = min(1.0, max(0.0, (val[i] - 70) / 120))
            aus.append(mische(t, nahtext[i], TEXT))
        elif k in ("gelb", "cyan"):
            gross = fgr[fid[i]] >= FLAECHE
            ziel = {("gelb", True): BLAU, ("gelb", False): BLAU_LOGO,
                    ("cyan", True): GRAU, ("cyan", False): GRAU_LOGO}[(k, gross)]
            r = ref[k]
            if True:   # lokale Flaechenhelligkeit: Verlauf wird glatt, sonst entstehen Kaesten um die Schrift
                x, y = i % w, i // w
                r = max([val[(y+dy) * w + x+dx] for dy in range(-4, 5) for dx in range(-4, 5)
                         if 0 <= x+dx < w and 0 <= y+dy < hgt and kl[(y+dy) * w + x+dx] == k] or [r])
            t = min(1.0, val[i] / r)
            unten = TEXT if nahtext[i] else (0, 0, 0)
            aus.append(mische(t, ziel, unten))
        elif k == "rot":
            aus.append(tuple(int(c * ROT_FAKTOR) for c in p))
        else:
            # unbunt (Schwarz, Weiss, Grau) oder sonstige Toene: nur abdunkeln, Weiss -> Hellgrau
            aus.append(tuple(int(c * HELL_FAKTOR) for c in p))
    return [v565(*c) for c in aus], aus


def schreibe(pfad_ein, pfad_aus, vorschau):
    s, bilder = lies(pfad_ein)
    teile = []; pos = 0
    for name, (a, e, groesse, werte) in sorted(bilder.items(), key=lambda x: x[1][0]):
        neu, farben = umfaerben(werte)
        vorschau.append((name, farben))
        zeilen = [", ".join("0x%04X" % v for v in neu[j:j+16]) + "," for j in range(0, len(neu), 16)]
        teile.append(s[pos:a]); teile.append("const unsigned short %s[%s] PROGMEM ={\n%s\n};" % (name, groesse, "\n".join(zeilen)))
        pos = e
    teile.append(s[pos:])
    open(pfad_aus, "w").write("// Automatisch erzeugt von werkzeug/farben.py aus %s - nicht von Hand aendern\n" % pfad_ein.split("/")[-1] + "".join(teile))


if __name__ == "__main__":
    from PIL import Image
    vorschau = []
    for d in DATEIEN:
        schreibe(MEDIA + d, MEDIA + d.replace(".h", "_dunkel.h"), vorschau)
    zeige = [v for v in vorschau if v[0] in ("MinerScreen", "minerClockScreen", "globalHashScreen", "priceScreen", "bottonPoolScreen", "bottonPoolScreen_g")]
    H = sum(len(f) // 320 + 5 for _, f in zeige)
    o = Image.new("RGB", (320, H), (255, 0, 255)); y = 0
    for _, f in zeige:
        im = Image.new("RGB", (320, len(f) // 320)); im.putdata(f); o.paste(im, (0, y)); y += im.height + 5
    o.save(sys.argv[1] if len(sys.argv) > 1 else "vorschau.png")
    print("fertig")
