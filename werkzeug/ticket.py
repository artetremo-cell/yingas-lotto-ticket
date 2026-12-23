"""Baut die Bildschirme von "Yingas Lotto Ticket": Ticket statt NerdMiner-Logo, Beschriftungen in Schreibschrift, Weiss -> Gold.

Ausgangsbilder: basis/*_dunkel.h (Ergebnis von farben.py).  Aufruf: python3 ticket.py [vorschau.png]
"""
import sys
from PIL import Image, ImageDraw, ImageFont
from bilder import lies, rgb, v565

MEDIA = "../src/media/"
F = 6                                        # Ticket gross zeichnen, dann weich verkleinern
GOLD, GOLD_D, DUNKEL = (196, 152, 62), (120, 90, 34), (24, 20, 12)
GRAU, BLAU = rgb(0x31C7), rgb(0x196B)        # = CYD_GRAU / CYD_BLAU in der Firmware
BAND = (15, 25, 42)


def schrift(g): return ImageFont.truetype("schrift/OleoScript-Bold.ttf", g)


def ticket(w=108, h=54):
    im = Image.new("RGBA", (w * F, h * F), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, w * F - 1, h * F - 1), 4 * F, fill=GOLD)
    d.rounded_rectangle((3 * F, 3 * F, (w - 3) * F, (h - 3) * F), 2 * F, outline=GOLD_D, width=F)
    for y in range(9, h - 4, 9):             # Abrisskante links und rechts
        for x in (0, w): d.ellipse(((x - 2.2) * F, (y - 2.2) * F, (x + 2.2) * F, (y + 2.2) * F), fill=(0, 0, 0, 0))
    d.text((w * F / 2, 17 * F), "Yingas", font=schrift(25 * F), fill=DUNKEL, anchor="mm")
    d.text((w * F / 2, 39 * F), "Lotto Ticket", font=schrift(18 * F), fill=DUNKEL, anchor="mm")
    return im


def logo(w=121, h=86):
    im = Image.new("RGB", (w * F, h * F)); t = ticket().rotate(3, expand=True, resample=Image.BICUBIC)
    im.paste(t, ((im.width - t.width) // 2 + F, 3 * F), t)
    im = im.resize((w, h), Image.LANCZOS)
    ImageDraw.Draw(im).text((w / 2 + 1, 77), "powered by NerdMiner", font=schrift(12), fill=GOLD, anchor="ms")
    return im


def weg(im, x0, y0, x1, y1):
    """Alte Schrift entfernen: jede Zeile zwischen den Raendern links/rechts ueberblenden."""
    p = im.load()
    for y in range(y0, y1 + 1):
        a, b = p[x0 - 1, y], p[min(x1 + 1, 319), y]
        for x in range(x0, x1 + 1):
            t = (x - x0) / max(1, x1 - x0); p[x, y] = tuple(round(u + (v - u) * t) for u, v in zip(a, b))


def dunkler(im, x0, y0, x1, y1, grenze=16, ziel=(6, 6, 6)):
    """Schrift ueber der Weltkarte entfernen: helle Punkte abdunkeln."""
    p = im.load()
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            if max(p[x, y]) > grenze: p[x, y] = ziel


def symbol(im, x0, y0, x1, y1):
    """Schwarze Symbole auf grauem Reiter -> Gold."""
    p = im.load(); g = max(p[x0, y0])
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            t = max(0, min(1, 1 - max(p[x, y]) / g)); p[x, y] = tuple(round(u + (v - u) * t) for u, v in zip(p[x0, y0], GOLD))


def vergolden(im):
    """Alles Helle ohne Farbe (Linien, Rahmen, QR-Hintergrund) -> Gold."""
    p = im.load()
    for y in range(im.height):
        for x in range(320):
            c = p[x, y]; v = max(c)
            if v > 95 and v - min(c) < 0.2 * v: p[x, y] = tuple(min(255, round(g * v / 170)) for g in GOLD)


def text(im, x, y, s, g, anker="ls", farbe=GOLD): ImageDraw.Draw(im).text((x, y), s, font=schrift(g), fill=farbe, anchor=anker)


def qr(im):
    """QR-Code, mit dem sich das Handy direkt mit dem Einrichtungs-WLAN verbindet."""
    import segno
    m = [list(z) for z in segno.make("WIFI:T:WPA;S:YingasLottoMiner;P:FindeDeinGlueck;;", error="l", micro=False).matrix]; n = len(m); g = 3; r = n * g + 6 * g
    x0, y0 = 250 - r // 2, 82 - r // 2; d = ImageDraw.Draw(im)
    im.paste((0, 0, 0), (190, 26, 303, 141)); d.rounded_rectangle((x0, y0, x0 + r - 1, y0 + r - 1), 6, fill=GOLD)
    for y in range(n):
        for x in range(n):
            if m[y][x]: d.rectangle((x0 + (x + 3) * g, y0 + (y + 3) * g, x0 + (x + 4) * g - 1, y0 + (y + 4) * g - 1), fill=(0, 0, 0))


def umbau(name, im):
    if name == "MinerScreen":
        im.paste((0, 0, 0), (119, 18, 182, 98)); im.paste((0, 0, 0), (270, 33, 312, 56)); weg(im, 207, 108, 222, 124)
        weg(im, 132, 141, 164, 159); weg(im, 270, 139, 316, 163); symbol(im, 288, 1, 317, 15)
        p = im.load()                         # Wecker
        for y in range(105, 124):
            for x in range(152, 170): v = max(p[x, y]); p[x, y] = tuple(min(g, round(g * v / 75)) for g in GOLD)
    elif name in ("minerClockScreen", "priceScreen"):
        weg(im, 99, 145, 132, 162); weg(im, 262, 140, 314, 163); symbol(im, 283, 3, 318, 19)
        if name == "minerClockScreen": symbol(im, 179, 1, 197, 20)
    elif name == "globalHashScreen":
        dunkler(im, 16, 14, 132, 66); dunkler(im, 220, 36, 308, 51); dunkler(im, 228, 71, 308, 86)
        weg(im, 60, 86, 150, 101); weg(im, 284, 150, 317, 165); symbol(im, 180, 2, 197, 19)
        p = im.load()
        for y in range(119, 136):             # heller Balken "Global Hashrate"
            for x in range(200, 294): p[x, y] = p[196, y]
        ImageDraw.Draw(im).polygon([(146, 149), (167, 119), (182, 119), (182, 135), (150, 167), (146, 167)], fill=(170, 170, 170))   # Schraegbalken "Halving"
    elif name == "setupModeScreen":
        weg(im, 17, 94, 123, 108); weg(im, 17, 108, 142, 120); weg(im, 17, 134, 148, 147); weg(im, 17, 147, 166, 161)
    elif name == "initScreen":
        weg(im, 178, 22, 306, 36); weg(im, 180, 36, 306, 50); weg(im, 149, 96, 215, 120); weg(im, 91, 123, 215, 158)
        im.paste((170, 170, 170), (223, 68, 301, 79))
    vergolden(im)
    l = logo()
    if name in ("initScreen", "setupModeScreen"): im.paste(l.crop((0, 0, l.width, 81)), (0, 1))
    elif name != "globalHashScreen": im.paste(l, (0, 8))
    if name == "MinerScreen":
        for y, a, b in ((29, "Block", "Templates"), (56, "Best", "Difficulty"), (83, "32 Bit", "Shares")):
            text(im, 180, y, a, 13, "rs"); text(im, 180, y + 12, b, 13, "rs")
        text(im, 291, 43, "Valid", 13, "ms"); text(im, 291, 55, "Blocks", 13, "ms")
        text(im, 134, 155, "KH/s", 15); text(im, 314, 149, "Million", 13, "rs"); text(im, 314, 161, "Hashes", 13, "rs")
    elif name in ("minerClockScreen", "priceScreen"):
        text(im, 101, 160, "KH/s", 15); text(im, 314, 149, "Current", 13, "rs"); text(im, 314, 161, "Block", 13, "rs")
    elif name == "globalHashScreen":
        text(im, 20, 38, "Global", 32); text(im, 34, 62, "Stats", 32)
        text(im, 304, 48, "Medium Fee", 15, "rs"); text(im, 304, 83, "Difficulty", 15, "rs")
        text(im, 147, 99, "Current Block", 15, "rs"); text(im, 247, 132, "Global Hashrate", 14, "ms", DUNKEL)
        text(im, 286, 162, "EH/s", 15)
        h = Image.new("L", (60, 20)); ImageDraw.Draw(h).text((30, 10), "Halving", font=schrift(14), fill=255, anchor="mm")
        h = h.rotate(55, expand=True, resample=Image.BICUBIC); im.paste(DUNKEL, (165 - h.width // 2, 142 - h.height // 2), h)
    elif name == "setupModeScreen":
        text(im, 20, 105, "Bitte einrichten", 15); text(im, 20, 118, "Verbinde dein Handy mit:", 12)
        text(im, 8, 143, "WLAN: YingasLottoMiner", 14); text(im, 8, 159, "Passwort: FindeDeinGlueck", 14); qr(im)
    elif name == "initScreen":
        text(im, 304, 33, "Einen Moment bitte", 14, "rs"); text(im, 304, 47, "Verbinde mit WLAN ...", 14, "rs")
        text(im, 213, 106, "Designed by", 12, "rs"); text(im, 213, 118, "Bitmaker", 12, "rs"); text(im, 213, 133, "Credits to", 12, "rs")
        text(im, 213, 145, "@ValerioVaccaro, @Alc4r", 11, "rs"); text(im, 213, 156, "@golden-guy, @nitroxgas", 11, "rs")
        text(im, 262, 77, "#TeamNerdMiner", 10, "ms", DUNKEL)
    return im


def leiste(flaeche):
    """Untere Leiste komplett neu zeichnen (320x70)."""
    g = Image.new("RGB", (320 * F, 70 * F), flaeche); d = ImageDraw.Draw(g)
    d.rectangle((0, 0, 320 * F, 10 * F), fill=BAND); d.polygon([(x * F, y * F) for x, y in ((93, 0), (93, 10), (107, 22), (213, 22), (227, 10), (227, 0))], fill=BAND)
    d.line([(x * F, y * F) for x, y in ((0, 10), (93, 10), (107, 22), (213, 22), (227, 10), (320, 10))], fill=GOLD, width=F, joint="curve")
    im = g.resize((320, 70), Image.LANCZOS)
    text(im, 160, 17, "Viel Glück!", 21, "ms"); text(im, 54, 27, "Best Difficulty", 14, "ms"); text(im, 160, 35, "Workers", 13, "ms"); text(im, 266, 27, "Total Hashrate", 14, "ms")
    return im


def lade(datei, bau):
    fertig = {}
    for name, (_, _, _, werte) in lies("basis/" + datei)[1].items():
        h = min(170, len(werte) // 320); im = Image.new("RGB", (320, h)); im.putdata([rgb(v) for v in werte[:320 * h]])
        im = bau(name, im)
        if im is not None: fertig[name] = im
    return fertig


def packe(z):
    """Zeile (Palettennummern) packen: n<128 = n+1 einzelne Werte, sonst n-125 mal derselbe Wert."""
    aus = bytearray(); roh = []; i = 0
    def raus():
        while roh: t = roh[:128]; del roh[:128]; aus.append(len(t) - 1); aus.extend(t)
    while i < len(z):
        n = 1
        while i + n < len(z) and z[i + n] == z[i] and n < 130: n += 1
        if n >= 3: raus(); aus += bytes((n + 125, z[i])); i += n
        else: roh.append(z[i]); i += 1
    raus(); return aus


def farben256(px):
    """Hoechstens 256 Farben; Gold, Grau, Blau und Schwarz bleiben exakt."""
    from collections import Counter
    c = Counter(px)
    if len(c) <= 256: return px, len(c)
    fest = [v565(*GOLD), v565(*GRAU), v565(*BLAU), 0]
    im = Image.new("RGB", (len(px), 1)); im.putdata([rgb(v) for v in px]); q = im.quantize(250).convert("RGB")
    neu = {}
    for a, b in zip(px, q.getdata()): neu.setdefault(a, v565(*b))
    for f in fest: neu[f] = f
    return [neu[v] for v in px], len(c)


def schreibe(bilder):
    t = ["// Automatisch erzeugt von werkzeug/ticket.py - nicht von Hand aendern. 256 Farben, zeilenweise gepackt.", "#pragma once", "#include <Arduino.h>",
         "struct Bild { uint16_t w, h; const uint16_t *farben; const uint32_t *zeilen; const uint8_t *daten; };"]
    summe = 0
    for name, im in bilder.items():
        px, n = farben256([v565(*p) for p in im.getdata()]); pal = sorted(set(px)); nr = {v: i for i, v in enumerate(pal)}
        assert len(pal) <= 256
        daten = bytearray(); start = []
        for y in range(im.height): start.append(len(daten)); daten += packe([nr[v] for v in px[y * 320:(y + 1) * 320]])
        f = lambda w, k: "\n".join(",".join(k % v for v in w[i:i + 24]) + "," for i in range(0, len(w), 24))
        t += ["static const uint16_t %s_f[] = {\n%s};" % (name, f(pal, "0x%04X")), "static const uint32_t %s_z[] = {\n%s};" % (name, f(start, "%d")),
              "static const uint8_t %s_d[] = {\n%s};" % (name, f(daten, "%d")), "static const Bild %s = {320, %d, %s_f, %s_z, %s_d};" % (name, im.height, name, name, name)]
        summe += len(daten); print(name, n, "Farben,", len(daten), "Bytes")
        im.putdata([rgb(v) for v in px])
    open(MEDIA + "bilder_ticket.h", "w").write("\n".join(t) + "\n"); print("zusammen", summe)


if __name__ == "__main__":
    alle = lade("images_320_170_dunkel.h", lambda n, im: None if n == "ChristmasScreen" else umbau(n, im))
    alle.update(lade("images_bottom_320_70_dunkel.h", lambda n, im: leiste(BLAU if n.endswith("_g") else GRAU) if n.startswith("bottonPool") else None))
    schreibe(alle)
    if len(sys.argv) > 1:
        o = Image.new("RGB", (650, 600))
        for i, im in enumerate(alle.values()): o.paste(im, (i % 2 * 330, i // 2 * 175))
        o.resize((1300, 1200), Image.NEAREST).save(sys.argv[1])
