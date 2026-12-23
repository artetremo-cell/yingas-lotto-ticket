// WLAN, Einrichtung und Einstellungsseite von "Yingas Lotto Ticket".
// Einrichtung: eigenes WLAN, http://192.168.4.1   Zuhause: http://lottoticket.local
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <esp_wifi.h>
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include "wManager.h"
#include "monitor.h"
#include "drivers/displays/display.h"
#include "drivers/storage/SDCard.h"
#include "drivers/storage/nvMemory.h"
#include "drivers/storage/storage.h"
#include "mining.h"
#include "ticket_version.h"
#include "ticket_update.h"
#include "ticket_web.h"

TSettings Settings;
nvMemory nvMem;
extern monitor_data mMonitor;
extern SDCard SDCrd;
extern uint32_t totalKHashes; extern uint64_t upTime; extern double best_diff; extern uint32_t templates;
extern volatile uint32_t shares, valids;
extern unsigned long mTriggerUpdate;
// Bildschirmtreiber
void cydHelligkeit(int h);
void cydAdresseZeigen(const String &a, const String &b);
bool cydDisplayAn();
bool cydGrussZeigen(const String &url);
bool cydGrussFertig();
const uint8_t *ticketSchrift(size_t &n);
void ticketKnopf();                           // NerdMinerV2.ino.cpp
String ticketHashrate();                      // monitor.cpp

static const char NAME[] = "lottoticket";
static WebServer server(80);
static DNSServer dns;
static bool portal = false, neuVerbunden = false, sommerzeit = true;
static String csrf, sitzung, hinweis, netze;
static uint8_t fehlversuche = 0; static uint32_t gesperrtSeit = 0;
static uint32_t portalAktiv = 0;

// ---------------------------------------------------------------- kleine Helfer
static String zufall() { char t[33]; for (int i = 0; i < 4; i++) sprintf(t + 8 * i, "%08x", esp_random()); return t; }
static String hole(const char *k) { Preferences p; p.begin("ticket", true); String s = p.isKey(k) ? p.getString(k) : String(); p.end(); return s; }
static void setze(const char *k, const String &v) { Preferences p; p.begin("ticket", false); if (v.length()) p.putString(k, v); else if (p.isKey(k)) p.remove(k); p.end(); }
static String esc(const String &s) {
  String a; a.reserve(s.length() + 16);
  for (char c : s) { if (c == '&') a += "&amp;"; else if (c == '<') a += "&lt;"; else if (c == '>') a += "&gt;"; else if (c == '"') a += "&quot;"; else if (c == '\'') a += "&#39;"; else a += c; }
  return a;
}
static bool gleich(const String &a, const String &b) {   // zeitgleich vergleichen
  if (a.length() != b.length() || !a.length()) return false;
  uint8_t d = 0; for (unsigned i = 0; i < a.length(); i++) d |= a[i] ^ b[i]; return d == 0;
}
static String hashe(const String &pw, const String &salz) {
  uint8_t h[32]; mbedtls_md_context_t c; mbedtls_md_init(&c); mbedtls_md_setup(&c, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
  mbedtls_pkcs5_pbkdf2_hmac(&c, (const uint8_t *)pw.c_str(), pw.length(), (const uint8_t *)salz.c_str(), salz.length(), 3000, 32, h);
  mbedtls_md_free(&c); char t[65]; for (int i = 0; i < 32; i++) sprintf(t + 2 * i, "%02x", h[i]); return t;
}
// "pw": leer = noch nicht entschieden, "-" = bewusst ohne, sonst salz:hash
static String pwStand;
static bool pwOffen() { return !pwStand.length(); }
static bool pwOhne() { return pwStand == "-"; }
static void pwSetzen(const String &pw) { String salz = zufall(); pwStand = salz + ":" + hashe(pw, salz); setze("pw", pwStand); sitzung = zufall(); }
static bool pwStimmt(const String &pw) { int i = pwStand.indexOf(':'); return i > 0 && gleich(hashe(pw, pwStand.substring(0, i)), pwStand.substring(i + 1)); }
void ticketPasswortWeg() { pwStand = ""; setze("pw", ""); sitzung = zufall(); }

// ---------------------------------------------------------------- Sommerzeit (EU)
static int letzterSonntag(int jahr, int monat) {   // Maerz/Oktober haben beide 31 Tage
  int m = monat, j = jahr; static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int w = (j + j / 4 - j / 100 + j / 400 + t[m - 1] + 31) % 7; return 31 - w;
}
int32_t ticketZeitversatz(uint32_t utc) {
  int32_t v = Settings.Timezone * 3600; if (!sommerzeit) return v;
  time_t z = utc; struct tm g; gmtime_r(&z, &g); int m = g.tm_mon + 1, t = g.tm_mday, j = g.tm_year + 1900;
  bool s = m > 3 && m < 10;
  if (m == 3) { int l = letzterSonntag(j, 3); s = t > l || (t == l && g.tm_hour >= 1); }
  if (m == 10) { int l = letzterSonntag(j, 10); s = t < l || (t == l && g.tm_hour < 1); }
  return v + (s ? 3600 : 0);
}

// ---------------------------------------------------------------- Seiten
static const char KOPF[] PROGMEM = R"(<!DOCTYPE html><html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Yingas Lotto Ticket</title><style>
@font-face{font-family:T;src:url(/schrift.ttf)}*{box-sizing:border-box}
body{margin:0;background:#0b0d12;color:#e6dcc6;font:16px/1.5 system-ui,sans-serif}main{max-width:520px;margin:0 auto;padding:16px}
.t{background:#c4983e;color:#18140c;font-family:T,cursive;text-align:center;border-radius:10px;padding:10px;margin:8px auto 4px;width:250px;transform:rotate(-2deg);outline:2px solid #785a22;outline-offset:-7px}
.t b{display:block;font-size:34px;line-height:1.1;font-weight:400}.t span{font-size:24px;line-height:1.1}.p{text-align:center;color:#c4983e;font-family:T,cursive;margin:8px 0 16px}
section{background:#161b26;border:1px solid #2c3446;border-radius:12px;padding:16px;margin:14px 0}h2{font:400 24px T,cursive;color:#d9ae55;margin:0 0 8px}
label{display:block;margin:12px 0 4px}input,select,textarea{font-family:inherit;width:100%;padding:11px;border-radius:8px;border:1px solid #4a5468;background:#0b0d12;color:#fff;font-size:16px}
input[type=checkbox]{width:20px;height:20px;vertical-align:middle;margin-right:8px}input[type=range]{padding:0}
button,.k{display:block;width:100%;margin-top:14px;padding:12px;border:0;border-radius:8px;background:#c4983e;color:#18140c;font-size:17px;font-weight:600;text-align:center;text-decoration:none;cursor:pointer}
.g{background:#2c3446;color:#e6dcc6}.r{background:#8f2a2a;color:#fff}small{color:#a9a393;display:block}.w{border:2px solid #d05a3a;background:#2a1613;border-radius:10px;padding:12px;margin:12px 0}.h{border:1px solid #c4983e;border-radius:10px;padding:12px;margin:12px 0}
dl{display:grid;grid-template-columns:auto auto;gap:4px 12px;margin:0}dd{margin:0;text-align:right;color:#d9ae55;overflow-wrap:anywhere}summary{cursor:pointer;margin-top:14px;color:#d9ae55}a{color:#d9ae55}
</style></head><body><main><div class="t"><b>Yingas</b><span>Lotto Ticket</span></div><div class="p">Viel Glück!</div>)";

static void sicherheitskopf() {
  server.sendHeader("Cache-Control", "no-store"); server.sendHeader("X-Frame-Options", "DENY"); server.sendHeader("X-Content-Type-Options", "nosniff"); server.sendHeader("Referrer-Policy", "no-referrer");
  server.sendHeader("Content-Security-Policy", "default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline';font-src 'self';connect-src 'self';form-action 'self';frame-ancestors 'none'");
}
static void seite(const String &inhalt, int code = 200) {
  sicherheitskopf();
  server.setContentLength(CONTENT_LENGTH_UNKNOWN); server.send(code, "text/html; charset=utf-8", "");
  server.sendContent_P(KOPF);
  if (hinweis.length()) { server.sendContent("<div class=h>" + esc(hinweis) + "</div>"); hinweis = ""; }
  server.sendContent(inhalt); server.sendContent("</main></body></html>"); server.sendContent("");
}
static void zurStartseite() { sicherheitskopf(); server.sendHeader("Location", "/"); server.send(303, "text/plain", ""); }
static String form(const char *ziel) { return String("<form method=post action=") + ziel + "><input type=hidden name=c value=" + csrf + ">"; }
static void fehler(const String &t) { hinweis = t; zurStartseite(); }

// Fremde Webseiten sollen nicht ueber einen eigenen Namen auf das Geraet zugreifen koennen (DNS-Rebinding)
static bool hostOk() {
  String h = server.hostHeader(); int i = h.indexOf(':'); if (i >= 0) h = h.substring(0, i); h.toLowerCase();
  String n = NAME;
  if (h == (portal ? WiFi.softAPIP() : WiFi.localIP()).toString() || h == n || h == n + ".local" || h == n + ".fritz.box" || h == n + ".lan" || h == n + ".home") return true;
  sicherheitskopf(); server.sendHeader("Location", "http://" + (portal ? WiFi.softAPIP() : WiFi.localIP()).toString() + "/"); server.send(302, "text/plain", ""); return false;
}
static bool angemeldet() {
  if (pwOffen() || pwOhne()) return true;
  String c = server.header("Cookie"); int i = c.indexOf("ticket="); return i >= 0 && gleich(c.substring(i + 7, i + 39), sitzung);
}
static void cookie() { server.sendHeader("Set-Cookie", "ticket=" + sitzung + "; Path=/; HttpOnly; SameSite=Strict"); }
static bool postOk(bool brauchtAnmeldung = true) {
  portalAktiv = millis();
  if (!hostOk()) return false;
  if (!gleich(server.arg("c"), csrf)) { fehler("Die Seite war veraltet. Bitte noch einmal versuchen."); return false; }
  if (brauchtAnmeldung && (pwOffen() || !angemeldet())) { zurStartseite(); return false; }
  return true;
}
static void neustartSeite(const String &t) { seite("<section><h2>Einen Moment ...</h2><p>" + t + "</p></section>"); delay(800); ticketNeustart(); }

// Fehlerbericht: oeffnet ein vorausgefuelltes GitHub-Issue im Browser. Absichtlich kein GitHub-Schluessel im Geraet
// (die Firmware ist oeffentlich) und keine persoenlichen Daten im Bericht.
static void seiteFeedback() {
  static const char *grund[] = {"unbekannt", "eingeschaltet", "extern", "Software", "Absturz", "Watchdog (Interrupt)", "Watchdog (Task)", "Watchdog", "Tiefschlaf", "Spannungseinbruch", "SDIO"};
  int g = esp_reset_reason(); uint32_t l = millis() / 1000; char t[260];
  snprintf(t, sizeof(t), "Version: " TICKET_VERSION "\nLaufzeit seit Start: %u Std. %u Min.\nLetzter Start: %s\nWLAN-Empfang: %d dBm\nFreier Speicher: %u (kleinster Wert %u)\nTemperatur: %.0f °C",
           l / 3600, l % 3600 / 60, g >= 0 && g <= 10 ? grund[g] : "?", WiFi.RSSI(), ESP.getFreeHeap(), ESP.getMinFreeHeap(), temperatureRead());
  seite("<section><h2>Fehler melden & Feedback</h2><label>Worum geht es?<select id=a><option>Fehler</option><option>Idee</option><option>Lob</option><option>Frage</option></select></label>"
        "<label>Kurz gesagt<input id=k maxlength=80 placeholder=\"z. B. Uhrzeit ist falsch\"></label><label>Beschreibung<textarea id=b rows=6 maxlength=1500 placeholder=\"Was ist passiert? Was hast du vorher gemacht?\"></textarea></label>"
        "<label>Diese Gerätedaten gehen mit<textarea id=d rows=6 readonly>" + String(t) + "</textarea></label><small>Keine Bitcoin-Adresse, kein WLAN-Name, keine Passwörter.</small>"
        "<div class=w>Der Bericht ist <b>öffentlich</b> im Internet zu lesen. Bitte nichts Persönliches hineinschreiben!</div>"
        "<button type=button id=o>Auf GitHub öffnen</button><small>Dafür brauchst du ein (kostenloses) GitHub-Konto. Abgeschickt wird erst, wenn du dort auf den grünen Knopf drückst.</small>"
        "<button type=button id=c class=g>Kein GitHub? Text kopieren</button><small>Dann kannst du ihn einfach per Nachricht an die Person schicken, von der du das Ticket hast.</small></section><a class='k g' href=/>Zurück</a>"
        "<script>const $=i=>document.getElementById(i),T=()=>'['+$('a').value+'] '+($('k').value.trim()||'Ohne Titel'),B=()=>($('b').value.trim()||'(keine Beschreibung)')+'\\n\\n---\\n'+$('d').value;"
        "$('o').onclick=()=>{if(!$('k').value.trim()&&!$('b').value.trim()){alert('Bitte erst kurz beschreiben, worum es geht.');return}window.open('https://github.com/artetremo-cell/yingas-lotto-ticket/issues/new?title='+encodeURIComponent(T())+'&body='+encodeURIComponent(B()),'_blank','noopener')};"
        "$('c').onclick=()=>{const x=document.createElement('textarea');x.value=T()+'\\n\\n'+B();document.body.append(x);x.select();x.setSelectionRange(0,9999);const ok=document.execCommand('copy');x.remove();$('c').textContent=ok?'Kopiert!':'Kopieren ging nicht'}</script>");
}
static String grussLink();
static String passwortFelder() { return "<label>Neues Passwort<input type=password name=p1 minlength=6 maxlength=64 required autocomplete=new-password></label><label>Noch einmal<input type=password name=p2 minlength=6 maxlength=64 required autocomplete=new-password></label>"; }
static void seitePasswort() {
  seite("<section><h2>Willkommen!</h2><p>Vergib zuerst ein Passwort für diese Oberfläche. Damit meldest du dich später auch zu Hause im WLAN an, wenn du etwas ändern möchtest.</p>" + form("/passwort") + passwortFelder() +
        "<small>Mindestens 6 Zeichen. Bitte gut merken oder aufschreiben!</small><button>Passwort speichern</button></form><a class='k g' href=/ohne>Ohne Passwort weiter</a></section>");
}
static void seiteLogin() {
  seite("<section><h2>Anmelden</h2>" + form("/login") + "<label>Passwort<input type=password name=p maxlength=64 required autofocus autocomplete=current-password></label><button>Anmelden</button></form></section><a class='k g' href=/feedback>Fehler melden & Feedback</a>");
}
static String walletFeld() {
  String w = strcmp(Settings.BtcWallet, DEFAULT_WALLETID) ? String(Settings.BtcWallet) : String();
  return "<label>Deine Bitcoin-Adresse<input name=wallet maxlength=74 required autocapitalize=off autocorrect=off spellcheck=false value=\"" + esc(w) + "\" placeholder=\"bc1q...\"></label><small>Hierhin geht der Gewinn. Es ist die Empfangsadresse aus deiner Wallet-App, am besten kopieren und einfügen.</small>";
}
static String poolFelder() {
  return "<label>Pool-Adresse<input name=pool maxlength=64 required value=\"" + esc(Settings.PoolAddress) + "\"></label><label>Pool-Port<input type=number name=port min=1 max=65535 required value=" + String(Settings.PoolPort) +
         "></label><label>Pool-Passwort<input name=ppw maxlength=64 value=\"" + esc(Settings.PoolPassword) + "\"></label><small>Normalerweise muss hier nichts geändert werden.</small>";
}
static String wlanFelder() {
  return "<label>WLAN<select name=ssid>" + netze + "<option value=\"\">Anderes (unten eintragen)</option></select></label><label>WLAN-Name, falls nicht in der Liste<input name=ssid2 maxlength=32></label><label>WLAN-Passwort<input type=password name=wpw maxlength=63 autocomplete=off></label>";
}
static void seiteEinrichten() {
  seite("<section><h2>Einrichten</h2>" + form("/einrichten") + wlanFelder() + "<small>Nur 2,4-GHz-Netze. <a href=/suchen>Neu suchen</a></small>" + walletFeld() + "<details><summary>Für Fortgeschrittene</summary>" + poolFelder() +
        "</details><button>Speichern und verbinden</button></form></section>");
}
static void seiteEinstellungen() {
  String s; s.reserve(6500);
  if (pwOhne()) s += "<div class=w>Kein Passwort gesetzt: Jeder in deinem WLAN kann hier alles ändern, auch die Bitcoin-Adresse.</div>";
  s += "<section><h2>Übersicht</h2><dl id=d></dl></section><script>async function l(){try{let j=await(await fetch('/status')).json(),d=document.getElementById('d');d.textContent='';for(let k in j){let a=document.createElement('dt'),b=document.createElement('dd');a.textContent=k;b.textContent=j[k];d.append(a,b)}}catch(e){}}l();setInterval(l,5000)</script>";
  String gruss = grussLink(); if (gruss.length()) s += "<a class=k target=_blank rel=\"noopener noreferrer\" href=\"" + esc(gruss) + "\">💌 Deine Nachricht ansehen</a>";
  s += "<section><h2>Gewinn-Adresse</h2>" + form("/speichern") + walletFeld() + "<details><summary>Pool (für Fortgeschrittene)</summary>" + poolFelder() + "</details><button>Speichern</button></form></section>";
  s += "<section><h2>Anzeige</h2>" + form("/anzeige") + "<label>Helligkeit<input type=range name=hell min=10 max=255 value=" + String(constrain(Settings.Brightness, 10, 255)) + "></label><label>Zeitzone (Stunden zur Weltzeit)<input type=number name=zone min=-12 max=14 required value=" + String(Settings.Timezone) +
       "></label><small>Deutschland: 1</small><label><input type=checkbox name=sommer value=1" + (sommerzeit ? " checked" : "") + ">Sommerzeit automatisch</label><button>Speichern</button></form>" + form("/drehen") + "<button class=g>Bild auf den Kopf drehen</button></form></section>";
  s += "<section><h2>WLAN wechseln</h2>" + form("/wlan") + "<label>WLAN-Name<input name=ssid2 maxlength=32 required value=\"" + esc(WiFi.SSID()) + "\"></label><label>WLAN-Passwort<input type=password name=wpw maxlength=63 autocomplete=off></label><small>Klappt das neue WLAN nicht, nimmt das Gerät wieder das alte.</small><button>Wechseln</button></form></section>";
  s += "<section><h2>Passwort</h2>" + form("/passwort") + (pwOhne() ? "" : "<label>Bisheriges Passwort<input type=password name=alt maxlength=64 required autocomplete=current-password></label>") + passwortFelder() + "<button>Passwort speichern</button></form>";
  if (!pwOhne()) s += form("/logout") + "<button class=g>Abmelden</button></form>";
  s += "</section><section><h2>Gerät</h2>" + form("/neustart") + "<button class=g>Neu starten</button></form><details><summary>Alles löschen</summary><div class=w>Löscht WLAN, Bitcoin-Adresse, Passwort und die Statistik. Danach muss das Gerät neu eingerichtet werden.</div>" + form("/loeschen") + "<label>Zum Bestätigen LÖSCHEN eintippen<input name=ja required autocomplete=off></label>" +
       (pwOhne() ? "" : "<label>Passwort<input type=password name=alt maxlength=64 required></label>") + "<button class=r>Alles löschen</button></form></details><small>Version " TICKET_VERSION ". Updates kommen von selbst. Powered by NerdMiner.</small></section><a class='k g' href=/feedback>Fehler melden & Feedback</a>";
  seite(s);
}

// ---------------------------------------------------------------- Aktionen
static bool nimmMining() {
  String w = server.arg("wallet"), p = server.arg("pool"), q = server.arg("ppw"); w.trim(); p.trim(); long port = server.arg("port").toInt();
  if (!ticketWalletOk(w)) { fehler("Diese Bitcoin-Adresse stimmt nicht. Bitte prüfen, am besten kopieren und einfügen. Es wurde nichts gespeichert."); return false; }
  bool ok = p.length() > 3 && p.length() <= 64 && q.length() <= 64 && port > 0 && port < 65536;
  for (char c : p) if (!isalnum(c) && c != '.' && c != '-') ok = false;
  if (!ok) { fehler("Die Pool-Angaben stimmen nicht. Es wurde nichts gespeichert."); return false; }
  strlcpy(Settings.BtcWallet, w.c_str(), sizeof(Settings.BtcWallet)); strlcpy(Settings.PoolPassword, q.c_str(), sizeof(Settings.PoolPassword)); Settings.PoolAddress = p; Settings.PoolPort = port;
  return true;
}
static bool nimmWlan(String &ssid, String &pw) {
  ssid = server.arg("ssid"); if (!ssid.length() || server.arg("ssid2").length()) ssid = server.arg("ssid2"); pw = server.arg("wpw");
  if (ssid.length() < 1 || ssid.length() > 32) { fehler("Bitte ein WLAN auswählen oder eintragen."); return false; }
  if (pw.length() && (pw.length() < 8 || pw.length() > 63)) { fehler("Ein WLAN-Passwort hat 8 bis 63 Zeichen."); return false; }
  return true;
}
static bool altesPasswortOk() {
  if (pwOffen() || pwOhne()) return true;
  if (fehlversuche >= 5) { if (millis() - gesperrtSeit < 60000UL) { fehler("Zu viele falsche Versuche. Bitte eine Minute warten."); return false; } fehlversuche = 4; }
  if (pwStimmt(server.arg(server.hasArg("alt") ? "alt" : "p"))) { fehlversuche = 0; return true; }
  fehlversuche++; gesperrtSeit = millis(); fehler("Das Passwort stimmt nicht."); return false;
}

static void seitenAnmelden() {
  static const char *kopf[] = {"Cookie"}; server.collectHeaders(kopf, 1);
  server.on("/", HTTP_GET, [] { portalAktiv = millis(); if (!hostOk()) return; if (pwOffen()) seitePasswort(); else if (!angemeldet()) seiteLogin(); else if (portal) seiteEinrichten(); else seiteEinstellungen(); });
  server.on("/feedback", HTTP_GET, [] { if (hostOk() && !portal) seiteFeedback(); else if (portal) zurStartseite(); });
  server.on("/schrift.ttf", HTTP_GET, [] { size_t n; const uint8_t *d = ticketSchrift(n); server.sendHeader("Cache-Control", "max-age=86400"); server.send_P(200, "font/ttf", (const char *)d, n); });
  server.on("/passwort", HTTP_POST, [] {
    if (!postOk(!pwOffen()) || !altesPasswortOk()) return;
    String a = server.arg("p1"); if (a != server.arg("p2")) return fehler("Die beiden Passwörter sind nicht gleich.");
    if (a.length() < 6 || a.length() > 64) return fehler("Das Passwort braucht mindestens 6 Zeichen.");
    pwSetzen(a); hinweis = "Passwort gespeichert."; cookie(); zurStartseite(); });
  server.on("/ohne", HTTP_GET, [] { if (!hostOk()) return; if (!pwOffen()) return zurStartseite();
    seite("<section><h2>Wirklich ohne Passwort?</h2><div class=w><b>Achtung!</b> Ohne Passwort kann <b>jeder in deinem WLAN</b>, auch Kinder und Gäste, alles ändern. Zum Beispiel eine fremde Bitcoin-Adresse eintragen: Dann geht ein Gewinn an jemand anderen und ist für immer weg.</div><a class=k href=/>Zurück, Passwort vergeben</a>" + form("/ohne") + "<label><input type=checkbox required name=ja value=1>Ich habe die Warnung verstanden</label><button class=r>Ohne Passwort weiter</button></form></section>"); });
  server.on("/ohne", HTTP_POST, [] { if (!postOk(false)) return; if (!pwOffen() || server.arg("ja") != "1") return zurStartseite(); pwStand = "-"; setze("pw", "-"); zurStartseite(); });
  server.on("/login", HTTP_POST, [] { if (!postOk(false)) return; if (!pwOffen() && !pwOhne()) { if (!altesPasswortOk()) return; cookie(); } zurStartseite(); });
  server.on("/logout", HTTP_POST, [] { if (!postOk()) return; sitzung = zufall(); zurStartseite(); });
  server.on("/suchen", HTTP_GET, [] { if (!hostOk()) return; if (portal && !pwOffen() && angemeldet()) netze = ""; zurStartseite(); });
  server.on("/einrichten", HTTP_POST, [] { String s, p; if (!postOk() || !portal || !nimmWlan(s, p) || !nimmMining()) return;
    nvMem.saveConfig(&Settings); setze("ssid", s); setze("psk", p);
    neustartSeite("Das Ticket verbindet sich jetzt mit <b>" + esc(s) + "</b>. Schau aufs Display: Nach etwa einer halben Minute sollte es loslegen.</p><p>Die Einstellungen findest du dann in deinem WLAN unter <b>http://lottoticket.local</b></p><p>Erscheint stattdessen wieder das Einrichtungsbild, war wahrscheinlich das WLAN-Passwort falsch. Dann einfach noch einmal verbinden."); });
  server.on("/speichern", HTTP_POST, [] { if (!postOk() || portal || !nimmMining()) return; nvMem.saveConfig(&Settings); neustartSeite("Gespeichert. Das Ticket startet kurz neu. <a href=/>Zurück</a>"); });
  server.on("/anzeige", HTTP_POST, [] { if (!postOk() || portal) return; int h = server.arg("hell").toInt(), z = server.arg("zone").toInt(); if (h < 10 || h > 255 || z < -12 || z > 14) return fehler("Ungültiger Wert.");
    Settings.Brightness = h; Settings.Timezone = z; sommerzeit = server.arg("sommer") == "1"; setze("sommer", sommerzeit ? "1" : "0"); nvMem.saveConfig(&Settings); cydHelligkeit(h); hinweis = "Gespeichert."; zurStartseite(); });
  server.on("/drehen", HTTP_POST, [] { if (!postOk() || portal) return; alternateScreenRotation(); hinweis = "Bild gedreht."; zurStartseite(); });
  server.on("/wlan", HTTP_POST, [] { String s, p; if (!postOk() || portal || !nimmWlan(s, p)) return;
    setze("alt_s", WiFi.SSID()); setze("alt_p", WiFi.psk()); setze("ssid", s); setze("psk", p); neustartSeite("Das Ticket wechselt jetzt zu <b>" + esc(s) + "</b>. Klappt das nicht, ist es in etwa einer Minute wieder im alten WLAN."); });
  server.on("/neustart", HTTP_POST, [] { if (postOk() && !portal) neustartSeite("Das Ticket startet neu. <a href=/>Zurück</a>"); });
  server.on("/loeschen", HTTP_POST, [] { if (!postOk() || portal || !altesPasswortOk()) return; if (server.arg("ja") != "LÖSCHEN") return fehler("Nicht bestätigt, es wurde nichts gelöscht.");
    seite("<section><h2>Alles gelöscht</h2><p>Das Ticket startet jetzt neu und wartet auf die Einrichtung.</p></section>"); delay(800); reset_configuration(); });
  server.on("/status", HTTP_GET, [] { if (!hostOk()) return; if (portal || pwOffen() || !angemeldet()) { server.send(403, "application/json", "{}"); return; }
    char t[420]; uint32_t u = upTime;
    snprintf(t, sizeof(t), "{\"Hashrate\":\"%s KH/s\",\"Gefundene Blöcke\":\"%u\",\"Shares (32 Bit)\":\"%u\",\"Beste Difficulty\":\"%.3f\",\"Gerechnete Hashes\":\"%.2f Milliarden\",\"Laufzeit gesamt\":\"%u Tage %u Std. %u Min.\",\"Temperatur\":\"%.0f °C\",\"WLAN-Empfang\":\"%d dBm\"}",
      ticketHashrate().c_str(), valids, shares, best_diff, totalKHashes / 1e6, u / 86400, u % 86400 / 3600, u % 3600 / 60, temperatureRead(), WiFi.RSSI());
    sicherheitskopf(); server.send(200, "application/json; charset=utf-8", t); });
  server.onNotFound([] { portalAktiv = millis(); if (portal) { sicherheitskopf(); server.sendHeader("Location", "http://192.168.4.1/"); server.send(302, "text/plain", ""); } else if (hostOk()) server.send(404, "text/plain", "Nicht gefunden"); });
}

// ---------------------------------------------------------------- WLAN
static bool verbinde(const String &s, const String &p, uint32_t ms) {
  Serial.printf("WLAN: verbinde mit %s\n", s.c_str());
  WiFi.begin(s.c_str(), p.length() ? p.c_str() : nullptr);
  for (uint32_t t = millis(); millis() - t < ms;) { if (WiFi.status() == WL_CONNECTED) return true; ticketKnopf(); delay(50); }
  WiFi.disconnect(false, false); delay(200); return false;
}
// Nach Stoerungen meldet der ESP32 manchmal "verbunden", obwohl nichts durchgeht (Empfang 0 dBm). Dann hilft nur
// neu verbinden. Wird vom Mining und vom Update benutzt, deshalb gesperrt; kurz hintereinander nur einmal.
static SemaphoreHandle_t wlanSperre = xSemaphoreCreateMutex();
bool ticketWlanNeu() {
  static uint32_t letzte = 0;
  xSemaphoreTake(wlanSperre, portMAX_DELAY);
  if (!letzte || millis() - letzte > 20000UL || WiFi.status() != WL_CONNECTED) {
    Serial.println("Selbstheilung: WLAN wird komplett neu aufgebaut");
    String s = WiFi.SSID(), p = WiFi.psk(); if (!s.length()) { s = hole("ssid"); p = hole("psk"); }
    WiFi.disconnect(false, false); vTaskDelay(1000 / portTICK_PERIOD_MS);
    if (s.length()) WiFi.begin(s.c_str(), p.length() ? p.c_str() : nullptr); else WiFi.begin();
    for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) vTaskDelay(500 / portTICK_PERIOD_MS);
    Serial.printf("WLAN nach Neuaufbau: %s, %d dBm\n", WiFi.status() == WL_CONNECTED ? "verbunden" : "noch nicht", WiFi.RSSI());
    letzte = millis();
  }
  bool ok = WiFi.status() == WL_CONNECTED; xSemaphoreGive(wlanSperre); return ok;
}
static void suche() {
  int n = WiFi.scanNetworks(); netze = "";
  for (int i = 0; i < n && i < 20; i++) { String s = WiFi.SSID(i); bool doppelt = !s.length(); for (int k = 0; k < i; k++) if (WiFi.SSID(k) == s) doppelt = true; if (!doppelt) netze += "<option value=\"" + esc(s) + "\">" + esc(s) + "</option>"; }
  WiFi.scanDelete(); if (!netze.length()) netze = " ";
}
static void starteEinrichtung(bool endlos) {
  portal = true; mMonitor.NerdStatus = NM_waitingConfig;
  suche();
  WiFi.mode(WIFI_AP); WiFi.softAP(DEFAULT_SSID, DEFAULT_WIFIPW, 1, 0, 4); delay(200);
  dns.setErrorReplyCode(DNSReplyCode::NoError); dns.start(53, "*", WiFi.softAPIP());
  server.begin(); drawSetupScreen(); Serial.printf("Einrichtung: WLAN %s, http://%s\n", DEFAULT_SSID, WiFi.softAPIP().toString().c_str());
  for (portalAktiv = millis();;) {
    dns.processNextRequest(); server.handleClient(); ticketKnopf();
    if (!netze.length()) { WiFi.mode(WIFI_AP_STA); suche(); WiFi.mode(WIFI_AP); }
    if (!endlos && millis() - portalAktiv > 180000UL) ticketNeustart();   // WLAN war nur weg: alle 3 min neu versuchen
    delay(5);
  }
}

// Persoenliche Nachricht: Der Link liegt nur auf dem Geraet, in einem eigenen Speicherbereich, der auch
// "Alles loeschen" uebersteht. Danach wird die Nachricht vor der Einrichtung wieder gezeigt.
static String grussLink() { Preferences p; p.begin("gruss", true); String s = p.isKey("url") ? p.getString("url") : String(); p.end(); return s; }
bool ticketGrussSetzen(const String &u) {
  String url = u; url.trim(); bool weg = url == "-";
  if (!weg) { if (!url.startsWith("https://") || url.length() > 110) return false; for (char c : url) if (c <= ' ' || c > '~' || strchr("\"'<>`\\", c)) return false; }
  Preferences p; p.begin("gruss", false); if (weg) p.clear(); else p.putString("url", url); p.end();
  return true;
}
static void grussVorEinrichtung() {
  String url = grussLink(); if (!url.length() || !cydGrussZeigen(url)) return;
  Serial.println("Nachricht wird gezeigt"); mMonitor.NerdStatus = NM_hashing;   // LED: Regenbogen
  while (!cydGrussFertig()) { ticketKnopf(); delay(20); }
  drawLoadingScreen(); Serial.println("Nachricht gelesen");
}

void reset_configuration() {
  Serial.println("Alles loeschen, Neustart");
  Preferences p; p.begin("ticket", false); p.clear(); p.end();
  nvMem.deleteConfig(); resetStat(); WiFi.disconnect(false, true); delay(300); ESP.restart();
}

void init_WifiManager() {
  SDCrd.terminate();                        // SD-Karte wird nicht gebraucht (auch nicht zum Umstellen der Einstellungen)
  csrf = zufall(); sitzung = zufall(); pwStand = hole("pw"); sommerzeit = hole("sommer") != "0";
  WiFi.setHostname(NAME); WiFi.mode(WIFI_STA);
  { wifi_country_t land = {"DE", 1, 13, 20, WIFI_COUNTRY_POLICY_MANUAL}; esp_wifi_set_country(&land); }   // Kanal 12/13 erlauben
  WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t i) { Serial.printf("WLAN getrennt, Grund %d\n", i.wifi_sta_disconnected.reason); }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t i) { Serial.printf("WLAN IP erhalten: %s\n", WiFi.localIP().toString().c_str()); neuVerbunden = true; }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  seitenAnmelden();
  bool konfig = nvMem.loadConfig(&Settings) && strcmp(Settings.BtcWallet, DEFAULT_WALLETID);
  String s = hole("ssid"), p = hole("psk");
  if (!s.length()) { wifi_config_t c; if (esp_wifi_get_config(WIFI_IF_STA, &c) == ESP_OK) { char t[65]; strlcpy(t, (char *)c.sta.ssid, 33); s = t; strlcpy(t, (char *)c.sta.password, 65); p = t; } }
  // Nachricht bei jedem Einschalten, bis das Ticket einmal erfolgreich im WLAN war. Nicht nach dem eigenen Neustart
  // beim Einrichten: War das WLAN-Passwort falsch, soll gleich wieder die Einrichtung mit der Meldung kommen.
  bool leer = !konfig || !s.length();
  if (hole("fertig") != "1" && (leer || esp_reset_reason() != ESP_RST_SW)) grussVorEinrichtung();
  if (leer) starteEinrichtung(true);
  mMonitor.NerdStatus = NM_Connecting;
  String as = hole("alt_s");
  if (verbinde(s, p, 40000)) { if (as.length()) { setze("alt_s", ""); setze("alt_p", ""); } }
  else if (as.length() && verbinde(as, hole("alt_p"), 40000)) { setze("ssid", as); setze("psk", hole("alt_p")); setze("alt_s", ""); setze("alt_p", ""); hinweis = "Das neue WLAN \"" + s + "\" hat nicht geklappt. Das Ticket ist wieder im alten."; }
  else { hinweis = "Mit dem WLAN \"" + s + "\" hat es nicht geklappt. Stimmt das Passwort?"; starteEinrichtung(hole("fertig") != "1"); }
  if (hole("fertig") != "1") setze("fertig", "1");
  if (cydDisplayAn()) { cydAdresseZeigen("Einstellungen:", String(NAME) + ".local"); delay(3000); }
}

void ticketWebTick() {
  if (neuVerbunden) { neuVerbunden = false; MDNS.end(); if (MDNS.begin(NAME)) MDNS.addService("http", "tcp", 80); server.begin(); }
  server.handleClient();
}
void wifiManagerProcess() { ticketWebTick(); }
