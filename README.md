# ESPet — Standalone Commodore PET & SuperPET Computer on ESP32-S3

A cycle-scaled, multi-model **Commodore PET (4032 / 8032 / 8096)** and **SuperPET (6502 + 6809)** standalone computer running natively on an **ESP32-S3 (N16R8)** microcontroller. It drives a 640×400 VGA display directly via the ESP32-S3 RGB LCD peripheral, accepts standard USB HID keyboards via USB-OTG, emulates a Commodore 2031 IEEE-488 disk drive with `.D64` support, and includes a built-in Supermon serial monitor and Wi-Fi Web Disk Manager.

---

## Key Features

### Multi-Model & Dual-CPU Architecture
* **PET 4032 (`cpu6502.h`):** 40-column display, 32 KB RAM, BASIC 4.0, Graphics/Uppercase keyboard matrix.
* **PET 8032 (`cpu6502.h`):** 80-column display, 32 KB RAM, BASIC 4.0, Business keyboard matrix.
* **PET 8096 (`pet_bus.h`):** 80-column display with 64 KB banked expansion RAM (`$FFF0` control register, 96 KB total).
* **SuperPET SP9000 (`cpu6809.h`, `superpet_roms.h`):** Dual-CPU architecture supporting both **MOS 6502** and **Motorola 6809** (`$EFFE` CPU/RAM switch), 64 KB banked RAM (`$EFFC`), Waterloo 6809 ROMs (`$A000-$FFFF` for microBASIC, microPascal, microFORTRAN, microAPL, and 6809 Assembly), APL character set, 6551 ACIA serial port, and MOS 6702 hardware protection dongle emulation.

### Video & MTU High-Resolution Graphics
* **Direct 640×400 VGA Output:** Uses ESP32-S3 DMA RGB panel output (`esp_lcd_panel_rgb`) with 8-color palette support, programmable Color RAM (`$8800-$8FFF`), border color control, and borderless/bordered scaling.
* **40/80-Column Character Display (`font.h`):** Authentic PETSCII rendering with CRTC (6545) emulation, upper/graphics and lower/upper character sets, and reverse video.
* **MTU K-1008-6 Visible Memory Graphics:** Built-in support for Micro Technology Unlimited (MTU) 320×200 high-resolution monochrome bitmapped graphics.

### Storage & Peripherals
* **Commodore 2031 IEEE-488 Disk Drive (`pet_ieee2031.h`, Device 8):** Full bus-level IEEE-488 handshake emulation backed by onboard LittleFS flash storage. Supports raw `.PRG` files, subdirectories, and read/write `.D64` disk images (`CATALOG`, `DLOAD`, `DSAVE`, `SCRATCH`, `RENAME`, `COPY`, `HEADER`, `DS$`), with onboard RGB LED (`GPIO 48`) activity and DOS error blink indication.
* **USB-OTG Keyboard Support (`usb_kbd.h`):** Plug any standard USB HID keyboard directly into the ESP32-S3 native USB-OTG port with automatic mapping for both Graphics (4032) and Business (8032/SuperPET) layouts.
* **Datasette (Tape) Support:** Load and save `.TAP` files via virtual cassette emulation *(on the TODO list)*.

### Built-In Diagnostics, Menu & Web Manager
* **System Menu (`F12`) & Help Overlay (`F1`):** Live VGA OSD to switch models, toggle turbo speeds (`1 MHz` / `AUTO` / `MAX`), change color themes (PET Green, Amber, C64 Blue), mount `.D64` images, load `.PRG` or Option/Character ROMs (`$9000`, `$A000`, `.CHR`), and configure Wi-Fi, plus a 4-page quick reference & live hardware diagnostics screen (`F1`).
* **Wi-Fi Web Disk Manager:** Upload `.PRG`/`.D64`/`.ROM` files, create blank `.D64` disks, manage directories, or paste plain-text BASIC listings to auto-tokenize and save as `.PRG` directly from a browser.
* **Supermon Interactive Serial Monitor (`pet_monitor.h`, 115200 Baud):** Always-available live debugger over USB/UART supporting both 6502 and 6809 disassembly, single-line assembly, breakpoints, memory dump/fill/transfer/compare/hunt, register editing, and direct file load/save.

---

## Hardware Wiring & Pinout

### Core Components
* **Microcontroller:** **ESP32-S3-DevKitC-1 (N16R8)** with **16 MB Flash** and **8 MB OPI PSRAM**.
* **Display Output (VGA):** Driven via the native `esp_lcd_panel_rgb` peripheral through simple series current-limiting resistors to a standard VGA connector.
* **Keyboard Input:** Standard **USB HID Keyboard** connected via the ESP32-S3 native **USB OTG** port (`GPIO 19` / `GPIO 20`) using a USB OTG adapter.
* **Audio Circuit (CB2 Sound):** Piezo buzzer driven by a **2N3904 NPN transistor** and resistors powered from the **3.3V** rail.

### Audio Driver Wiring (CB2 Piezo Output)
To safely drive the piezo element without overloading `GPIO 9`:
* **Base:** Connected to `GPIO 9` through a `1 kΩ` current-limiting resistor.
* **Collector:** Connected to one lead of the piezo buzzer (with the other piezo lead tied to **3.3V**, and a `1 kΩ` parallel bleed/load resistor across the piezo for crisp square-wave switching).
* **Emitter:** Connected directly to **GND**.

### ESP32-S3 Pinout Table

| Peripheral | Signal | ESP32-S3 GPIO | Connection Notes |
| :--- | :--- | :--- | :--- |
| **VGA Video** | HSYNC | `GPIO 13` | Direct or via 68–100 Ω resistor to VGA Pin 13 |
| **VGA Video** | VSYNC | `GPIO 14` | Direct or via 68–100 Ω resistor to VGA Pin 14 |
| **VGA Video** | RED (MSB) | `GPIO 12` | Via 270–330 Ω resistor to VGA Pin 1 |
| **VGA Video** | GREEN (MSB) | `GPIO 11` | Via 270–330 Ω resistor to VGA Pin 2 |
| **VGA Video** | BLUE (MSB) | `GPIO 10` | Via 270–330 Ω resistor to VGA Pin 3 |
| **VGA Video** | GND | `GND` | Connect to VGA Pins 5, 6, 7, 8, and 10 |
| **USB Keyboard** | D- / D+ | `GPIO 19 / 20` | Connect USB keyboard via OTG adapter to native **USB** port |
| **Audio (CB2)** | Piezo Out | `GPIO 9` | To **2N3904** base via `1 kΩ` resistor; piezo tied to **3.3V** (emulates 6522 VIA Shift Register audio) |
| **6551 ACIA** | TX / RX | `GPIO 21 / 47` | 3.3V TTL UART (`$EFF0-$EFF3`, SuperPET / serial comm) |
| **User Port** | PA0 – PA7 | `GPIO 4, 5, 6, 7, 15, 16, 17, 18` | 6522 VIA Port A (3.3V logic levels only!) |
| **User Port** | CA1 | `GPIO 8` | 6522 VIA CA1 input handshake (3.3V logic only!) |
| **Drive LED** | Status RGB | `GPIO 48` | Onboard WS2812 RGB LED (Green=Idle, Red=Busy, Blink=Error) |

---

## ROM Setup (Required Before Compiling)

Due to copyright restrictions, Commodore PET and SuperPET ROM binaries are not included in **ESPet**.

1. Create a folder named `raw_roms` inside your `ESPet` sketch directory and place the following standard VICE / Zimmers.net `.bin` files inside it:

| ROM Filename | Size | Target Header & Array |
| :--- | :--- | :--- |
| `basic-4-b000.901465-23.bin` | 4,096 B | `pet_roms.h` (`pet_rom_basic4`) |
| `basic-4-c000.901465-20.bin` | 4,096 B | `pet_roms.h` (`pet_rom_basic4`) |
| `basic-4-d000.901465-21.bin` | 4,096 B | `pet_roms.h` (`pet_rom_basic4`) |
| `edit-4-40-n-50Hz.901498-01.bin` | 2,048 B | `pet_roms.h` (`pet_rom_edit40`) |
| `edit-4-80-b-50Hz.901474-04.bin` | 2,048 B | `pet_roms.h` (`pet_rom_edit80`) |
| `kernal-4.901465-22.bin` | 4,096 B | `pet_roms.h` (`pet_rom_kernal`) |
| `characters-2.901447-10.bin` | 2,048 B | `font.h` (`cbm_font`) |
| `waterloo-a000.901898-01.bin` | 4,096 B | `superpet_roms.h` (`superpet_rom_a000`) |
| `waterloo-b000.901898-02.bin` | 4,096 B | `superpet_roms.h` (`superpet_rom_b000`) |
| `waterloo-c000.901898-03.bin` | 4,096 B | `superpet_roms.h` (`superpet_rom_c000`) |
| `waterloo-d000.901898-04.bin` | 4,096 B | `superpet_roms.h` (`superpet_rom_d000`) |
| `waterloo-e000.901897-01.bin` | 2,048 B | `superpet_roms.h` (`superpet_rom_e000`) |
| `waterloo-f000.901898-05.bin` | 4,096 B | `superpet_roms.h` (`superpet_rom_f000`) |

2. Run the converter script:
   * **Windows:** Double-click `convert_roms.bat` (or run `py convert_roms.py`).
   * **macOS / Linux:** Run `python3 convert_roms.py`.
3. Open `ESPet.ino` in the Arduino IDE and compile.

---

## Arduino IDE Setup & Board Settings

### 1. IDE & Board Package
**ESPet** uses the native ESP32-S3 RGB LCD peripheral driver (`esp_lcd_panel_rgb`) and built-in ESP32 core libraries—**no external third-party libraries need to be installed** via the Library Manager.

Built using :
* **Arduino IDE:** `v2.3.11`
* **Board Package:** `esp32` by **Espressif Systems** (`v4.0.0`)
* **Included Core Libraries:** `WiFi.h`, `WebServer.h`, `LittleFS.h`, `esp_lcd_panel_rgb.h`, `esp_lcd_panel_ops.h`, `rom/cache.h`

### 2. Board Configuration (`Tools` Menu)
Select **ESP32S3 Dev Module** and set every option under the **Tools** menu to match the configuration below:

| Setting | Value | Notes |
| :--- | :--- | :--- |
| **Board** | `ESP32 / ESP32S3 Dev Module` | |
| **USB CDC On Boot** | `Disabled` | Frees native USB-OTG port for the keyboard |
| **CPU Frequency** | `240MHz (WiFi)` | |
| **Core Debug Level** | `None` | |
| **USB DFU On Boot** | `Disabled` | |
| **Erase All Flash** | `Disabled` | Set to `Enabled` once if changing partitions |
| **Events Run On** | `Core 1` | |
| **Flash Mode** | `QIO 80MHz` | |
| **Flash Size** | `16MB (128Mb)` | |
| **JTAG Adapter** | `Disabled` | |
| **Arduino Runs On** | `Core 1` | |
| **USB Firmware MSC** | `Disabled` | |
| **Partition Scheme** | `Custom` | Uses `partitions.csv` included in the repository |
| **PSRAM** | `OPI PSRAM` | Required for 640×400 RGB framebuffer and expansion RAM |
| **Upload Mode** | `UART0 / Hardware CDC` | |
| **Upload Speed** | `921600` | |
| **USB Mode** | `USB-OTG (TinyUSB)` | |

---

## Keyboard Shortcuts

| Key | Function |
| :--- | :--- |
| **`F1`** | Toggle 4-page Help & Live Diagnostics Overlay |
| **`F9`** | Cold Reboot PET |
| **`F12`** | Open / Close System Configuration Menu |
| **`ESC`** | Exit System Menu / Help (acts as `ESC` in 80-column modes) |
| **`Pause / Break`** | PET `RUN/STOP` |
| **`Tab`** | `RVS ON/OFF` (Inverse video) |
| **`Home` / `Shift+Home`** | Cursor `HOME` / `CLR` screen |
| **`Insert` / `Delete`** | PET `INST` / `DEL` |
| **`~` (Backtick / Tilde)** | PET Left Arrow (`←`) |
| **`Left Alt`** | PET Graphic Symbols |

---

## Custom Memory-Mapped Registers & Memory Map

* **`$0000 – $7FFF`:** 32 KB Base System RAM
* **`$8000 – $87FF`:** Video Screen RAM (1 KB in 40-col, 2 KB in 80-col)
* **`$8800 – $8FFF`:** Color Attribute RAM (`BG * 16 + FG`, values `0–7`)
* **`$9000 – $9FFF`:** Option ROM Socket 1 / SuperPET 64 KB Banked RAM (`$EFFC`) / MTU Memory (when enabled, in 4032 and 8032 modes)
* **`$A000 – $AFFF`:** Option ROM Socket 2 / SuperPET ROM (`$A000`)
* **`$B000 – $DFFF`:** Commodore BASIC 4.0 ROM (or SuperPET 6809 ROMs)
* **`$E000 – $E7FF`:** Screen Editor ROM (40-col or 80-col)
* **`$E800 – $EFFF`:** I/O Space (PIA1 `$E810`, PIA2 `$E820`, VIA `$E840`, CRTC `$E880`, ACIA `$EFF0`)
  * **`59568` (`$E8B0`):** Border Color (`0–7`)
  * **`59569` (`$E8B1`):** Screen Mode (`0`=40-Col, `1`=80-Col, `2`=40-Col Full, `3`=80-Col Full)
  * **`59570` (`$E8B2`):** Character Set Control (`Bits 0-1`: Bank `0–3`, `Bit 2`: Lock Bank, `Bit 3`: Map `$8C00-$8FFF` to Char RAM)
* **`$F000 – $FFFF`:** Commodore KERNAL ROM (or SuperPET 6809 Monitor/Vectors)

---

## Supermon Serial Monitor

Connect a serial terminal at **115200 baud (8-N-1)** to the UART0 port to use Supermon live without halting emulation. Type `?` or `HELP` at the prompt for the full list of commands (`R`, `;`, `M`, `:`, `D`, `A`, `F`, `T`, `C`, `H`, `L`, `W`, `B`, `K`, `P`, `S`, `G`, `I`).

## PLEASE NOTE! ***

This is still a work in progress, (nice) comments, bug reports and feature requests welcome... Not guaranteed suitable for any purpose, for educational purposes only.


---

## License

This project is licensed under the **PolyForm Noncommercial License 1.0.0** — see the [LICENSE](LICENSE) file for details.  
**Commercial use and resale are strictly prohibited.** You may build, modify, and share this project for personal, hobby, and educational use only; you may not sell the software, pre-flashed microcontrollers, or assembled hardware kits based on this project.

*Commodore, PET, and SuperPET are trademarks of their respective owners. Proprietary ROM binaries are not distributed with this software.*

** Like most creations on this service, this project is only possible because of the work many, many others have put in - Thank you!. 
** This project was largely created with AI, therefore the original sources for parts of the code in this project may not be known. 

 