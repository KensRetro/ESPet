# ESPet — Standalone Commodore PET & SuperPET Computer on ESP32-S3

A cycle-scaled, multi-model **Commodore PET (4032 / 8032 / 8096)** and **SuperPET (6502 + 6809)** standalone computer running natively on an **ESP32-S3 (N16R8)** microcontroller. It drives a 640×400 RGB222 VGA display directly via the ESP32-S3 RGB LCD peripheral, accepts standard USB HID keyboards via USB-OTG, emulates a Commodore 2031 IEEE-488 disk drive with `.D64` and `.TAP` support, and includes a built-in Supermon monitor (Serial + Web) and Wi-Fi Web Disk Manager.
"PET on a chip"

---

## Key Features

### Multi-Model & Dual-CPU Architecture
* **PET 4032 (`cpu6502.h`):** 40-column display, 32 KB RAM, BASIC 4.0, Graphics/Uppercase keyboard matrix.
* **PET 8032 (`cpu6502.h`):** 80-column display, 32 KB RAM, BASIC 4.0, Business keyboard matrix.
* **PET 8096 (`pet_bus.h`):** 80-column display with 64 KB banked expansion RAM (`$FFF0` control register, 96 KB total).
* **SuperPET SP9000 (`cpu6809.h`, `superpet_roms.h`):** Dual-CPU architecture supporting both **MOS 6502** and **Motorola 6809** (`$EFFE` CPU/RAM switch), 64 KB banked RAM (`$EFFC`), Waterloo 6809 ROMs (`$A000-$FFFF` for microBASIC, microPascal, microFORTRAN, microAPL, and 6809 Assembly), APL character set, 6551 ACIA serial port, and MOS 6702 hardware protection dongle emulation.

### Video & MTU High-Resolution Graphics
* **Direct 640×400 RGB222 VGA Output (`pet_vga.h`, `vga_gfx.h`):** Uses ESP32-S3 DMA RGB panel output (`esp_lcd_panel_rgb`) with 6-bit RGB222 color (64 hardware colors, 16-color palette), programmable Color RAM (`$8800-$8FFF`), border color control, borderless/bordered scaling, and a built-in RGB222 calibration test card (`F2`).
* **40/80-Column Character Display (`font_rom.h`):** Authentic PETSCII rendering with CRTC (6545) emulation, upper/graphics, business/lowercase, APL, and user-programmable character sets, plus reverse video.
* **MTU K-1008-6 Visible Memory Graphics:** Built-in support for Micro Technology Unlimited (MTU) 320×200 high-resolution monochrome bitmapped graphics (`$9000-$AFFF`).

### Storage & Peripherals
* **Commodore 2031 IEEE-488 Disk Drive (`pet_ieee2031.h`, Device 8):** Full bus-level IEEE-488 handshake emulation backed by onboard LittleFS flash storage. Supports raw `.PRG` files, subdirectories, and read/write `.D64` disk images (`CATALOG`, `DLOAD`, `DSAVE`, `SCRATCH`, `RENAME`, `COPY`, `HEADER`, `DS$`), with onboard RGB LED (`GPIO 48`) activity and DOS error blink indication.
* **`.TAP` Cassette Image Import & Direct Load (`pet_tap_decoder.h`):** Automatically decodes Commodore `.TAP` (v0/v1) cassette images into `.PRG` programs with relative pulse-pair detection and Pass 1 + Pass 2 parity error repair—both on Device #8 (`DLOAD`/`LOAD`) and via the Web Disk Manager.
* **Physical C2N / 1530 Datasette Port (`pet_tape.h`):** Hardware GPIO interface (`Motor`, `Read`, `Write`, `Sense`) for connecting a real Commodore Datasette deck.
* **USB-OTG Keyboard Support (`usb_kbd.h`):** Plug any standard USB HID keyboard directly into the ESP32-S3 native USB-OTG port with automatic mapping for both Graphics (4032) and Business (8032/SuperPET) layouts.

### Built-In Diagnostics, Menu & Web Manager
* **System Menu (`F12`) & Help Overlay (`F1`) (`pet_ui.h`):** Live VGA OSD to switch models, toggle turbo speeds (`1.00 MHz` / `TURBO`), cycle color themes (`F10`: PET Green, Amber, White, C64, VIC-20, C128, Custom), mount `.D64` images, load `.PRG` or Option/Character ROMs (`$9000`, `$A000`, `.CHR`), and configure Wi-Fi, plus a 4-page quick reference & live hardware diagnostics screen (`F1`).
* **Wi-Fi Web Disk Manager (`pet_web.h`):** Drag-and-drop upload for `.PRG`/`.TAP`/`.D64`/`.ROM`/`.CHR` files, auto-tokenize plain-text `.TXT` BASIC listings into `.PRG`, detokenize and view `.PRG` BASIC listings in your browser (`[VIEW]`), one-click `[RUN]` on the PET, rename/delete files, create blank `.D64` disks, and manage directories.
* **Supermon Interactive Monitor (`pet_monitor.h`, Serial 115200 Baud + Web Console):** Always-available live debugger over USB/UART and the Web UI supporting both 6502 and 6809 disassembly, single-line assembly, execution breakpoints, memory dump/fill/transfer/compare/hunt, register editing, direct file load/save, and Up/Down Arrow command history.

---

## Project File Structure

* `ESPet.ino` — Hardware pin setup, RGB LCD initialization, telemetry, Core 0 CPU/VIA loop, and Core 1 main loop.
* `pet_bus.h` — PET/SuperPET memory map, bank switching, PIA1/PIA2/VIA/CRTC/ACIA/6702 I/O chips, and BASIC 4.0 tokenizer/detokenizer.
* `pet_vga.h` — Dirty-cell VGA text/border renderer and MTU K-1008-6 graphics compositor.
* `vga_gfx.h` — 6-bit RGB222 palette, 2D graphics primitives, and `F2` VGA calibration test card.
* `pet_ui.h` — `F12` System Configuration Menu, `F10` color theme presets, `/menu.cfg` persistence, and `F1` Help/Diagnostics screens.
* `pet_web.h` — Wi-Fi AP/STA manager, HTTP server, collapsible storage tree, `.TAP` report builder, BASIC viewer, and Web Supermon console.
* `pet_ieee2031.h` — Commodore 2031 IEEE-488 disk drive and `.D64` filesystem emulator.
* `pet_tap_decoder.h` — `.TAP` v0/v1 pulse-pair decoder with Pass 1 + Pass 2 byte-level error correction.
* `pet_tape.h` — Physical C2N / 1530 Datasette GPIO definitions and read ISR.
* `pet_monitor.h` — Dual-CPU (6502/6809) Supermon interactive monitor with `MonStream` dual Serial/Web output.
* `usb_kbd.h` — USB HID keyboard host driver and PET 4032 / 8032 / SuperPET matrix translator.
* `cpu6502.h` & `cpu6809.h` — Cycle-accurate MOS 6502 and Motorola MC6809 CPU emulators.
* `font_rom.h`, `pet_roms.h`, `superpet_roms.h` — Generated PROGMEM font and ROM arrays.

---

## Hardware Wiring & Pinout

### Core Components
* **Microcontroller:** **ESP32-S3-DevKitC-1 (N16R8)** with **16 MB Flash** and **8 MB OPI PSRAM**.
* **Display Output (RGB222 VGA):** Driven via the native `esp_lcd_panel_rgb` peripheral through simple 2-bit resistor DACs (`330 Ω` MSB / `680 Ω` LSB) to a standard VGA connector.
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
| **VGA Video** | VSYNC | `GPIO 1` | Via 68 Ω resistor to VGA Pin 14 |
| **VGA Video** | HSYNC | `GPIO 2` | Via 68 Ω resistor to VGA Pin 13 |
| **VGA Video** | RED (MSB / LSB) | `GPIO 42 / 41` | `330 Ω` (MSB) + `680 Ω` (LSB) summed to VGA Pin 1 |
| **VGA Video** | GREEN (MSB / LSB) | `GPIO 40 / 39` | `330 Ω` (MSB) + `680 Ω` (LSB) summed to VGA Pin 2 |
| **VGA Video** | BLUE (MSB / LSB) | `GPIO 38 / 47` | `330 Ω` (MSB) + `680 Ω` (LSB) summed to VGA Pin 3 |
| **VGA Video** | GND | `GND` | Connect to VGA Pins 5, 6, 7, 8, and 10 |
| **USB Keyboard** | D- / D+ | `GPIO 19 / 20` | Connect USB keyboard via OTG adapter to native **USB** port |
| **Audio (CB2)** | Piezo Out | `GPIO 9` | To **2N3904** base via `1 kΩ` resistor; piezo tied to **3.3V** |
| **6551 ACIA** | TX / RX | `GPIO 14 / 21` | 3.3V TTL UART (`$EFF0-$EFF3`, SuperPET / serial comm) |
| **User Port** | PA0 – PA7 | `GPIO 5, 6, 7, 15, 16, 17, 18, 8` | 6522 VIA Port A (User Port Pins C..L, 3.3V logic only!) |
| **User Port** | CA1 | `GPIO 4` | 6522 VIA CA1 input handshake (User Port Pin B, 3.3V logic only!) |
| **C2N Cassette** | Motor / Read / Write / Sense | `GPIO 10, 11, 12, 13` | Optional physical Commodore 1530/C2N Datasette port |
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
| `edit-4-40-n-60Hz.901499-01.bin` | 2,048 B | `pet_roms.h` (`pet_rom_edit40`) |
| `edit-4-80-b-60Hz.901474-03.bin` | 2,048 B | `pet_roms.h` (`pet_rom_edit80`) |
| `kernal-4.901465-22.bin` | 4,096 B | `pet_roms.h` (`pet_rom_kernal`) |
| `characters-2.901447-10.bin` | 2,048 B | `font_rom.h` (`superpet_font_rom`) |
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

Built using:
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
| **`F2`** | Toggle RGB222 VGA Calibration Test Card |
| **`F9`** | Cold Reboot PET |
| **`F10`** | Cycle Color Theme Presets |
| **`F11`** | Reset All Settings to Default |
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
* **`$8800 – $8FFF`:** Color Attribute RAM (`BG * 16 + FG`, values `0–15`)
* **`$9000 – $9FFF`:** Option ROM Socket 1 / SuperPET 64 KB Banked RAM (`$EFFC`) / MTU Memory (when enabled, in 4032 and 8032 modes)
* **`$A000 – $AFFF`:** Option ROM Socket 2 / SuperPET ROM (`$A000`)
* **`$B000 – $DFFF`:** Commodore BASIC 4.0 ROM (or SuperPET 6809 ROMs)
* **`$E000 – $E7FF`:** Screen Editor ROM (40-col or 80-col)
* **`$E800 – $EFFF`:** I/O Space (PIA1 `$E810`, PIA2 `$E820`, VIA `$E840`, CRTC `$E880`, ACIA `$EFF0`)
  * **`59568` (`$E8B0`):** Border Color (`0–15`)
  * **`59569` (`$E8B1`):** Screen Mode (`0`=40-Col, `1`=80-Col, `2`=40-Col Full, `3`=80-Col Full)
  * **`59570` (`$E8B2`):** Character Set Control (`Bits 0-1`: Bank `0–3`, `Bit 2`: Lock Bank, `Bit 3`: Map `$8C00-$8FFF` to Char RAM)
* **`$F000 – $FFFF`:** Commodore KERNAL ROM (or SuperPET 6809 Monitor/Vectors)

---

## Supermon Serial & Web Monitor

Connect a serial terminal at **115200 baud (8-N-1)** to the UART0 port—or use the built-in Web Supermon Console in the Wi-Fi Web Disk Manager—to debug live without halting emulation. Type `?` or `HELP` at the prompt for the full list of commands (`R`, `;`, `M`, `:`, `D`, `A`, `F`, `T`, `C`, `H`, `L`, `W`, `B`, `K`, `P`, `S`, `G`, `I`).

---

## Disclaimer

This is still a work in progress—comments, bug reports, and feature requests are welcome. Not guaranteed suitable for any purpose; provided for educational and hobbyist purposes only.

---

## License

This project is licensed under the **PolyForm Noncommercial License 1.0.0** — see the [LICENSE](LICENSE) file for details.  
**Commercial use and resale are strictly prohibited.** You may build, modify, and share this project for personal, hobby, and educational use only; you may not sell the software, pre-flashed microcontrollers, or assembled hardware kits based on this project.

*Commodore, PET, and SuperPET are trademarks of their respective owners. Proprietary ROM binaries are not distributed with this software.*

*Like most creations of this kind, this project is only possible because of the work many, many others have put in — thank you! This project was largely created with AI, therefore the original sources for parts of the code in this project may not be known.*
