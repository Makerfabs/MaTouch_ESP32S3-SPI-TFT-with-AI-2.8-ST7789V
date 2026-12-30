#pragma once
#include <Arduino.h>

// All calls run on the application loop; no network wait is allowed here.
namespace devicesetup {
void begin();
void loop();
bool complete();
bool apActive();
String apName();
String apPassword(); // Only returned through the protected access-details action.
bool shortenApPassword(); // Explicit action; existing configured keys otherwise remain valid.
bool canChangeApPassword();
bool setApPassword(const String& password);
String savedSsid();
bool connectionBusy();
bool testCredentials(const String& ssid, const String& password);
const char* connectionState();
const char* connectionError();
bool save(bool finish);
void reconnect(const uint8_t* bssid = nullptr);
bool reset(bool factory);
}
