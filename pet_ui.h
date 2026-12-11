/*
 * ============================================================================
 *  COMMODORE PET ON-SCREEN SYSTEM MENU, THEMES & DIAGNOSTICS UI
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & EXTERNAL STATE
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <LittleFS.h>
#include "rom/cache.h"
#include "pet_vga.h"
#include "pet_bus.h"
#include "pet_web.h"

extern CPU6502 cpu;
extern CPU6809 cpu6809;
extern volatile uint8_t kbdMatrix[10];
extern volatile uint8_t menuLastKey;
extern volatile char menuLastChar;
extern volatile float diagCpuMhz;
extern volatile float diagVgaFps;
extern void buildPet80Keymap();

// ============================================================================
//  SYSTEM MENU & THEME STATE
// ============================================================================
volatile bool menuActive = true;
volatile bool helpActive = false;
volatile bool testCardActive = false;

int menuCursor = 0;
int helpPage = 0;
const int MENU_ITEM_COUNT = 15;
String statusBanner = "PRESS ESC TO BOOT PET";

bool menuModel80Col = false;
bool menuBorderless = false;
bool menuDirectBoot = false;
bool menuColorMode = false;
int turboMode = 2;

uint8_t themeFgCol = 2;
uint8_t themeBgCol = 0;
uint8_t themeBdrCol = 0;

int activeThemePreset = 0;
bool userColorMode = false;
uint8_t userFgCol = 2;
uint8_t userBgCol = 0;
uint8_t userBdrCol = 0;

int prgSelectIdx = 0;
int rom9Idx = 0;
int romAIdx = 0;
int chrSelectIdx = 0;
bool pendingAutoRun = false;
bool petBooted = false;

int cachedPrgCount = 0;
String cachedPrgName = "NONE";
int cachedRomCount = 0;
String cachedRom9Name = "OFF";
String cachedRomAName = "OFF";
int cachedChrCount = 0;
String cachedChrName = "PET DEFAULT";

// ============================================================================
//  FORWARD DECLARATIONS
// ============================================================================
void applyColorTheme();
void captureUserTheme();
void applyThemePreset(int presetIdx);
void refreshMenuFileCache();
void applySelectedRomsAndCharset();
void saveMenuConfig();
void loadMenuConfig();
void resetMenuToDefaults();
void renderSystemMenu(bool clearFirst);
void handleMenuInput();
bool promptMenuText(const char* title, String& outText, bool maskChars = false);
void handleWifiMenuSetup();
void renderHelpScreen(bool clearFirst = true);
void handleHelpInput();

// ============================================================================
//  ---- COLOR THEMES & PRESETS ----
// ============================================================================

inline void applyColorTheme() {
  uint8_t fg = themeFgCol & 0x0F;
  uint8_t bg = themeBgCol & 0x0F;
  if (fg == bg) fg = (bg == 0) ? 5 : 0;
  uint8_t attr = (bg << 4) | fg;

  defaultTextAttr = attr;
  defaultBorderCol = themeBdrCol & 0x0F;
  regBorder = defaultBorderCol;
  for (int i = 0; i < 2048; i++) cram[i] = attr;
}

inline void captureUserTheme() {
  userColorMode = menuColorMode;
  userFgCol = themeFgCol;
  userBgCol = themeBgCol;
  userBdrCol = themeBdrCol;
  activeThemePreset = 6;
}

inline void applyThemePreset(int presetIdx) {
  static const char* const presetNames[7] = {
    "STD PET", "AMBER PET", "WHITE PET", "C64", "VIC-20", "C128 80-COL", "USER CUSTOM"
  };
  activeThemePreset = (presetIdx + 7) % 7;

  switch (activeThemePreset) {
    case 0: menuColorMode = false; themeFgCol = 5;  themeBgCol = 0; themeBdrCol = 0;  break;
    case 1: menuColorMode = false; themeFgCol = 8;  themeBgCol = 0; themeBdrCol = 0;  break;
    case 2: menuColorMode = false; themeFgCol = 1;  themeBgCol = 0; themeBdrCol = 0;  break;
    case 3: menuColorMode = true;  themeFgCol = 14; themeBgCol = 6; themeBdrCol = 14; menuBorderless = false; isBorderlessMode = false; break;
    case 4: menuColorMode = true;  themeFgCol = 6;  themeBgCol = 1; themeBdrCol = 3;  menuBorderless = false; isBorderlessMode = false; break;
    case 5: menuColorMode = true;  themeFgCol = 13; themeBgCol = 0; themeBdrCol = 0;  break;
    case 6: menuColorMode = userColorMode; themeFgCol = userFgCol; themeBgCol = userBgCol; themeBdrCol = userBdrCol; break;
  }

  applyColorTheme();
  saveMenuConfig();
  statusBanner = String("THEME: ") + presetNames[activeThemePreset];
}
// ============================================================================
//  ---- ROM/CHARSET CACHE & CONFIGURATION PERSISTENCE ----
// ============================================================================

inline void refreshMenuFileCache() {
  String curPrg = (prgSelectIdx > 0) ? getActiveDrivePrgByIndex(prgSelectIdx - 1, cachedPrgCount) : "";
  if (prgSelectIdx == 0) getActiveDrivePrgByIndex(0, cachedPrgCount);
  if (prgSelectIdx > 0 && cachedPrgCount > 0 && curPrg.length() > 0) {
    cachedPrgName = curPrg.startsWith("D64:") ? curPrg.substring(4) : cleanLeafName(curPrg);
  } else {
    cachedPrgName = "NONE";
  }

  getFilteredFileByIndex("/roms", false, 0, cachedRomCount);
  if (rom9Idx > 0 && rom9Idx <= cachedRomCount) {
    cachedRom9Name = cleanLeafName(getFilteredFileByIndex("/roms", false, rom9Idx - 1, cachedRomCount));
  } else {
    cachedRom9Name = "OFF";
  }

  if (romAIdx > 0 && romAIdx <= cachedRomCount) {
    cachedRomAName = cleanLeafName(getFilteredFileByIndex("/roms", false, romAIdx - 1, cachedRomCount));
  } else {
    cachedRomAName = "OFF";
  }

  getFilteredFileByIndex("/roms", true, 0, cachedChrCount);
  if (chrSelectIdx == 0) cachedChrName = "PET DEFAULT";
  else if (chrSelectIdx == 1) cachedChrName = "APL (BANK 3)";
  else if ((chrSelectIdx - 2) < cachedChrCount) {
    cachedChrName = cleanLeafName(getFilteredFileByIndex("/roms", true, chrSelectIdx - 2, cachedChrCount));
  } else {
    cachedChrName = "PET DEFAULT";
  }
}

inline void applySelectedRomsAndCharset() {
  unloadOptionROM(9);
  unloadOptionROM(0xA);
  unloadSuperPetROM();

  bool canRom9 = (hardwareModel != MODEL_SUPERPET);
  int romFileCount = 0;
  getFilteredFileByIndex("/roms", false, 0, romFileCount);

  if (romFileCount > 0) {
    if (canRom9 && rom9Idx > 0 && rom9Idx <= romFileCount) {
      String p9 = getFilteredFileByIndex("/roms", false, rom9Idx - 1, romFileCount);
      if (p9.length() > 0) loadOptionROM(9, p9.c_str());
    } else if (!canRom9) {
      rom9Idx = 0;
    }

    if (romAIdx > 0 && romAIdx <= romFileCount) {
      String pA = getFilteredFileByIndex("/roms", false, romAIdx - 1, romFileCount);
      if (pA.length() > 0) loadOptionROM(0xA, pA.c_str());
    }
  } else {
    rom9Idx = 0;
    romAIdx = 0;
  }

  int chrFileCount = 0;
  getFilteredFileByIndex("/roms", true, 0, chrFileCount);
  if (chrSelectIdx == 0) {
    if (customChrLoaded) unloadCustomCharacterSet();
    regCharCtrl = 0x00;
    activeFontBank = (hardwareModel == MODEL_SUPERPET) ? 2 : (is80ColMode ? 1 : 0);
  } else if (chrSelectIdx == 1) {
    if (customChrLoaded) unloadCustomCharacterSet();
    activeFontBank = 3;
    regCharCtrl = 0x07;
  } else if (chrSelectIdx >= 2 && (chrSelectIdx - 2) < chrFileCount) {
    String pChr = getFilteredFileByIndex("/roms", true, chrSelectIdx - 2, chrFileCount);
    if (pChr.length() > 0) loadCharacterSetFile(pChr.c_str());
  } else {
    chrSelectIdx = 0;
    if (customChrLoaded) unloadCustomCharacterSet();
    regCharCtrl = 0x00;
    activeFontBank = is80ColMode ? 1 : 0;
  }
  fullRedrawNeeded = true;
  screenDirty = true;
}

inline void saveMenuConfig() {
  beginSafeFlashOp();
  File f = LittleFS.open("/menu.cfg", "w");
  if (f) {
    f.println((int)hardwareModel);
    f.println(menuBorderless ? 1 : 0);
    f.println((int)themeFgCol);
    f.println((int)themeBgCol);
    f.println((int)themeBdrCol);
    f.println(prgSelectIdx);
    f.println(rom9Idx);
    f.println(romAIdx);
    f.println(chrSelectIdx);
    f.println(menuDirectBoot ? 1 : 0);
    f.println(drive2031.activeDrive);
    f.println(mtuGfxEnabled ? 1 : 0);
    f.println(turboMode);
    f.println(menuColorMode ? 1 : 0);
    f.println(activeThemePreset);
    f.println(userColorMode ? 1 : 0);
    f.println((int)userFgCol);
    f.println((int)userBgCol);
    f.println((int)userBdrCol);
    f.close();
  }
  endSafeFlashOp();
}

inline void loadMenuConfig() {
  if (!LittleFS.exists("/menu.cfg")) return;
  File f = LittleFS.open("/menu.cfg", "r");
  if (!f) return;

  int m = f.readStringUntil('\n').toInt();
  if (m >= 0 && m <= 3) hardwareModel = (uint8_t)m;
  menuModel80Col = (hardwareModel != MODEL_PET_4032);
  menuBorderless = (f.readStringUntil('\n').toInt() != 0);

  int fg = f.readStringUntil('\n').toInt();
  int bg = f.readStringUntil('\n').toInt();
  int bd = f.readStringUntil('\n').toInt();
  if (fg >= 0 && fg <= 15) themeFgCol = (uint8_t)fg;
  if (bg >= 0 && bg <= 15) themeBgCol = (uint8_t)bg;
  if (bd >= 0 && bd <= 15) themeBdrCol = (uint8_t)bd;

  int pIdx = f.readStringUntil('\n').toInt();
  if (pIdx >= 0) prgSelectIdx = pIdx;

  int r9 = f.readStringUntil('\n').toInt();
  int rA = f.readStringUntil('\n').toInt();
  int ch = f.readStringUntil('\n').toInt();
  if (r9 >= 0) rom9Idx = r9;
  if (rA >= 0) romAIdx = rA;
  if (ch >= 0) chrSelectIdx = ch;

  menuDirectBoot = (f.readStringUntil('\n').toInt() != 0);

  String savedDrive = f.readStringUntil('\n');
  savedDrive.trim();
  drive2031.activeDrive = (savedDrive.startsWith("/prg") && LittleFS.exists(savedDrive)) ? savedDrive : "/prg";

  mtuGfxEnabled = (f.readStringUntil('\n').toInt() != 0);
  if (f.available()) turboMode = (f.readStringUntil('\n').toInt() == 0) ? 0 : 2;
  if (f.available()) menuColorMode = (f.readStringUntil('\n').toInt() != 0);
  if (f.available()) activeThemePreset = f.readStringUntil('\n').toInt() % 7;
  if (f.available()) userColorMode = (f.readStringUntil('\n').toInt() != 0);
  if (f.available()) userFgCol = (uint8_t)(f.readStringUntil('\n').toInt() & 0x0F);
  if (f.available()) userBgCol = (uint8_t)(f.readStringUntil('\n').toInt() & 0x0F);
  if (f.available()) userBdrCol = (uint8_t)(f.readStringUntil('\n').toInt() & 0x0F);
  f.close();

  is80ColMode = menuModel80Col;
  isBorderlessMode = menuBorderless;
  if (hardwareModel == MODEL_PET_8096 || hardwareModel == MODEL_SUPERPET) mtuGfxEnabled = false;

  int prgCount = 0;
  getActiveDrivePrgByIndex(0, prgCount);
  if (prgCount == 0 || prgSelectIdx > prgCount) prgSelectIdx = 0;

  applySelectedRomsAndCharset();
}
// ============================================================================
//  ---- SYSTEM CONFIGURATION MENU RENDERING ----
// ============================================================================

inline bool isMenuOptionEnabled(int idx) {
  if (idx == 2) return (hardwareModel == MODEL_PET_4032 || hardwareModel == MODEL_PET_8032);
  if (idx == 6) return menuColorMode;
  if (idx == 7) return (menuColorMode && !menuBorderless);
  if (idx == 10) return (hardwareModel != MODEL_SUPERPET);
  return true;
}

inline void enforceHardwareExclusions() {
  if (hardwareModel == MODEL_PET_8096 || hardwareModel == MODEL_SUPERPET) {
    mtuGfxEnabled = false;
  }
  if (hardwareModel == MODEL_SUPERPET) {
    rom9Idx = 0;
    unloadOptionROM(9);
  }
  if (hardwareModel != MODEL_SUPERPET && superRomCustom) {
    unloadSuperPetROM();
  }
}

inline void resetMenuToDefaults() {
  hardwareModel = MODEL_PET_4032;
  menuModel80Col = false;
  is80ColMode = false;
  menuBorderless = true;
  isBorderlessMode = true;
  menuColorMode = false;
  mtuGfxEnabled = false;
  turboMode = 0;
  activeThemePreset = 0;
  themeFgCol = 5;
  themeBgCol = 0;
  themeBdrCol = 0;
  prgSelectIdx = 0;
  rom9Idx = 0;
  romAIdx = 0;
  chrSelectIdx = 0;
  menuDirectBoot = false;
  pendingAutoRun = false;
  drive2031.activeDrive = "/prg";

  buildPet80Keymap();
  pet_bus_reset();
  applySelectedRomsAndCharset();
  applyColorTheme();
  saveMenuConfig();
  cpu.reset();
  cpu6809.reset();
  petBooted = false;
  statusBanner = "DEFAULTS: 4032 | 1MHZ | FULL | GREEN";
  refreshMenuFileCache();
}

inline void renderMenuRow(int itemIdx) {
  int row = 3 + itemIdx;
  bool enabled = isMenuOptionEnabled(itemIdx);
  bool selected = (menuCursor == itemIdx);
  uint8_t attr = defaultTextAttr;

  static const char* const colorNames[16] = {
    "BLACK", "WHITE", "RED", "CYAN",
    "PURPLE", "GREEN", "BLUE", "YELLOW",
    "ORANGE", "BROWN", "PINK", "DARK GREY",
    "MED GREY", "LT GREEN", "LT BLUE", "LT GREY"
  };
  static const char* const modelNames[4] = {
    "PET 4032 (40-COL)",
    "PET 8032 (80-COL)",
    "PET 8096 (96K RAM)",
    "SUPERPET (6502+6809)"
  };
  static const char* const wifiLabels[3] = {
    "OFF (VGA CLEAN)", "AP (192.168.4.1)", "LOCAL LAN (STA)"
  };

  char lineBuf[40];
  switch (itemIdx) {
    case 0: snprintf(lineBuf, sizeof(lineBuf), " 1. MODEL     : %s", modelNames[hardwareModel & 0x03]); break;
    case 1: snprintf(lineBuf, sizeof(lineBuf), " 2. SCREEN    : %s", menuBorderless ? "FULLSCREEN" : "BORDERED"); break;
    case 2:
      snprintf(lineBuf, sizeof(lineBuf), enabled ? " 3. MTU GFX   : %s" : " 3. MTU GFX   : N/A (4032/8032 ONLY)",
               mtuGfxEnabled ? "ON ($9000-$AFFF)" : "OFF");
      break;
    case 3: snprintf(lineBuf, sizeof(lineBuf), " 4. CPU SPEED : %s", (turboMode == 0) ? "1.00 MHZ" : "TURBO"); break;
    case 4: snprintf(lineBuf, sizeof(lineBuf), " 5. COLOR MODE: %s", menuColorMode ? "ON (16-COLOR)" : "OFF (MONO)"); break;
    case 5: snprintf(lineBuf, sizeof(lineBuf), " 6. TEXT COLOR: %s", colorNames[themeFgCol & 0x0F]); break;
    case 6:
      snprintf(lineBuf, sizeof(lineBuf), enabled ? " 7. BACK COLOR: %s" : " 7. BACK COLOR: N/A (MONO MODE)",
               colorNames[themeBgCol & 0x0F]);
      break;
    case 7:
      if (enabled) snprintf(lineBuf, sizeof(lineBuf), " 8. BDR COLOR : %s", colorNames[themeBdrCol & 0x0F]);
      else if (menuBorderless) snprintf(lineBuf, sizeof(lineBuf), " 8. BDR COLOR : N/A (FULLSCREEN)");
      else snprintf(lineBuf, sizeof(lineBuf), " 8. BDR COLOR : N/A (MONO MODE)");
      break;
    case 8: snprintf(lineBuf, sizeof(lineBuf), " 9. DRIVE #8  : %.20s", drive2031.activeDrive.c_str()); break;
    case 9: snprintf(lineBuf, sizeof(lineBuf), "10. AUTO-START: %.20s", cachedPrgName.c_str()); break;
    case 10:
      if (!enabled) snprintf(lineBuf, sizeof(lineBuf), "11. ROM $9000 : N/A (SUPERPET RAM)");
      else snprintf(lineBuf, sizeof(lineBuf), "11. ROM $9000 : %.20s", cachedRom9Name.c_str());
      break;
    case 11: snprintf(lineBuf, sizeof(lineBuf), "12. ROM $A000 : %.20s", cachedRomAName.c_str()); break;
    case 12: snprintf(lineBuf, sizeof(lineBuf), "13. CHARSET   : %.20s", cachedChrName.c_str()); break;
    case 13:
      if (wifiModeSelect == 2 && WiFi.status() == WL_CONNECTED) {
        snprintf(lineBuf, sizeof(lineBuf), "14. WIFI      : %s", WiFi.localIP().toString().c_str());
      } else {
        snprintf(lineBuf, sizeof(lineBuf), "14. WIFI      : %s", wifiLabels[wifiModeSelect]);
      }
      break;
    case 14:
      snprintf(lineBuf, sizeof(lineBuf), "15. SSID:%.9s | BOOT:%s",
               wifiSsid.length() ? wifiSsid.c_str() : "NONE",
               menuDirectBoot ? "DIRECT" : "MENU");
      break;
  }

  menuPrintLine(row, lineBuf, attr, selected && enabled, !enabled);
}

inline void renderSystemMenu(bool clearFirst) {
  enforceHardwareExclusions();
  if (!isMenuOptionEnabled(menuCursor)) menuCursor = 0;

  uint8_t mAttr = defaultTextAttr;
  if (clearFirst) {
    refreshMenuFileCache();
    for (int r = 0; r < 25; r++) {
      for (int c = 0; c < 40; c++) {
        drawCharScaled(c, r, 16, 16, 0, 0, 0x20, mAttr, 0);
      }
    }
  }

  menuPrintLine(0, "**** COMMODORE PET SYSTEM MENU ****", mAttr, true);
  menuPrintLine(1, "UP/DN: ROW  LT/RT/ENT: SET  ESC: EXIT", mAttr);

  for (int i = 0; i < MENU_ITEM_COUNT; i++) {
    renderMenuRow(i);
  }

  menuPrintLine(19, "F1:HELP  F9:BOOT  F10:THEME  F11:DFLT", mAttr);
  menuPrintLine(21, "ENTER #10: RUN PRG  | #15: WIFI CFG", mAttr);
  menuPrintLine(23, statusBanner.c_str(), mAttr, true);

  Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
}
// ============================================================================
//  ---- SYSTEM MENU INPUT & WIFI PROMPT ----
// ============================================================================

inline void handleMenuInput() {
  uint8_t key = menuLastKey;
  if (key == 0) return;
  menuLastKey = 0;
  menuLastChar = 0;

  if (key == 0x52 || key == 0x51) {
    int prevCursor = menuCursor;
    int dir = (key == 0x52) ? -1 : 1;
    for (int step = 0; step < MENU_ITEM_COUNT; step++) {
      menuCursor = (menuCursor + dir + MENU_ITEM_COUNT) % MENU_ITEM_COUNT;
      if (isMenuOptionEnabled(menuCursor)) break;
    }
    if (prevCursor != menuCursor) {
      renderMenuRow(prevCursor);
      renderMenuRow(menuCursor);
      uint32_t startByte = (uint32_t)(3 * 16) * 640 * sizeof(uint16_t);
      uint32_t byteLen = (uint32_t)(MENU_ITEM_COUNT * 16) * 640 * sizeof(uint16_t);
      Cache_WriteBack_Addr((uint32_t)frameBuffer + startByte, byteLen);
    }
    return;
  }

  if (key == 0x29) {
    delay(80);
    for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
    menuActive = false;
    emuPaused = false;
    fullRedrawNeeded = true;
    screenDirty = true;
    return;
  }

  bool isLeft = (key == 0x50), isRight = (key == 0x4F), isEnter = (key == 0x28 || key == 0x58);
  if (!isLeft && !isRight && !isEnter) return;
  if (!isMenuOptionEnabled(menuCursor)) return;

  int dir = isLeft ? -1 : 1;
  bool fullMenuRedraw = false;

  switch (menuCursor) {
    case 0:
      hardwareModel = (hardwareModel + dir + 4) % 4;
      menuModel80Col = (hardwareModel != MODEL_PET_4032);
      is80ColMode = menuModel80Col;
      isBorderlessMode = menuBorderless;
      enforceHardwareExclusions();
      buildPet80Keymap();
      pet_bus_reset();
      applySelectedRomsAndCharset();
      applyColorTheme();
      refreshMenuFileCache();
      saveMenuConfig();
      cpu.reset();
      cpu6809.reset();
      petBooted = false;
      statusBanner = "MODEL CHANGED & RESET";
      break;
    case 1:
      menuBorderless = !menuBorderless;
      isBorderlessMode = menuBorderless;
      applyColorTheme();
      saveMenuConfig();
      statusBanner = menuBorderless ? "FULLSCREEN LARGE FONT ON" : "BORDERED SCREEN ON";
      break;
    case 2:
      mtuGfxEnabled = !mtuGfxEnabled;
      saveMenuConfig();
      statusBanner = mtuGfxEnabled ? "MTU K-1008 GFX ENABLED" : "MTU K-1008 GFX OFF";
      break;
    case 3:
      turboMode = (turboMode == 0) ? 2 : 0;
      saveMenuConfig();
      statusBanner = (turboMode == 0) ? "SPEED: 1.00 MHZ" : "SPEED: TURBO (AUTO-THROTTLE)";
      break;
    case 4:
      menuColorMode = !menuColorMode;
      captureUserTheme();
      applyColorTheme();
      saveMenuConfig();
      fullMenuRedraw = true;
      statusBanner = menuColorMode ? "USER THEME: COLOR ON" : "USER THEME: MONO";
      break;
    case 5:
      themeFgCol = (themeFgCol + dir + 16) % 16;
      if (themeFgCol == 0 && !menuColorMode) themeFgCol = (themeFgCol + dir + 16) % 16;
      if (menuColorMode && themeFgCol == themeBgCol) themeFgCol = (themeFgCol + dir + 16) % 16;
      captureUserTheme();
      applyColorTheme();
      saveMenuConfig();
      fullMenuRedraw = true;
      statusBanner = "USER THEME: TEXT SAVED";
      break;
    case 6:
      themeBgCol = (themeBgCol + dir + 16) % 16;
      if (themeBgCol == themeFgCol) themeBgCol = (themeBgCol + dir + 16) % 16;
      captureUserTheme();
      applyColorTheme();
      saveMenuConfig();
      fullMenuRedraw = true;
      statusBanner = "USER THEME: BACK SAVED";
      break;
    case 7:
      themeBdrCol = (themeBdrCol + dir + 16) % 16;
      captureUserTheme();
      applyColorTheme();
      saveMenuConfig();
      statusBanner = "USER THEME: BORDER SAVED";
      break;
    case 8:
      cycleActiveDrive(dir);
      refreshMenuFileCache();
      break;
    case 9: {
      int prgCount = 0;
      String curPrg = (prgSelectIdx > 0) ? getActiveDrivePrgByIndex(prgSelectIdx - 1, prgCount) : "";
      if (prgSelectIdx == 0) getActiveDrivePrgByIndex(0, prgCount);
      if (isEnter) {
        saveMenuConfig();
        if (prgSelectIdx == 0) { pendingAutoRun = false; statusBanner = "AUTO-START: NONE"; }
        else if (prgCount > 0 && curPrg.length() > 0) {
          statusBanner = "RUNNING " + curPrg;
          delay(100);
          for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
          menuActive = false;
          emuPaused = false;
          fullRedrawNeeded = true;
          screenDirty = true;
          if (!petBooted) pendingAutoRun = true;
          else injectAndRunPRG(curPrg.c_str());
          return;
        } else statusBanner = "NO PROGRAM ON DRIVE";
      } else {
        prgSelectIdx = (prgCount > 0) ? ((prgSelectIdx + dir + (prgCount + 1)) % (prgCount + 1)) : 0;
        refreshMenuFileCache();
        saveMenuConfig();
      }
      break;
    }
    case 10:
      rom9Idx = (cachedRomCount > 0) ? ((rom9Idx + dir + (cachedRomCount + 1)) % (cachedRomCount + 1)) : 0;
      applySelectedRomsAndCharset();
      refreshMenuFileCache();
      saveMenuConfig();
      statusBanner = (rom9Idx == 0) ? "ROM $9000: OFF" : "ROM $9000 MOUNTED";
      break;
    case 11:
      romAIdx = (cachedRomCount > 0) ? ((romAIdx + dir + (cachedRomCount + 1)) % (cachedRomCount + 1)) : 0;
      applySelectedRomsAndCharset();
      refreshMenuFileCache();
      saveMenuConfig();
      statusBanner = (romAIdx == 0) ? "ROM $A000: OFF" : "ROM $A000 MOUNTED";
      break;
    case 12: {
      int totalChrOpts = 2 + cachedChrCount;
      chrSelectIdx = (chrSelectIdx + dir + totalChrOpts) % totalChrOpts;
      applySelectedRomsAndCharset();
      refreshMenuFileCache();
      saveMenuConfig();
      statusBanner = "CHARACTER SET UPDATED";
      break;
    }
    case 13:
      wifiModeSelect = (wifiModeSelect + dir + 3) % 3;
      saveWifiConfig(wifiSsid, wifiPass);
      startWifiMode(wifiModeSelect);
      break;
    case 14:
      if (isEnter) handleWifiMenuSetup();
      else {
        menuDirectBoot = !menuDirectBoot;
        saveMenuConfig();
        statusBanner = menuDirectBoot ? "DIRECT BOOT ENABLED" : "BOOT TO MENU ENABLED";
      }
      break;
  }
  renderSystemMenu(fullMenuRedraw);
}

inline bool promptMenuText(const char* title, String& outText, bool maskChars) {
  String buf = outText;
  menuLastKey = 0; menuLastChar = 0;
  while (true) {
    if (wifiPortalActive) server.handleClient();
    for (int r = 9; r <= 14; r++) {
      for (int c = 3; c < 37; c++) drawCharScaled(c, r, 16, 16, 0, 0, 0x20, 0x07, 0);
    }
    menuPrint(4, 10, title, 0x03, true);
    menuPrint(4, 13, "ENTER: SAVE   ESC: CANCEL", 0x02);
    String disp = "";
    if (maskChars) { for (size_t i = 0; i < buf.length(); i++) disp += '*'; }
    else disp = buf;
    disp += "<";
    if (disp.length() > 31) disp = disp.substring(disp.length() - 31);
    menuPrint(4, 11, disp.c_str(), 0x06);
    Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));

    while (menuLastKey == 0 && menuLastChar == 0) {
      if (wifiPortalActive) server.handleClient();
      delay(10);
    }
    uint8_t k = menuLastKey; char ch = menuLastChar;
    menuLastKey = 0; menuLastChar = 0;
    if (k == 0x29) return false;
    else if (k == 0x28 || k == 0x58) { outText = buf; return true; }
    else if (k == 0x2A && buf.length() > 0) buf.remove(buf.length() - 1);
    else if (ch >= 0x20 && ch <= 0x7E && buf.length() < 48) buf += ch;
  }
}

inline void handleWifiMenuSetup() {
  String newSsid = wifiSsid, newPass = wifiPass;
  if (promptMenuText("ENTER WIFI SSID:", newSsid, false)) {
    if (promptMenuText("ENTER WIFI PASSWORD:", newPass, true)) {
      wifiModeSelect = 2;
      saveWifiConfig(newSsid, newPass);
      startWifiMode(2);
    } else statusBanner = "WIFI SETUP CANCELLED";
  } else statusBanner = "WIFI SETUP CANCELLED";
}
// ============================================================================
//  ---- QUICK HELP & LIVE SYSTEM DIAGNOSTICS SCREENS (F1) ----
// ============================================================================

inline void renderHelpScreen(bool clearFirst) {
  if (clearFirst) {
    for (int r = 0; r < 25; r++) {
      for (int c = 0; c < 40; c++) {
        drawCharScaled(c, r, 16, 16, 0, 0, 0x20, 0x61, 0);
      }
    }
  }

  char hdr[40];
  snprintf(hdr, sizeof(hdr), "** PET QUICK HELP (PAGE %d OF 4) **", helpPage + 1);
  menuPrintLine(1, hdr, 0x63, true);

  if (helpPage == 0) {
    menuPrintLine(3, "SYSTEM & KEYBOARD SHORTCUTS:", 0x67);
    menuPrintLine(5, "F1         : TOGGLE THIS HELP SCREEN", 0x61);
    menuPrintLine(6, "F9         : COLD REBOOT PET", 0x61);
    menuPrintLine(7, "F12        : SYSTEM CONFIG MENU", 0x61);
    menuPrintLine(8, "PAUSE/BREAK: PET RUN/STOP", 0x61);
    menuPrintLine(9, "ESC        : ESC (8032/8096/SUPERPET)", 0x61);
    menuPrintLine(10, "TAB        : RVS ON/OFF (INVERSE)", 0x61);
    menuPrintLine(11, "HOME/SH+HM : HOME / CLEAR SCREEN", 0x61);
    menuPrintLine(12, "INS / DEL  : PET INST / DEL", 0x61);
    menuPrintLine(13, "` (TICK)   : PET LEFT ARROW (<-)", 0x61);
    menuPrintLine(14, "LEFT ALT   : PET GRAPHIC SYMBOLS", 0x61);
    menuPrintLine(16, "CHARACTER SETS (IN BASIC):", 0x67);
    menuPrintLine(18, "POKE 59468,14 : LOWERCASE / BUSINESS", 0x61);
    menuPrintLine(19, "POKE 59468,12 : UPPERCASE / GRAPHICS", 0x61);
    menuPrintLine(21, "ROMS: $9000 SYS 36864 | $A000 SYS 40960", 0x61);
  } else if (helpPage == 1) {
    menuPrintLine(3, "2031 DISK & .D64 COMMANDS (DEV 8):", 0x67);
    menuPrintLine(5, "CATALOG OR DIRECTORY", 0x61);
    menuPrintLine(6, "  LIST FILES IN ACTIVE DIR OR .D64", 0x61);
    menuPrintLine(7, "DLOAD \"NAME\"  OR  LOAD \"NAME\",8", 0x61);
    menuPrintLine(8, "  LOAD PROGRAM INTO BASIC RAM", 0x61);
    menuPrintLine(9, "DSAVE \"NAME\"  OR  SAVE \"NAME\",8", 0x61);
    menuPrintLine(10, "  SAVE PROGRAM TO ACTIVE DRIVE", 0x61);
    menuPrintLine(11, "SAVE \"@0:NAME\",8  : OVERWRITE FILE", 0x61);
    menuPrintLine(12, "SCRATCH \"NAME\"    : DELETE (*,? OK)", 0x61);
    menuPrintLine(13, "RENAME \"OLD\" TO \"NEW\"", 0x61);
    menuPrintLine(14, "COPY \"SRC\" TO \"DST\"", 0x61);
    menuPrintLine(15, "HEADER \"NAME\",I01 : FORMAT .D64", 0x61);
    menuPrintLine(16, "PRINT DS$         : READ DOS STATUS", 0x61);
    menuPrintLine(18, "ACTIVE DRIVE (MENU #9 / WEB UI):", 0x67);
    menuPrintLine(19, "MOUNT /prg, SUBFOLDERS, OR .D64!", 0x61);
    menuPrintLine(21, "", 0x61);
  } else if (helpPage == 2) {
    menuPrintLine(3, "CUSTOM COLOR & VIDEO REGISTERS:", 0x67);
    menuPrintLine(5, "COLORS: 0=BLK 1=WHT 2=RED 3=CYN", 0x61);
    menuPrintLine(6, "        4=PUR 5=GRN 6=BLU 7=YEL", 0x61);
    menuPrintLine(8, "34816-36863 ($8800-$8FFF): COLOR RAM", 0x61);
    menuPrintLine(9, "  ATTR = BG * 16 + FG", 0x61);
    menuPrintLine(11, "59568 ($E8B0): BORDER COLOR (0-15)", 0x61);
    menuPrintLine(12, "59569 ($E8B1): SCREEN MODE (0-3)", 0x61);
    menuPrintLine(13, "  0=40C 1=80C 2=40C-FULL 3=80C-FULL", 0x61);
    menuPrintLine(15, "59570 ($E8B2): CHARSET CONTROL", 0x61);
    menuPrintLine(16, "  BITS 0-1: BANK (0-1=PET,2=APL,3=USR)", 0x61);
    menuPrintLine(17, "  BIT 2 (+4): LOCK BANK", 0x61);
    menuPrintLine(18, "  BIT 3 (+8): MAP $8C00-$8FFF CHAR RAM", 0x61);
    menuPrintLine(20, "WEB UI: DRAG & DROP .PRG / .TAP / .TXT", 0x61);
    menuPrintLine(21, "", 0x61);
  } else {
    char line[40];
    uint32_t upSec = millis() / 1000UL;
    uint32_t upMin = upSec / 60UL;
    uint32_t upHr = upMin / 60UL;

    menuPrintLine(3, "LIVE SYSTEM DIAGNOSTICS:", 0x67);
    snprintf(line, sizeof(line), "CPU: %s  SPD: %.2f MHZ  VGA: %.1f FPS",
             cpu6809Active ? "6809" : "6502", diagCpuMhz, diagVgaFps);
    menuPrintLine(5, line, 0x61);

    snprintf(line, sizeof(line), "TURBO: %-4s  MODE: %s  MTU: %s",
             (turboMode == 0) ? "1MHZ" : "TURBO",
             is80ColMode ? "80-COL" : "40-COL",
             mtuGfxEnabled ? "ON" : "OFF");
    menuPrintLine(6, line, 0x61);

    menuPrintLine(8, "MEMORY & STORAGE:", 0x67);
    snprintf(line, sizeof(line), "DRAM FREE : %lu KB (MIN: %lu KB)",
             (unsigned long)(ESP.getFreeHeap() / 1024UL), (unsigned long)(ESP.getMinFreeHeap() / 1024UL));
    menuPrintLine(10, line, 0x61);

    snprintf(line, sizeof(line), "MAX CONTIG: %lu KB  ESP CPU: %lu MHZ",
             (unsigned long)(ESP.getMaxAllocHeap() / 1024UL), (unsigned long)ESP.getCpuFreqMHz());
    menuPrintLine(11, line, 0x61);

    snprintf(line, sizeof(line), "PSRAM FREE: %lu / %lu KB",
             (unsigned long)(ESP.getFreePsram() / 1024UL), (unsigned long)(ESP.getPsramSize() / 1024UL));
    menuPrintLine(12, line, 0x61);

    snprintf(line, sizeof(line), "LITTLEFS  : %lu / %lu KB USED",
             (unsigned long)(LittleFS.usedBytes() / 1024UL), (unsigned long)(LittleFS.totalBytes() / 1024UL));
    menuPrintLine(13, line, 0x61);

    menuPrintLine(15, "PERIPHERALS & NETWORK:", 0x67);
    snprintf(line, sizeof(line), "DRIVE #8  : %.24s", drive2031.activeDrive.c_str());
    menuPrintLine(17, line, 0x61);

    if (wifiModeSelect == 0) snprintf(line, sizeof(line), "WIFI      : OFF");
    else if (wifiModeSelect == 1) snprintf(line, sizeof(line), "WIFI AP   : 192.168.4.1");
    else if (WiFi.status() == WL_CONNECTED) {
      snprintf(line, sizeof(line), "WIFI LAN  : %s (%ddBm)", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else snprintf(line, sizeof(line), "WIFI LAN  : DISCONNECTED / AP FALLBACK");
    menuPrintLine(18, line, 0x61);

    snprintf(line, sizeof(line), "UPTIME    : %02lu:%02lu:%02lu  TEMP: %.1f C",
             (unsigned long)upHr, (unsigned long)(upMin % 60UL), (unsigned long)(upSec % 60UL), temperatureRead());
    menuPrintLine(19, line, 0x61);
    menuPrintLine(21, "LAST ACTIVE CPU/FPS SHOWN WHILE PAUSED", 0x63);
  }

  menuPrintLine(23, "LT/RT OR SPACE: PAGE | ESC/F1: EXIT", 0x63, true);
  Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
}

inline void handleHelpInput() {
  uint8_t key = menuLastKey;
  if (key == 0) return;
  menuLastKey = 0;
  menuLastChar = 0;

  if (key == 0x4F || key == 0x2C || key == 0x28 || key == 0x58) {
    helpPage = (helpPage + 1) % 4;
    renderHelpScreen(true);
  } else if (key == 0x50) {
    helpPage = (helpPage + 3) % 4;
    renderHelpScreen(true);
  } else if (key == 0x29) {
    helpActive = false;
    if (menuActive) renderSystemMenu(true);
    else {
      delay(120);
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }
}

