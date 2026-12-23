#include <WiFi.h>
#include "displayDriver.h"

#if defined ESP32_2432S028R || ESP32_2432S028_2USB

#include <TFT_eSPI.h>
#include "media/bilder_ticket.h"
#include "media/schrift_ticket.h"
#include "media/Free_Fonts.h"
#include "ticket_version.h"
#include "ticket_update.h"
#include "ticket_web.h"
#include <qrcode.h>
#include "monitor.h"
#include "OpenFontRender.h"
#include <SPI.h>
#include "rotation.h"
#include "drivers/storage/nvMemory.h"
#include "drivers/storage/storage.h"

// Dunkles Farbschema (Bilder umgefaerbt von werkzeug/farben.py): Schrift hellgrau, Flaechen dunkelblau/-grau
#define CYD_TXT  0xC4C8   // Gold wie der Ticket-Hintergrund
#define CYD_DUNKEL 0x18A1 // dunkle Schrift auf Gold
#define CYD_BLAU 0x196B
#define CYD_GRAU 0x31C7
#define CYD_ROT  0x7165

// ---- CYD-Anpassung: Display an/aus, fluessiger Touch, LED-Show ----------
// Ein eigener UI-Task (alle 20 ms) liest Touch, schaltet Hintergrundlicht
// und LEDs. Gezeichnet wird nur im Monitor-Task (TFT ist nicht threadsicher);
// der UI-Task meldet Bildwechsel per Flag, der Monitor reagiert binnen 40 ms.
#define CYD_BL_CH   0
#define CYD_LED_R_CH 1
#define CYD_LED_G_CH 2
#define CYD_LED_B_CH 3
#define CYD_TOUCH_IRQ 36
static volatile bool cydDispOn = true;        // Display an?
static volatile bool cydToggleReq = false;    // BOOT-Knopf: umschalten
static volatile bool cydRotateReq = false;    // BOOT-Doppelklick: Bild 180 Grad drehen
static volatile bool cydFlipped = false;      // Rotation 3 aktiv -> Touch spiegeln
void saveStat();   // mining.cpp: Statistik in NVS sichern
#define CYD_AUTO_AUS_MS (30UL * 60UL * 1000UL)    // Display geht nach 30 min ohne Bedienung aus
static volatile unsigned long cydLastAction = 0; // letzte Bedienung (Touch/Knopf/Drehen)
static volatile bool cydRedrawReq = false;    // UI-Task: sofort neu zeichnen
static volatile unsigned long cydFlashUntil = 0; // LED-Blitz (Touch/Share)
static volatile uint16_t cydFlashColor = 0;   // 0=weiss 1=gruen 2=gold
static unsigned long cydLastElapsed = 1000;
static volatile bool cydShotReq = false;      // USB "bild": Bildschirmfoto
static volatile unsigned long cydMonitorSeen = 0; // letzter Lauf des Monitor-Tasks
static volatile uint32_t cydGrussSeit = 0;      // Nachricht wird gezeigt (0 = nein)
static volatile bool cydGrussWeiter = false;
static void cydSendShot();
static void cydUiTask(void *);

// ---- Touch XPT2046 per Bit-Bang (wie Spieleabend/RetroCYD): Druckschwelle,
// Median aus 5 Messungen und Streuungspruefung -> keine Geisterberuehrungen
static const int T_CLK = TOUCH_CLK, T_MOSI = TOUCH_MOSI, T_MISO = TOUCH_MISO, T_CS = ETOUCH_CS;
// auf diesem CYD gemessen (Spieleabend): Rohwert -> 320x240 quer
static const float K_KX = -0.0896f, K_DX = 331.5f, K_KY = -0.0671f, K_DY = 256.7f;
static uint16_t xptRaw(uint8_t cmd) {
  for (int i = 7; i >= 0; i--) { digitalWrite(T_MOSI, (cmd >> i) & 1); digitalWrite(T_CLK, LOW); delayMicroseconds(2); digitalWrite(T_CLK, HIGH); delayMicroseconds(2); }
  digitalWrite(T_MOSI, LOW); digitalWrite(T_CLK, LOW);
  uint16_t v = 0;
  for (int i = 15; i >= 0; i--) { digitalWrite(T_CLK, HIGH); delayMicroseconds(2); digitalWrite(T_CLK, LOW); delayMicroseconds(2); v |= digitalRead(T_MISO) << i; }
  return v >> 4;
}
static int xptMedian5(uint8_t cmd, int &spanne) {
  int v[5]; for (int i = 0; i < 5; i++) v[i] = xptRaw(cmd);
  for (int i = 1; i < 5; i++) for (int j = i; j > 0 && v[j] < v[j - 1]; j--) { int t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  spanne = v[3] - v[1]; return v[2];
}
static void cydTouchStart() {
  pinMode(T_CLK, OUTPUT); pinMode(T_MOSI, OUTPUT); pinMode(T_CS, OUTPUT); pinMode(T_MISO, INPUT);
  digitalWrite(T_CS, HIGH); digitalWrite(T_CLK, LOW);
}
static bool cydTouch(int16_t &x, int16_t &y) {
  digitalWrite(T_CS, LOW);
  int z = xptRaw(0xB1) + 4095 - xptRaw(0xC1);
  bool ok = z >= 600;
  if (ok) {
    int sa, sb; int a = xptMedian5(0x91, sa), b = xptMedian5(0xD1, sb);
    int z2 = xptRaw(0xB1) + 4095 - xptRaw(0xC0);
    if (z2 < 600 || sa > 40 || sb > 40) ok = false;
    else { x = constrain((int)(K_KX * a + K_DX), 0, 319); y = constrain((int)(K_KY * b + K_DY), 0, 239); if (cydFlipped) { x = 319 - x; y = 239 - y; } }
  } else xptRaw(0xD0);
  digitalWrite(T_CS, HIGH);
  return ok;
}

#define WIDTH 130 //320
#define HEIGHT 170 

extern nvMemory nvMem;

OpenFontRender render;
TFT_eSPI tft = TFT_eSPI();                  // Invoke library, pins defined in platformio.ini
TFT_eSprite background = TFT_eSprite(&tft); // Invoke library sprite

extern monitor_data mMonitor;
extern pool_data pData;
extern DisplayDriver *currentDisplayDriver;
extern bool invertColors; 
extern TSettings Settings;
bool hasChangedScreen = true;

// Gepacktes Bild zeichnen (auf Display oder in ein Sprite), Zeile fuer Zeile ausgepackt
template <class T> static void cydBild(T &ziel, int dx, int dy, const Bild &b, int hoehe = 9999) {
  static uint16_t zeile[320];
  for (int y = 0; y < b.h && y < hoehe; y++) {
    if (dy + y < 0) continue;
    if (dy + y >= ziel.height()) break;
    const uint8_t *q = b.daten + b.zeilen[y];
    for (int x = 0; x < b.w;) {
      int n = *q++;
      if (n < 128) for (n++; n--;) zeile[x++] = b.farben[*q++];
      else { uint16_t f = b.farben[*q++]; for (n -= 125; n--;) zeile[x++] = f; }
    }
    ziel.pushImage(dx, dy + y, b.w, 1, zeile);
  }
}

bool cydDisplayAn() { return cydDispOn; }
void cydHelligkeit(int h) { if (cydDispOn) ledcWrite(CYD_BL_CH, h); }
const uint8_t *ticketSchrift(size_t &n) { n = sizeof(SchriftTicket); return SchriftTicket; }

void getChipInfo(void){
  Serial.print("Chip: ");
  Serial.println(ESP.getChipModel());
  Serial.print("ChipRevision: ");
  Serial.println(ESP.getChipRevision());
  Serial.print("Psram size: ");
  Serial.print(ESP.getPsramSize() / 1024);
  Serial.println("KB");
  Serial.print("Flash size: ");
  Serial.print(ESP.getFlashChipSize() / 1024);
  Serial.println("KB");
  Serial.print("CPU frequency: ");
  Serial.print(ESP.getCpuFreqMHz());
  Serial.println("MHz");  
}

void esp32_2432S028R_Init(void)
{ 
  // getChipInfo();  
  tft.init();
  if (nvMem.loadConfig(&Settings))
    {      
     // Serial.print("Invert Colors: ");
     // Serial.println(Settings.invertColors);  
      invertColors = Settings.invertColors;           
    }  
  tft.invertDisplay(invertColors);
  cydFlipped = Settings.Rotation == 3;
  tft.setRotation(cydFlipped ? 3 : 1);
  tft.setSwapBytes(true); // Swap the colour byte order when rendering
  if (invertColors) {
    tft.writecommand(ILI9341_GAMMASET);
    tft.writedata(2);
    delay(120);
    tft.writecommand(ILI9341_GAMMASET); //Gamma curve selected
    tft.writedata(1); 
  }
  cydTouchStart();

  // Configuring screen backlight brightness using ledcontrol channel 0.
  // Using 5000Hz in 8bit resolution, which gives 0-255 possible duty cycle setting.
  // 20 kHz statt 5 kHz: kein sichtbares (auch nicht per Kamera) Flimmern
  ledcSetup(CYD_BL_CH, 20000, 8);
  ledcAttachPin(TFT_BL, CYD_BL_CH);
  if (ticketLeiseGestartet()) cydDispOn = false;   // nach stillem Update/Selbstheilung dunkel bleiben
  ledcWrite(CYD_BL_CH, cydDispOn ? Settings.Brightness : 0);
 
  //background.createSprite(WIDTH, HEIGHT); // Background Sprite
  //background.setSwapBytes(true);
  //render.setDrawer(background);  // Link drawing object to background instance (so font will be rendered on background)
  //render.setLineSpaceRatio(0.9); // Espaciado entre texto

  // Load the font and check it can be read OK
  // if (render.loadFont(NotoSans_Bold, sizeof(NotoSans_Bold)))
  if (render.loadFont(SchriftTicket, sizeof(SchriftTicket)))
  {
    Serial.println("Initialise error");
    return;
  }
  
  // RGB-LED (low-aktiv) per PWM, damit sie weich faden kann
  ledcSetup(CYD_LED_R_CH, 5000, 8); ledcAttachPin(LED_PIN,   CYD_LED_R_CH);
  ledcSetup(CYD_LED_G_CH, 5000, 8); ledcAttachPin(LED_PIN_G, CYD_LED_G_CH);
  ledcSetup(CYD_LED_B_CH, 5000, 8); ledcAttachPin(LED_PIN_B, CYD_LED_B_CH);
  ledcWrite(CYD_LED_R_CH, 255); ledcWrite(CYD_LED_G_CH, 255); ledcWrite(CYD_LED_B_CH, 255);
  pinMode(CYD_TOUCH_IRQ, INPUT);
  xTaskCreatePinnedToCore(cydUiTask, "CydUI", 3072, NULL, 6, NULL, 1);
  pData.bestDifficulty = "0";
  pData.workersHash = "0";
  pData.workersCount = 0;
  //Serial.println("=========== Fim Display ==============") ;
}

void esp32_2432S028R_AlternateScreenState(void)
{
  // BOOT-Knopf (oder Touch oben rechts): Display an/aus
  cydToggleReq = true;
}

void esp32_2432S028R_AlternateRotation(void)
{
  // BOOT-Doppelklick: 180 Grad drehen (Touch wird in cydTouch mitgespiegelt)
  cydRotateReq = true;
}

bool bottomScreenBlue = true;

void printheap(){
  Serial.print("$$ Free Heap:");
  Serial.println(ESP.getFreeHeap()); 
  // Serial.printf("### stack WMark usage: %d\n", uxTaskGetStackHighWaterMark(NULL));
}

bool createBackgroundSprite(int16_t wdt, int16_t hgt){  // Set the background and link the render, used multiple times to fit in heap
  background.createSprite(wdt, hgt) ; //Background Sprite
  // printheap();
  if (background.created()) {
      background.setColorDepth(16);
      background.setSwapBytes(true);
      render.setDrawer(background); // Link drawing object to background instance (so font will be rendered on background)
      render.setLineSpaceRatio(0.9);      
  } else {
    Serial.println("#### Sprite Error ####");
    Serial.printf("Size w:%d h:%d \n", wdt, hgt);
    printheap();
  }
  return background.created();
}

// Text in Schreibschrift: x = linker Rand / Mitte / rechter Rand (art 'l','m','r'), y = Grundlinie.
// Zu breite Werte werden verkleinert, bis sie in maxBreite passen.
static void cydText(const String &s, char art, int x, int y, int groesse, int maxBreite, uint16_t farbe, uint16_t grund) {
  render.setFontSize(groesse);
  while (groesse > 9 && (int)render.getTextWidth("%s", s.c_str()) > maxBreite) render.setFontSize(--groesse);
  y -= (SCHRIFT_ASC * groesse + SCHRIFT_EM - 1) / SCHRIFT_EM;   // Bibliothek rechnet ab Oberkante
  render.setAlignment(Align::TopLeft);
  if (art == 'r') render.rdrawString(s.c_str(), x, y, farbe, grund);
  else if (art == 'm') render.cdrawString(s.c_str(), x, y, farbe, grund);
  else render.drawString(s.c_str(), x, y, farbe, grund);
}

extern unsigned long mPoolUpdate;

void printPoolData(){
  if ((hasChangedScreen) || (mPoolUpdate == 0) || (millis() - mPoolUpdate > UPDATE_POOL_min * 60 * 1000)){     
      if (Settings.PoolAddress != "tn.vkbit.com") { 
          pData = getPoolData();             
          background.createSprite(320,50); //Background Sprite
          if (!background.created()) {    
            Serial.println("###### POOL SPRITE ERROR ######");
          // Serial.printf("Pool data W:%d H:%s D:%s\n", pData.workersCount, pData.workersHash, pData.bestDifficulty);
            printheap();        
          }       
          background.setSwapBytes(true);
          if (bottomScreenBlue) {
            cydBild(background, 0, -20, bottonPoolScreen);
            cydBild(tft, 0, 170, bottonPoolScreen, 20);      
          } else {
            cydBild(background, 0, -20, bottonPoolScreen_g);
            cydBild(tft, 0, 170, bottonPoolScreen_g, 20);
          }
                
          render.setDrawer(background); // Link drawing object to background instance (so font will be rendered on background)
          render.setLineSpaceRatio(1);
          
          const uint16_t grund = bottomScreenBlue ? CYD_GRAU : CYD_BLAU;
          cydText(String(pData.workersCount), 'm', 160, 41, 26, 80, CYD_TXT, grund);
          cydText(pData.workersHash, 'm', 266, 36, 24, 100, CYD_TXT, grund);
          cydText(pData.bestDifficulty, 'm', 54, 36, 24, 100, CYD_TXT, grund);
          background.pushSprite(0,190);      
          background.deleteSprite();
      } else {
        pData.bestDifficulty = "TESTNET";
        pData.workersHash = "TESTNET";
        pData.workersCount = 1;
        tft.fillRect(0,170,320,70, TFT_DARKGREEN);        
        background.createSprite(320,40); //Background Sprite
        background.fillSprite(TFT_DARKGREEN);
          if (!background.created()) {    
            Serial.println("###### POOL SPRITE ERROR ######");
          // Serial.printf("Pool data W:%d H:%s D:%s\n", pData.workersCount, pData.workersHash, pData.bestDifficulty);
            printheap();        
          }
        background.setFreeFont(FF24);
        background.setTextDatum(TL_DATUM);
        background.setTextSize(1);
        background.setTextColor(TFT_WHITE, TFT_DARKGREEN);        
        background.drawString("TESTNET", 50, 0, GFXFF);
        background.pushSprite(0,185);  
        mPoolUpdate = millis();
        Serial.println("Testnet");
        background.deleteSprite();
      }
  }
}



void esp32_2432S028R_MinerScreen(unsigned long mElapsed)
{
  cydLastElapsed = mElapsed;
  if (!cydDispOn) return; // Display aus: nichts zeichnen, mehr Rechenzeit fuers Minen
  mining_data data = getMiningData(mElapsed);

  printPoolData();

  if (hasChangedScreen) cydBild(tft, 0, 0, MinerScreen);
    
  hasChangedScreen = false; 
 
  int wdtOffset = 190;
  // Recreate sprite to the right side of the screen
  // in zwei Teilen (0-93, 94-162): braucht weniger Speicher am Stueck
  String laufzeit = data.timeMining; laufzeit.replace("  ", " d  ");
  for (int teil = 0; teil < 2; teil++) {
  const int oben = teil ? 94 : 0;
  createBackgroundSprite(WIDTH-5, teil ? HEIGHT-7-94 : 94);
  //Print background screen    
  cydBild(background, -190, -oben, MinerScreen);
  if (teil) {
  cydText(data.totalMHashes, 'r', 268-wdtOffset, 159-oben, 23, 76, CYD_TXT, CYD_GRAU);
  cydText(laufzeit, 'r', 314-wdtOffset, 121-oben, 19, 122, CYD_TXT, TFT_BLACK);
  } else {
  
  cydText(data.templates, 'l', 189-wdtOffset, 35, 22, 78, CYD_TXT, TFT_BLACK);
  cydText(data.bestDiff, 'l', 189-wdtOffset, 62, 22, 78, CYD_TXT, TFT_BLACK);
  cydText(data.completedShares, 'l', 189-wdtOffset, 89, 22, 78, CYD_TXT, TFT_BLACK);
  cydText(data.valids, 'm', 291-wdtOffset, 82, 30, 40, CYD_TXT, TFT_BLACK);
  // Reiter oben: Temperatur und Uhrzeit
  cydText(data.temp + "\xC2\xB0 " + data.currentTime, 'r', 284-wdtOffset, 12, 14, 56, CYD_TXT, 0x4A49);

  }
  // Push prepared background to screen
  background.pushSprite(190, oben);

  // Delete sprite to free the memory heap
  background.deleteSprite();   
  }
  // printheap();

   //Serial.println("=========== Mining Display ==============") ;
  // Create background sprite to print data at once
  createBackgroundSprite(132, 60);
  //Print background screen    
  cydBild(background, 0, -105, MinerScreen);

  cydText(data.currentHashRate, 'r', 128, 155-105, 44, 122, CYD_TXT, CYD_BLAU);

  // Push prepared background to screen
  background.pushSprite(0, 105);
  
  // Delete sprite to free the memory heap
  background.deleteSprite();  

  Serial.printf(">>> Completed %s share(s), %s Khashes, avg. hashrate %s KH/s\n",
                data.completedShares.c_str(), data.totalKHashes.c_str(), data.currentHashRate.c_str()); 
   
  #ifdef DEBUG_MEMORY
    // Print heap
    printheap();
  #endif
}

void esp32_2432S028R_ClockScreen(unsigned long mElapsed)
{
  cydLastElapsed = mElapsed;
  if (!cydDispOn) return; // Display aus: nichts zeichnen, mehr Rechenzeit fuers Minen

  if (hasChangedScreen) cydBild(tft, 0, 0, minerClockScreen);
  
  printPoolData();

  hasChangedScreen = false;

  clock_data data = getClockData(mElapsed);

 // Create background sprite to print data at once
  createBackgroundSprite(270,36);

  // Print background screen
  cydBild(background, 0, -130, minerClockScreen);
  // Hashrate
  cydText(data.currentHashRate, 'r', 97, 160-130, 33, 92, CYD_TXT, CYD_BLAU);
  cydText(data.blockHeight, 'r', 258, 160-130, 26, 100, CYD_TXT, CYD_GRAU);

  // Push prepared background to screen
  background.pushSprite(0, 130);
  // Delete sprite to free the memory heap
  background.deleteSprite(); 

  createBackgroundSprite(184,105);
  // Print background screen
  cydBild(background, -130, -3, minerClockScreen);
  
  cydText(data.btcPrice, 'l', 202-130, 17-3, 17, 78, CYD_TXT, 0x4A49);
  cydText(data.currentTime, 'm', 222-130, 88-3, 68, 176, CYD_TXT, TFT_BLACK);

  // Push prepared background to screen
  background.pushSprite(130, 3);

  // Delete sprite to free the memory heap
  background.deleteSprite();   

  Serial.printf(">>> Completed %s share(s), %s Khashes, avg. hashrate %s KH/s\n",
                data.completedShares.c_str(), data.totalKHashes.c_str(), data.currentHashRate.c_str());

  #ifdef DEBUG_MEMORY
  // Print heap
  printheap();
  #endif
}

void esp32_2432S028R_GlobalHashScreen(unsigned long mElapsed)
{
  cydLastElapsed = mElapsed;
  if (!cydDispOn) return; // Display aus: nichts zeichnen, mehr Rechenzeit fuers Minen
  if (hasChangedScreen) cydBild(tft, 0, 0, globalHashScreen);
  
  printPoolData();
  
  hasChangedScreen = false;
  
  coin_data data = getCoinData(mElapsed);

  // Create background sprite to print data at once
  createBackgroundSprite(169,105);
  // Print background screen
  cydBild(background, -160, -3, globalHashScreen);
  
  cydText(data.btcPrice, 'l', 202-160, 17-3, 17, 58, CYD_TXT, 0x4A49);
  cydText(data.currentTime, 'r', 312-160, 17-3, 17, 45, CYD_TXT, 0x4A49);
  cydText(data.halfHourFee, 'r', 304-160, 65-3, 16, 120, CYD_TXT, TFT_BLACK);
  cydText(data.netwrokDifficulty, 'r', 304-160, 100-3, 16, 120, CYD_TXT, TFT_BLACK);
  // Push prepared background to screen
  background.pushSprite(160, 3);
  // Delete sprite to free the memory heap
  background.deleteSprite();   

 // Create background sprite to print data at once
  createBackgroundSprite(280,30);
  // Print background screen
  cydBild(background, 0, -139, globalHashScreen);
  //background.fillSprite(TFT_CYAN);
  // Print Global Hashrate
  cydText(data.globalHashRate, 'r', 278, 162-139, 24, 100, CYD_TXT, CYD_BLAU);

  // Draw percentage rectangle
  int x2 = 2 + (138 * data.progressPercent / 100);
  background.fillRect(2, 149-139, x2, 168, CYD_TXT);

  // Print Remaining BLocks
  data.remainingBlocks.replace("BLOCKS", "Blocks");
  cydText(data.remainingBlocks, 'm', 72, 164-139, 15, 130, CYD_DUNKEL, CYD_TXT);

  // Push prepared background to screen
  background.pushSprite(0, 139);
  // Delete sprite to free the memory heap
  background.deleteSprite();   

 // Create background sprite to print data at once
  createBackgroundSprite(144,38);
  // Print background screen
  cydBild(background, -5, -100, globalHashScreen);
  //background.fillSprite(TFT_CYAN);
  // Print BlockHeight
  cydText(data.blockHeight, 'r', 146-5, 130-100, 36, 134, CYD_TXT, 0x3000);

  // Push prepared background to screen
  background.pushSprite(5, 100);
  // Delete sprite to free the memory heap
  background.deleteSprite();   

  Serial.printf(">>> Completed %s share(s), %s Khashes, avg. hashrate %s KH/s\n",
                data.completedShares.c_str(), data.totalKHashes.c_str(), data.currentHashRate.c_str());

  #ifdef DEBUG_MEMORY
  // Print heap
  printheap();
  #endif
}
void esp32_2432S028R_BTCprice(unsigned long mElapsed)
{
  cydLastElapsed = mElapsed;
  if (!cydDispOn) return; // Display aus: nichts zeichnen, mehr Rechenzeit fuers Minen
  
  if (hasChangedScreen) cydBild(tft, 0, 0, priceScreen);
  printPoolData();
  hasChangedScreen = false;

  clock_data data = getClockData(mElapsed);

 // Create background sprite to print data at once
  createBackgroundSprite(270,36);

  // Print background screen
  cydBild(background, 0, -130, priceScreen);
  // Hashrate
  cydText(data.currentHashRate, 'r', 97, 160-130, 33, 92, CYD_TXT, CYD_BLAU);
  cydText(data.blockHeight, 'r', 258, 160-130, 26, 100, CYD_TXT, CYD_ROT);

  // Push prepared background to screen
  background.pushSprite(0, 130);
  // Delete sprite to free the memory heap
  background.deleteSprite(); 

  createBackgroundSprite(184,105);
  // Print background screen
  cydBild(background, -130, -3, priceScreen);
  
  cydText(data.currentTime, 'l', 202-130, 17-3, 17, 78, CYD_TXT, 0x4A49);
  cydText(data.btcPrice, 'm', 222-130, 84-3, 52, 176, CYD_TXT, TFT_BLACK);

  // Push prepared background to screen
  background.pushSprite(130, 3);

  // Delete sprite to free the memory heap
  background.deleteSprite();   

  Serial.printf(">>> Completed %s share(s), %s Khashes, avg. hashrate %s KH/s\n",
                data.completedShares.c_str(), data.totalKHashes.c_str(), data.currentHashRate.c_str());

  #ifdef DEBUG_MEMORY
  // Print heap
  printheap();
  #endif
}

void esp32_2432S028R_LoadingScreen(void)
{
  tft.fillScreen(TFT_BLACK);
  cydBild(tft, 0, 33, initScreen);
  tft.setTextColor(CYD_TXT);
  tft.drawString("v" TICKET_VERSION, 24, 170, FONT2);
  // delay(2000);
  // tft.fillScreen(TFT_BLACK);
  // cydBild(tft, 0, 0, MinerScreen);
}

// Startbild: statt "Verbinde ..." die Adresse der Einstellungsseite zeigen
void cydAdresseZeigen(const String &a, const String &b) {
  createBackgroundSprite(142, 32); background.fillSprite(TFT_BLACK);
  cydText(a, 'r', 134, 13, 14, 140, CYD_TXT, TFT_BLACK); cydText(b, 'r', 134, 28, 15, 140, CYD_TXT, TFT_BLACK);
  background.pushSprite(170, 53); background.deleteSprite();
}

// "Eine Nachricht fuer dich": QR-Code mit dem hinterlegten Link, bis aufs Display getippt wird
static void cydQrMalen(esp_qrcode_handle_t q) {
  int n = esp_qrcode_get_size(q), g = 192 / (n + 6); if (g < 2) return;
  int r = (n + 6) * g, x0 = 222 - r / 2, y0 = 120 - r / 2;
  tft.fillRoundRect(x0, y0, r, r, 6, CYD_TXT);
  for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) if (esp_qrcode_get_module(q, x, y)) tft.fillRect(x0 + (x + 3) * g, y0 + (y + 3) * g, g, g, TFT_BLACK);
}
bool cydGrussZeigen(const String &url) {
  tft.fillScreen(TFT_BLACK);
  esp_qrcode_config_t c = {cydQrMalen, 12, ESP_QRCODE_ECC_LOW};
  if (esp_qrcode_generate(&c, url.c_str()) != ESP_OK) return false;
  createBackgroundSprite(122, 118); background.fillSprite(TFT_BLACK);
  cydText("Eine", 'm', 61, 34, 32, 118, CYD_TXT, TFT_BLACK); cydText("Nachricht", 'm', 61, 66, 28, 118, CYD_TXT, TFT_BLACK); cydText("f\xC3\xBCr dich!", 'm', 61, 98, 32, 118, CYD_TXT, TFT_BLACK);
  background.pushSprite(2, 6); background.deleteSprite();
  createBackgroundSprite(122, 104); background.fillSprite(TFT_BLACK);
  cydText("QR-Code mit dem", 'm', 61, 16, 15, 118, CYD_TXT, TFT_BLACK); cydText("Handy scannen", 'm', 61, 32, 15, 118, CYD_TXT, TFT_BLACK);
  cydText("Fertig gelesen?", 'm', 61, 66, 15, 118, CYD_TXT, TFT_BLACK); cydText("Hier tippen", 'm', 61, 82, 15, 118, CYD_TXT, TFT_BLACK);
  background.pushSprite(2, 130); background.deleteSprite();
  cydGrussWeiter = false; cydGrussSeit = millis() | 1;
  return true;
}
bool cydGrussFertig() { if (cydGrussWeiter) cydGrussSeit = 0; return cydGrussWeiter; }

void esp32_2432S028R_SetupScreen(void)
{
  tft.fillScreen(TFT_BLACK);
  if (!cydDispOn && !strcmp(Settings.BtcWallet, DEFAULT_WALLETID)) { cydDispOn = true; ledcWrite(CYD_BL_CH, Settings.Brightness); }  // Ersteinrichtung immer sichtbar
  cydBild(tft, 0, 33, setupModeScreen);
}

void esp32_2432S028R_AnimateCurrentScreen(unsigned long frame)
{
}

char currentScreen = 0;
static uint32_t cydLastShares = 0, cydLastValids = 0;
extern volatile uint32_t shares, valids;
extern bool hashrateRepeat;

// ---- UI-Task: Touch + Hintergrundlicht + LEDs (laeuft unabhaengig vom Monitor) ----
static void cydSetLed(uint8_t r, uint8_t g, uint8_t b) {
  // low-aktiv: 255 = aus
  ledcWrite(CYD_LED_R_CH, 255 - r);
  ledcWrite(CYD_LED_G_CH, 255 - g);
  ledcWrite(CYD_LED_B_CH, 255 - b);
}

static void cydApplyDisplay(bool on) {
  cydDispOn = on;
  cydLastAction = millis();
  if (on) {
    hasChangedScreen = true;   // alles frisch zeichnen
    cydRedrawReq = true;
    ledcWrite(CYD_BL_CH, Settings.Brightness);
  } else {
    ledcWrite(CYD_BL_CH, 0);
    cydSetLed(0, 0, 0);
  }
  Serial.printf("Display %s\n", on ? "AN" : "AUS");
}

static void cydHandleTap(int16_t t_x, int16_t t_y) {
  cydLastAction = millis();
  if (!cydDispOn) { cydApplyDisplay(true); return; }  // Tippen weckt das Display
  if (cydGrussSeit) { if (millis() - cydGrussSeit > 3000) cydGrussWeiter = true; return; }   // nicht aus Versehen beim Einstecken
  if (((t_x > 109) && (t_x < 211)) && ((t_y > 185) && (t_y < 241))) {
    bottomScreenBlue ^= true;                          // Farbe der Pool-Leiste
    hasChangedScreen = true;
  } else if ((t_x > 235) && (t_y < 16)) {
    cydApplyDisplay(false);                            // oben rechts: Display aus
    return;
  } else if (t_x >= 160) {
    currentDisplayDriver->current_cyclic_screen = (currentDisplayDriver->current_cyclic_screen + 1) % currentDisplayDriver->num_cyclic_screens;
  } else {
    int n = currentDisplayDriver->current_cyclic_screen - 1;
    if (n < 0) n = currentDisplayDriver->num_cyclic_screens - 1;
    currentDisplayDriver->current_cyclic_screen = n;
  }
  cydFlashColor = 1; cydFlashUntil = millis() + 120;   // kurzer gruener Blitz als Rueckmeldung
  cydRedrawReq = true;
}

static uint8_t cydSin8(uint32_t ph) {               // 0..255 Dreieck->weich
  ph &= 511; uint32_t v = ph < 256 ? ph : 511 - ph;
  return (v * v) >> 8;
}

static void cydLedShow(unsigned long now) {
  if (!cydDispOn) { cydSetLed(0, 0, 0); return; }
  // Neuer 32-Bit-Share oder gar ein Block: goldenes/weisses Blitzen
  if (shares != cydLastShares) { cydLastShares = shares; cydFlashColor = 2; cydFlashUntil = now + 1500; }
  if (valids != cydLastValids) { cydLastValids = valids; cydFlashColor = 0; cydFlashUntil = now + 60000; }
  if ((int32_t)(cydFlashUntil - now) > 0) {
    bool blink = ((now / 80) & 1);
    if (cydFlashColor == 1) cydSetLed(0, 160, 0);
    else if (cydFlashColor == 2) blink ? cydSetLed(255, 140, 0) : cydSetLed(0, 0, 0);
    else blink ? cydSetLed(255, 255, 255) : cydSetLed(255, 0, 0);
    return;
  }
  switch (mMonitor.NerdStatus) {
    case NM_waitingConfig:   // Einrichtung: rotes Atmen
      cydSetLed(cydSin8(now / 4), 0, 0); break;
    case NM_Connecting:      // Verbinden: blaues Blinken
      ((now / 400) & 1) ? cydSetLed(0, 0, 200) : cydSetLed(0, 0, 0); break;
    case NM_hashing: {       // Minen: langsamer Regenbogen
      uint32_t h = (now / 12) % 768; uint8_t r, g, b;
      if (h < 256)      { r = 255 - h; g = h;       b = 0; }
      else if (h < 512) { h -= 256; r = 0;     g = 255 - h; b = h; }
      else              { h -= 512; r = h;     g = 0;       b = 255 - h; }
      cydSetLed(r >> 1, g >> 1, b >> 1);  // halbe Helligkeit reicht, blendet sonst
      break; }
    default: cydSetLed(0, 0, 0);
  }
}

static void cydSendShot() {   // Bildschirm aus dem ILI9341 zuruecklesen (RGB565, zeilenweise)
  static uint16_t zeileBuf[320];
  Serial.printf("BILD565 320 240\n");
  for (int y = 0; y < 240; y++) { tft.readRect(0, y, 320, 1, zeileBuf); Serial.write((uint8_t*)zeileBuf, sizeof(zeileBuf)); }
  Serial.println("\nENDE");
}

static void cydUiTask(void *) {
  bool wasDown = false;
  unsigned long downSince = 0;
  String zeile;
  bool zuLang = false;
  for (;;) {
    unsigned long now = millis();
    if (cydToggleReq) { cydToggleReq = false; cydApplyDisplay(!cydDispOn); }
    if (cydDispOn && now - cydLastAction >= CYD_AUTO_AUS_MS) { Serial.println("Auto-Aus nach 30 min"); cydApplyDisplay(false); }

    // Touch: IRQ-Pin ist LOW solange beruehrt -> SPI nur dann abfragen
    // Touch: IRQ-Pin ist LOW solange beruehrt -> nur dann messen
    bool down = false; int16_t t_x = 0, t_y = 0;
    bool irq = digitalRead(CYD_TOUCH_IRQ) == LOW;
    if (irq) down = cydTouch(t_x, t_y);
    if (down && !wasDown) { downSince = now; Serial.printf("Touch %d %d\n", t_x, t_y); cydHandleTap(t_x, t_y); }  // reagiert sofort beim Antippen
    wasDown = down || (wasDown && irq && now - downSince < 3000);

    // USB-Konsole: "bild" = Bildschirmfoto, "tipp X Y" = Beruehrung einspeisen, "knopf" = BOOT
    while (Serial.available()) {
      char c = Serial.read();
      if (c == '\r') continue;
      if (c != '\n') { if (zeile.length() < 120) zeile += c; else zuLang = true; continue; }
      zeile.trim();
      if (zuLang) { Serial.println("Zeile zu lang, ignoriert"); zeile = ""; zuLang = false; continue; }
      int x, y;
      if (zeile == "bild") cydShotReq = true;
      else if (zeile == "knopf") cydToggleReq = true;
      else if (zeile == "netz") Serial.printf("WLAN %s, IP %s, RSSI %d, Kanal %d, Laufzeit %lu s\n", WiFi.status() == WL_CONNECTED ? "verbunden" : "getrennt", WiFi.localIP().toString().c_str(), WiFi.RSSI(), WiFi.channel(), millis() / 1000);
      else if (sscanf(zeile.c_str(), "statistik %d", &x) == 1) {   // Statistik ueber Neustarts behalten an/aus
        if (Settings.saveStats) saveStat();
        Settings.saveStats = x != 0; nvMem.saveConfig(&Settings);
        Serial.printf("Statistik behalten: %s, Neustart\n", Settings.saveStats ? "an" : "aus"); delay(300); ESP.restart();
      }
      else if (zeile.startsWith("stat ")) {   // Statistik von Hand setzen (z. B. nach dem Flashen): stat Mhashes shares valids templates laufzeit_s bestdiff
        extern uint32_t Mhashes, hashes, templates, totalKHashes; extern uint64_t upTime; extern double best_diff;
        unsigned long mh, sh, va, te, up; double bd;
        if (sscanf(zeile.c_str(), "stat %lu %lu %lu %lu %lu %lf", &mh, &sh, &va, &te, &up, &bd) == 6) {
          Mhashes = mh; shares = sh; valids = va; templates = te; upTime = up; best_diff = bd;
          totalKHashes = Mhashes * 1000 + hashes / 1000;   // sonst einmaliger Sprung in der Hashrate
          saveStat(); hasChangedScreen = true;
          Serial.printf("Statistik gesetzt: %lu MH, %lu Shares, %lu Bloecke, %lu Templates, %lu s, Best %.4f\n", mh, sh, va, te, up, bd);
        } else Serial.println("Format: stat Mhashes shares valids templates laufzeit_s bestdiff");
      }
      else if (zeile == "neustart") { Serial.println("Neustart"); saveStat(); delay(300); ESP.restart(); }
      else if (zeile == "version") Serial.printf("Ticket %s (%d)\n", TICKET_VERSION, TICKET_BUILD);
      else if (zeile == "update") { Serial.println("Suche Update"); ticketUpdateSofort(); }
      else if (zeile.startsWith("updatequelle ")) { ticketUpdateQuelle(zeile.substring(13)); Serial.println("ok"); }
      else if (zeile == "passwortweg") { ticketPasswortWeg(); Serial.println("ok, Passwort der Oberflaeche geloescht"); }
      else if (zeile.startsWith("gruss ")) Serial.println(ticketGrussSetzen(zeile.substring(6)) ? "Nachricht gespeichert" : "Link ungueltig");
      else if (zeile == "wlanaus") { Serial.println("Test: WLAN wird getrennt"); WiFi.setAutoReconnect(false); WiFi.disconnect(false, false); }
      else if (zeile == "drehen") { Serial.println("ok"); cydRotateReq = true; }
      else if (sscanf(zeile.c_str(), "tipp %d %d", &x, &y) == 2) { Serial.println("ok"); cydHandleTap(x, y); }
      else if (zeile.startsWith("wallet ")) {   // Empfangsadresse setzen, ohne WLAN-Portal
        String w = zeile.substring(7); w.trim();
        if (ticketWalletOk(w)) {
          strncpy(Settings.BtcWallet, w.c_str(), sizeof(Settings.BtcWallet) - 1); Settings.BtcWallet[sizeof(Settings.BtcWallet) - 1] = 0; nvMem.saveConfig(&Settings);
          Serial.println("Wallet gespeichert, Neustart"); saveStat(); delay(300); ESP.restart();
        } else Serial.println("Adresse ungueltig");
      }
      else if (sscanf(zeile.c_str(), "hell %d", &x) == 1 && x >= 5 && x <= 255) {   // Hintergrundbeleuchtung setzen + speichern
        Settings.Brightness = x; if (cydDispOn) ledcWrite(CYD_BL_CH, x); nvMem.saveConfig(&Settings); Serial.printf("Helligkeit %d gespeichert\n", x);
      }
      else if (sscanf(zeile.c_str(), "invert %d", &x) == 1) {   // Farbinvertierung live umschalten + speichern
        Settings.invertColors = x != 0; invertColors = Settings.invertColors; tft.invertDisplay(invertColors); nvMem.saveConfig(&Settings);
        Serial.printf("Invertierung %d gespeichert\n", x != 0);
      }
      else if (zeile == "info") Serial.printf("Wallet %s Pool %s:%d Heap %u Hell %d Invert %d Rotation %d Display %s Statistik %s\n", Settings.BtcWallet, Settings.PoolAddress.c_str(), Settings.PoolPort, ESP.getFreeHeap(), Settings.Brightness, Settings.invertColors, Settings.Rotation, cydDispOn ? "an" : "aus", Settings.saveStats ? "an" : "aus");
      zeile = "";
    }

    // Monitor laeuft noch nicht (WLAN-Einrichtung): Foto hier machen, sonst nie parallel zum Monitor zeichnen
    const bool monitorRuht = now - cydMonitorSeen > 15000;   // waehrend der Einrichtung zeichnet er nie
    if (cydShotReq && monitorRuht) { cydShotReq = false; cydSendShot(); }
    if (cydRotateReq && monitorRuht) {   // Einrichtungsbild: speichern + neu starten
      Settings.Rotation = Settings.Rotation == 3 ? 1 : 3; nvMem.saveConfig(&Settings);
      Serial.printf("Rotation %d gespeichert, Neustart\n", Settings.Rotation); saveStat(); delay(300); ESP.restart();
    }
    cydLedShow(now);
    vTaskDelay(20 / portTICK_PERIOD_MS);
  }
}

// Monitor-Task (alle 40 ms): Bildwechsel nach Touch sofort zeichnen
void esp32_2432S028R_DoLedStuff(unsigned long frame)
{
  if (currentScreen != currentDisplayDriver->current_cyclic_screen) hasChangedScreen = true; // war "^=": konnte Bildreste stehen lassen
  currentScreen = currentDisplayDriver->current_cyclic_screen;
  cydMonitorSeen = millis();
  if (cydShotReq) { cydShotReq = false; cydSendShot(); }
  if (cydRotateReq) {   // nur hier drehen: TFT gehoert dem Monitor-Task
    cydRotateReq = false;
    cydFlipped = !cydFlipped;
    tft.setRotation(cydFlipped ? 3 : 1);
    tft.fillScreen(TFT_BLACK);
    Settings.Rotation = cydFlipped ? 3 : 1; nvMem.saveConfig(&Settings);
    Serial.printf("Rotation %d gespeichert\n", Settings.Rotation);
    hasChangedScreen = true; cydRedrawReq = true;
    cydFlashColor = 1; cydFlashUntil = millis() + 120;
    cydLastAction = millis();
  }
  if (cydRedrawReq && cydDispOn) {
    cydRedrawReq = false;
    hashrateRepeat = true;
    currentDisplayDriver->cyclic_screens[currentDisplayDriver->current_cyclic_screen](cydLastElapsed);
    hashrateRepeat = false;
  }
}

CyclicScreenFunction esp32_2432S028RCyclicScreens[] = {esp32_2432S028R_MinerScreen, esp32_2432S028R_ClockScreen, esp32_2432S028R_GlobalHashScreen, esp32_2432S028R_BTCprice};

DisplayDriver esp32_2432S028RDriver = {
    esp32_2432S028R_Init,
    esp32_2432S028R_AlternateScreenState,
    esp32_2432S028R_AlternateRotation,
    esp32_2432S028R_LoadingScreen,
    esp32_2432S028R_SetupScreen,
    esp32_2432S028RCyclicScreens,
    esp32_2432S028R_AnimateCurrentScreen,
    esp32_2432S028R_DoLedStuff,
    SCREENS_ARRAY_SIZE(esp32_2432S028RCyclicScreens),
    0,
    WIDTH,
    HEIGHT};
#endif
