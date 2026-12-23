"""Schrift verkleinern (nur ASCII + Grad + Umlaute) und als Header ablegen. Mit python3 (mit fonttools) starten."""
from fontTools.ttLib import TTFont
from fontTools import subset
f = TTFont("schrift/OleoScript-Bold.ttf")
o = subset.Options(); o.layout_features = []; o.hinting = False; o.name_IDs = [0, 13, 14]
s = subset.Subsetter(o); s.populate(unicodes=list(range(32, 127)) + [ord(c) for c in "°äöüÄÖÜß"]); s.subset(f)
f.save("schrift/klein.ttf"); d = open("schrift/klein.ttf", "rb").read()
z = ["  " + ",".join("0x%02X" % b for b in d[i:i + 20]) + "," for i in range(0, len(d), 20)]
open("../src/media/schrift_ticket.h", "w").write("// Automatisch erzeugt von werkzeug/schrift.py: Auszug aus Oleo Script Bold (SIL Open Font License 1.1)\n#pragma once\n#include <Arduino.h>\n"
  "#define SCHRIFT_ASC %d   // Oberlaenge\n#define SCHRIFT_EM %d\nconst unsigned char SchriftTicket[] PROGMEM = {\n%s\n};\n" % (f["hhea"].ascent, f["head"].unitsPerEm, "\n".join(z)))
print(len(d), f["hhea"].ascent, f["head"].unitsPerEm)
