#pragma once
#include <Arduino.h>
void ticketUpdateTick();                 // regelmaessig aus loop() aufrufen
void ticketUpdateSofort();
void ticketUpdateIn(uint32_t ms);
void ticketUpdateQuelle(const String &url);
void ticketNeustart();                   // Statistik sichern, neu starten; war das Display aus, bleibt es aus
bool ticketLeiseGestartet();
