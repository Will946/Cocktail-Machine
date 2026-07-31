# Bill of Materials — AI Cocktail Machine

This BOM covers the complete system as built with 4 pumps across 2 motor driver boards. The architecture supports expansion to 8 pumps across 4 motor driver boards — add additional boards and update firmware pin assignments accordingly.

---

## Main Electronics

| Qty | Component | Description | Notes |
|-----|-----------|-------------|-------|
| 1 | ESP32-S3 WROOM Dev Board | Main microcontroller — dual-core 240MHz, WiFi, 4MB flash | Any ESP32-S3 dev board with sufficient exposed GPIO |
| 1 | 2.8" ILI9341 TFT LCD | 320×240 SPI display with onboard SD card slot | 3.3V logic native, 5V/3.3V compatible |
| 1 | MicroSD card | Stores BMP glass images loaded at runtime | FAT32 formatted, any capacity |
| 1 | 12V USB-PD power supply | Main system power source | PD 3.0 / 2.0 / BC1.2, 100W recommended for headroom |
| 1 | Sparkfun buck-boost converter | Converts 12V rail to regulated 5V for ESP32 | Any buck converter rated ≥1A output works |

---

## Motor Driver Boards

Each board drives 2 pumps. Build 2 boards for a 4-pump system, up to 4 boards for an 8-pump system.

| Ref | Qty (per board) | Component | Value / Description |
|-----|-----------------|-----------|---------------------|
| U1 | 1 | TB6612FNG | Dual H-bridge motor driver IC, SSOP-24, 0.65mm lead pitch |
| C6 | 1 | Ceramic capacitor | 0.1 µF, 50V, X7R — VM rail high-frequency decoupling, place close to IC |
| C7 | 1 | Electrolytic capacitor | 10 µF, 25V — VM rail bulk decoupling |
| C8 | 1 | Ceramic capacitor | 0.1 µF, 50V, X7R — VCC rail high-frequency decoupling, place close to IC |
| C9 | 1 | Electrolytic capacitor | 10 µF, 25V — VCC rail bulk decoupling |
| R2 | 1 | Resistor | 2.4 kΩ, 0805 SMD — current limiter for VM power indicator LED |
| D2 | 1 | LED | 0805 SMD red LED — power indicator, lit whenever VM (12V) is present |
| J1 | 1 | 5-pin socket header | Motor outputs: AO1, AO2, BO1, BO2, GND |
| J2 | 1 | 5-pin socket header | Control inputs: AIN1, AIN2, BIN1, BIN2, GND |
| J3 | 1 | 5-pin socket header | VM power input: VM ×3 pins, GND ×1 (parallel pins for current capacity) |
| J6 | 1 | 3-pin socket header | VCC logic power: VCC ×2, GND ×1 |

**Per board total: 1 IC, 2 ceramics, 2 electrolytics, 1 resistor, 1 LED, 4 socket headers**

**For 2-board (4-pump) build: double all quantities above**

**For 4-board (8-pump) build: quadruple all quantities above**

---

## Shared Power Components

| Qty | Component | Value / Description | Notes |
|-----|-----------|---------------------|-------|
| 1 | Bulk electrolytic capacitor | 100 µF, 25V through-hole | Placed on 12V input rail before it fans out to motor driver boards |

---

## Pumps and Tubing

| Qty | Component | Description | Notes |
|-----|-----------|-------------|-------|
| 4 | Peristaltic pump | 12V DC brushed motor, rated 0.5A peak | Expandable to 8 with additional motor driver boards |
| 3m | Silicone tubing | Food-safe, flexible | Inner diameter must match pump head specification exactly |

---

## Buttons

| Qty | Component | ESP32 Pin | Function |
|-----|-----------|-----------|----------|
| 1 | Momentary push button | GPIO8 | BTN1 — Cancel / hold 3s to abort dispensing |
| 1 | Momentary push button | GPIO3 | BTN2 — Resume dispensing after pause |
| 1 | Momentary push button | GPIO18 | BTN3 — Pause active dispensing |

All buttons are wired normally open, one leg to GPIO and one leg to GND. Internal pullups are enabled in firmware (INPUT_PULLUP), so no external resistors are needed.

---

## Miscellaneous / Interconnects

| Qty | Component | Description |
|-----|-----------|-------------|
| As needed | 22 AWG stranded wire | Power distribution — 12V rail and GND bus |
| As needed | 26–28 AWG wire | Signal wiring — GPIO to motor driver control pins |
| As needed | 2.54mm pin headers (male) | Board-to-board and wire-to-board connections |
| As needed | 2.54mm Dupont cables (F-F) | ESP32 GPIO to motor driver board J2 connectors |
| 1 | Power distribution hub / terminal block | Common ground and 12V rail distribution point |

---

## Notes

- All capacitor voltage ratings should be ≥25V for 12V rail components. 50V rated parts provide extra margin at minimal cost difference.
- The TB6612FNG SSOP-24 package has 0.65mm lead pitch — verify footprint pitch matches before ordering PCBs.
- Peristaltic pumps should be food-safe rated if dispensing consumable beverages.
- Silicone tubing inner diameter must match the pump head bore exactly — a loose fit causes leakage, too tight won't seat properly.
- The ESP32-S3's 3.3V output pin supplies VCC to both motor driver boards. Total logic draw is ~8mA across both boards — well within the onboard regulator's capacity.
- Pump C has reversed motor polarity in firmware (`PUMP_C_IN1` and `PUMP_C_IN2` are swapped relative to A, B, D) — account for this when wiring or adjust in firmware if your physical pump orientation differs.
