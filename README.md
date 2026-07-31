# AI Cocktail Machine

An automated cocktail dispenser powered by an ESP32-S3, up to eight peristaltic pumps, and a Groq AI backend. Users connect to the machine via a self-hosted web interface, input available ingredients, and receive AI-generated cocktail suggestions tailored to exactly what they have on hand. Selections are confirmed via onboard buttons and dispensed automatically with real-time LCD feedback and glass-type imagery loaded from SD card.

The system is designed around a modular motor driver architecture — each custom TB6612FNG PCB drives two pumps, and up to four boards can be chained together to support up to eight pumps total. The current firmware configuration drives four pumps across two boards, all mounted on a central ESP32-S3 carrier board.

---

## Machine Render

![Machine Render](machinerender.PNG)

---

## PCB Overview

### ESP32-S3 Cocktail Carrier Board

The main carrier board hosts the ESP32-S3 WROOM module in the center, with four TB6612FNG motor driver sub-boards mounted in the corners — one per two pumps. Power input, bulk capacitance, and pin headers for the LCD and buttons are also on this board.

![Cocktail Carrier PCB — KiCad 3D Render](Cocktail_PCB.png)

![Cocktail Carrier PCB — Full Render](PCB.PNG)

**KiCad files:** `Cocktail_PCB.kicad_pcb`, `Cocktail_PCB.kicad_sch`, `Cocktail_PCB.kicad_pro`

---

### TB6612FNG Motor Driver Sub-Board

A compact self-contained dual H-bridge driver board. Each board drives two peristaltic pumps and includes local decoupling capacitors, a power indicator LED, and pin socket connectors for motor outputs, control inputs, and power. Boards are panelized for cost-effective fabrication.

![TB6612FNG Motor Driver — PCB Render](TB6612FNG.png)

![TB6612FNG Motor Driver — Schematic](TB6612FNG_Sch.png)

**KiCad files:** `TB6612FNG.kicad_pcb`, `TB6612FNG.kicad_sch`, `TB6612FNG.kicad_pro`

---

## System Overview

```
User's Phone/Laptop Browser
        ↕ HTTP (AsyncWebServer on ESP32)
ESP32-S3 (WiFi access point + web server)
        ↕ HTTPS (Groq Cloud API)
Groq LLM (llama-3.3-70b-versatile)
        ↕ parsed JSON recipe data
Motor Driver Boards (TB6612FNG ×2, expandable to ×4)
        ↕ H-bridge direction control
Peristaltic Pumps ×4 (expandable to ×8)
        ↕
Drink in glass
```

---

## Features

- **AI-generated cocktail suggestions** — powered by Groq's Llama 3.3 70B model, running on custom LPU hardware for near-instant inference
- **Up to 15 cocktail suggestions** per query, strictly based on available ingredients
- **Strict recipe accuracy** — AI cross-references authoritative recipes and never silently drops required ingredients
- **Mocktail support** — suggests adapted recipes when exactly one ingredient is missing, with a clear substitution note
- **Proportional volume scaling** — user can adjust total cocktail volume and all ingredient ratios scale automatically
- **Custom pour mode** — manually dial in ml per pump without any AI involvement, useful for testing or simple pours
- **Real-time LCD feedback** — per-ingredient dispensing screens with animated progress bar
- **Pause/resume dispensing** — BTN3 pauses the active pump mid-pour, BTN2 resumes exactly where it left off
- **Cancel dispensing** — hold BTN1 for 3 seconds during dispensing to abort and return to idle
- **Glass type imagery** — loads a matching BMP image from SD card based on the AI's glass recommendation (highball, martini, rocks, champagne, mule mug)
- **Pump confirmation screen** — before dispensing, LCD shows the full pump assignment layout so the user can verify the correct bottles are loaded
- **Expandable to 8 pumps** — motor driver board design supports up to 4 boards (8 pumps) driven from a single ESP32-S3
- **Power indicator LED** — on each motor driver board, lights whenever the 12V motor rail is live

---

## Hardware

### Main Controller
- **ESP32-S3 WROOM** dev board — dual-core Xtensa LX7 at 240MHz, 512KB SRAM, 4MB flash, integrated 2.4GHz WiFi. Runs the web server, Groq API client, LCD driver, SD card reader, and pump control concurrently using FreeRTOS.

### Display
- **2.8" ILI9341 TFT LCD** — 320×240 resolution, SPI interface, 3.3V logic native. Includes an onboard SD card slot used for loading BMP glass images. Driven via hardware SPI on the ESP32-S3.

### Motor Driver Boards (×2, expandable to ×4)
- **TB6612FNG** dual H-bridge IC in SSOP-24 package. Each custom PCB drives two pumps and is self-contained with decoupling capacitors, power indicator LED, and pin headers. Multiple boards share the same 12V and 3.3V rails. See schematic for full details.

### Pumps
- **4× peristaltic pumps** — 12V DC brushed motors, rated 0.5A peak per pump. Maximum of two pumps run simultaneously. Expandable to 8 by adding two more motor driver boards.

### Power
- **12V USB-PD power supply** — negotiates 12V via PD 3.0 / PD 2.0 / BC1.2. 100W supply provides ~8.3A at 12V, sufficient for 4–8 pumps plus system overhead.
- **Sparkfun buck-boost converter** — steps 12V down to regulated 5V for ESP32 power input, isolated from motor switching noise.

### Buttons
- **3× momentary push buttons** — normally open, pulled up internally. Active low.

### Tubing
- **3m food-safe silicone tubing** — inner diameter matched to the peristaltic pump head.

---

## Pin Connections

### LCD (ILI9341) + SD Card
| LCD Pin | ESP32 GPIO |
|---------|------------|
| VCC | 3.3V |
| GND | GND |
| CS | GPIO41 |
| RESET | GPIO40 |
| DC | GPIO39 |
| SDI (MOSI) | GPIO37 |
| SCK | GPIO36 |
| LED | 3.3V |
| SDO (MISO) | GPIO35 |
| SD_CS | GPIO15 |

### Motor Driver Board 1 (Pumps A & B)
| Signal | ESP32 GPIO |
|--------|------------|
| AIN1 | GPIO4 |
| AIN2 | GPIO5 |
| BIN1 | GPIO6 |
| BIN2 | GPIO7 |
| VCC | 3.3V |
| VM | 12V |
| GND | GND |

### Motor Driver Board 2 (Pumps C & D)
| Signal | ESP32 GPIO |
|--------|------------|
| AIN1 | GPIO1 |
| AIN2 | GPIO2 |
| BIN1 | GPIO47 |
| BIN2 | GPIO48 |
| VCC | 3.3V |
| VM | 12V |
| GND | GND |

### Buttons
| Button | GPIO | Function |
|--------|------|----------|
| BTN1 | GPIO8 | Cancel selection / hold 3s to abort dispensing |
| BTN2 | GPIO3 | Resume dispensing after pause |
| BTN3 | GPIO18 | Pause active dispensing |

### Expanding to 8 Pumps
Add Motor Driver Boards 3 and 4, wiring their IN pins to available GPIOs. Update `pumpOn()` and `pumpOff()` in firmware to add cases 4–7.

---

## Software Dependencies

| Library | Source |
|---------|--------|
| Adafruit GFX Library | Arduino Library Manager |
| Adafruit ILI9341 | Arduino Library Manager |
| Adafruit ImageReader Library | Arduino Library Manager |
| SdFat — Adafruit Fork | Arduino Library Manager |
| ArduinoJson (by Benoit Blanchon) | Arduino Library Manager |
| AsyncTCP | GitHub: me-no-dev/AsyncTCP |
| ESPAsyncWebServer | GitHub: me-no-dev/ESPAsyncWebServer |

> **Note:** If both the standalone SdFat and SdFat-Adafruit-Fork libraries are installed, delete the standalone one. The Adafruit ImageReader requires the Adafruit fork.

---

## Configuration

```cpp
const char* ssid       = "YOUR_WIFI_NAME";
const char* password   = "YOUR_WIFI_PASSWORD";
const char* groqApiKey = "YOUR_GROQ_API_KEY";
```

Get a free Groq API key at [console.groq.com](https://console.groq.com) — no credit card required.

### Flow Rate Calibration

```cpp
#define ML_PER_SECOND 1.31
```

To calibrate: order a cocktail with a known total volume, measure the actual output, then:

```
new ML_PER_SECOND = current × (actual_ml / expected_ml)
```

Example: expected 200ml, got 175ml → `1.31 × (175/200) = 1.146`

---

## SD Card Setup

Format as FAT32. Place in root directory:

| Filename | Used for |
|----------|----------|
| `start.bmp` | Boot screen, idle state, waiting for selection |
| `highball.bmp` | Highball / Collins glass |
| `martini.bmp` | Martini / Coupe glass |
| `rocks.bmp` | Rocks glass |
| `champagne.bmp` | Champagne flute |
| `mulemug.bmp` | Moscow Mule mug |

All images: **320×240 pixels, 24-bit RGB BMP, uncompressed**.

```bash
magick input.jpg -resize 320x240! -type TrueColor output.bmp
```

---

## Operation Flow

1. **Power on** — `start.bmp` loads with "Press Button To Start"
2. **Press any button** — connects to WiFi, shows IP on LCD
3. **Open browser** — navigate to IP on any device on the same network
4. **Assign ingredients** — enter what's in each pump (A–D) plus any extras not in a pump
5. **Get AI suggestions** — Groq returns up to 15 cocktail options with amounts, glass type, and serving style
6. **Select a cocktail** — tap a card; confirmation dialog shows full recipe
7. **Pump confirmation screen** — LCD shows all pump assignments; press any button to confirm
8. **Ready screen** — glass BMP + cocktail details; BTN2/BTN3 to dispense, BTN1 to cancel
9. **Dispensing** — each ingredient poured one at a time with animated progress bar
   - BTN3 = pause, BTN2 = resume, hold BTN1 3s = cancel all
10. **ENJOY!** — shown for 4 seconds, then returns to idle

### Custom Pour Mode
Press **Custom Pour** on the website to skip AI and manually set ml per pump.

---

## Groq API — Free Tier Limits

Model: `llama-3.3-70b-versatile`

| Limit | Value |
|-------|-------|
| Requests per minute | 30 |
| Requests per day | 1,000 |
| Tokens per minute | 12,000 |
| Tokens per day | 100,000 |

At ~3,800 tokens per request, approximately **26 suggestion requests per day** = **390 cocktail suggestions**. Adding a credit card to Groq (free, no minimum spend) unlocks ~10× higher limits.

---

## Project File Structure

```
cocktail_machine/
├── cocktail_machine.ino         # Main Arduino sketch
├── README.md                    # This file
├── BOM.md                       # Bill of materials
├── Cocktail_PCB.kicad_pcb       # Main carrier board PCB layout
├── Cocktail_PCB.kicad_sch       # Main carrier board schematic
├── Cocktail_PCB.kicad_pro       # KiCad project file
├── TB6612FNG.kicad_pcb          # Motor driver sub-board PCB layout
├── TB6612FNG.kicad_sch          # Motor driver sub-board schematic
├── TB6612FNG.kicad_pro          # KiCad project file
└── sd_card/
    ├── start.bmp
    ├── highball.bmp
    ├── martini.bmp
    ├── rocks.bmp
    ├── champagne.bmp
    └── mulemug.bmp
```
