#pragma once
#include <Arduino.h>

// Called from the application loop; SPI is never used by the audio task.
namespace matouchdisplay {
void loop();
void clearBird();
// Main-loop queue consumer supplies BirdNET-Go detection events; no audio-task access.
void updateBird(const String& name, const String& scientific, const String& detectedAt,
                uint8_t confidence, uint32_t ageSeconds, bool available);
}
