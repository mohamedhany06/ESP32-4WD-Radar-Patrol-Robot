# ESP32 4WD IoT Radar Patrol Robot

A low-cost, multifunctional **4WD IoT Patrol Robot** built on a single **ESP32 microcontroller**. It combines an interrupt-driven ultrasonic radar sweep, environmental and motion sensing, SPI RFID identification, a local `16x2` I2C LCD display, an embedded **Wi-Fi HTTP Web Dashboard**, and **Blynk Cloud** integration for simultaneous offline and online control.

> Developed as part of the **Internet of Things (IoT)** course at **King Salman International University (KSIU)** — Faculty of Computer Science.

---

## Key Features
- **Dual-Mode Connectivity (AP + STA):** Hosts a standalone local Wi-Fi Access Point (`ESP32_CAR` at `http://192.168.4.1`) while simultaneously connecting to a mobile hotspot for **Blynk Cloud** telemetry and remote control.
- **Non-Blocking Firmware Architecture:** Uses `millis()` task scheduling and hardware timers instead of blocking `delay()` calls so servo sweeping, ultrasonic ranging, RFID polling, LCD updates, and HTTP requests run concurrently.
- **Ultrasonic Radar Sweep:** Mounts an HC-SR04 sensor on an SG90 servo sweeping continuously `0°–180°` via dedicated hardware LEDC PWM (`50 Hz`, `16-bit`) with an `IRAM_ATTR` external interrupt service routine (`echoISR`) for accurate echo timing.
- **Multi-Zone Proximity Alerts:** Traffic-light status LEDs and pulsed buzzer warnings based on distance:
  - **Red (≤ 15 cm):** Fast buzzer pulse (120 ms)
  - **Yellow (16–40 cm):** Slow buzzer pulse (500 ms)
  - **Green (> 40 cm):** Silent
- **RFID Checkpoint Identification:** Reads MFRC522 tags over SPI, displays the hexadecimal UID on the LCD and web dashboard, and triggers a priority dual-beep confirmation.
- **Motor Safety Watchdog:** Automatically stops all motors if no drive command is received within **600 ms**.
- **ESP32 Core 2.x / 3.x Compatible:** Includes preprocessor wrappers (`pwmSetup()` / `pwmWrite()`) for seamless compilation across Arduino-ESP32 major versions.

---

## Hardware Components
| Component | Role | ESP32 GPIO |
| :--- | :--- | :--- |
| **ESP32 DevKit (38-pin)** | Central MCU (PWM, ISR, Wi-Fi, SPI/I2C/ADC) | — |
| **L298N + 4× TT Motors** | 4WD differential drive | `ENA: 25`, `IN1: 27`, `IN2: 26`, `IN3: 21`, `IN4: 22` |
| **HC-SR04 Ultrasonic** | Non-contact distance ranging | `TRIG: 14`, `ECHO: 34` (Input-only, ISR) |
| **SG90 Micro Servo** | `0°–180°` radar sweep | `Signal: 13` (LEDC Ch 4) |
| **PIR Motion Sensor** | Human / warm-body motion detection | `OUT: 35` (Input-only) |
| **LDR Light Sensor** | Ambient light intensity (ADC1) | `AO: 36 (VP)` |
| **MFRC522 RFID Reader** | 13.56 MHz tag UID scanning (3.3V SPI) | `SS: 4`, `RST: 15`, `SCK: 18`, `MISO: 39`, `MOSI: 2` |
| **16×2 LCD (I2C `0x27`)** | Local telemetry & RFID UID display | `SDA: 32`, `SCL: 33` |
| **Status LEDs (R / Y / G)** | Proximity zone indicators (220 Ω) | `R: 16`, `Y: 12`, `G: 19` |
| **Active Buzzer** | Proximity alarm & RFID dual-beep | `Positive: 23` |

---

## Software & Libraries
- **Arduino IDE** (ESP32 Arduino Core 2.x or 3.x)
- `WiFi.h` & `WebServer.h`
- `BlynkSimpleEsp32.h`
- `Wire.h` & `LiquidCrystal_I2C.h`
- `SPI.h` & `MFRC522.h`

---

## Setup & Usage
1. Clone this repository:
   ```bash
   git clone [https://github.com/mohamedhany06/ESP32-4WD-Radar-Patrol-Robot.git](https://github.com/mohamedhany06/ESP32-4WD-Radar-Patrol-Robot.git)
