// Stille Updates fuer "Yingas Lotto Ticket".
// Stuendlich wird die Datei stand.txt der neuesten GitHub-Freigabe geholt:
//   Zeile 1: YLT1 <produkt> <build> <groesse> <sha256> <url>
//   Zeile 2: ECDSA-P256-Signatur (DER, hex) ueber Zeile 1
// Vertraut wird allein der Signatur, nicht dem Server: TLS laeuft ohne Zertifikatspruefung, damit Updates
// auch noch gehen, wenn GitHub in ein paar Jahren andere Stammzertifikate nutzt.
// Eingespielt wird nur bei dunklem Display; der Neustart bleibt dunkel. Meldet sich die neue Firmware nicht
// gesund (eigene Update-Abfrage klappt), startet beim naechsten Neustart wieder die alte.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include "ticket_version.h"
#include "ticket_update.h"
#include "ticket_web.h"

static const char SCHLUESSEL[] =
  "-----BEGIN PUBLIC KEY-----\n"
  "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE0Vw40tCmwFXQzezlS4EGJsjjix4y\n"
  "cxH41OJ8ZE+pBKGMhhH+S7GaNXaJEJKXZGqWEq+oJO7jdj/nAhxxISNwbw==\n"
  "-----END PUBLIC KEY-----\n"
  ;
static const char QUELLE[] = "https://github.com/artetremo-cell/yingas-lotto-ticket/releases/latest/download/stand.txt";
static const uint32_t STUNDE = 3600000UL;
static const uint8_t MAX_VERSUCHE = 3;       // dieselbe Version hoechstens so oft einspielen (falls sie nicht startet)

void saveStat();                             // mining.cpp
extern bool cydDisplayAn();                  // Bildschirmtreiber
static volatile bool sofort = false;
static volatile bool laeuft = false;

// Arduino-Kern: neue Firmware nicht automatisch fuer gut erklaeren
extern "C" bool verifyRollbackLater() { return true; }
static bool aufProbe() {
  esp_ota_img_states_t st;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
}

// ---- dunkler Neustart: ueberlebt esp_restart(), nicht aber Strom weg ----
static RTC_NOINIT_ATTR uint32_t leiseMarke;
static const uint32_t LEISE = 0x4C454953;
bool ticketLeiseGestartet() {
  static int8_t w = -1;
  if (w < 0) { w = leiseMarke == LEISE && esp_reset_reason() != ESP_RST_POWERON; if (!w || !aufProbe()) leiseMarke = 0; }   // auf Probe: auch nach einem Absturz dunkel zurueck
  return w;
}
void ticketNeustart() {
  saveStat();
  leiseMarke = cydDisplayAn() ? 0 : LEISE;
  delay(300);
  ESP.restart();
}

static bool hexBytes(const String &h, uint8_t *aus, size_t max, size_t &n) {
  if (h.length() % 2 || h.length() / 2 > max || !h.length()) return false;
  for (n = 0; n < h.length() / 2; n++) {
    char a = h[2 * n], b = h[2 * n + 1];
    if (!isxdigit(a) || !isxdigit(b)) return false;
    char t[3] = {a, b, 0}; aus[n] = strtoul(t, nullptr, 16);
  }
  return true;
}

static bool signaturOk(const String &text, const String &sigHex) {
  uint8_t sig[80], hash[32]; size_t n;
  if (!hexBytes(sigHex, sig, sizeof(sig), n)) return false;
  mbedtls_sha256_ret((const uint8_t *)text.c_str(), text.length(), hash, 0);
  mbedtls_pk_context pk; mbedtls_pk_init(&pk);
  bool ok = mbedtls_pk_parse_public_key(&pk, (const uint8_t *)SCHLUESSEL, sizeof(SCHLUESSEL)) == 0 &&
            mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), sig, n) == 0;
  mbedtls_pk_free(&pk);
  return ok;
}

struct Stand { uint32_t build, groesse; uint8_t sha[32]; String url; };

// Oeffnet eine Adresse (https oder http, folgt Weiterleitungen); Rueckgabe HTTP-Code
static int hole(HTTPClient &http, WiFiClientSecure &tls, WiFiClient &offen, const String &url, uint32_t ab = 0) {
  tls.setInsecure(); tls.setHandshakeTimeout(20);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS); http.setTimeout(15000); http.setReuse(false);
  http.setUserAgent("lotto-ticket");
  bool ok = url.startsWith("https:") ? http.begin(tls, url) : http.begin(offen, url);
  if (ok && ab) http.addHeader("Range", "bytes=" + String(ab) + "-");
  return ok ? http.GET() : -100;
}

static bool leseStand(Stand &s) {
  Preferences p; p.begin("ticket", true); String quelle = p.getString("quelle", QUELLE); p.end();
  String t;
  { WiFiClientSecure tls; WiFiClient offen; HTTPClient http;
    int code = hole(http, tls, offen, quelle);
    if (code != 200 || http.getSize() > 1024) { Serial.printf("[Update] Abfrage: Code %d\n", code); http.end(); if (code < 0 && WiFi.RSSI() == 0) ticketWlanNeu(); return false; }
    t = http.getString(); http.end(); }
  int nl = t.indexOf('\n'); if (nl < 0 || t.length() > 1024) return false;
  String z = t.substring(0, nl), sig = t.substring(nl + 1); z.trim(); sig.trim();
  if (!signaturOk(z, sig)) { Serial.println("[Update] Signatur ungueltig, verworfen"); return false; }
  char produkt[40], sha[65], url[400]; unsigned long b, g; size_t n;
  if (sscanf(z.c_str(), "YLT1 %39s %lu %lu %64s %399s", produkt, &b, &g, sha, url) != 5) return false;
  if (strcmp(produkt, TICKET_PRODUKT) || !hexBytes(sha, s.sha, 32, n) || n != 32) return false;
  s.build = b; s.groesse = g; s.url = url;
  return true;
}

// Laedt und schreibt die Firmware. Reisst die Verbindung ab, wird an derselben Stelle weitergeladen.
static bool einspielen(const Stand &s) {
  if (!Update.begin(s.groesse)) { Serial.printf("[Update] kein Platz: %s\n", Update.errorString()); return false; }
  const size_t PUF = 2048; uint8_t *puf = (uint8_t *)malloc(PUF);
  mbedtls_sha256_context sha; mbedtls_sha256_init(&sha); mbedtls_sha256_starts_ret(&sha, 0);
  uint32_t da = 0; bool ok = puf != nullptr;
  int ohne = 0;                              // Runden ohne Fortschritt
  for (int runde = 0; ok && da < s.groesse && runde < 40 && ohne < 6; runde++) {
    if (runde) {
      Serial.printf("[Update] weiter ab %u (WLAN %d, %d dBm)\n", da, WiFi.status(), WiFi.RSSI());
      if (WiFi.status() != WL_CONNECTED || WiFi.RSSI() == 0 || ohne) ticketWlanNeu();
      vTaskDelay((ohne ? 8000 : 2000) / portTICK_PERIOD_MS);
    }
    const uint32_t vorher = da; ohne++;
    WiFiClientSecure tls; WiFiClient offen; HTTPClient http;
    int code = hole(http, tls, offen, s.url, da);
    if (code != (da ? 206 : 200)) { Serial.printf("[Update] Firmware: Code %d\n", code); http.end(); continue; }
    WiFiClient *st = http.getStreamPtr(); uint32_t letzte = millis();
    while (ok && da < s.groesse && millis() - letzte < 15000) {
      int v = st->available();
      if (v <= 0) { if (!st->connected()) break; vTaskDelay(10 / portTICK_PERIOD_MS); continue; }
      int n = st->read(puf, min((size_t)v, min(PUF, (size_t)(s.groesse - da))));
      if (n <= 0) { vTaskDelay(10 / portTICK_PERIOD_MS); continue; }
      mbedtls_sha256_update_ret(&sha, puf, n);
      if (Update.write(puf, n) != (size_t)n) ok = false;
      da += n; letzte = millis(); vTaskDelay(1);
    }
    http.end();
    if (da > vorher) ohne = 0;
  }
  uint8_t h[32]; mbedtls_sha256_finish_ret(&sha, h); mbedtls_sha256_free(&sha); free(puf);
  ok = ok && da == s.groesse && memcmp(h, s.sha, 32) == 0;
  if (!ok) { Update.abort(); Serial.printf("[Update] Datei unvollstaendig oder falsch (%u von %u)\n", da, s.groesse); return false; }
  if (!Update.end()) { Serial.printf("[Update] Fehler: %s\n", Update.errorString()); return false; }
  return true;
}

static void updateTask(void *) {
  Stand s; bool ok = leseStand(s); uint32_t naechste = ok ? STUNDE : 10 * 60000UL;
  if (ok) {
    if (aufProbe()) { esp_ota_mark_app_valid_cancel_rollback(); leiseMarke = 0; Serial.println("[Update] neue Version laeuft, bestaetigt"); }
    Preferences p; p.begin("ticket", false);
    uint8_t versuche = p.getUInt("build", 0) == s.build ? p.getUChar("versuche", 0) : 0;
    if (s.build <= TICKET_BUILD) Serial.printf("[Update] aktuell (%d)\n", TICKET_BUILD);
    else if (versuche >= MAX_VERSUCHE) Serial.printf("[Update] %u startete %u-mal nicht, uebersprungen\n", s.build, versuche);
    else if (cydDisplayAn()) { Serial.printf("[Update] %u wartet auf dunkles Display\n", s.build); naechste = 60000UL; }
    else {
      Serial.printf("[Update] lade %u (%u Bytes)\n", s.build, s.groesse);
      if (einspielen(s)) {
        p.putUInt("build", s.build); p.putUChar("versuche", versuche + 1); p.end();
        while (cydDisplayAn()) vTaskDelay(1000 / portTICK_PERIOD_MS);
        Serial.println("[Update] fertig, dunkler Neustart"); ticketNeustart();
      }
      naechste = 10 * 60000UL;
    }
    p.end();
  }
  Serial.printf("[Update] Heap %u, Stapelrest %u\n", ESP.getFreeHeap(), uxTaskGetStackHighWaterMark(NULL));
  ticketUpdateIn(naechste); laeuft = false; vTaskDelete(NULL);
}

static uint32_t gestellt = 0, warten = 3 * 60000UL;   // erste Abfrage 3 min nach dem Start
void ticketUpdateIn(uint32_t ms) { gestellt = millis(); warten = ms; }
void ticketUpdateSofort() { sofort = true; }
void ticketUpdateTick() {
  if (laeuft || WiFi.status() != WL_CONNECTED) return;
  if (!sofort && millis() - gestellt < warten) return;
  sofort = false; laeuft = true;
  if (xTaskCreatePinnedToCore(updateTask, "Update", 9000, NULL, 4, NULL, 1) != pdPASS) { laeuft = false; ticketUpdateIn(10 * 60000UL); }
}
void ticketUpdateQuelle(const String &url) {     // nur zum Testen ueber USB; die Signatur schuetzt auch hier
  Preferences p; p.begin("ticket", false); url.length() > 1 ? (void)p.putString("quelle", url) : (void)p.remove("quelle"); p.end();
}
