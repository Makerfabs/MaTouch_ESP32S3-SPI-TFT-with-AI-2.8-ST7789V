# BirdNETMic · MaTouch streaming firmware

This sketch is dedicated to the Makerfabs MaTouch ESP32-S3 2.8-inch ST7789V board.
See the [installation and usage guide](../README.md).

## Included

- INMP441 Philips I2S capture: BCLK GPIO42, WS GPIO2, data GPIO41; left channel, mono 16-bit PCM output.
- Wi-Fi setup, saved credentials and automatic backup AP access.
- RTSP, browser Listen, gain, high-pass and optional adaptive noise reduction.
- BirdNET-Go live detection events, ST7789 display and GT911 touch navigation.
- Temperature protection/recovery, logs, time sync and stream schedules.

## Removed

SD recording, battery monitoring, field power management, software antenna switching, MQTT/Home Assistant and all OTA update interfaces have been removed. Install future firmware through USB. PubSubClient is no longer required.

## Arduino IDE

Keep the existing working ESP32 core and library installation. Select ESP32S3 Dev Module, 16MB flash, OPI PSRAM and 3MB APP / 9MB FATFS partitions. External libraries: ArduinoJson, Adafruit ST7735 and ST7789 Library, Adafruit GFX Library, Adafruit BusIO and bb_captouch.

The board has two INMP441 microphones; this firmware retains the existing left-channel capture path. Bird identification runs on the Windows computer. Configure its BirdNET-Go server at /birdnet.

Wi-Fi and AP-password settings keep their saved binary layout. BirdNET-Go settings, gain and the existing display/touch behavior remain. The interface stays in English.

The user compiles, flashes and verifies the firmware on hardware.
