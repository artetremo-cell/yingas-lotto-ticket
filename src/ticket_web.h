#pragma once
#include <Arduino.h>
void ticketWebTick();                       // aus loop()
int32_t ticketZeitversatz(uint32_t utc);    // Sekunden zur Weltzeit inkl. Sommerzeit
void ticketPasswortWeg();                   // Notfall ueber USB: Oberflaechen-Passwort vergessen
bool ticketWlanNeu();                       // WLAN komplett neu aufbauen (haengt manchmal trotz "verbunden")
bool ticketGrussSetzen(const String &url);   // USB: Link zu einer persoenlichen Nachricht ("-" = keine)
bool ticketWalletOk(const String &w);
