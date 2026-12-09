# ESPet User Manual & Practical Guide

Welcome to **ESPet**, a standalone Commodore PET (4032 / 8032 / 8096) and SuperPET (SP9000) computer running on the ESP32-S3. This manual walks through daily operation, disk management, SuperPET 6809 languages, custom VGA/MTU graphics programming, and live debugging with Supermon.

---

## 1. First Boot & Interface Overview

1. **Connect Hardware:** Plug your VGA monitor into the VGA connector, attach a standard USB HID keyboard via an OTG adapter to the ESP32-S3 native **USB** port (`GPIO 19/20`), and apply 5V power.
2. **Startup Screen:** ESPet boots directly into **Commodore BASIC 4.0** (displaying `*** COMMODORE BASIC 4.0 ***` and `31743 BYTES FREE`).
3. **Status LED (`GPIO 48`):**
   * **Green:** Disk drive idle.
   * **Red:** IEEE-488 disk activity (loading or saving).
   * **Blinking Red:** Disk drive error (read `DS$` in BASIC to check the error message).

### Essential Hotkeys

| Key | Action |
| :--- | :--- |
| **`F12`** | Open / Close the **System Configuration Menu** |
| **`F1`** | Open / Close the **4-Page Help & Live Diagnostics Overlay** |
| **`F9`** | Cold reboot the emulated PET |
| **`Pause / Break`** | PET `RUN/STOP` key (halts running BASIC programs) |
| **`Tab`** | Toggle `RVS ON/OFF` (reverse video text) |
| **`Home` / `Shift+Home`** | Move cursor `HOME` / Clear screen (`CLR`) |
| **`Insert` / `Delete`** | PET `INST` / `DEL` |
| **`~` (Backtick / Tilde)** | PET Left Arrow (`←`) |
| **`Left Alt`** | PET Graphic Symbols |

---

## 2. Using the System Menu (`F12`)

Press **`F12`** at any time to pause the screen overlay and configure hardware options without losing your program in RAM:

* **Select Machine Model:** Switch between **PET 4032** (40-col, Graphics keyboard), **PET 8032** (80-col, Business keyboard), **PET 8096** (96 KB banked RAM), and **SuperPET SP9000** (Dual 6502 + 6809).
* **CPU Speed:**
  * `1 MHz`: Cycle-accurate authentic PET speed for games and timing-sensitive demos.
  * `AUTO`: Runs at 1 MHz during normal execution and boosts speed automatically during disk loads.
  * `MAX`: Unthrottled ESP32-S3 speed for fast BASIC calculations and compiling.
* **Display Theme:** Switch monochrome palettes between **PET P31 Green**, **Amber**, and **C64 Blue**, or toggle **Borderless / Bordered** scaling.
* **Mount `.D64` / Load `.PRG`:** Browse onboard LittleFS flash storage to mount a virtual floppy image or inject a `.PRG` directly into RAM.
* **Wi-Fi Setup:** Connect to your local Wi-Fi network to enable the **Web Disk Manager**.

---

## 3. Commodore 2031 Disk Drive Usage (Device 8)

ESPet emulates an IEEE-488 Commodore 2031 disk drive backed by onboard LittleFS flash storage. You can work directly with loose `.PRG` files in flash or mount `.D64` floppy disk images via `F12`.

### Everyday BASIC 4.0 Disk Commands

* **View Disk Directory:**
  ```basic
  CATALOG
  ```
  *(Or use `DIRECTORY` / `LOAD"$",8` followed by `LIST`.)*

* **Load and Run a Program:**
  ```basic
  DLOAD "SPACE INVADERS"
  RUN
  ```
  *(Classic BASIC 2.0 syntax `LOAD "SPACE INVADERS",8` also works.)*

* **Save Your Program:**
  ```basic
  DSAVE "MY PROGRAM"
  ```
  *(To overwrite an existing file on disk, prefix the name with `@0:`)*:
  ```basic
  DSAVE "@0:MY PROGRAM"
  ```

* **Format a Blank `.D64` Disk:**
  ```basic
  HEADER "WORK DISK",I01
  ```

* **Rename, Copy, or Delete Files:**
  ```basic
  RENAME "OLDNAME" TO "NEWNAME"
  COPY "SOURCE" TO "BACKUP"
  SCRATCH "UNWANTED"
  ```

* **Check Disk Drive Status / Errors:**
  ```basic
  PRINT DS$
  ```
  *(Returns `00, OK,00,00` when no error is present.)*

---

## 4. Wi-Fi Web Disk Manager

1. Press **`F12`**, configure your Wi-Fi credentials, and check the assigned IP address on the **`F1`** Diagnostics screen (for example, `192.168.1.45`).
2. Open that IP address in any web browser on your PC, phone, or tablet.
3. **What you can do from the browser:**
   * **Drag & Drop Uploads:** Upload `.D64` disk images, `.PRG` programs, or Option ROMs (`.ROM` / `.BIN`) directly to ESPet's flash storage.
   * **Create Blank `.D64` Disks:** Generate fresh formatted `.D64` images with one click.
   * **Paste & Auto-Tokenize BASIC:** Paste plain-text BASIC source code into the web editor, give it a filename, and ESPet will automatically tokenize it into a ready-to-run Commodore `.PRG` file.

---

## 5. Using SuperPET Mode (Motorola 6809 & Waterloo Languages)

To boot into the Waterloo SuperPET environment:

1. Press **`F12`**, change **Model** to **`SuperPET (SP9000)`**, and trigger a cold reset (**`F9`**).
2. You will see the **Waterloo SuperPET Menu** displaying the installed 6809 languages (`microBASIC`, `microPascal`, `microFORTRAN`, `microAPL`, `6809 Monitor/Assembler`, or `6502 Commodore BASIC`).
3. Type the name of the language you want to launch (for example, `BASIC` or `PASCAL`) and press **Return**.

### Example: Running a Waterloo microBASIC Program
Once inside Waterloo `microBASIC` on the 6809 CPU:
```basic
10 PRINT "HELLO FROM THE MOTOROLA 6809 CPU!"
20 FOR I = 1 TO 5
30 PRINT "6809 LOOP COUNT:"; I
40 NEXT I
50 END
RUN
```
*(Tip: While in SuperPET mode, the 6551 ACIA serial port is mapped to `$EFF0–$EFF3` on `GPIO 21` (TX) and `GPIO 47` (RX) for external serial terminal or modem transfers.)*

---

## 6. Programming Custom VGA Colors & MTU High-Res Graphics

ESPet extends standard PET hardware with memory-mapped VGA color registers and **MTU K-1008-6 Visible Memory** (320×200 monochrome bitmap graphics).

### Example 1: Custom Screen & Border Colors (`$E8B0` & `$8800`)
* **`59568` (`$E8B0`):** Sets the screen border color (`0` = Black, `1` = White, `2` = Red, `3` = Cyan, `4` = Purple, `5` = Green, `6` = Blue, `7` = Yellow).
* **`34816` (`$8800`):** Color Attribute RAM (`Background * 16 + Foreground`).

```basic
10 POKE 59568, 6 : REM BLUE BORDER
20 PRINT CHR$(147) : REM CLEAR SCREEN
30 FOR I = 0 TO 39
40 POKE 32768 + I, 81 : REM PETSCII FILLED CIRCLE AT TOP ROW
50 POKE 34816 + I, (6 * 16) + 7 : REM YELLOW FOREGROUND ON BLUE BACKGROUND
60 NEXT I
70 PRINT : PRINT "COLOR RAM & BORDER DEMO ON ESPET!"
```

### Example 2: Screen Mode & Character Bank Control (`\(E8B1` & `\)E8B2`)
* **`POKE 59569, M`:** Switch display layout (`0` = 40-Col, `1` = 80-Col, `2` = 40-Col Fullscreen, `3` = 80-Col Fullscreen).
* **`POKE 59570, B`:** Select character ROM bank (`0–3`) or map `\$8C00–\$8FFF` as programmable character RAM (`Bit 3 = 8`).

---

## 7. Live Debugging with Supermon Serial Monitor

Connect a USB-to-TTL serial adapter (or UART0 monitor) at **115200 baud (8-N-1)** to inspect or modify the system live without stopping the display.

### Common Supermon Commands

| Command | Example | Description |
| :--- | :--- | :--- |
| **`R`** | `R` | Display current 6502 or 6809 CPU registers (`PC`, `A`, `X`, `Y`, `SP`, `SR`) |
| **`M`** | `M 0400 043F` | Hex + PETSCII memory dump from `\$0400` to `\$043F` |
| **`:`** | `: 0400 A9 41 8D 00 80` | Write raw hex bytes directly into RAM starting at `\$0400` |
| **`D`** | `D E000 E020` | Disassemble 6502 (or 6809 in SuperPET mode) machine code |
| **`A`** | `A 0400 LDA #\$01` | Assemble a single instruction directly into memory |
| **`F`** | `F 8000 83E7 20` | Fill screen memory (`\$8000–\$83E7`) with space (`\$20`) |
| **`H`** | `H B000 DFFF "READY"` | Hunt/search memory for an ASCII string or hex sequence |
| **`B`** | `B 0410` | Set an execution breakpoint at `\$0410` (`K` clears breakpoints) |
| **`G`** | `G 0400` | Start code execution at `\$0400` |
| **`?`** | `?` | List all available Supermon commands |

---

## 8. Troubleshooting Quick Reference

* **No VGA Image / Out of Range:** Verify `GPIO 13` (HSYNC), `GPIO 14` (VSYNC), and `GPIO 10–12` (RGB) connections and ensure your monitor supports standard **640×400 @ 70 Hz** VGA timing.
* **USB Keyboard Not Responding:**
  * Confirm **USB CDC On Boot** was set to **`Disabled`** and **USB Mode** was set to **`USB-OTG (TinyUSB)`** when flashing.
  * Ensure your OTG adapter provides **5V power** to the keyboard's VBUS pin (some bare ESP32-S3 dev boards require bridging the `5V-IN / VBUS` solder jumper on the bottom of the board).
* **No Piezo Audio:** Verify the **2N3904** emitter is tied to **GND**, base is connected to **`GPIO 9`** via a `1 kΩ` resistor, and the piezo is tied between the collector and **3.3V**.
* **Disk Errors on Boot:** If you changed `partitions.csv`, set **Erase All Flash Before Sketch Upload** to **`Enabled`** once in Arduino IDE so LittleFS formats cleanly on first boot.
