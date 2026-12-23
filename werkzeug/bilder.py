"""Liest RGB565-Bilder aus den NerdMiner-Headern (gemeinsam genutzt von farben.py)."""
import re
def lies(pfad):
    s = open(pfad).read()
    bilder = {}
    for m in re.finditer(r'const unsigned short\s+(\w+)\s*\[([^\]]*)\]\s*PROGMEM\s*=\s*\{(.*?)\};', s, re.S):
        werte = [int(x, 16) for x in re.findall(r'0x[0-9A-Fa-f]+', re.sub(r'//[^\n]*', '', m.group(3)))]
        bilder[m.group(1)] = (m.start(), m.end(), m.group(2), werte)
    return s, bilder
def rgb(v): return ((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31
def v565(r, g, b): return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)
