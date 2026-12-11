/*
 * ============================================================================
 *  STANDALONE COMMODORE PET 4032 / 8032 / 8096 / SUPERPET ON ESP32-S3 (N16R8)
 * ============================================================================
 *  Hardware Connections:
 *    - VGA VSYNC / HSYNC : GPIO 1, 2 (68 ohm -> VGA Pins 14, 13)
 *    - VGA RGB222        : R=42/41, G=40/39, B=38/47 (330/680 ohm -> VGA 1,2,3)
 *    - USB Keyboard      : DevKitC-1 native 'USB' Type-C port via OTG adapter
 *    - Piezo Audio (CB2) : GPIO 9 -> Piezo Buzzer -> GND
 *    - User Port (VIA)   : PA0-PA7 on GPIO 5,6,7,15,16,17,18,8 | CA1 on GPIO 4
 *    - Cassette #1 (C2N) : Motor=10, Read=11, Write=12, Sense=13
 *    - 6551 ACIA Serial  : TX=14, RX=21 (3.3V TTL / MAX3232)
 *    - Activity LED      : GPIO 48 (Onboard RGB LED: Green=OK, Red=Busy/Err)
 * ============================================================================
 */

// ============================================================================
//  INCLUDES
// ============================================================================
#include <Arduino.h>
#include <LittleFS.h>
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_panel_ops.h"
#include "rom/cache.h"

#include "font_rom.h"
#include "pet_roms.h"
#include "pet_bus.h"
#include "cpu6502.h"
#include "cpu6809.h"
#include "usb_kbd.h"
#include "pet_monitor.h"
#include "vga_gfx.h"
#include "pet_vga.h"
#include "pet_web.h"
#include "pet_ui.h"

// ============================================================================
//  HARDWARE PIN DEFINITIONS
// ============================================================================
#define PIN_VSYNC     1   // VSYNC (68 ohm -> VGA Pin 14)
#define PIN_HSYNC     2   // HSYNC (68 ohm -> VGA Pin 13)
#define PIN_RED_MSB   42  // R1 (330 ohm -> VGA Pin 1)
#define PIN_RED_LSB   41  // R0 (680 ohm -> VGA Pin 1)
#define PIN_GREEN_MSB 40  // G1 (330 ohm -> VGA Pin 2)
#define PIN_GREEN_LSB 39  // G0 (680 ohm -> VGA Pin 2)
#define PIN_BLUE_MSB  38  // B1 (330 ohm -> VGA Pin 3)
#define PIN_BLUE_LSB  47  // B0 (680 ohm -> VGA Pin 3)

#ifndef LED_PIN
#define LED_PIN       48  // Onboard RGB LED (Commodore 2031 Drive Activity/Error)
#endif

// ============================================================================
//  CORE EMULATOR & DISPLAY GLOBALS
// ============================================================================
esp_lcd_panel_handle_t panel_handle = NULL;
uint16_t* frameBuffer = NULL;

CPU6502 cpu;
CPU6809 cpu6809;
volatile bool emuPaused = true;
volatile bool frameSyncReady = false;

volatile float diagCpuMhz = 0.0f;
volatile float diagVgaFps = 0.0f;
volatile uint32_t diagVgaFrames = 0;

// ============================================================================
//  ---- TELEMETRY & ACTIVITY LED ----
// ============================================================================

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

void updateDriveLed() {
  static uint8_t lastR = 255, lastG = 255, lastB = 255;
  uint8_t r = 0, g = 0, b = 0;

  bool isAccessing = (drive2031.busDevice == drive2031.deviceNum) &&
                     (drive2031.listening || drive2031.talking) &&
                     ((drive2031.secAddr & 0x0F) != 15);

  if (isAccessing) {
    r = 40; g = 0; b = 0;
  } else if (drive2031.hasError) {
    bool blinkOn = ((millis() / 160) & 1) == 0;
    r = blinkOn ? 40 : 0; g = 0; b = 0;
  } else {
    r = 0; g = 28; b = 0;
  }

  if (r != lastR || g != lastG || b != lastB) {
    lastR = r; lastG = g; lastB = b;
    rgbLedWrite(LED_PIN, r, g, b);
  }
}

// ============================================================================
//  ---- CORE 0 EMULATION TASK (6502 / 6809 + VIA + PHYSICAL C2N) ----
// ============================================================================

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
    bool diskBusy = ((drive2031.busDevice == drive2031.deviceNum) &&
                     (drive2031.listening || drive2031.talking) &&
                     ((drive2031.secAddr & 0x0F) != 15));
    if (diskBusy) lastDiskMs = nowMs;

    bool tapeBusy = (tapeMotorOn && digitalRead(PIN_TAPE_SENSE) == LOW);
    bool boostActive = !tapeBusy && ((turboMode == 2) || (turboMode == 1 && (diskBusy || (nowMs - lastDiskMs) < 50)));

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

        if (tapeMotorOn && physicalTapePulse) {
          physicalTapePulse = false;
          pia1.cra |= 0x80;
          if (pia1.cra & 0x01) {
            if (cpu6809Active) cpu6809.triggerIRQ();
            else cpu.triggerIRQ();
          }
        } else {
          physicalTapePulse = false;
        }

        if (via.t1c <= c) {
          via.ifr |= 0x40;
          if (via.acr & 0x40) via.t1c = via.t1l;
        } else {
          via.t1c -= c;
        }

        if (via.t2Armed && via.t2c < c) {
          via.ifr |= 0x20;
          via.t2Armed = false;
        }
        via.t2c -= c;

        if ((via.ifr & via.ier & 0x7F) != 0) {
          if (cpu6809Active) cpu6809.triggerIRQ();
          else cpu.triggerIRQ();
        }

        if (cyclesRun >= 14000) vblankActive = true;
      }

      if (emuPaused) break;

      if (!tapeMotorOn) {
        pia1.crb |= 0x80;
        if (pia1.crb & 0x01) {
          if (cpu6809Active) cpu6809.triggerIRQ();
          else cpu.triggerIRQ();
        }
      }

      if (boostActive && (micros() - burstStartUs) >= 12000) break;
    }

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
    while ((int32_t)(nextFrameTime - micros()) > 0) {}
  }
}

// ============================================================================
//  ---- SYSTEM INITIALIZATION (SETUP) ----
// ============================================================================

void setup() {
  Serial.begin(115200);
  delay(150);
  initUsbKeyboard();
  delay(150);

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS Mount Failed!");
  } else {
    if (!LittleFS.exists("/prg")) LittleFS.mkdir("/prg");
    if (!LittleFS.exists("/roms")) LittleFS.mkdir("/roms");
    loadWifiConfig();
    loadMenuConfig();
    refreshMenuFileCache();
  }

  gpio_reset_pin((gpio_num_t)PIN_VSYNC);
  gpio_reset_pin((gpio_num_t)PIN_HSYNC);
  gpio_reset_pin((gpio_num_t)PIN_RED_MSB);
  gpio_reset_pin((gpio_num_t)PIN_RED_LSB);
  gpio_reset_pin((gpio_num_t)PIN_GREEN_MSB);
  gpio_reset_pin((gpio_num_t)PIN_GREEN_LSB);
  gpio_reset_pin((gpio_num_t)PIN_BLUE_MSB);
  gpio_reset_pin((gpio_num_t)PIN_BLUE_LSB);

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

  for (int i = 0; i < 16; i++) panel_config.data_gpio_nums[i] = (gpio_num_t)-1;
  panel_config.data_gpio_nums[15] = (gpio_num_t)PIN_RED_MSB;
  panel_config.data_gpio_nums[14] = (gpio_num_t)PIN_RED_LSB;
  panel_config.data_gpio_nums[10] = (gpio_num_t)PIN_GREEN_MSB;
  panel_config.data_gpio_nums[9]  = (gpio_num_t)PIN_GREEN_LSB;
  panel_config.data_gpio_nums[4]  = (gpio_num_t)PIN_BLUE_MSB;
  panel_config.data_gpio_nums[3]  = (gpio_num_t)PIN_BLUE_LSB;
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
  applyColorTheme();
  cpu.reset();
  cpu6809.reset();
  petBooted = false;

  if (wifiModeSelect != 0) startWifiMode(wifiModeSelect);

  xTaskCreatePinnedToCore(cpuTask, "CPU6502", 4096, NULL, 2, NULL, 0);

  if (menuDirectBoot) {
    menuActive = false;
    emuPaused = false;
    screenDirty = true;
    if (prgSelectIdx > 0) pendingAutoRun = true;
  } else {
    menuActive = true;
    emuPaused = true;
    renderSystemMenu(true);
  }

  Serial.println("\r\nCommodore PET / SuperPET Standalone Computer Ready!");
  Serial.println("Supermon Serial Monitor Active (Type ? for commands)");
  supermon.printPrompt();
}

// ============================================================================
//  ---- MAIN CORE 1 LOOP (UI, WEB, HOTKEYS & VGA COMPOSITING) ----
// ============================================================================

void loop() {
  supermon.poll();
  updateDriveLed();
  updateDiagnosticsTelemetry();
  if (wifiPortalActive) server.handleClient();

  if (!emuPaused && (acia.cmd & 0x02) == 0 && Serial1.available() > 0) {
    if (cpu6809Active) cpu6809.triggerIRQ();
    else cpu.triggerIRQ();
  }

  if (!emuPaused && !petBooted) {
    if (cpu.totalCycles > 2200000 && sysRAM[0x28] == 0x01 && sysRAM[0x29] == 0x04) {
      petBooted = true;
    }
  }

  if (testCardToggleRequested) {
    testCardToggleRequested = false;
    menuLastKey = 0; menuLastChar = 0;
    testCardActive = !testCardActive;

    if (testCardActive) {
      emuPaused = true;
      renderVgaTestCard(20);
      Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
    } else if (helpActive) renderHelpScreen(true);
    else if (menuActive) renderSystemMenu(true);
    else {
      delay(80);
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }

  if (testCardActive) {
    if (menuLastKey == 0x29) {
      menuLastKey = 0; menuLastChar = 0;
      testCardToggleRequested = true;
    }
    delay(5);
    return;
  }

  if (themeCycleRequested) {
    themeCycleRequested = false;
    applyThemePreset(activeThemePreset + 1);
    if (menuActive) renderSystemMenu(true);
    else { fullRedrawNeeded = true; screenDirty = true; }
  }

  if (defaultsResetRequested) {
    defaultsResetRequested = false;
    menuLastKey = 0; menuLastChar = 0;
    emuPaused = true;
    delay(20);
    resetMenuToDefaults();
    if (menuActive) renderSystemMenu(true);
    else {
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
    return;
  }

  if (rebootRequested) {
    rebootRequested = false;
    pendingAutoRun = false;
    helpActive = false;
    menuLastKey = 0; menuLastChar = 0;
    emuPaused = true;
    delay(20);
    is80ColMode = menuModel80Col;
    isBorderlessMode = menuBorderless;
    pet_bus_reset();
    applyColorTheme();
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
      if (prgCount > 0 && curPrg.length() > 0) injectAndRunPRG(curPrg.c_str());
    }
  }

  if (helpToggleRequested) {
    helpToggleRequested = false;
    menuLastKey = 0; menuLastChar = 0;
    helpActive = !helpActive;
    if (helpActive) { emuPaused = true; renderHelpScreen(true); }
    else if (menuActive) renderSystemMenu(true);
    else {
      delay(120);
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
  }

  if (menuToggleRequested) {
    menuToggleRequested = false;
    menuLastKey = 0; menuLastChar = 0;
    helpActive = false;
    menuActive = !menuActive;
    if (menuActive) { emuPaused = true; renderSystemMenu(true); }
    else {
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
    handleMenuInput();
    delay(2);
    return;
  }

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

        if (doFull && !borderless) drawBorder(palette16[regBorder & 0x0F], borderX, borderY);

        uint16_t crtcStart = ((crtcRegs[12] & 0x03) << 8) | crtcRegs[13];
        if (col80) crtcStart <<= 1;

        int minDirtyY = 400;
        int maxDirtyY = -1;

        for (int row = 0; row < VGA_TEXT_ROWS; row++) {
          int rowBase = crtcStart + (row * activeCols);
          bool rowChanged = false;

          for (int col = 0; col < activeCols; col++) {
            int idx = (rowBase + col) & 0x07FF;
            if (!doFull && !doGfxOverlay && !cellDirty[idx]) continue;

            cellDirty[idx] = 0;
            rowChanged = true;

            drawCharComposite(col, row, charW, charH, borderX, borderY,
                              vram[idx], cram[idx], fontBank, mtuGfxEnabled);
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

        diagVgaFrames = diagVgaFrames + 1;
      } else {
        renderMtuGraphicsOnly();
        Cache_WriteBack_Addr((uint32_t)frameBuffer, 640 * 400 * sizeof(uint16_t));
        diagVgaFrames = diagVgaFrames + 1;
      }
    }
  }
  delay(1);
}
