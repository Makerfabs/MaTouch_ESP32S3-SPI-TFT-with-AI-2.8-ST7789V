# MaTouch AI ESP32-S3 Water Meter Reader V4.0

Read five integer digits on a mechanical water meter using the onboard camera and 2.8-inch display of the MaTouch AI ESP32-S3 V1.1. The three INT8 models run offline.

## Build and flash from a PC

1. Download [MaTouch_V4_ESP32S3_Ready.zip](./MaTouch_V4_ESP32S3_Ready.zip) from this folder and extract it. The firmware source includes all three models.
2. Install [ESP-IDF 5.5.4 for Windows](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/get-started/windows-setup.html). Open ESP-IDF PowerShell and change to the extracted `matouch_meter` folder containing `CMakeLists.txt`. Build and verify the application.

   ```powershell
   idf.py build
   python .\verify_build.py --build-dir build
   ```

3. Connect a USB data cable to the **USB-TTL** port. Find the COM port in Device Manager and close other serial monitors. Hold **FLASH**, press and release **RESET**, then release **FLASH**.
4. Replace `COM6` with your port. Flashing replaces the current firmware.

   ```powershell
   idf.py -p COM6 flash
   idf.py -p COM6 monitor
   ```

5. Press **RESET** once the monitor opens. Check for `self-test PASS` for `detector`, `corners` and `wheels-v1`.

## Read a meter

Keep all five wheels visible and avoid glare. Check the straightened strip at the bottom left of the display. Hold the camera steady until the dashes turn into cyan digits. The reader checks for three matching readings among the last five valid observations. It preserves leading zeros and skips the decimal dials.

To reproduce training, download [MaTouch_V4_Repro.zip](https://github.com/Makerfabs/MaTouch_ESP32S3-SPI-TFT-with-AI-2.8-ST7789V/releases/download/water-meter-v4.0/MaTouch_V4_Repro.zip) from the [V4.0 release](https://github.com/Makerfabs/MaTouch_ESP32S3-SPI-TFT-with-AI-2.8-ST7789V/releases/tag/water-meter-v4.0). It includes the same firmware, datasets, labels and training tools. Start with `repro_v4/README.md` (Chinese). Leave the three dataset ZIPs compressed.
