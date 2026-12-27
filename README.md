# META VOLT (v1.1)

**A non-contact current detector for the M5Stack Cardputer ADV.**

Strip about 5 mm from one end of a short wire, push that bare end into G3, hold the Cardputer still in the air, then bring the other tip close to an outlet, a junction box, or a hidden cable. The bars rise, the LED blinks red, and it beeps only when live current is nearby.

---

## How It Works

1. **Wire in G3:** The help screen shows the two-row header and marks G3 in yellow. Strip only the end that goes into the pin.
2. **Hold in air:** Wait until the screen says CLEAR. That reading is the quiet room level.
3. **Approach slowly:** Move the tip toward an outlet or a junction box. Green stays CLEAR. Red CURRENT means live current is close.
4. **Help:** Press `H`. Arrow keys move forward and back through the pages. The detector stays quiet while help is open.

---

## Key Features

* **Non-contact check:** Listens for the 50/60 Hz hum of a live outlet.
* **Clear screen:** Green CLEAR, red CURRENT, and ten bars for signal strength.
* **Blink and beep:** The red LED blinks and the speaker beeps only after a close, steady jump.
* **On-device help (`H`):** G3, the wire, safety, use, and limits.
* **Quiet keys:** `M` mutes the beep. `ENT` measures the air again.

No direct contact: never touch live metal, and never push the wire into a socket. This is a helper, not a certified safety meter.

---

## Hardware

* **Supported:** M5Stack Cardputer ADV (Stamp-S3A, ESP32-S3, 8 MB flash, no PSRAM).
* **Not supported:** Original Cardputer.

---

## Installation (M5Burner)

1. Open **M5Burner** and select **Cardputer ADV**.
2. Load [`firmware/MetaVolt-1.1.bin`](firmware/MetaVolt-1.1.bin). This is the full flash image, bootloader included, which is what M5Burner writes.
3. Flash **1.1**.

Flash settings: ESP32-S3, **DIO**, 8 MB, 80 MHz.

`firmware/MetaVolt-1.1-app.bin` is only the application, for M5Launcher on a microSD card. Do not upload that file to M5Burner.

---

## Build from source

```bash
python -m platformio run -e cardputer-adv
```

The application image is written to `.pio/build/cardputer-adv/firmware.bin`. Merging that with the bootloader, the partition table, and `boot_app0` at DIO / 8 MB / 80 MHz produces the M5Burner file.
