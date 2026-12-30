#pragma once
#include <Arduino.h>
namespace birdnetevents {
void begin();
void loop();
String server();
String source();
const char* status();
bool online();
bool save(const String& server, const String& source);
}
