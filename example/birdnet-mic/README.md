# BirdNETMic for MaTouch ESP32-S3

Bird audio capture and display firmware for the **Makerfabs MaTouch ESP32-S3 SPI TFT with AI 2.8-inch ST7789V**. The board streams audio over Wi-Fi to BirdNET-Go on a Windows computer and displays new detection results. **Bird identification runs on the computer; the ESP32 does not run the recognition model.**

This project is based on [Sukecz/esp32-birdnet-mic](https://github.com/Sukecz/esp32-birdnet-mic). The original MIT license and copyright notice are retained.

## Hardware and features

- ESP32-S3 with 16 MB flash and 8 MB OPI PSRAM.
- ST7789V display in landscape orientation, 320 × 240, with GT911 touch.
- Two onboard INMP441 microphones. The current firmware captures only the left channel and outputs mono 16-bit PCM.
- Philips I²S input: BCLK GPIO42, WS GPIO2 and DATA GPIO41. MCLK is unused.
- Browser-based Wi-Fi setup, backup access point, Listen playback, RTSP streaming, microphone gain, high-pass filtering and optional adaptive noise reduction.
- Temperature protection and recovery, logs, time synchronization, streaming schedules, sleep outside the streaming window and scheduled restarts.
- STATUS and BIRDS display pages. Tap the corresponding bottom tab to switch pages. The device interface is in English.

SD recording, battery monitoring, field power management, software antenna switching, MQTT/Home Assistant and OTA have been removed. Use USB for future firmware updates.

## 1. Install the development environment

1. Install Arduino IDE and the Espressif ESP32 board package through Boards Manager.
2. The project's dependency record specifies ESP32 **4.0.0-RC1**. The original development environment also used **4.0.0-RC1-cn**. Compatibility with other versions requires verification. If the prerelease is not listed, use the [Espressif development package index](https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_dev_index.json).
3. Install the following libraries and their dependencies:

| Library | Version | Purpose |
| --- | --- | --- |
| ArduinoJson | 7.0.4 | BirdNET-Go event parsing and JSON |
| Adafruit ST7735 and ST7789 Library | 1.11.0 | Display driver |
| Adafruit GFX Library | 1.12.6 | Graphics |
| Adafruit BusIO | 1.17.4 | Display library dependency |
| bb_captouch by Larry Bank | 1.3.1 | GT911 touch |

The versions above match the libraries installed in the development environment. Compatibility of the complete firmware still requires compilation and hardware verification. PubSubClient, LVGL and Arduino_GFX are not required.

## 2. Compile and upload over USB

1. Download and extract the repository. Open [esp32-birdnet-mic.ino](esp32-birdnet-mic/esp32-birdnet-mic.ino). Keep the complete `esp32-birdnet-mic` folder, including its source and header files.
2. Select these board options:

| Option | Setting |
| --- | --- |
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB |
| PSRAM | OPI PSRAM |
| Partition Scheme | 3MB APP / 9MB FATFS for 16MB flash |
| Port | The USB serial port assigned to the board |

3. Connect the board using a USB data cable, then compile and upload. Keep other USB and upload options consistent with a working configuration for your board. Serial logs use **115200 baud**.
4. For ordinary updates, leave `Erase All Flash Before Sketch Upload` set to Disabled to retain Wi-Fi, audio and BirdNET-Go settings. Erase flash only when intentionally clearing saved settings.

`WebUI_gz.h` and `SetupAssets_gz.h` already contain the device web pages. A normal firmware build does not require running the web asset generator or installing Node.js or Python. Keep both headers in the sketch folder.

## 3. Set up Wi-Fi

1. After startup, connect to the device access point named `BirdNETMic-XXXXXX`. Before initial setup is complete, this access point does not require a password.
2. Open `http://192.168.4.1/` in a browser, select your home Wi-Fi network, enter its password and click **Connect**.
3. After the connection test succeeds, save the device access point name and password shown on the page, then click **Finish setup**. The backup access point will then use the displayed password.
4. Reconnect your phone or computer to the same LAN as the board and open `http://BOARD-IP/`. Find the board's IP address on its display, in the serial logs or in your router's client list.

After approximately 15 seconds without a home Wi-Fi connection, the device provides a backup access point for recovering its settings. The main web page shows device status and offers gain, high-pass filter and **Listen** controls. Listen volume affects browser playback only; Microphone gain affects the transmitted audio.

## 4. Receive audio with BirdNET-Go on Windows

1. Install and start BirdNET-Go on Windows using the [official BirdNET-Go instructions](https://github.com/tphakala/birdnet-go). Keep the computer and board on the same LAN.
2. Add this RTSP audio source in BirdNET-Go:

   ```text
   rtsp://BOARD-IP:8554/audio1
   ```

3. The primary stream uses TCP. Confirm that Stream 1 is enabled in the device web page. The second RTSP stream is another streaming output, not a second microphone input or stereo audio.
4. Wait for BirdNET-Go to receive audio and save new detections. Use Listen and adjust microphone gain as needed to avoid persistent clipping.

DHCP reservations for the computer and board are recommended to keep their addresses stable after restarts.

## 5. Display detection results

Open `http://BOARD-IP/birdnet` and enter:

| Field | Value |
| --- | --- |
| BirdNET-Go address on your Windows PC | `http://PC-LAN-IP:8080`, using your actual service port |
| Audio source URL | The exact RTSP source URL configured in BirdNET-Go. Leave empty to use this board's current IP address and `/audio1`. |

Save the settings, reload the page and check the Event connection status. Tap **BIRDS** at the bottom of the display and wait for a new detection.

- The computer and board have different IP addresses. Enter each address in the correct field.
- Do not use `localhost` or `127.0.0.1` for the computer address; those addresses refer to the ESP32 itself when accessed from the board.
- BirdNET-Go must accept LAN connections, rather than listening only on a loopback address. If needed, allow inbound connections to its actual service port through Windows Firewall on your private network.
- Results use BirdNET-Go's SSE stream of new detections. Your BirdNET-Go version must provide the expected event interface and audio source information. An interface requiring login may prevent the connection.
- The display shows the English common name, scientific name, confidence and timestamp. After a restart, it waits for new events and does not load historical detections.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| No serial port or upload failure | USB data cable, drivers, port selection and whether the board needs to enter download mode |
| Blank or incorrect display | Board model, OPI PSRAM, display libraries and initialization logs |
| Web controls work but BirdNET-Go receives no audio | RTSP URL, Stream 1 enable switch, TCP transport and LAN connectivity |
| Event connection succeeds but no bird name appears | Wait for a new detection after saving the connection and verify that the audio source URL matches exactly |
| BIRDS reports an offline connection | Computer IP, service port, listening address, firewall and API access requirements |
| Distorted audio or persistent clipping | Reduce Microphone gain and check Listen playback and the level meter |
| Temperature protection is active | Improve cooling, wait for the required cooling period and acknowledge the warning as instructed |

## Project notes

- This version supports MaTouch only. Other boards and PDM/MSB microphone configurations from the original project are not supported.
- Page transitions use a full-page PSRAM buffer; ordinary status updates redraw only the affected regions. SPI transfers still take time.
- Source checks and mocked-browser checks do not replace hardware validation. After changing board packages or library versions, verify audio capture, sustained streaming, bird results, touch navigation and temperature recovery.
- Editable web sources are in `esp32-birdnet-mic/webui/src/`. This reduced distribution does not include the complete web build toolchain. After changing web sources, regenerate the embedded headers in the complete development project for those changes to appear on the device.
- See [LICENSE](LICENSE) for licensing terms.
