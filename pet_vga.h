/*
 * ============================================================================
 *  COMMODORE PET VGA RENDERING & TEXT/GRAPHICS COMPOSITOR (640x400 RGB222)
 * ============================================================================
 *  Handles border rendering, 40/80-column scaled character blitting, MTU
 *  K-1008-6 composite graphics overlay, and ASCII-to-PETSCII translation.
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES
// ============================================================================
#include <Arduino.h>
#include "vga_gfx.h"

// ============================================================================
//  CONSTANTS & PALETTES
// ============================================================================
constexpr int VGA_TEXT_ROWS = 25;
constexpr uint16_t COLOR_MENU_DISABLED = rgb222(1, 1, 2); // Muted slate-blue for disabled rows

const uint16_t palette8[9] = {
  0x0000,  // 0: Black
  0x0100,  // 1: Blue    (Bit 8)
  0x0400,  // 2: Green   (Bit 10)
  0x0500,  // 3: Cyan    (Bits 10 + 8)
  0x8000,  // 4: Red     (Bit 15)
  0x8100,  // 5: Magenta (Bits 15 + 8)
  0x8400,  // 6: Yellow  (Bits 15 + 10)
  0x8500,  // 7: White   (Bits 15 + 10 + 8)
  0x0100   // 8: Grey / Disabled Option
};

// ============================================================================
//  EXTERNAL HARDWARE & VIDEO STATE
// ============================================================================
extern uint16_t* frameBuffer;
extern uint8_t charRAM[4][128][8];
extern uint8_t* expRAM64K;
extern volatile uint8_t regMtuCtrl;
extern volatile uint8_t defaultTextAttr;

// ============================================================================
//  FORWARD DECLARATIONS
// ============================================================================
void drawBorder(uint16_t color, int borderX, int borderY);
void drawCharScaled(int col, int row, int charW, int charH, int borderX, int borderY,
                    uint8_t ch, uint8_t attr, uint8_t fontBank, bool disabledRow = false);
void drawCharComposite(int col, int row, int charW, int charH, int borderX, int borderY,
                       uint8_t ch, uint8_t attr, uint8_t fontBank, bool compositeMtu);
void renderMtuGraphicsOnly();
uint8_t asciiToPetScreen(char c);
void menuPrint(int col, int row, const char* str, uint8_t attr, bool inverse = false);
void menuPrintLine(int row, const char* str, uint8_t attr, bool inverse = false, bool disabled = false);

// ============================================================================
//  ---- BORDER & SCALED CHARACTER RENDERING ----
// ============================================================================

inline void drawBorder(uint16_t color, int borderX, int borderY) {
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

inline void drawCharScaled(int col, int row, int charW, int charH, int borderX, int borderY,
                           uint8_t ch, uint8_t attr, uint8_t fontBank, bool disabledRow) {
  int startX = borderX + (col * charW);
  int startY = borderY + (row * charH);

  uint16_t fgColor = disabledRow ? COLOR_MENU_DISABLED : palette16[attr & 0x0F];
  uint16_t bgColor = palette16[(attr >> 4) & 0x0F];

  bool isInverse = (ch & 0x80) != 0;
  const uint8_t* glyph = charRAM[fontBank & 0x03][ch & 0x7F];

  int pxOff[9];
  for (int x = 0; x <= 8; x++) {
    pxOff[x] = startX + ((x * charW) / 8);
  }
  size_t rowBytes = (size_t)charW * sizeof(uint16_t);

  for (int y = 0; y < 8; y++) {
    uint8_t line = isInverse ? (uint8_t)(~glyph[y]) : glyph[y];
    int py0 = startY + ((y * charH) / 8);
    int py1 = startY + (((y + 1) * charH) / 8);

    uint16_t lineBuf[16];
    for (int x = 0; x < 8; x++) {
      uint16_t c = (line & (0x80 >> x)) ? fgColor : bgColor;
      for (int p = pxOff[x]; p < pxOff[x + 1]; p++) {
        lineBuf[p - startX] = c;
      }
    }
    for (int py = py0; py < py1; py++) {
      memcpy(&frameBuffer[py * 640 + startX], lineBuf, rowBytes);
    }
  }
}

// ============================================================================
//  ---- MTU K-1008-6 COMPOSITE & BITMAP GRAPHICS ----
// ============================================================================

inline void drawCharComposite(int col, int row, int charW, int charH, int borderX, int borderY,
                              uint8_t ch, uint8_t attr, uint8_t fontBank, bool compositeMtu) {
  int startX = borderX + (col * charW);
  int startY = borderY + (row * charH);

  uint16_t fgColor = palette16[attr & 0x0F];
  uint16_t bgColor = palette16[(attr >> 4) & 0x0F];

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

inline void renderMtuGraphicsOnly() {
  if (!expRAM64K) return;
  const bool gfxOn = (regMtuCtrl & 0x01) != 0;
  const bool invert = (regMtuCtrl & 0x04) != 0;
  const uint16_t fg = palette16[defaultTextAttr & 0x0F];
  const uint16_t bg = palette16[(defaultTextAttr >> 4) & 0x0F];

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
        dstRow0[px] = c;
        dstRow0[px + 1] = c;
        dstRow1[px] = c;
        dstRow1[px + 1] = c;
      }
    }
  }
}

// ============================================================================
//  ---- MENU TEXT & PETSCII SCREEN HELPERS ----
// ============================================================================

inline uint8_t asciiToPetScreen(char c) {
  if (c >= 'A' && c <= 'Z') return (uint8_t)(c - '@');
  if (c >= 'a' && c <= 'z') return (uint8_t)(c - '`');
  if (c == '[') return 0x1B;
  if (c == ']') return 0x1D;
  if (c == '_') return 0x64;  // PET bottom-row underline bar
  if (c == '|') return 0x5D;  // PET vertical bar
  if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) return 0x20;
  return (uint8_t)c;
}

inline void menuPrint(int col, int row, const char* str, uint8_t attr, bool inverse) {
  for (int i = 0; str[i] != '\0' && (col + i) < 40; i++) {
    uint8_t sc = asciiToPetScreen(str[i]);
    if (inverse) sc |= 0x80;
    drawCharScaled(col + i, row, 16, 16, 0, 0, sc, attr, 0);
  }
}

inline void menuPrintLine(int row, const char* str, uint8_t attr, bool inverse, bool disabled) {
  int len = 0;
  for (int c = 0; c < 40; c++) {
    uint8_t sc = 0x20;
    if (c >= 2 && str[len] != '\0') {
      sc = asciiToPetScreen(str[len++]);
    }
    if (inverse && c >= 2 && c < 38) sc |= 0x80;
    drawCharScaled(c, row, 16, 16, 0, 0, sc, attr, 0, disabled);
  }
}
