# Helko OS — SpotPear 1.28 BOX visual alpha

This branch is an **unverified first hardware port**, not a production-ready
firmware. It adapts the expressive eyes of [Aymo/Lumo](https://github.com/Aymo/Lumo)
(GPL-3.0) to the **SpotPear ESP32-S3 1.28 BOX** (16 MB flash, 8 MB PSRAM,
GC9A01 240x240 SPI).

## Hardware source of truth

Pin map: [official XiaoZhi SpotPear board definition](https://github.com/78/xiaozhi-esp32/blob/main/main/boards/spotpear/sp-esp32-s3-1.28-box/config.h).

| Feature | GPIO |
|---|---|
| GC9A01 SCLK / MOSI / CS / DC / RESET | 4 / 2 / 5 / 47 / 38 |
| Backlight, inverted (LOW = on) | 42 |
| Power hold | 3 |
| BOOT input | 0 |

Keep GPIO 3 asserted HIGH when running. Do **not** flash the original Lumo
CO5300/Waveshare firmware to this SpotPear board.

## Implemented in visual alpha

- Lumo seven expressive emotion presets, blinking, looking around, transitions.
- GC9A01 SPI circular screen, 240x240, scaled eye geometry / heart icon.
- "HELKO" boot splash; cyan neutral eye color and Spanish serial diagnostics.
- Short BOOT press: cycle emotions. Long BOOT press: visual standby/wake.
- Automatic *visual standby* after five minutes without input.
- Compiles on GitHub Actions using PlatformIO; no local build required.

## Explicitly not implemented

- This is **not true deep sleep**. Display and backlight switch off, but
  the ESP32 stays awake to detect BOOT presses.
- **No** AI assistant / XiaoZhi integration, OTA, microphone or speaker functionality.
- **No** touch, IMU, external RTC, PMU, battery percentage or configuration menu
  in this first hardware-safe build; presence of some sensors is unconfirmed.
- No physical tests or validation of color order / display orientation yet.

## Build

From GitHub Actions, run the workflow **Helko SpotPear visual firmware**.
A successful run produces an artifact named **helko-spotpear-visual-alpha**
containing firmware.bin, bootloader.bin, partitions.bin, boot_app0.bin, flash-addresses.txt and SHA256SUMS.

For local developer builds (optional):
\`\`\`sh
pio run --project-conf platformio-helko.ini -e helko_spotpear
\`\`\`

## Flashing — only after checking the board and backing up

**WARNING:** Flashing replaces the original XiaoZhi firmware. This build has
not been tested on hardware yet. Keep a valid full 16 MB original flash backup
and verify the SHA-256 checksum before proceeding.

First inspect the GitHub Actions build logs and confirm the four BIN files
exist. Then, if the board has been independently confirmed as SpotPear ESP32-S3
1.28 BOX, bootloader and partition table use the typical ESP32-S3 offsets:

\`\`\`sh
python -m esptool --chip esp32s3 --port /dev/cu.usbmodem101 write-flash \
  0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
\`\`\`

These offsets must also be verified against the **actual build flash command**
before use. The above command is documented for review, **not executed**.
Never erase or flash without first confirming the downloaded artifacts.

## Next steps

1. Confirm CI build success and resolve compilation issues.
2. Physically verify GC9A01, BOOT, colors, backlight and visual standby.
3. Add CST816D detection and safe touch fallback.
4. Integrate ES8311 audio using the SpotPear reference implementation.
5. Integrate XiaoZhi voice transport and activation/configuration flow.
6. Add real battery ADC power management and safe sleep/wake.

### License and credits
Helko visual alpha is derived from Lumo and is distributed under GPL-3.0.
Retain upstream LICENSE and authorship attribution. SpotPear pinout is
referenced from the open-source XiaoZhi board support.
