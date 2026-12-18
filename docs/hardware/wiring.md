---
status: draft (wiring session, W-questions; decisions accepted by the hardware/firmware owner on 2026-12-11)
---

# Wiring and pin map (Station v1)

Power topology: `docs/adr/0001-mains-power-for-prototype.md`. Board split: `docs/adr/0002-two-boards-linked-by-uart.md`. Build order: `docs/hardware/build-plan.md`.

## DevKit pin map (ESP32-WROOM-32, "Kit ESP32 CH340 30P")

Checked against the silkscreen of the real board on 2026-12-11. The board prints `Dxx` for GPIO xx, `VP` for GPIO36 and `VN` for GPIO39.

| Function | GPIO | Silkscreen | Note |
|---|---|---|---|
| Servo pan / tilt | 25 / 26 | D25 / D26 | LEDC PWM, 3.3 V signal on a common GND |
| UART2 to the camera board, TX2 / RX2 | 17 / 16 | D17 / D16 | crossed TX↔RX, plus common GND |
| LCD I2C SDA / SCL | 21 / 22 | D21 / D22 | through the level shifter |
| HC-SR04 trig A / B / C | 18 / 19 / 23 | D18 / D19 / D23 | 3.3 V trigger |
| HC-SR04 echo A / B / C | 34 / 35 / 39 | D34 / D35 / VN | input-only; **must** go through a 1k/2k divider |
| IR item sensor | 32 | D32 | INPUT_PULLUP, Active LOW; powered at 5 V (`VIN`) with 10k/20k divider on `OUT` (~3.3 V logic) — see [ir-sensor-setup.md](ir-sensor-setup.md) |
| Button 1 / 2 | 27 / 33 | D27 / D33 | INPUT_PULLUP, press = LOW |
| Compartment LEDs A / B / C | 4 / 13 / 14 | D4 / D13 / D14 | GPIO14 may flicker at boot |
| Buzzer | 5 | D5 | fitted later; may chirp at boot |
| On-board LED | 2 | D2 | "alive" blink |

Spare: GPIO36 (`VP`, input only). GPIO12 and 15 are strapping pins: leave them free.

The board is 28.5 mm wide, so on a standard breadboard it leaves at most one free row of holes on one side. Use two breadboards side by side, or female jumpers straight onto the header pins.

## Camera board pins (ESP32-S3 N16R8 CAM, two USB-C ports)

From the board's silkscreen legend: underline = camera, `~` = SD card, `*` = PSRAM.

- Camera: GPIO 4–13, 15–18. SD card: 38, 39, 40. PSRAM: 35, 36, 37.
- USB-OTG port: 19 / 20. Board LEDs: 2 (`IO2`), 48 (RGB). Printed `TX`/`RX` = UART0, wired to the USB-UART port (flashing and logs).
- **W-1: UART1 to the DevKit uses TX = GPIO21, RX = GPIO47**, next to the GND pin.

| Camera board | | DevKit |
|---|---|---|
| GPIO21 (TX) | → | GPIO16 (RX2) |
| GPIO47 (RX) | ← | GPIO17 (TX2) |
| GND | ↔ | GND |

Both sides are 3.3 V: no divider.

## Power rules

- **W-2:** a board is fed **either** from USB **or** from the 5 V rail on `VIN`/`5V`, never both. While USB is plugged in (flashing, serial monitor), the `VIN` wire is unplugged and GND stays connected. The `VIN` wire carries a red tag.
- **W-3:** the adapter enters through a female DC jack with screw terminals (`+`/`−` marked), size matched to the adapter's plug.
- **W-4:** servo current never flows through a breadboard.
  - A screw terminal block (or lever connectors) is the distribution point and the single **star ground**: adapter, both servos, DevKit and camera board GND all land there.
  - Servo branch wire: AWG 20 or thicker. Board branch: ordinary jumper wire.
  - One 1000 µF capacitor at each servo's lead, `−` stripe to GND.
  - No separate fuse: the certified adapter has its own overcurrent protection.
- **W-5:** signals go through a breadboard during the bench steps (build-plan steps 1–4). Move to perfboard or locking connectors before mounting in the cardboard body.

## Servos

An MG995 is interchangeable with an MG996R: same size, mounting, 25T spline, 4.8–7.2 V supply and 50 Hz PWM. The MG995 jitters more around its target. If only one MG996R is available, it goes on **tilt** (it holds the Tray and the Item), and the MG995 goes on pan. Buy the 180° version, not the 360° continuous-rotation one.

## Pending

- LED series resistors (LEDs are mixed colours), 4-pin button wiring, buzzer (fitted later).
- LCD backpack: I2C address (0x27 / 0x3F) and pull-up voltage, measured once the meter is in use.
- IR sensor placement, decided with the Tray trial build.
