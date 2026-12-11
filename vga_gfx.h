/*
 * ============================================================================
 *  VGA RGB222 PALETTE, 2D GRAPHICS PRIMITIVES & CALIBRATION TEST CARD
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES, SCREEN DIMENSIONS & RGB222 COLOR PALETTE
// ============================================================================
#include <Arduino.h>

extern uint16_t* frameBuffer;

constexpr int VGA_SCREEN_W = 640;
constexpr int VGA_SCREEN_H = 400;

constexpr uint16_t rgb222(uint8_t r, uint8_t g, uint8_t b) {
  return (((r & 0x02) ? 0x8000 : 0) | ((r & 0x01) ? 0x4000 : 0) |
          ((g & 0x02) ? 0x0400 : 0) | ((g & 0x01) ? 0x0200 : 0) |
          ((b & 0x02) ? 0x0010 : 0) | ((b & 0x01) ? 0x0008 : 0));
}

inline uint16_t colorFromIndex64(uint8_t idx) {
  uint8_t r = (idx >> 4) & 0x03;
  uint8_t g = (idx >> 2) & 0x03;
  uint8_t b = idx & 0x03;
  return rgb222(r, g, b);
}

static const uint16_t palette16[16] = {
  rgb222(0, 0, 0), //  0: Black
  rgb222(3, 3, 3), //  1: White
  rgb222(2, 0, 0), //  2: Red
  rgb222(1, 3, 3), //  3: Cyan
  rgb222(2, 0, 2), //  4: Purple / Magenta
  rgb222(0, 2, 0), //  5: Green
  rgb222(0, 0, 2), //  6: Blue (Dark C64 Blue)
  rgb222(3, 3, 0), //  7: Yellow
  rgb222(3, 1, 0), //  8: Orange
  rgb222(1, 1, 0), //  9: Brown / Dark Olive
  rgb222(3, 1, 1), // 10: Light Red / Pink
  rgb222(1, 1, 1), // 11: Dark Grey
  rgb222(2, 2, 2), // 12: Medium Grey
  rgb222(1, 3, 1), // 13: Light Green
  rgb222(1, 1, 3), // 14: Light Blue (C64 Border)
  rgb222(2, 3, 2)  // 15: Light Grey
};

// ============================================================================
//  ---- 2D GRAPHICS PRIMITIVES ----
// ============================================================================

inline void setPixel(int x, int y, uint16_t color) {
  if (frameBuffer && x >= 0 && x < VGA_SCREEN_W && y >= 0 && y < VGA_SCREEN_H) {
    frameBuffer[y * VGA_SCREEN_W + x] = color;
  }
}

inline void fillRect(int x0, int y0, int w, int h, uint16_t color) {
  for (int y = y0; y < y0 + h; y++) {
    for (int x = x0; x < x0 + w; x++) {
      setPixel(x, y, color);
    }
  }
}

inline void drawLine(int x0, int y0, int x1, int y1, uint16_t color) {
  int dx = abs(x1 - x0);
  int sx = (x0 < x1) ? 1 : -1;
  int dy = -abs(y1 - y0);
  int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;

  while (true) {
    setPixel(x0, y0, color);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

inline void drawCircle(int cx, int cy, int r, uint16_t color) {
  int x = r;
  int y = 0;
  int err = 0;

  while (x >= y) {
    setPixel(cx + x, cy + y, color);
    setPixel(cx + y, cy + x, color);
    setPixel(cx - y, cy + x, color);
    setPixel(cx - x, cy + y, color);
    setPixel(cx - x, cy - y, color);
    setPixel(cx - y, cy - x, color);
    setPixel(cx + y, cy - x, color);
    setPixel(cx + x, cy - y, color);

    y += 1;
    err += 1 + 2 * y;
    if (2 * (err - x) + 1 > 0) {
      x -= 1;
      err += 1 - 2 * x;
    }
  }
}

inline void fillEllipse(int cx, int cy, int rx, int ry, uint16_t color) {
  for (int y = -ry; y <= ry; y++) {
    for (int x = -rx; x <= rx; x++) {
      long lhs = (long)(x * x) * (ry * ry) + (long)(y * y) * (rx * rx);
      long rhs = (long)(rx * rx) * (ry * ry);
      if (lhs <= rhs) {
        setPixel(cx + x, cy + y, color);
      }
    }
  }
}

inline void drawAspectRing(int cx, int cy, int rInnerY, int rOuterY, uint16_t color) {
  int rOuterX = (rOuterY * 6) / 5;
  long outSq = (long)rOuterY * rOuterY;
  long inSq  = (long)rInnerY * rInnerY;

  for (int dy = -rOuterY; dy <= rOuterY; dy++) {
    for (int dx = -rOuterX; dx <= rOuterX; dx++) {
      int nx = (dx * 5) / 6;
      long distSq = (long)nx * nx + (long)dy * dy;
      if (distSq <= outSq && distSq >= inSq) {
        setPixel(cx + dx, cy + dy, color);
      }
    }
  }
}

// ============================================================================
//  ---- VGA RGB222 CALIBRATION TEST CARD (F2) ----
// ============================================================================

inline void drawGradientBorder(int borderThickness) {
  for (int y = 0; y < VGA_SCREEN_H; y++) {
    for (int x = 0; x < VGA_SCREEN_W; x++) {
      bool inTop    = (y < borderThickness);
      bool inBottom = (y >= VGA_SCREEN_H - borderThickness);
      bool inLeft   = (x < borderThickness);
      bool inRight  = (x >= VGA_SCREEN_W - borderThickness);

      if (inTop || inBottom || inLeft || inRight) {
        int perimPos = 0;
        if (inTop) {
          perimPos = (x * 64) / VGA_SCREEN_W;
        } else if (inRight) {
          perimPos = ((y * 64) / VGA_SCREEN_H + 16) & 0x3F;
        } else if (inBottom) {
          perimPos = (((VGA_SCREEN_W - 1 - x) * 64) / VGA_SCREEN_W + 32) & 0x3F;
        } else {
          perimPos = (((VGA_SCREEN_H - 1 - y) * 64) / VGA_SCREEN_H + 48) & 0x3F;
        }
        setPixel(x, y, colorFromIndex64((uint8_t)perimPos));
      }
    }
  }
}

inline void drawGeometricTestPattern(int borderThickness) {
  const uint16_t colBlack    = rgb222(0, 0, 0);
  const uint16_t colDarkGrey = rgb222(1, 1, 1);
  const uint16_t colMedGrey  = rgb222(2, 2, 2);
  const uint16_t colWhite    = rgb222(3, 3, 3);

  const int cx = VGA_SCREEN_W / 2;
  const int cy = VGA_SCREEN_H / 2;

  int innerL = borderThickness;
  int innerR = VGA_SCREEN_W - borderThickness - 1;
  int innerT = borderThickness;
  int innerB = VGA_SCREEN_H - borderThickness - 1;

  fillRect(innerL, innerT, innerR - innerL + 1, innerB - innerT + 1, colMedGrey);

  for (int gx = innerL; gx <= innerR; gx += 37) {
    drawLine(gx, innerT, gx, innerB, colWhite);
  }
  for (int gy = innerT; gy <= innerB; gy += 35) {
    drawLine(innerL, gy, innerR, gy, colWhite);
  }

  int cornerOffsets[4][2] = {
    {innerL + 55, innerT + 48},
    {innerR - 55, innerT + 48},
    {innerL + 55, innerB - 48},
    {innerR - 55, innerB - 48}
  };

  for (int i = 0; i < 4; i++) {
    int bx = cornerOffsets[i][0];
    int by = cornerOffsets[i][1];
    fillEllipse(bx, by, 36, 30, colBlack);
    fillEllipse(bx, by, 26, 22, colWhite);
    fillEllipse(bx, by, 16, 13, colBlack);
    fillEllipse(bx, by, 6,  5,  colWhite);
  }

  fillEllipse(cx, cy, 186, 155, colWhite);
  fillEllipse(cx, cy, 180, 150, colBlack);
  fillEllipse(cx, cy, 168, 140, colMedGrey);

  for (int i = -6; i <= 6; i++) {
    uint16_t wedgeCol = (i % 2 == 0) ? colBlack : colWhite;
    drawLine(cx + i, cy - 138, cx + (i * 3), cy - 75, wedgeCol);
    drawLine(cx + i, cy + 138, cx + (i * 3), cy + 75, wedgeCol);
    drawLine(cx - 165, cy + i, cx - 90, cy + (i * 2), wedgeCol);
    drawLine(cx + 165, cy + i, cx + 90, cy + (i * 2), wedgeCol);
  }

  uint16_t graySteps[4] = {colBlack, colDarkGrey, colMedGrey, colWhite};
  for (int s = 0; s < 4; s++) {
    int barY = cy - 48 + (s * 24);
    for (int y = barY; y < barY + 22; y++) {
      for (int x = cx - 125; x < cx - 85; x++) setPixel(x, y, graySteps[s]);
      for (int x = cx + 85;  x < cx + 125; x++) setPixel(x, y, graySteps[s]);
    }
  }

  fillEllipse(cx, cy, 66, 55, colWhite);
  fillEllipse(cx, cy, 60, 50, colDarkGrey);
  drawLine(cx - 54, cy, cx + 54, cy, colWhite);
  drawLine(cx, cy - 45, cx, cy + 45, colWhite);
  drawAspectRing(cx, cy, 24, 26, colWhite);
  fillEllipse(cx, cy, 6, 5, colBlack);
}

inline void renderVgaTestCard(int borderThickness = 20) {
  drawGradientBorder(borderThickness);
  drawGeometricTestPattern(borderThickness);
}

