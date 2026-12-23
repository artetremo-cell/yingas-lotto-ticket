# Persoenliche Pfade (Benutzerordner) nicht in die Firmware schreiben
import os
Import("env")
env.Append(CCFLAGS=["-fmacro-prefix-map=%s=~" % os.path.expanduser("~")])
