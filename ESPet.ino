/*
 * ============================================================================
 *  STANDALONE COMMODORE PET 4032 / 8032 COMPUTER ON ESP32-S3 (N16R8)
 * ============================================================================
 *  Hardware Connections:
 *    - VGA HSYNC:   GPIO 13 -> VGA Pin 13 (Direct or 68-100 ohm)
 *    - VGA VSYNC:   GPIO 14 -> VGA Pin 14 (Direct or 68-100 ohm)
 *    - VGA RED:     GPIO 12 -> 270-330 ohm -> VGA Pin 1
 *    - VGA GREEN:   GPIO 11 -> 270-330 ohm -> VGA Pin 2
 *    - VGA BLUE:    GPIO 10 -> 270-330 ohm -> VGA Pin 3
 *    - VGA GND:     GND     -> VGA Pins 5, 6, 7, 8, 10
 *    - USB Keyboard: Plugged into DevKitC-1 'USB' Type-C port via OTG adapter
 *    - Piezo Audio: GPIO 9  -> Piezo Buzzer -> GND (Optional PET CB2 sound)
 *    - User Port:   PA0-PA7 on GPIO 4,5,6,7,15,16,17,18 | CA1 on GPIO 8 (3.3V!)
 * ============================================================================
 */

/*
 * ============================================================================
 *  ARDUINO IDE BOARD & TOOLS SETTINGS (ESP32-S3 N16R8)
 * ============================================================================
 *    - Board:             "EPS32 / ESP32S3 Dev Module"
 *    - USB CDC On Boot:   "Disabled" (Frees native USB-OTG port for Keyboard)
 *    - CPU Frequency:     "240MHz (WiFi)"
 *    - Core Debug Level:  "None"
 *    - USB DFU On Boot:   "Disabled"
 *    - Erase All Flash:   "Disabled" (Set "Enabled" once if changing partitions)
 *    - Events Run On:     "Core 1"
 *    - Flash Mode:        "QIO 80MHz"
 *    - Flash Size:        "16MB (128Mb)"
 *    - JTAG Adapter:      "Disabled"
 *    - Arduino Runs On:   "Core 1"
 *    - USB Firmware MSC:  "Disabled"
 *    - Partition Scheme:  "Custom"
 *    - PSRAM:             "OPI PSRAM" (Required for 640x400 RGB Framebuffer)
 *    - Upload Mode:       "UART0 / Hardware CDC"
 *    - Upload Speed:      "921600"
 *    - USB Mode:          "USB-OTG (TinyUSB)"
 * ============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_panel_ops.h"
#include "rom/cache.h"

#include "font.h"
#include "pet_roms.h"
#include "pet_bus.h"
#include "cpu6502.h"
#include "cpu6809.h"
#include "usb_kbd.h"
#include "pet_monitor.h"

// --- Forward Declarations for Clean Arduino IDE 2.3.x AST & Code Folding ---
void renderSystemMenu(bool clearFirst = true);
void renderHelpScreen(bool clearFirst = true);
void handleHelpInput();
void handleMenuInput();
void handleWifiMenuSetup();
bool promptMenuText(const char* title, String& outText, bool maskChars = false);
String getFileByIndex(const char* dirPath, int targetIdx, int& totalCount);
void startWifiMode(int mode);
void saveMenuConfig();
void saveWifiConfig(const String& ssid, const String& pass);
void loadWifiConfig();

// --- VGA Output Pins (PCB Layout & USB-OTG Safe) ---
#define PIN_HSYNC 13
#define PIN_VSYNC 14
#define PIN_RED 12    // R4 MSB
#define PIN_GREEN 11  // G5 MSB
#define PIN_BLUE 10   // B4 MSB (Frees GPIO 19 & 20 for USB-OTG Keyboard)

// --- Display & Border Geometry (640x400 VGA) ---
const int ROWS = 25;

esp_lcd_panel_handle_t panel_handle = NULL;
uint16_t* frameBuffer = NULL;

const uint16_t palette8[8] = {
  0x0000,  // 0: Black
  0x001F,  // 1: Blue
  0x07E0,  // 2: Green
  0x07FF,  // 3: Cyan
  0xF800,  // 4: Red
  0xF81F,  // 5: Magenta
  0xFFE0,  // 6: Yellow
  0xFFFF   // 7: White
};

// --- Emulator & Persistent System Menu State ---
CPU6502 cpu;
CPU6809 cpu6809;
volatile bool emuPaused = true;
volatile bool menuActive = true;
int menuCursor = 0;

// Persistent menu settings (unaffected by POKEs inside PET BASIC)
bool menuModel80Col = false;
bool menuBorderless = false;
bool menuDirectBoot = false;
int turboMode = 1; // 0 = OFF (1MHz), 1 = AUTO (Fast Disk), 2 = MAX
int colorTheme = 0;  // 0 = PET Green, 1 = Amber/Yellow, 2 = C64 Blue/Cyan
int prgSelectIdx = 0;
int romSelectIdx = 0;
bool pendingAutoRun = false;
bool petBooted = false;
int getAvailableDrives(String* list, int maxItems);
String getActiveDrivePrgByIndex(int targetIdx, int& totalCount);
bool wifiPortalActive = false;
int wifiModeSelect = 0;  // 0 = Off, 1 = AP (PET-VGA-DISK), 2 = Local Wi-Fi (STA)
String wifiSsid = "";
String wifiPass = "";
WebServer server(80);
String statusBanner = "PRESS ESC TO BOOT PET";
volatile bool helpActive = false;
int helpPage = 0;
volatile bool frameSyncReady = false;

// --- Live System Diagnostics Telemetry ---
volatile float diagCpuMhz = 0.0f;
volatile float diagVgaFps = 0.0f;
volatile uint32_t diagVgaFrames = 0;

void updateDiagnosticsTelemetry() {
  static uint32_t lastSampleMs = 0;
  static uint64_t lastCycles = 0;
  static uint32_t lastFrames = 0;
  static bool wasPaused = true;

  if (emuPaused) {
    wasPaused = true;
    return;
  }

  uint32_t now = millis();
  uint64_t curCycles = cpu6809Active ? cpu6809.totalCycles : cpu.totalCycles;
  uint32_t curFrames = diagVgaFrames;

  if (wasPaused || lastSampleMs == 0) {
    wasPaused = false;
    lastSampleMs = now;
    lastCycles = curCycles;
    lastFrames = curFrames;
    return;
  }

  uint32_t elapsed = now - lastSampleMs;
  if (elapsed >= 500) {
    diagCpuMhz = (float)(curCycles - lastCycles) / (elapsed * 1000.0f);
    diagVgaFps = (float)(curFrames - lastFrames) * 1000.0f / (float)elapsed;
    lastCycles = curCycles;
    lastFrames = curFrames;
    lastSampleMs = now;
  }
}

// --- Core 0 Task: 1.000 MHz / 10x Turbo (All Clocks & IRQs Scaled 10x) ---
void cpuTask(void* pvParameters) {
  const uint32_t BASE_CYCLES_PER_FRAME = 16667;  // 1.000 MHz / 60 Hz
  const uint32_t FRAME_US = 16667;
  uint32_t nextFrameTime = micros();

  while (true) {
    if (emuPaused) {
      vTaskDelay(pdMS_TO_TICKS(10));
      nextFrameTime = micros();
      continue;
    }

    uint32_t nowMs = millis();
    static uint32_t lastDiskMs = 0;
    bool diskBusy = (drive2031.busDevice == drive2031.deviceNum) &&
                    (drive2031.listening || drive2031.talking) &&
                    ((drive2031.secAddr & 0x0F) != 15);
    if (diskBusy) lastDiskMs = nowMs;

    bool boostActive = (turboMode == 2) || (turboMode == 1 && (diskBusy || (nowMs - lastDiskMs) < 50));

    // Scale entire machine (CPU + VIA + 60Hz VBlank IRQ) by 10x in Turbo, 1x in Normal
    int framesToRun = boostActive ? 10 : 1;
    uint32_t burstStartUs = micros();

    for (int f = 0; f < framesToRun; f++) {
      uint32_t cyclesRun = 0;
      vblankActive = false;

      while (cyclesRun < BASE_CYCLES_PER_FRAME) {
        if (bpCount > 0) {
          uint16_t curPC = cpu6809Active ? cpu6809.PC : cpu.PC;
          if (checkBreakpoint(curPC)) {
            bpHitAddr = curPC;
            bpJustHit = true;
            emuPaused = true;
            break;
          }
        }

        uint8_t c = cpu6809Active ? cpu6809.step() : cpu.step();
        cyclesRun += c;
        if (emuPaused) break;

        if (via.t1c <= c) {
          via.ifr |= 0x40;
          if (via.acr & 0x40) via.t1c = via.t1l;
        } else {
          via.t1c -= c;
        }

        if (cyclesRun >= 14000) vblankActive = true;
      }

      if (emuPaused) break;

      // Fire VBlank IRQ at exact 16,667-cycle intervals
      pia1.crb |= 0x80;
      if (cpu6809Active) {
        cpu6809.triggerIRQ();
      } else {
        cpu.triggerIRQ();
      }

      if (boostActive && (micros() - burstStartUs) >= 12000) {
        break;
      }
    }

    // Signal Core 1 VGA loop right at VBlank when game frame updates are complete
    frameSyncReady = true;

    if (emuPaused) continue;

    nextFrameTime += FRAME_US;
    int32_t waitUs = (int32_t)(nextFrameTime - micros());
    if (waitUs > 1000) {
      vTaskDelay(pdMS_TO_TICKS(waitUs / 1000));
    } else {
      vTaskDelay(1);
      if (waitUs < -16667) nextFrameTime = micros();
    }
    while ((int32_t)(nextFrameTime - micros()) > 0) {
    }
  }
}

// --- VGA Drawing Helpers ---
void drawBorder(uint16_t color, int borderX, int borderY) {
  if (borderX <= 0 && borderY <= 0) return;
  for (int y = 0; y < borderY; y++) {
    uint16_t* topRow = &frameBuffer[y * 640];
    uint16_t* botRow = &frameBuffer[(399 - y) * 640];
    for (int x = 0; x < 640; x++) {
      topRow[x] = color;
      botRow[x] = color;
    }
  }
  for (int y = borderY; y < 400 - borderY; y++) {
    uint16_t* rowPtr = &frameBuffer[y * 640];
    for (int x = 0; x < borderX; x++) {
      rowPtr[x] = color;
      rowPtr[639 - x] = color;
    }
  }
}

void drawCharScaled(int col, int row, int charW, int charH, int borderX, int borderY,
                    uint8_t ch, uint8_t attr, uint8_t fontBank) {
  int startX = borderX + (col * charW);
  int startY = borderY + (row * charH);

  uint16_t fgColor = palette8[attr & 0x07];
  uint16_t bgColor = palette8[(attr >> 4) & 0x07];

  bool isInverse = (ch & 0x80) != 0;
  const uint8_t* glyph = cbm_font[fontBank][ch & 0x7F];

  for (int y = 0; y < 8; y++) {
    uint8_t line = isInverse ? (uint8_t)(~glyph[y]) : glyph[y];
    int py0 = startY + ((y * charH) / 8);
    int py1 = startY + (((y + 1) * charH) / 8);

    for (int x = 0; x < 8; x++) {
      uint16_t px = (line & (0x80 >> x)) ? fgColor : bgColor;
      int px0 = startX + ((x * charW) / 8);
      int px1 = startX + (((x + 1) * charW) / 8);

      for (int py = py0; py < py1; py++) {
        uint16_t* rowPtr = &frameBuffer[py * 640];
        for (int p = px0; p < px1; p++) {
          rowPtr[p] = px;
        }
      }
    }
  }
}

// Update drawCharComposite() in main .ino:
void drawCharComposite(int col, int row, int charW, int charH, int borderX, int borderY,
                       uint8_t ch, uint8_t attr, uint8_t fontBank, bool compositeMtu) {
  int startX = borderX + (col * charW);
  int startY = borderY + (row * charH);

  uint16_t fgColor = palette8[attr & 0x07];
  uint16_t bgColor = palette8[(attr >> 4) & 0x07];

  bool isInverse = (ch & 0x80) != 0;
  const uint8_t* glyph = charRAM[fontBank & 0x03][ch & 0x7F];
  const bool mtuOn = compositeMtu && expRAM64K && ((regMtuCtrl & 0x01) != 0);
  const bool mtuInv = (regMtuCtrl & 0x04) != 0;

  int pxOff[9];
  for (int x = 0; x <= 8; x++) {
    pxOff[x] = startX + ((x * charW) / 8);
  }

  for (int y = 0; y < 8; y++) {
    uint8_t line = isInverse ? (uint8_t)(~glyph[y]) : glyph[y];
    int py0 = startY + ((y * charH) / 8);
    int py1 = startY + (((y + 1) * charH) / 8);

    if (!mtuOn) {
      uint16_t lineBuf[16];
      for (int x = 0; x < 8; x++) {
        uint16_t c = (line & (0x80 >> x)) ? fgColor : bgColor;
        for (int p = pxOff[x]; p < pxOff[x + 1]; p++) {
          lineBuf[p - startX] = c;
        }
      }
      size_t rowBytes = (size_t)charW * sizeof(uint16_t);
      for (int py = py0; py < py1; py++) {
        memcpy(&frameBuffer[py * 640 + startX], lineBuf, rowBytes);
      }
    } else {
      for (int py = py0; py < py1; py++) {
        uint16_t* rowPtr = &frameBuffer[py * 640];
        const uint8_t* mtuRow = &expRAM64K[(py >> 1) * 40];
        for (int x = 0; x < 8; x++) {
          bool textBit = (line & (0x80 >> x)) != 0;
          for (int p = pxOff[x]; p < pxOff[x + 1]; p++) {
            bool finalBit = textBit;
            int mx = p >> 1;
            uint8_t mb = mtuInv ? (uint8_t)(~mtuRow[mx >> 3]) : mtuRow[mx >> 3];
            if (mb & (0x80 >> (mx & 7))) finalBit = true;
            rowPtr[p] = finalBit ? fgColor : bgColor;
          }
        }
      }
    }
  }
}

void renderMtuGraphicsOnly() {
  if (!expRAM64K) return;
  const bool gfxOn  = (regMtuCtrl & 0x01) != 0;
  const bool invert = (regMtuCtrl & 0x04) != 0;
  const uint16_t fg = palette8[defaultTextAttr & 0x07];
  const uint16_t bg = palette8[(defaultTextAttr >> 4) & 0x07];

  if (!gfxOn) {
    for (int i = 0; i < 640 * 400; i++) frameBuffer[i] = bg;
    return;
  }

  for (int y = 0; y < 200; y++) {
    const uint8_t* srcRow = &expRAM64K[y * 40];
    uint16_t* dstRow0 = &frameBuffer[(y * 2) * 640];
    uint16_t* dstRow1 = &frameBuffer[(y * 2 + 1) * 640];

    for (int bx = 0; bx < 40; bx++) {
      uint8_t bits = invert ? (uint8_t)(~srcRow[bx]) : srcRow[bx];
      int xBase = bx * 16;
      for (int bit = 0; bit < 8; bit++) {
        uint16_t c = (bits & (0x80 >> bit)) ? fg : bg;
        int px = xBase + (bit * 2);
        dstRow0[px] = c; dstRow0[px + 1] = c;
        dstRow1[px] = c; dstRow1[px + 1] = c;
      }
    }
  }
}

uint8_t asciiToPetScreen(char c) {
  if (c >= 'A' && c <= 'Z') return (uint8_t)(c - '@');
  if (c >= 'a' && c <= 'z') return (uint8_t)(c - '`');
  if (c == '[') return 0x1B;
  if (c == ']') return 0x1D;
  if (c == '_') return 0x64; // PET bottom-row underline bar instead of 0x5F triangle
  if (c == '|') return 0x5D; // PET vertical bar instead of 0x7C block graphic
  if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) return 0x20;
  return (uint8_t)c;
}

void menuPrint(int col, int row, const char* str, uint8_t attr, bool inverse = false) {
  for (int i = 0; str[i] != '\0' && (col + i) < 40; i++) {
    uint8_t sc = asciiToPetScreen(str[i]);
    if (inverse) sc |= 0x80;
    // System Menu always renders in crisp full-screen 16x16 font
    drawCharScaled(col + i, row, 16, 16, 0, 0, sc, attr, 0);
  }
}

void applyColorTheme(int theme) {
  uint8_t attr = 0x02;  // PET Green on Black
  uint8_t bdr = 0;
  if (theme == 1) {
    attr = 0x06;
    bdr = 0;
  }  // Amber/Yellow on Black
  else if (theme == 2) {
    attr = 0x17;
    bdr = 3;
  }  // C64 White on Blue + Cyan Border

  defaultTextAttr = attr;
  defaultBorderCol = bdr;
  regBorder = bdr;
  for (int i = 0; i < 2048; i++) cram[i] = attr;
}

void loadWifiConfig() {
  if (!LittleFS.exists("/wifi.cfg")) return;
  File f = LittleFS.open("/wifi.cfg", "r");
  if (!f) return;
  wifiSsid = f.readStringUntil('\n');
  wifiPass = f.readStringUntil('\n');
  String modeStr = f.readStringUntil('\n');
  wifiSsid.trim();
  wifiPass.trim();
  modeStr.trim();

  // Strip any stray non-printable characters
  String cleanSsid = "";
  for (size_t i = 0; i < wifiSsid.length(); i++) {
    char c = wifiSsid[i];
    if (c >= 0x20 && c <= 0x7E) cleanSsid += c;
  }
  wifiSsid = cleanSsid;

  String cleanPass = "";
  for (size_t i = 0; i < wifiPass.length(); i++) {
    char c = wifiPass[i];
    if (c >= 0x20 && c <= 0x7E) cleanPass += c;
  }
  wifiPass = cleanPass;

  if (modeStr.length() > 0) {
    int m = modeStr.toInt();
    if (m >= 0 && m <= 2) wifiModeSelect = m;
  }
  f.close();
}

void saveWifiConfig(const String& ssid, const String& pass) {
  wifiSsid = ssid;
  wifiPass = pass;
  File f = LittleFS.open("/wifi.cfg", "w");
  if (f) {
    f.println(wifiSsid);
    f.println(wifiPass);
    f.println(wifiModeSelect);
    f.close();
  }
}

void saveMenuConfig() {
  int romSlot = 0;
  if (superRomCustom)      romSlot = 11;
  else if (optROM9Loaded)  romSlot = 9;
  else if (optROMLoadedA)  romSlot = 10;

  File f = LittleFS.open("/menu.cfg", "w");
  if (f) {
    f.println((int)hardwareModel);
    f.println(menuBorderless ? 1 : 0);
    f.println(colorTheme);
    f.println(prgSelectIdx);
    f.println(romSelectIdx);
    f.println(romSlot);
    f.println(menuDirectBoot ? 1 : 0);
    f.println(drive2031.activeDrive);
    f.println(mtuGfxEnabled ? 1 : 0);
    f.println(turboMode);
    f.close();
  }
}

void loadMenuConfig() {
  if (!LittleFS.exists("/menu.cfg")) return;
  File f = LittleFS.open("/menu.cfg", "r");
  if (!f) return;

  int m = f.readStringUntil('\n').toInt();
  if (m >= 0 && m <= 3) hardwareModel = (uint8_t)m;
  menuModel80Col = (hardwareModel != MODEL_PET_4032);
  menuBorderless = (f.readStringUntil('\n').toInt() != 0);

  int theme = f.readStringUntil('\n').toInt();
  if (theme >= 0 && theme <= 2) colorTheme = theme;

  int pIdx = f.readStringUntil('\n').toInt();
  if (pIdx >= 0) prgSelectIdx = pIdx;

  int rIdx = f.readStringUntil('\n').toInt();
  if (rIdx >= 0) romSelectIdx = rIdx;

  int romSlot = f.readStringUntil('\n').toInt();
  menuDirectBoot = (f.readStringUntil('\n').toInt() != 0);

  String savedDrive = f.readStringUntil('\n');
  savedDrive.trim();
  if (savedDrive.startsWith("/prg") && LittleFS.exists(savedDrive)) {
    drive2031.activeDrive = savedDrive;
  } else {
    drive2031.activeDrive = "/prg";
  }

  mtuGfxEnabled = (f.readStringUntil('\n').toInt() != 0);
  if (f.available()) {
    int tm = f.readStringUntil('\n').toInt();
    if (tm >= 0 && tm <= 2) turboMode = tm;
  }
  f.close();

  is80ColMode = menuModel80Col;
  isBorderlessMode = menuBorderless;

  int prgCount = 0;
  getActiveDrivePrgByIndex(0, prgCount);
  if (prgCount == 0 || prgSelectIdx > prgCount) prgSelectIdx = 0;

  int romCount = 0;
  String curRom = getFileByIndex("/roms", romSelectIdx, romCount);
  if (romCount == 0 || romSelectIdx >= romCount) {
    romSelectIdx = 0;
    curRom = getFileByIndex("/roms", 0, romCount);
  }

  unloadOptionROM(9);
  unloadOptionROM(0xA);
  unloadSuperPetROM();
  if (romCount > 0 && curRom.length() > 0) {
    if (romSlot == 9)       loadOptionROM(9, curRom.c_str());
    else if (romSlot == 10) loadOptionROM(0xA, curRom.c_str());
    else if (romSlot == 11) loadSuperPetROM(curRom.c_str());
  }
}

void menuPrintLine(int row, const char* str, uint8_t attr, bool inverse = false) {
  int len = 0;
  for (int c = 0; c < 40; c++) {
    uint8_t sc = 0x20;
    if (c >= 2 && str[len] != '\0') {
      sc = asciiToPetScreen(str[len++]);
    }
    if (inverse && c >= 2 && c < 38) sc |= 0x80;
    drawCharScaled(c, row, 16, 16, 0, 0, sc, attr, 0);
  }
}

void renderSystemMenu(bool clearFirst) {
  if (clearFirst) {
    for (int r = 0; r < 25; r++) {
      for (int c = 0; c < 40; c++) {
        drawCharScaled(c, r, 16, 16, 0, 0, 0x20, 0x17, 0);
      }
    }
  }

  menuPrintLine(1, "**** COMMODORE PET SYSTEM MENU ****", 0x13, true);
  menuPrintLine(3, "UP/DN: SELECT   ENTER/LT/RT: CHANGE", 0x17);
  menuPrintLine(4, "ESC/F12: RESUME   F1: HELP", 0x17);

  int prgCount = 0;
  int romCount = 0;
  String curPrg = (prgSelectIdx > 0) ? getActiveDrivePrgByIndex(prgSelectIdx - 1, prgCount) : "";
  if (prgSelectIdx == 0) getActiveDrivePrgByIndex(0, prgCount);
  String curRom = getFileByIndex("/roms", romSelectIdx, romCount);

  String dispPrg = "NONE";
  if (prgSelectIdx > 0 && prgCount > 0) {
    dispPrg = curPrg.startsWith("D64:") ? curPrg.substring(4) : cleanLeafName(curPrg);
  }

  const char* modelNames[4] = {
    "PET 4032 (40-COL)",
    "PET 8032 (80-COL)",
    "PET 8096 (96K RAM)",
    "SUPERPET (6502+6809)"
  };

  char lineBuf[40];
  snprintf(lineBuf, sizeof(lineBuf), "1. MODEL: %s", modelNames[hardwareModel & 0x03]);
  menuPrintLine(6, lineBuf, 0x16, menuCursor == 0);

  const char* turboNames[3] = { "1MHz", "AUTO", "MAX" };
  snprintf(lineBuf, sizeof(lineBuf), "2. %s|MTU:%s|SPD:%s",
           menuBorderless ? "FULL" : "BDR",
           mtuGfxEnabled ? "ON" : "OFF",
           turboNames[turboMode]);
  menuPrintLine(8, lineBuf, 0x16, menuCursor == 1);

  const char* themeNames[3] = { "PET GREEN", "AMBER", "C64 BLUE" };
  snprintf(lineBuf, sizeof(lineBuf), "3. THEME: %s", themeNames[colorTheme]);
  menuPrintLine(10, lineBuf, 0x16, menuCursor == 2);

  snprintf(lineBuf, sizeof(lineBuf), "4. DRIVE: %.27s", drive2031.activeDrive.c_str());
  menuPrintLine(12, lineBuf, 0x16, menuCursor == 3);

  snprintf(lineBuf, sizeof(lineBuf), "5. PRG (%d): %.22s", prgCount, dispPrg.c_str());
  menuPrintLine(14, lineBuf, 0x16, menuCursor == 4);

  String dispRom = romCount ? cleanLeafName(curRom) : "NONE";
  snprintf(lineBuf, sizeof(lineBuf), "6. ROM (%d): %.22s", romCount, dispRom.c_str());
  menuPrintLine(16, lineBuf, 0x16, menuCursor == 5);

  const char* romMountStr = (hardwareModel == MODEL_SUPERPET) ? "SUPERPET BUILT-IN" : "OFF";
  if (customChrLoaded)            romMountStr = "CUSTOM .CHR (BANK 3)";
  else if (activeFontBank == 2)   romMountStr = "APL CHARSET (BANK 2)";
  else if (superRomCustom)        romMountStr = "SUPERPET CUSTOM FILE";
  else if (optROM9Loaded)         romMountStr = "OPTION ROM $9000";
  else if (optROMLoadedA)         romMountStr = "OPTION ROM $A000";
  snprintf(lineBuf, sizeof(lineBuf), "7. MOUNT: %s", romMountStr);
  menuPrintLine(18, lineBuf, 0x16, menuCursor == 6);

  const char* wifiLabels[3] = { "OFF", "AP (192.168.4.1)", "LOCAL LAN (STA)" };
  if (wifiModeSelect == 2 && WiFi.status() == WL_CONNECTED) {
    snprintf(lineBuf, sizeof(lineBuf), "8. WIFI: %s", WiFi.localIP().toString().c_str());
  } else {
    snprintf(lineBuf, sizeof(lineBuf), "8. WIFI: %s", wifiLabels[wifiModeSelect]);
  }
  menuPrintLine(20, lineBuf, 0x16, menuCursor == 7);

  snprintf(lineBuf, sizeof(lineBuf), "9. SSID:%.14s | BOOT:%s",
           wifiSsid.length() ? wifiSsid.c_str() : "NONE",
           menuDirectBoot ? "DIRECT" : "MENU");
  menuPrintLine(22, lineBuf, 0x16, menuCursor == 8);

  menuPrintLine(24, statusBanner.c_str(), 0x13, true);

  Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
}

String cleanLeafName(String raw) {
  int s1 = raw.lastIndexOf('/');
  if (s1 >= 0) raw = raw.substring(s1 + 1);
  int s2 = raw.lastIndexOf('\\');
  if (s2 >= 0) raw = raw.substring(s2 + 1);
  raw.trim();
  return raw;
}

void handleWebRoot() {
  String drives[32];
  int drvCount = getAvailableDrives(drives, 32);

  String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'></head>";
  html += "<body style='font-family:monospace;background:#001122;color:#55ff55;padding:16px;max-width:900px'>";
  html += "<h2>COMMODORE PET ESP32-S3 DISK MANAGER</h2>";
  html += "<p style='color:#ffff55'>" + statusBanner + "</p>";
  html += "<details style='background:#001a33;border:1px solid #55ff55;padding:8px;margin-bottom:12px'>";
  html += "<summary style='cursor:pointer;font-weight:bold;color:#55ffff'>[?] QUICK HELP: KEYS, DOS COMMANDS, .D64 &amp; POKES (CLICK TO EXPAND)</summary>";
  html += "<pre style='color:#aaffaa;white-space:pre-wrap;margin-top:8px'>";
  html += "KEYS: F1=Help | F9=Reboot | F12=System Menu | Pause=RUN/STOP | ESC=Escape(80-Col) | Tab=RVS | `=LeftArrow | LeftAlt=Graphics\n";
  html += "CHARSET: POKE 59468,14 (Lowercase) | POKE 59468,12 (Uppercase/Graphics)\n";
  html += "DOS (DEV 8): CATALOG | DLOAD \"NAME\" | DSAVE \"NAME\" | SAVE \"@0:NAME\",8 | SCRATCH \"NAME\" | RENAME \"OLD\" TO \"NEW\" | PRINT DS$\n";
  html += "DRIVES: Mount /prg, subfolders (/prg/SUB), or .D64 disk images via Menu #4 or the selector below.\n";
  html += "COLOR RAM (34816-36863): POKE addr, BG*16+FG (0=Blk,1=Blu,2=Grn,3=Cyn,4=Red,5=Mag,6=Yel,7=Wht)\n";
  html += "VIDEO & CHARSET: POKE 59568,0-7 (Border) | POKE 59569,0-3 (Mode) | POKE 59570,0-15 (Charset/CharRAM $8C00)\n";
  html += "OPTION ROMS: $9000 -> SYS 36864 | $A000 -> SYS 40960";
  html += "</pre></details>";

  // 1. Active Device 8 Drive Selector
  html += "<form method='POST' action='/mount' style='margin-bottom:12px'>";
  html += "<b>Active Drive (Device 8):</b> <select name='drive'>";
  for (int i = 0; i < drvCount; i++) {
    String sel = (drives[i] == drive2031.activeDrive) ? " selected" : "";
    html += "<option value='" + drives[i] + "'" + sel + ">" + drives[i] + "</option>";
  }
  html += "</select> <input type='submit' value='Set Active Drive'></form>";

  // 2. Create Subfolder or Blank .D64 Image
  html += "<form method='POST' action='/mkdir' style='display:inline-block;margin-right:16px'>";
  html += "New Subfolder: <input type='text' name='name' size='12' placeholder='GAMES' required> ";
  html += "<input type='submit' value='Create Dir'></form>";

  html += "<form method='POST' action='/newd64' style='display:inline-block'>";
  html += "New .D64 Disk: <input type='text' name='name' size='12' placeholder='DISK1' required> ";
  html += "<input type='submit' value='Create & Mount D64'></form><hr>";

  // 3. Upload File to Active Folder or /roms/
  String upTarget = drive2031.isD64Mounted() ? "/prg" : drive2031.activeDrive;
  html += "<form method='POST' action='/upload' enctype='multipart/form-data'>";
  html += "<b>Upload File:</b> <select name='dir'>";
  html += "<option value='" + upTarget + "'>" + upTarget + " (Active Folder)</option>";
  if (upTarget != "/prg") html += "<option value='/prg'>/prg (Root Disk)</option>";
  html += "<option value='/roms'>/roms (Option ROMs)</option></select> ";
  html += "<input type='file' name='file' required> <input type='submit' value='Upload'></form><hr>";

  // 4. Paste BASIC Listing -> Tokenize & Save as .PRG on Active Drive
  html += "<h3>Paste BASIC Listing -> Save as .PRG (on " + drive2031.activeDrive + "):</h3>";
  html += "<form method='POST' action='/paste_basic'>";
  html += "Program Name: <input type='text' name='name' size='16' placeholder='MYPROG' required> ";
  html += "<input type='submit' value='Tokenize & Save .PRG'><br>";
  html += "<textarea name='code' rows='8' cols='72' placeholder='10 PRINT \"HELLO PET\"&#10;20 GOTO 10' ";
  html += "style='background:#002233;color:#55ff55;border:1px solid #55ff55;margin-top:6px'></textarea></form><hr>";

  // 5. Stored Files & Subfolders Browser (with Mount, Copy, Delete)
  html += "<h3>Flash Storage & Mounted Disk Contents:</h3><ul>";
  if (drive2031.isD64Mounted()) {
    html += "<li><b>[MOUNTED D64] " + drive2031.activeDrive + "</b> ";
    html += "<a style='color:#ffff55' href='/mount?drive=/prg'>[UNMOUNT -> /prg]</a><ul>";
    int dCount = 0;
    getActiveDrivePrgByIndex(0, dCount);
    for (int i = 0; i < dCount; i++) {
      String item = getActiveDrivePrgByIndex(i, dCount);
      String pName = item.substring(4);
      html += "<li>" + pName + " (PRG) ";
      html += "<a style='color:#ff5555' href='/delete?d64prg=" + pName + "'>[DELETE]</a></li>";
    }
    html += "</ul></li>";
  }

  for (int d = 0; d < drvCount; d++) {
    if (drives[d].endsWith(".D64") || drives[d].endsWith(".d64")) continue;
    File root = LittleFS.open(drives[d]);
    if (root && root.isDirectory()) {
      File f = root.openNextFile();
      while (f) {
        String fname = cleanLeafName(String(f.name()));
        String fullPath = drives[d] + "/" + fname;
        if (f.isDirectory()) {
          html += "<li><b>[DIR] " + fullPath + "</b> ";
          html += "<a style='color:#ffff55' href='/mount?drive=" + fullPath + "'>[MOUNT]</a> ";
          html += "<a style='color:#ff5555' href='/delete?file=" + fullPath + "'>[DELETE]</a></li>";
        } else {
          html += "<li>" + fullPath + " (" + String(f.size()) + " B) ";
          String up = fname;
          up.toUpperCase();
          if (up.endsWith(".D64")) {
            html += "<a style='color:#ffff55' href='/mount?drive=" + fullPath + "'>[MOUNT]</a> ";
          }
          html += "<a style='color:#55ffff' href='/copy?file=" + fullPath + "'>[COPY]</a> ";
          html += "<a style='color:#ff5555' href='/delete?file=" + fullPath + "'>[DELETE]</a></li>";
        }
        f = root.openNextFile();
      }
      root.close();
    }
  }

  File romRoot = LittleFS.open("/roms");
  if (romRoot && romRoot.isDirectory()) {
    File f = romRoot.openNextFile();
    while (f) {
      if (!f.isDirectory()) {
        String fname = cleanLeafName(String(f.name()));
        String fullPath = "/roms/" + fname;
        html += "<li>" + fullPath + " (" + String(f.size()) + " B) ";
        html += "<a style='color:#55ffff' href='/copy?file=" + fullPath + "'>[COPY]</a> ";
        html += "<a style='color:#ff5555' href='/delete?file=" + fullPath + "'>[DELETE]</a></li>";
      }
      f = romRoot.openNextFile();
    }
    romRoot.close();
  }

  html += "</ul><hr><h3>Local Wi-Fi Network (STA) Settings:</h3>";
  html += "<form method='POST' action='/wifi'>";
  html += "SSID: <input type='text' name='ssid' value='" + wifiSsid + "'> ";
  html += "PASS: <input type='password' name='pass' value='" + wifiPass + "'> ";
  html += "<input type='submit' value='Save & Connect'></form>";
  size_t totalB = LittleFS.totalBytes();
  size_t usedB  = LittleFS.usedBytes();
  size_t freeB  = (totalB > usedB) ? (totalB - usedB) : 0;
  uint32_t pctUsed = (totalB > 0) ? ((usedB * 100UL) / totalB) : 0;
  uint32_t freeBlks = freeB / 254UL;

  html += "<p><b>LittleFS Storage:</b> " + String(usedB) + " / " + String(totalB) + " B used (" +
          String(pctUsed) + "%) | <b>Free:</b> " + String(freeB) + " B (" + String(freeBlks) + " blocks)</p>";

  html += "</body></html>";
  server.send(200, "text/html", html);
}

void handleWebMount() {
  String drv = server.hasArg("drive") ? server.arg("drive") : "";
  drv.trim();
  if (drv.startsWith("/prg") && LittleFS.exists(drv)) {
    drive2031.activeDrive = drv;
    drive2031.reset();
    prgSelectIdx = 0;
    saveMenuConfig();
    statusBanner = "DRIVE: " + drv;
    if (menuActive) renderSystemMenu();
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebMkdir() {
  if (server.hasArg("name")) {
    String sub = cleanLeafName(server.arg("name"));
    sub.replace(" ", "_");
    if (sub.length() > 0) {
      String path = "/prg/" + sub;
      if (LittleFS.mkdir(path)) {
        drive2031.activeDrive = path;
        drive2031.reset();
        prgSelectIdx = 0;
        saveMenuConfig();
        statusBanner = "CREATED & MOUNTED: " + path;
        if (menuActive) renderSystemMenu();
      } else {
        statusBanner = "MKDIR FAILED: " + path;
      }
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebNewD64() {
  if (server.hasArg("name")) {
    String dname = cleanLeafName(server.arg("name"));
    dname.replace(" ", "_");
    if (dname.length() > 0) {
      String baseDir = drive2031.isD64Mounted() ? "/prg" : drive2031.activeDrive;
      String fname = dname;
      if (!fname.endsWith(".d64") && !fname.endsWith(".D64")) fname += ".d64";
      String fullPath = baseDir + "/" + fname;
      if (Commodore2031::createBlankD64(fullPath, dname.c_str())) {
        drive2031.activeDrive = fullPath;
        drive2031.reset();
        prgSelectIdx = 0;
        saveMenuConfig();
        statusBanner = "MOUNTED D64: " + fullPath;
        if (menuActive) renderSystemMenu();
      } else {
        statusBanner = "D64 CREATE FAILED";
      }
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebCopy() {
  if (server.hasArg("file")) {
    String srcPath = server.arg("file");
    if ((srcPath.startsWith("/prg/") || srcPath.startsWith("/roms/")) && LittleFS.exists(srcPath)) {
      String dstPath = srcPath + ".copy";
      int dot = srcPath.lastIndexOf('.');
      if (dot > 5) dstPath = srcPath.substring(0, dot) + "_copy" + srcPath.substring(dot);
      File src = LittleFS.open(srcPath, "r");
      File dst = LittleFS.open(dstPath, "w");
      if (src && dst) {
        uint8_t buf[512];
        while (src.available()) {
          size_t n = src.read(buf, sizeof(buf));
          dst.write(buf, n);
        }
        statusBanner = "COPIED TO: " + dstPath;
      }
      if (src) src.close();
      if (dst) {
        dst.flush();
        dst.close();
      }
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebPasteBasic() {
  if (server.hasArg("name") && server.hasArg("code")) {
    String progName = cleanLeafName(server.arg("name"));
    String code = server.arg("code");
    if (saveBasicTextAsPrg(progName, code)) {
      statusBanner = "SAVED BASIC PRG: " + progName;
      if (menuActive) renderSystemMenu();
    } else {
      statusBanner = "BASIC TOKENIZE/SAVE ERR";
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebUploadDone() {
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebUploadData() {
  HTTPUpload& upload = server.upload();
  static File upFile;
  static String targetPath = "";
  static bool uploadOk = false;

  if (upload.status == UPLOAD_FILE_START) {
    uploadOk = false;
    String dir = server.hasArg("dir") ? server.arg("dir") : "/prg";
    if (!dir.startsWith("/prg") && dir != "/roms") dir = "/prg";
    if (!LittleFS.exists(dir)) LittleFS.mkdir(dir);

    String cleanName = cleanLeafName(upload.filename);
    if (cleanName.length() == 0) {
      statusBanner = "UPLOAD ERR: EMPTY NAME";
      return;
    }

    targetPath = dir + "/" + cleanName;
    if (LittleFS.exists(targetPath)) LittleFS.remove(targetPath);
    upFile = LittleFS.open(targetPath, "w");
    if (!upFile) statusBanner = "FS OPEN FAIL: " + targetPath;
    else uploadOk = true;
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (upFile && uploadOk) {
      if (upFile.write(upload.buf, upload.currentSize) != upload.currentSize) {
        uploadOk = false;
        statusBanner = "FLASH WRITE FULL/ERR";
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (upFile) {
      upFile.flush();
      upFile.close();
    }
    if (uploadOk) statusBanner = "UPLOADED: " + targetPath + " (" + String(upload.totalSize) + "B)";
    if (menuActive) renderSystemMenu();
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (upFile) upFile.close();
    if (targetPath.length() > 0 && LittleFS.exists(targetPath)) LittleFS.remove(targetPath);
    statusBanner = "UPLOAD ABORTED";
    if (menuActive) renderSystemMenu();
  }
}

void handleWebDelete() {
  if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
    String p = server.arg("d64prg");
    p.toUpperCase();
    if (drive2031.d64ScratchPrg(p) > 0) statusBanner = "SCRATCHED FROM D64: " + p;
  } else if (server.hasArg("file")) {
    String path = server.arg("file");
    if ((path.startsWith("/prg/") || path.startsWith("/roms/")) && LittleFS.exists(path)) {
      if (path == drive2031.activeDrive) {
        drive2031.activeDrive = "/prg";
        drive2031.reset();
        saveMenuConfig();
      }
      if (LittleFS.remove(path) || LittleFS.rmdir(path)) {
        statusBanner = "DELETED: " + path;
        if (menuActive) renderSystemMenu();
      }
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleWebWifi() {
  if (server.hasArg("ssid")) {
    wifiModeSelect = 2;
    saveWifiConfig(server.arg("ssid"), server.arg("pass"));
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
    statusBanner = "CONNECTING TO " + wifiSsid + "...";
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void setupWebRoutes() {
  server.on("/", HTTP_GET, handleWebRoot);
  server.on("/mount", HTTP_ANY, handleWebMount);
  server.on("/mkdir", HTTP_POST, handleWebMkdir);
  server.on("/newd64", HTTP_POST, handleWebNewD64);
  server.on("/copy", HTTP_GET, handleWebCopy);
  server.on("/paste_basic", HTTP_POST, handleWebPasteBasic);
  server.on("/upload", HTTP_POST, handleWebUploadDone, handleWebUploadData);
  server.on("/delete", HTTP_GET, handleWebDelete);
  server.on("/wifi", HTTP_POST, handleWebWifi);
}

void startWifiMode(int mode) {
  if (mode == 0) {  // Turn Wi-Fi Off for rock-solid VGA timing
    if (wifiPortalActive) {
      server.stop();
      wifiPortalActive = false;
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    statusBanner = "WIFI OFF (VGA CLEAN)";
    return;
  }

  if (mode == 1) {  // AP Mode
    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    delay(100);
    WiFi.softAP("PET-VGA-DISK");
    statusBanner = "AP: PET-VGA-DISK (192.168.4.1)";
  } else if (mode == 2) {  // Local Network (STA) Mode with AP fallback
    loadWifiConfig();
    if (wifiSsid.length() == 0) {
      WiFi.mode(WIFI_AP);
      WiFi.setSleep(false);
      delay(100);
      WiFi.softAP("PET-VGA-DISK");
      statusBanner = "NO SSID! SET AT 192.168.4.1";
    } else {
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(false);
      delay(100);
      WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
      uint32_t t0 = millis();
      while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 6000) {
        delay(200);
      }
      if (WiFi.status() == WL_CONNECTED) {
        statusBanner = "LAN IP: " + WiFi.localIP().toString();
      } else {
        WiFi.mode(WIFI_AP);
        delay(100);
        WiFi.softAP("PET-VGA-DISK");
        statusBanner = "STA FAIL -> AP 192.168.4.1";
      }
    }
  }

  if (!wifiPortalActive) {
    setupWebRoutes();
    server.begin();
    wifiPortalActive = true;
  }
}

String getFileByIndex(const char* dirPath, int targetIdx, int& totalCount) {
  totalCount = 0;
  String found = "";
  File root = LittleFS.open(dirPath);
  if (!root || !root.isDirectory()) return found;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String fname = String(f.name());
      int sl = fname.lastIndexOf('/');
      if (sl >= 0) fname = fname.substring(sl + 1);
      if (totalCount == targetIdx) found = String(dirPath) + "/" + fname;
      totalCount++;
    }
    f = root.openNextFile();
  }
  root.close();
  return found;
}

// Collect "/prg", all subfolders under "/prg", and all ".D64" disk images
int getAvailableDrives(String* list, int maxItems) {
  int count = 0;
  if (count < maxItems) list[count++] = "/prg";

  File root = LittleFS.open("/prg");
  if (root && root.isDirectory()) {
    File f = root.openNextFile();
    while (f && count < maxItems) {
      String name = String(f.name());
      int sl = name.lastIndexOf('/');
      if (sl >= 0) name = name.substring(sl + 1);
      String full = "/prg/" + name;
      String up = name;
      up.toUpperCase();

      if (f.isDirectory()) {
        list[count++] = full;
        File sub = LittleFS.open(full);
        if (sub && sub.isDirectory()) {
          File sf = sub.openNextFile();
          while (sf && count < maxItems) {
            if (!sf.isDirectory()) {
              String sname = String(sf.name());
              int ssl = sname.lastIndexOf('/');
              if (ssl >= 0) sname = sname.substring(ssl + 1);
              String sup = sname;
              sup.toUpperCase();
              if (sup.endsWith(".D64")) list[count++] = full + "/" + sname;
            }
            sf = sub.openNextFile();
          }
          sub.close();
        }
      } else if (up.endsWith(".D64")) {
        list[count++] = full;
      }
      f = root.openNextFile();
    }
    root.close();
  }
  return count;
}

// List PRGs inside activeDrive (supports folders AND mounted .D64 images)
String getActiveDrivePrgByIndex(int targetIdx, int& totalCount) {
  totalCount = 0;
  String found = "";

  if (drive2031.isD64Mounted()) {
    File img = LittleFS.open(drive2031.activeDrive, "r");
    if (!img) return found;
    uint8_t sec[256];
    uint8_t dirT = 18, dirS = 1;
    int guard = 0;
    while (dirT != 0 && guard++ < 32) {
      int32_t off = Commodore2031::d64SectorOffset(dirT, dirS);
      if (off < 0) break;
      img.seek(off);
      if (img.read(sec, 256) != 256) break;
      dirT = sec[0];
      dirS = sec[1];
      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &sec[e * 32];
        if ((ent[2] & 0x07) != 2) continue;
        char fn[17];
        int fl = 0;
        for (int i = 0; i < 16; i++) {
          if (ent[5 + i] == 0xA0 || ent[5 + i] == 0x00) break;
          fn[fl++] = (char)ent[5 + i];
        }
        fn[fl] = '\0';
        if (totalCount == targetIdx) found = "D64:" + String(fn);
        totalCount++;
      }
    }
    img.close();
    return found;
  }

  File root = LittleFS.open(drive2031.activeDrive);
  if (!root || !root.isDirectory()) return found;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String fname = String(f.name());
      int sl = fname.lastIndexOf('/');
      if (sl >= 0) fname = fname.substring(sl + 1);
      String up = fname;
      up.toUpperCase();
      if (!up.endsWith(".D64")) {
        if (totalCount == targetIdx) found = drive2031.activeDrive + "/" + fname;
        totalCount++;
      }
    }
    f = root.openNextFile();
  }
  root.close();
  return found;
}

void cycleActiveDrive(int dir) {
  String drives[32];
  int drvCount = getAvailableDrives(drives, 32);
  if (drvCount <= 0) return;
  int curIdx = 0;
  for (int i = 0; i < drvCount; i++) {
    if (drives[i] == drive2031.activeDrive) {
      curIdx = i;
      break;
    }
  }
  int nextIdx = (curIdx + dir + drvCount) % drvCount;
  drive2031.activeDrive = drives[nextIdx];
  drive2031.reset();
  prgSelectIdx = 0;
  saveMenuConfig();
  statusBanner = "DRIVE: " + drive2031.activeDrive;
}

void handleMenuInput() {
  uint8_t key = menuLastKey;
  if (key == 0) return;
  menuLastKey = 0;
  menuLastChar = 0;

  int prgCount = 0;
  int romCount = 0;
  String curPrg = (prgSelectIdx > 0) ? getActiveDrivePrgByIndex(prgSelectIdx - 1, prgCount) : "";
  if (prgSelectIdx == 0) getActiveDrivePrgByIndex(0, prgCount);
  String curRom = getFileByIndex("/roms", romSelectIdx, romCount);

  if (key == 0x52) {
    menuCursor = (menuCursor + 8) % 9;
  } else if (key == 0x51) {
    menuCursor = (menuCursor + 1) % 9;
  } else if (key == 0x4F) {
    if (menuCursor == 1) {
      turboMode = (turboMode + 1) % 3;
      saveMenuConfig();
      const char* tDesc[3] = { "SPEED: STRICT 1.000 MHz", "SPEED: AUTO TURBO DISK", "SPEED: MAX TURBO CPU" };
      statusBanner = tDesc[turboMode];
    }
    if (menuCursor == 3) cycleActiveDrive(1);
    if (menuCursor == 4) {
      prgSelectIdx = (prgCount > 0) ? ((prgSelectIdx + 1) % (prgCount + 1)) : 0;
      saveMenuConfig();
    }
    if (menuCursor == 5 && romCount > 0) {
      romSelectIdx = (romSelectIdx + 1) % romCount;
      saveMenuConfig();
    }
    if (menuCursor == 8) {
      menuDirectBoot = !menuDirectBoot;
      saveMenuConfig();
      statusBanner = menuDirectBoot ? "DIRECT BOOT ENABLED" : "BOOT TO MENU ENABLED";
    }
  } else if (key == 0x50) {
    if (menuCursor == 1) {
      mtuGfxEnabled = !mtuGfxEnabled;
      saveMenuConfig();
      statusBanner = mtuGfxEnabled ? "MTU K-1008 GFX ENABLED" : "MTU K-1008 GFX DISABLED";
    }
    if (menuCursor == 3) cycleActiveDrive(-1);
    if (menuCursor == 4) {
      prgSelectIdx = (prgCount > 0) ? ((prgSelectIdx + prgCount) % (prgCount + 1)) : 0;
      saveMenuConfig();
    }
    if (menuCursor == 5 && romCount > 0) {
      romSelectIdx = (romSelectIdx + romCount - 1) % romCount;
      saveMenuConfig();
    }
    if (menuCursor == 8) {
      menuDirectBoot = !menuDirectBoot;
      saveMenuConfig();
      statusBanner = menuDirectBoot ? "DIRECT BOOT ENABLED" : "BOOT TO MENU ENABLED";
    }
  } else if (key == 0x29) {
    delay(120);
    for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
    menuActive = false;
    emuPaused = false;
    fullRedrawNeeded = true;
    screenDirty = true;
    return;
  } else if (key == 0x28 || key == 0x58) {
    switch (menuCursor) {
      case 0:
        hardwareModel = (hardwareModel + 1) % 4;
        menuModel80Col = (hardwareModel != MODEL_PET_4032);
        is80ColMode = menuModel80Col;
        isBorderlessMode = menuBorderless;
        buildPet80Keymap();
        saveMenuConfig();
        pet_bus_reset();
        applyColorTheme(colorTheme);
        cpu.reset();
        cpu6809.reset();
        petBooted = false;
        statusBanner = "MODEL CHANGED & RESET";
        break;
      case 1:
        menuBorderless = !menuBorderless;
        isBorderlessMode = menuBorderless;
        saveMenuConfig();
        statusBanner = menuBorderless ? "BORDERLESS LARGE FONT ON" : "BORDERED SCREEN ON";
        break;
      case 2:
        colorTheme = (colorTheme + 1) % 3;
        applyColorTheme(colorTheme);
        saveMenuConfig();
        statusBanner = "COLOR THEME UPDATED";
        break;
      case 3:
        cycleActiveDrive(1);
        break;
      case 4:
        saveMenuConfig();
        if (prgSelectIdx == 0) {
          pendingAutoRun = false;
          statusBanner = "AUTO-LOAD PRG: NONE";
        } else if (prgCount > 0 && curPrg.length() > 0) {
          statusBanner = "RUNNING " + curPrg;
          delay(150);
          for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
          menuActive = false;
          emuPaused = false;
          fullRedrawNeeded = true;
          screenDirty = true;
          if (!petBooted) pendingAutoRun = true;
          else injectAndRunPRG(curPrg.c_str());
          return;
        } else {
          statusBanner = "NO .PRG ON DRIVE";
        }
        break;
      case 5:
        if (romCount > 0) {
          romSelectIdx = (romSelectIdx + 1) % romCount;
          saveMenuConfig();
        }
        break;

      case 6: {
        String lowerRom = curRom;
        lowerRom.toLowerCase();
        bool isChrFile = (romCount > 0 && lowerRom.endsWith(".chr"));

        if (isChrFile) {
          if (!customChrLoaded) {
            if (loadCharacterSetFile(curRom.c_str())) statusBanner = "LOADED .CHR FONT (BANK 3)";
          } else {
            unloadCustomCharacterSet();
            statusBanner = "CUSTOM .CHR UNMOUNTED";
          }
        } else if (!optROM9Loaded && !optROMLoadedA && !superRomLoaded && activeFontBank != 2) {
          if (romCount > 0 && loadOptionROM(9, curRom.c_str())) statusBanner = "MOUNTED AT $9000";
          else {
            activeFontBank = 2;
            regCharCtrl = 0x06; // Bank 2 (APL) + Lock
            fullRedrawNeeded = true;
            statusBanner = "APL CHARSET ENABLED";
          }
        } else if (optROM9Loaded) {
          unloadOptionROM(9);
          if (romCount > 0 && loadOptionROM(0xA, curRom.c_str())) statusBanner = "MOUNTED AT $A000";
        } else if (optROMLoadedA) {
          unloadOptionROM(0xA);
          if (romCount > 0 && loadSuperPetROM(curRom.c_str())) {
            statusBanner = "SUPERPET ROM MOUNTED";
            if (hardwareModel == MODEL_SUPERPET) {
              pet_bus_reset();
              cpu.reset();
              cpu6809.reset();
            }
          }
        } else if (superRomCustom) {
          unloadSuperPetROM();
          activeFontBank = 2;
          regCharCtrl = 0x06; // Bank 2 (APL) + Lock
          fullRedrawNeeded = true;
          statusBanner = "APL CHARSET ENABLED";
        } else if (activeFontBank == 2) {
          regCharCtrl = 0x00;
          activeFontBank = is80ColMode ? 1 : 0;
          fullRedrawNeeded = true;
          statusBanner = "ROMS & APL UNMOUNTED";
        } else {
          unloadSuperPetROM();
          statusBanner = "ROMS UNMOUNTED";
        }
        saveMenuConfig();
        break;
      }
      case 7:
        wifiModeSelect = (wifiModeSelect + 1) % 3;
        saveWifiConfig(wifiSsid, wifiPass);
        startWifiMode(wifiModeSelect);
        break;
      case 8:
        handleWifiMenuSetup();
        break;
    }
  }
  renderSystemMenu(false);
}

/* Prompt for a line of text directly on the VGA System Menu (returns false if ESC pressed) */
bool promptMenuText(const char* title, String& outText, bool maskChars) {
  String buf = outText;
  menuLastKey = 0;
  menuLastChar = 0;

  while (true) {
    if (wifiPortalActive) server.handleClient();

    for (int r = 9; r <= 14; r++) {
      for (int c = 3; c < 37; c++) {
        drawCharScaled(c, r, 16, 16, 0, 0, 0x20, 0x07, 0);
      }
    }
    menuPrint(4, 10, title, 0x03, true);
    menuPrint(4, 13, "ENTER: SAVE   ESC: CANCEL", 0x02);

    String disp = "";
    if (maskChars) {
      for (size_t i = 0; i < buf.length(); i++) disp += '*';
    } else {
      disp = buf;
    }
    disp += "<";
    if (disp.length() > 31) disp = disp.substring(disp.length() - 31);
    menuPrint(4, 11, disp.c_str(), 0x06);

    Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));

    while (menuLastKey == 0 && menuLastChar == 0) {
      if (wifiPortalActive) server.handleClient();
      delay(10);
    }

    uint8_t k = menuLastKey;
    char ch = menuLastChar;
    menuLastKey = 0;
    menuLastChar = 0;

    if (k == 0x29) {
      return false;
    } else if (k == 0x28 || k == 0x58) {
      outText = buf;
      return true;
    } else if (k == 0x2A) {
      if (buf.length() > 0) buf.remove(buf.length() - 1);
    } else if (ch >= 0x20 && ch <= 0x7E && buf.length() < 48) {
      buf += ch;
    }
  }
}

void handleWifiMenuSetup() {
  String newSsid = wifiSsid;
  String newPass = wifiPass;
  if (promptMenuText("ENTER WIFI SSID:", newSsid, false)) {
    if (promptMenuText("ENTER WIFI PASSWORD:", newPass, true)) {
      wifiModeSelect = 2;
      saveWifiConfig(newSsid, newPass);
      startWifiMode(2);
    } else {
      statusBanner = "WIFI SETUP CANCELLED";
    }
  } else {
    statusBanner = "WIFI SETUP CANCELLED";
  }
}

// --- Onboard RGB LED (GPIO 48) Commodore 2031 Activity & Error Indicator ---
#ifndef LED_PIN
#define LED_PIN 48
#endif

void updateDriveLed() {
  static uint8_t lastR = 255, lastG = 255, lastB = 255;
  uint8_t r = 0, g = 0, b = 0;

  bool isAccessing = (drive2031.busDevice == drive2031.deviceNum) &&
                     (drive2031.listening || drive2031.talking) &&
                     ((drive2031.secAddr & 0x0F) != 15);

  if (isAccessing) {
    // Solid Red while reading/writing data on the IEEE-488 bus
    r = 40; g = 0; b = 0;
  } else if (drive2031.hasError) {
    // Flashing Red (~3 Hz, 160ms on / 160ms off) like a real Commodore 2031 on DOS error
    bool blinkOn = ((millis() / 160) & 1) == 0;
    r = blinkOn ? 40 : 0;
    g = 0;
    b = 0;
  } else {
    // Solid Green when idle and OK
    r = 0; g = 28; b = 0;
  }

  if (r != lastR || g != lastG || b != lastB) {
    lastR = r; lastG = g; lastB = b;
    rgbLedWrite(LED_PIN, r, g, b);
  }
}

void setup() {
  Serial.begin(115200);

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS Mount Failed!");
  } else {
    if (!LittleFS.exists("/prg")) LittleFS.mkdir("/prg");
    if (!LittleFS.exists("/roms")) LittleFS.mkdir("/roms");
    loadWifiConfig();
    loadMenuConfig();
  }

  esp_lcd_rgb_panel_config_t panel_config = {};
  panel_config.clk_src = LCD_CLK_SRC_DEFAULT;
  panel_config.timings.pclk_hz = 21000000;
  panel_config.timings.h_res = 640;
  panel_config.timings.v_res = 400;
  panel_config.timings.hsync_pulse_width = 96;
  panel_config.timings.hsync_back_porch = 48;
  panel_config.timings.hsync_front_porch = 16;
  panel_config.timings.vsync_pulse_width = 2;
  panel_config.timings.vsync_back_porch = 35;
  panel_config.timings.vsync_front_porch = 12;
  panel_config.timings.flags.hsync_idle_low = false;
  panel_config.timings.flags.vsync_idle_low = true;
  panel_config.timings.flags.pclk_active_neg = false;

  panel_config.data_width = 16;
  panel_config.dma_burst_size = 64;
  panel_config.num_fbs = 1;
  panel_config.bounce_buffer_size_px = 640 * 20;
  panel_config.hsync_gpio_num = (gpio_num_t)PIN_HSYNC;
  panel_config.vsync_gpio_num = (gpio_num_t)PIN_VSYNC;
  panel_config.de_gpio_num = (gpio_num_t)-1;
  panel_config.pclk_gpio_num = (gpio_num_t)-1;
  panel_config.disp_gpio_num = (gpio_num_t)-1;

  for (int i = 0; i < 16; i++) {
    panel_config.data_gpio_nums[i] = (gpio_num_t)-1;
  }
  panel_config.data_gpio_nums[4] = (gpio_num_t)PIN_BLUE;
  panel_config.data_gpio_nums[10] = (gpio_num_t)PIN_GREEN;
  panel_config.data_gpio_nums[15] = (gpio_num_t)PIN_RED;
  panel_config.flags.fb_in_psram = true;

  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&panel_config, &panel_handle));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));

  void* fbPtr = NULL;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(panel_handle, 1, &fbPtr));
  frameBuffer = (uint16_t*)fbPtr;
  memset(frameBuffer, 0, 640 * 400 * sizeof(uint16_t));
  Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));

  Serial1.begin(9600, SERIAL_8N1, PIN_ACIA_RX, PIN_ACIA_TX);
  pet_bus_reset();
  applyColorTheme(colorTheme);
  cpu.reset();
  cpu6809.reset();
  petBooted = false;

  if (wifiModeSelect != 0) {
    startWifiMode(wifiModeSelect);
  }

  initUsbKeyboard();
  xTaskCreatePinnedToCore(cpuTask, "CPU6502", 4096, NULL, 2, NULL, 0);

  if (menuDirectBoot) {
    menuActive = false;
    emuPaused = false;
    screenDirty = true;
    if (prgSelectIdx > 0) {
      pendingAutoRun = true;
    }
  } else {
    menuActive = true;
    emuPaused = true;
    renderSystemMenu();
    delay(250);
    renderSystemMenu();
  }

  Serial.println("\r\nCommodore PET / SuperPET Standalone Computer Ready!");
  Serial.println("Supermon Serial Monitor Active (Type ? for commands)");
  supermon.printPrompt();
}

void loop() {
  supermon.poll();
  updateDriveLed();
  updateDiagnosticsTelemetry();
  if (wifiPortalActive) server.handleClient();

  // BASIC 4.0 takes ~2.1M cycles to finish 32KB RAM test, set $28/$29=$0401, and print READY.
  if (!emuPaused && !petBooted) {
    if (cpu.totalCycles > 2200000 && sysRAM[0x28] == 0x01 && sysRAM[0x29] == 0x04) {
      petBooted = true;
    }
  }

  if (rebootRequested) {
    rebootRequested = false;
    pendingAutoRun = false;
    helpActive = false;
    menuLastKey = 0;
    menuLastChar = 0;
    emuPaused = true;
    delay(20);
    is80ColMode = menuModel80Col;
    isBorderlessMode = menuBorderless;
    pet_bus_reset();
    applyColorTheme(colorTheme);
    cpu.reset();
    cpu6809.reset();
    petBooted = false;
    menuActive = false;
    emuPaused = false;
    fullRedrawNeeded = true;
    screenDirty = true;
    return;
  }

  if (pendingAutoRun && !emuPaused && petBooted) {
    pendingAutoRun = false;
    if (prgSelectIdx > 0) {
      int prgCount = 0;
      String curPrg = getActiveDrivePrgByIndex(prgSelectIdx - 1, prgCount);
      if (prgCount > 0 && curPrg.length() > 0) {
        injectAndRunPRG(curPrg.c_str());
      }
    }
  }

  if (helpToggleRequested) {
    helpToggleRequested = false;
    menuLastKey = 0;
    menuLastChar = 0;
    helpActive = !helpActive;
    if (helpActive) {
      emuPaused = true;
      renderHelpScreen();
    } else if (menuActive) {
      renderSystemMenu();
    } else {
      delay(120);
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }

  if (menuToggleRequested) {
    menuToggleRequested = false;
    menuLastKey = 0;
    menuLastChar = 0;
    helpActive = false;
    menuActive = !menuActive;

    if (menuActive) {
      emuPaused = true;
      renderSystemMenu();
    } else {
      delay(120);
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }
  if (helpActive) {
    static uint32_t lastDiagRefreshMs = 0;
    if (helpPage == 3 && (millis() - lastDiagRefreshMs) >= 500) {
      lastDiagRefreshMs = millis();
      renderHelpScreen(false);
    }
    handleHelpInput();
    delay(5);
    return;
  }

  if (menuActive) {
    static bool firstMenuFrame = true;
    if (firstMenuFrame) {
      firstMenuFrame = false;
      renderSystemMenu();
    }
    handleMenuInput();
    delay(5);
    return;
  }

  // Wait for VBlank sync so mid-frame sprite erase/redraw cycles never tear or vanish
  if (!frameSyncReady && !fullRedrawNeeded) {
    delay(1);
    return;
  }
  frameSyncReady = false;

  const bool showText = !mtuGfxEnabled || ((regMtuCtrl & 0x02) != 0);
  bool needRedraw = (showText && (screenDirty || fullRedrawNeeded || (mtuGfxEnabled && gfxDirty))) ||
                    (!showText && (gfxDirty || screenDirty || fullRedrawNeeded));

  if (needRedraw) {
    if (!showText && !gfxDirty && !fullRedrawNeeded && screenDirty) {
      screenDirty = false;
    } else {
      bool doFull = fullRedrawNeeded;
      bool doGfxOverlay = (mtuGfxEnabled && gfxDirty);
      fullRedrawNeeded = false;
      screenDirty = false;
      gfxDirty = false;

      if (showText) {
        const bool borderless = isBorderlessMode;
        const bool col80 = is80ColMode;
        const uint8_t fontBank = activeFontBank;

        const int borderX = borderless ? 0 : 40;
        const int borderY = borderless ? 0 : 25;
        const int charH = borderless ? 16 : 14;
        const int activeCols = col80 ? 80 : 40;
        const int charW = borderless ? (col80 ? 8 : 16) : (col80 ? 7 : 14);

        if (doFull && !borderless) {
          drawBorder(palette8[regBorder & 0x07], borderX, borderY);
        }

        uint16_t crtcStart = ((crtcRegs[12] & 0x03) << 8) | crtcRegs[13];
        if (col80) crtcStart <<= 1;

        int minDirtyY = 400;
        int maxDirtyY = -1;

        for (int row = 0; row < ROWS; row++) {
          int rowBase = crtcStart + (row * activeCols);
          bool rowChanged = false;

          for (int col = 0; col < activeCols; col++) {
            int idx = (rowBase + col) & 0x07FF;
            if (!doFull && !doGfxOverlay && !cellDirty[idx]) continue;

            cellDirty[idx] = 0;
            rowChanged = true;

            uint8_t sc = vram[idx];
            if (cpu6809Active) {
              uint8_t low7 = sc & 0x7F;
              if (low7 >= 0x61 && low7 <= 0x7A) {
                sc = (sc & 0x80) | (low7 - 0x60);
              } else if (low7 == 0x5B) {
                sc = (sc & 0x80) | 0x1B;
              } else if (low7 == 0x5D) {
                sc = (sc & 0x80) | 0x1D;
              } else if (low7 == 0x5F) {
                sc = (sc & 0x80) | 0x64;
              }
            }
            drawCharComposite(col, row, charW, charH, borderX, borderY,
                              sc, cram[idx], fontBank, mtuGfxEnabled);
          }

          if (rowChanged) {
            int py0 = borderY + (row * charH);
            int py1 = borderY + ((row + 1) * charH);
            if (py0 < minDirtyY) minDirtyY = py0;
            if (py1 > maxDirtyY) maxDirtyY = py1;
          }
        }

        if (doFull) {
          Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
        } else if (maxDirtyY > minDirtyY) {
          uint32_t startByte = (uint32_t)minDirtyY * 640 * sizeof(uint16_t);
          uint32_t byteLen = (uint32_t)(maxDirtyY - minDirtyY) * 640 * sizeof(uint16_t);
          Cache_WriteBack_Addr((uint32_t)frameBuffer + startByte, byteLen);
        }
        diagVgaFrames++;
      } else {
        renderMtuGraphicsOnly();
        Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
        diagVgaFrames++;
      }
    }
  }
  delay(1);
}

void renderHelpScreen(bool clearFirst) {
  if (clearFirst) {
    for (int r = 0; r < 25; r++) {
      for (int c = 0; c < 40; c++) {
        drawCharScaled(c, r, 16, 16, 0, 0, 0x20, 0x17, 0);
      }
    }
  }

  char hdr[40];
  snprintf(hdr, sizeof(hdr), "** PET QUICK HELP (PAGE %d OF 4) **", helpPage + 1);
  menuPrintLine(1, hdr, 0x13, true);

  if (helpPage == 0) {
    menuPrintLine(3, "SYSTEM & KEYBOARD SHORTCUTS:", 0x16);
    menuPrintLine(5, "F1         : TOGGLE THIS HELP SCREEN", 0x17);
    menuPrintLine(6, "F9         : COLD REBOOT PET", 0x17);
    menuPrintLine(7, "F12        : SYSTEM CONFIG MENU", 0x17);
    menuPrintLine(8, "PAUSE/BREAK: PET RUN/STOP", 0x17);
    menuPrintLine(9, "ESC        : ESC (8032/8096/SUPERPET)", 0x17);
    menuPrintLine(10, "TAB        : RVS ON/OFF (INVERSE)", 0x17);
    menuPrintLine(11, "HOME/SH+HM : HOME / CLEAR SCREEN", 0x17);
    menuPrintLine(12, "INS / DEL  : PET INST / DEL", 0x17);
    menuPrintLine(13, "` (TICK)   : PET LEFT ARROW (<-)", 0x17);
    menuPrintLine(14, "LEFT ALT   : PET GRAPHIC SYMBOLS", 0x17);
    menuPrintLine(16, "CHARACTER SETS (IN BASIC):", 0x16);
    menuPrintLine(18, "POKE 59468,14 : LOWERCASE / BUSINESS", 0x17);
    menuPrintLine(19, "POKE 59468,12 : UPPERCASE / GRAPHICS", 0x17);
    menuPrintLine(21, "ROMS: $9000 SYS 36864 | $A000 SYS 40960", 0x17);
  } else if (helpPage == 1) {
    menuPrintLine(3, "2031 DISK & .D64 COMMANDS (DEV 8):", 0x16);
    menuPrintLine(5, "CATALOG OR DIRECTORY", 0x17);
    menuPrintLine(6, "  LIST FILES IN ACTIVE DIR OR .D64", 0x17);
    menuPrintLine(7, "DLOAD \"NAME\"  OR  LOAD \"NAME\",8", 0x17);
    menuPrintLine(8, "  LOAD PROGRAM INTO BASIC RAM", 0x17);
    menuPrintLine(9, "DSAVE \"NAME\"  OR  SAVE \"NAME\",8", 0x17);
    menuPrintLine(10, "  SAVE PROGRAM TO ACTIVE DRIVE", 0x17);
    menuPrintLine(11, "SAVE \"@0:NAME\",8  : OVERWRITE FILE", 0x17);
    menuPrintLine(12, "SCRATCH \"NAME\"    : DELETE (*,? OK)", 0x17);
    menuPrintLine(13, "RENAME \"OLD\" TO \"NEW\"", 0x17);
    menuPrintLine(14, "COPY \"SRC\" TO \"DST\"", 0x17);
    menuPrintLine(15, "HEADER \"NAME\",I01 : FORMAT .D64", 0x17);
    menuPrintLine(16, "PRINT DS$         : READ DOS STATUS", 0x17);
    menuPrintLine(18, "ACTIVE DRIVE (MENU #4 / WEB UI):", 0x16);
    menuPrintLine(19, "MOUNT /prg, SUBFOLDERS, OR .D64!", 0x17);
    menuPrintLine(21, "", 0x17);
  } else if (helpPage == 2) {
    menuPrintLine(3, "CUSTOM COLOR & VIDEO REGISTERS:", 0x16);
    menuPrintLine(5, "COLORS: 0=BLK 1=BLU 2=GRN 3=CYN", 0x17);
    menuPrintLine(6, "        4=RED 5=MAG 6=YEL 7=WHT", 0x17);
    menuPrintLine(8, "34816-36863 ($8800-$8FFF): COLOR RAM", 0x17);
    menuPrintLine(9, "  ATTR = BG * 16 + FG", 0x17);
    menuPrintLine(11, "59568 ($E8B0): BORDER COLOR (0-7)", 0x17);
    menuPrintLine(12, "59569 ($E8B1): SCREEN MODE (0-3)", 0x17);
    menuPrintLine(13, "  0=40C 1=80C 2=40C-FULL 3=80C-FULL", 0x17);
    menuPrintLine(15, "59570 ($E8B2): CHARSET CONTROL", 0x17);
    menuPrintLine(16, "  BITS 0-1: BANK (0-1=PET,2=APL,3=USR)", 0x17);
    menuPrintLine(17, "  BIT 2 (+4): LOCK BANK", 0x17);
    menuPrintLine(18, "  BIT 3 (+8): MAP $8C00-$8FFF CHAR RAM", 0x17);
    menuPrintLine(20, "WEB UI: PASTE BASIC -> .PRG / .D64", 0x17);
    menuPrintLine(21, "", 0x17);
  } else {
    char line[40];
    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t minHeap  = ESP.getMinFreeHeap();
    uint32_t maxBlock = ESP.getMaxAllocHeap();
    uint32_t freePs   = ESP.getFreePsram();
    uint32_t totPs    = ESP.getPsramSize();
    size_t   fsUsed   = LittleFS.usedBytes();
    size_t   fsTot    = LittleFS.totalBytes();
    uint32_t upSec    = millis() / 1000UL;
    uint32_t upMin    = upSec / 60UL;
    uint32_t upHr     = upMin / 60UL;

    menuPrintLine(3, "LIVE SYSTEM DIAGNOSTICS:", 0x16);

    snprintf(line, sizeof(line), "CPU: %s  SPD: %.2f MHZ  VGA: %.1f FPS",
             cpu6809Active ? "6809" : "6502", diagCpuMhz, diagVgaFps);
    menuPrintLine(5, line, 0x17);

    const char* turboStr = (turboMode == 0) ? "1MHZ" : (turboMode == 1) ? "AUTO" : "MAX";
    snprintf(line, sizeof(line), "TURBO: %-4s  MODE: %s  MTU: %s",
             turboStr,
             is80ColMode ? "80-COL" : "40-COL",
             mtuGfxEnabled ? "ON" : "OFF");
    menuPrintLine(6, line, 0x17);

    menuPrintLine(8, "MEMORY & STORAGE:", 0x16);

    snprintf(line, sizeof(line), "DRAM FREE : %lu KB (MIN: %lu KB)",
             (unsigned long)(freeHeap / 1024UL), (unsigned long)(minHeap / 1024UL));
    menuPrintLine(10, line, 0x17);

    snprintf(line, sizeof(line), "MAX CONTIG: %lu KB  ESP CPU: %lu MHZ",
             (unsigned long)(maxBlock / 1024UL), (unsigned long)ESP.getCpuFreqMHz());
    menuPrintLine(11, line, 0x17);

    snprintf(line, sizeof(line), "PSRAM FREE: %lu / %lu KB",
             (unsigned long)(freePs / 1024UL), (unsigned long)(totPs / 1024UL));
    menuPrintLine(12, line, 0x17);

    snprintf(line, sizeof(line), "LITTLEFS  : %lu / %lu KB USED",
             (unsigned long)(fsUsed / 1024UL), (unsigned long)(fsTot / 1024UL));
    menuPrintLine(13, line, 0x17);

    menuPrintLine(15, "PERIPHERALS & NETWORK:", 0x16);

    snprintf(line, sizeof(line), "DRIVE #8  : %.24s", drive2031.activeDrive.c_str());
    menuPrintLine(17, line, 0x17);

    if (wifiModeSelect == 0) {
      snprintf(line, sizeof(line), "WIFI      : OFF");
    } else if (wifiModeSelect == 1) {
      snprintf(line, sizeof(line), "WIFI AP   : 192.168.4.1");
    } else if (WiFi.status() == WL_CONNECTED) {
      snprintf(line, sizeof(line), "WIFI LAN  : %s (%ddBm)",
               WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
      snprintf(line, sizeof(line), "WIFI LAN  : DISCONNECTED / AP FALLBACK");
    }
    menuPrintLine(18, line, 0x17);

    snprintf(line, sizeof(line), "UPTIME    : %02lu:%02lu:%02lu  TEMP: %.1f C",
             (unsigned long)upHr, (unsigned long)(upMin % 60UL),
             (unsigned long)(upSec % 60UL), temperatureRead());
    menuPrintLine(19, line, 0x17);

    menuPrintLine(21, "LAST ACTIVE CPU/FPS SHOWN WHILE PAUSED", 0x13);
  }

  menuPrintLine(23, "LT/RT OR SPACE: PAGE | ESC/F1: EXIT", 0x13, true);
  Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
}

void handleHelpInput() {
  uint8_t key = menuLastKey;
  if (key == 0) return;
  menuLastKey = 0;
  menuLastChar = 0;

  if (key == 0x4F || key == 0x2C || key == 0x28 || key == 0x58) { // Right / Space / Enter
    helpPage = (helpPage + 1) % 4;
    renderHelpScreen(true);
  } else if (key == 0x50) { // Left Arrow
    helpPage = (helpPage + 3) % 4;
    renderHelpScreen(true);
  } else if (key == 0x29) { // ESC -> Close Help
    helpActive = false;
    if (menuActive) {
      renderSystemMenu(true);
    } else {
      delay(120); // Let ESC release before resuming PET
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }
}

