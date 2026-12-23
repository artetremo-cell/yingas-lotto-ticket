# 🎫 Yingas Lotto Ticket

Ein kleines Display, das rund um die Uhr Bitcoin-Lotto spielt. Es rechnet ganz allein („Solo-Mining“) mit etwa 340 KH/s.
Die Chance auf einen Treffer ist **winzig**, aber wenn es klappt, geht der ganze Block an deine Adresse. Viel Glück!

*Powered by [NerdMiner v2](https://github.com/BitMaker-hub/NerdMiner_v2) von BitMaker.*

## Einrichten

1. Gerät per USB mit Strom versorgen. Auf dem Display erscheint „Bitte einrichten“.
2. QR-Code scannen oder mit dem WLAN `YingasLottoMiner` verbinden, Passwort `FindeDeinGlueck`.
3. Die Seite öffnet sich meist von selbst, sonst <http://192.168.4.1> aufrufen.
4. Passwort vergeben, WLAN auswählen (2,4 GHz), eigene Bitcoin-Adresse eintragen, fertig.

Danach gibt es die Einstellungen im eigenen WLAN unter <http://lottoticket.local>.

## Bedienung

| Aktion | Wirkung |
|---|---|
| Rechts / links aufs Display tippen | nächste / vorherige Seite |
| BOOT-Knopf einmal | Display an / aus (geht nach 30 Minuten von selbst aus, gerechnet wird weiter) |
| BOOT-Knopf zweimal schnell | Bild um 180° drehen |

Gelöscht wird nur über die Einstellungsseite, nie über den Knopf.
**Passwort vergessen?** Gerät per USB an einen PC, serielle Konsole mit 115200 Baud öffnen und `passwortweg` senden.

## Updates

Das Gerät **aktualisiert sich selbst**: Es fragt stündlich hier bei GitHub nach und installiert neue Versionen, während das Display aus ist.
Angenommen werden nur Updates mit gültiger Signatur (ECDSA P-256). Startet eine neue Version nicht richtig, kehrt es zur vorherigen zurück.
Dabei werden keine persönlichen Daten übertragen. GitHub sieht wie bei jedem Aufruf die IP-Adresse.

## Fehler und Ideen

Auf der Einstellungsseite gibt es „Fehler melden & Feedback“, oder direkt hier ein [Issue](https://github.com/artetremo-cell/yingas-lotto-ticket/issues) öffnen.

## Selbst aufspielen

Passt nur auf das „Cheap Yellow Display“ **ESP32-2432S028R** mit 4 MB Flash. `yingas-lotto-ticket-komplett.bin` aus den
[Releases](https://github.com/artetremo-cell/yingas-lotto-ticket/releases/latest) laden, dann:

```
esptool --port /dev/ttyUSB0 erase-flash
esptool --port /dev/ttyUSB0 write-flash 0 yingas-lotto-ticket-komplett.bin
```

Selbst bauen: `pio run -t upload`. Wer eigene Updates verteilen will, braucht einen eigenen Schlüssel und eine eigene Adresse in `src/ticket_update.cpp`.

## Persönliche Nachricht (zum Verschenken)

Über die USB-Konsole (115200 Baud) lässt sich mit `gruss https://...` ein Link hinterlegen, `gruss -` entfernt ihn. Das Gerät zeigt ihn
bei jedem Einschalten als QR-Code, bis die Einrichtung geklappt hat, und danach als Knopf auf der Einstellungsseite. Der Link liegt nur auf dem Gerät.

## Lizenzen

- Code: MIT, siehe [LICENSE](LICENSE). Grundlage ist NerdMiner v2, © 2023 Bitmaker, mit Teilen des HAN Miner von Valerio Vaccaro.
- Schrift: [Oleo Script](werkzeug/schrift/OFL-OleoScript.txt) von Soytutype, SIL Open Font License 1.1.
- TFT_eSPI: siehe [lib/TFT_eSPI/license.txt](lib/TFT_eSPI/license.txt).
