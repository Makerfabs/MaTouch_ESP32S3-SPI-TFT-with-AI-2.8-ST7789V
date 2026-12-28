# MaTouch AI ESP32-S3 Water Meter Reader V4.0

Read five integer digits on a mechanical water meter using the onboard camera and 2.8-inch display of the MaTouch AI ESP32-S3 V1.1. The three INT8 models run offline.

## Downloads

| Package | Size | Use it to |
| --- | ---: | --- |
| [MaTouch_V4_ESP32S3_Ready.zip](https://github.com/Makerfabs/MaTouch_ESP32S3-SPI-TFT-with-AI-2.8-ST7789V/raw/refs/heads/main/example/water_meter/MaTouch_V4_ESP32S3_Ready.zip) | 3.14 MiB | Build and flash the firmware with all three models. |
| [MaTouch_V4_Repro.zip](https://github.com/Makerfabs/MaTouch_ESP32S3-SPI-TFT-with-AI-2.8-ST7789V/raw/refs/heads/main/example/water_meter/MaTouch_V4_Repro.zip) | 10.05 MiB | Train the detector and Corners, run wheels-v1, export ONNX and quantize for ESP32-S3. |

**To run the board, download only the firmware ZIP.** No training datasets or Python training environment are needed.

## Build and flash from a PC

1. Extract `MaTouch_V4_ESP32S3_Ready.zip` from the table above.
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

## Datasets for training

Extract `MaTouch_V4_Repro.zip`. The package includes the training code, reference models, label index and fixed split. Download the photos separately from the original projects.

| Dataset | Download | Images used |
| --- | --- | ---: |
| [water-datas](https://github.com/914284382/water-datas) | [ZIP at eeb9669](https://github.com/914284382/water-datas/archive/eeb9669227a566d49f85d61cecb52423b99235ce.zip) | 1,241 |
| [WaterMeter-Recog](https://github.com/kkaiwwana/WaterMeter-Recog) | [ZIP at 53bdd22](https://codeload.github.com/kkaiwwana/WaterMeter-Recog/zip/53bdd22a3b91f18ed4f8140757368fe6ee44ecb7) | 998 |
| [WMeter5K](https://github.com/ZZZHANG-jx/WMeter-Reader#wmeter5k-dataset) | [OneDrive folder](https://1drv.ms/f/s!Ak15mSdV3Wy4ibBVkrDerbSXLaEH7Q?e=RUzERx) · Select only `WMeter5K.zip` | 582 |

Save the three ZIPs in `repro_v4/water_meter_datasets/` next to `five_digit_candidates.jsonl`. Keep them compressed and use the filenames below. The first two links point to specific revisions. For WMeter5K, download the ZIP file itself, not the whole shared folder.

```text
water-datas-eeb9669227a566d49f85d61cecb52423b99235ce.zip
WaterMeter-Recog-53bdd22a3b91f18ed4f8140757368fe6ee44ecb7.zip
WMeter5K.zip
```

Open `repro_v4/START_HERE.md` for the English guide or `repro_v4/README.md` for Chinese. The preparation scripts verify 2,821 images and reproduce the split of 2,215 training, 137 validation and 469 test images.
