/*
 * ============================================================================
 *  PHYSICAL COMMODORE C2N / 1530 DATASETTE PORT INTERFACE
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & PHYSICAL C2N DATASETTE GPIO PINS (LEFT HEADER)
// ============================================================================
#include <Arduino.h>

#define PIN_TAPE_MOTOR 10  // Output -> High-side transistor switch (+5V/+6V to C2N Pin C/3)
#define PIN_TAPE_READ  11  // Input  <- 1.8k/3.3k divider from C2N Pin D/4 (READ)
#define PIN_TAPE_WRITE 12  // Output -> 100 ohm to C2N Pin E/5 (WRITE)
#define PIN_TAPE_SENSE 13  // Input  <- 1k resistor from C2N Pin F/6 (SENSE, INPUT_PULLUP)

volatile bool tapeMotorOn = false;
volatile bool physicalTapePulse = false;

void IRAM_ATTR onPhysicalTapeReadISR() {
  physicalTapePulse = true;
}

// ============================================================================
//  COMMODORE PET DATASETTE EMULATOR STRUCT (.TAP v0 / v1 IN PSRAM)
// ============================================================================
struct PetDatasette {
  static constexpr size_t MAX_TAP_RAM = 1048576;  // Up to 1 MB .TAP in PSRAM

  // --- Tape Transport & Buffer State ---
  uint8_t* tapBuf = nullptr;
  String activeTapPath = "";
  bool playing = false;
  bool recording = false;
  bool motorOn = false;
  uint8_t tapVersion = 1;
  uint32_t dataSize = 0;
  uint32_t dataPos = 0;
  int32_t cyclesUntilPulse = 0;
  uint32_t writeCycleAccum = 0;
  uint8_t lastWriteBit = 0;

  // ==========================================================================
  //  ---- BUFFER & FILE MANAGEMENT ----
  // ==========================================================================

  bool ensureBuffer() {
    if (!tapBuf) {
      tapBuf = (uint8_t*)ps_malloc(MAX_TAP_RAM);
      if (!tapBuf) tapBuf = (uint8_t*)malloc(MAX_TAP_RAM);
    }
    return tapBuf != nullptr;
  }

  bool isMounted() const {
    return activeTapPath.length() > 0 && tapBuf != nullptr && (dataSize > 0 || recording);
  }

  void eject() {
    if (recording) saveRecordedTap();
    activeTapPath = "";
    playing = false;
    recording = false;
    motorOn = false;
    dataSize = 0;
    dataPos = 0;
    cyclesUntilPulse = 0;
  }

  bool mountTap(const String& path) {
    eject();
    if (!ensureBuffer()) return false;

    File f = LittleFS.open(path, "r");
    if (!f || f.size() < 21) {
      if (f) f.close();
      return false;
    }

    uint8_t hdr[20];
    if (f.read(hdr, 20) != 20) {
      f.close();
      return false;
    }

    if (memcmp(hdr, "C64-TAPE-RAW", 12) != 0 && memcmp(hdr, "C16-TAPE-RAW", 12) != 0) {
      f.close();
      return false;
    }

    tapVersion = hdr[12];
    uint32_t avail = f.size() - 20;
    if (avail > MAX_TAP_RAM) avail = MAX_TAP_RAM;

    size_t bytesRead = f.read(tapBuf, avail);
    f.close();
    if (bytesRead == 0) return false;

    dataSize = (uint32_t)bytesRead;
    activeTapPath = path;
    dataPos = 0;
    playing = false;
    recording = false;
    cyclesUntilPulse = 0;

    Serial.printf("[TAPE] Loaded '%s' (%lu B, v%u, mach=%u, vid=%u)\r\n",
                  path.c_str(), (unsigned long)dataSize, tapVersion, hdr[13], hdr[14]);
    return true;
  }

  bool createNewTap(const String& path) {
    eject();
    if (!ensureBuffer()) return false;

    activeTapPath = path;
    tapVersion = 1;
    dataSize = 0;
    dataPos = 0;
    recording = true;
    playing = false;
    writeCycleAccum = 0;
    lastWriteBit = 0;
    return true;
  }

  void saveRecordedTap() {
    if (!recording || activeTapPath.length() == 0 || !tapBuf) return;
    File f = LittleFS.open(activeTapPath, "w");
    if (f) {
      uint8_t hdr[20] = { 0 };
      memcpy(hdr, "C64-TAPE-RAW", 12);
      hdr[12] = 1;
      hdr[16] = (uint8_t)(dataSize & 0xFF);
      hdr[17] = (uint8_t)((dataSize >> 8) & 0xFF);
      hdr[18] = (uint8_t)((dataSize >> 16) & 0xFF);
      hdr[19] = (uint8_t)((dataSize >> 24) & 0xFF);
      f.write(hdr, 20);
      if (dataSize > 0) f.write(tapBuf, dataSize);
      f.flush();
      f.close();
    }
  }

  // ==========================================================================
  //  ---- TRANSPORT CONTROLS (PLAY / STOP / REWIND) ----
  // ==========================================================================

  void pressPlay() {
    if (!isMounted()) return;
    if (recording) {
      saveRecordedTap();
      recording = false;
    }
    if (dataPos >= dataSize) {
      dataPos = 0;
      cyclesUntilPulse = 0;
    }
    playing = true;
    if (cyclesUntilPulse <= 0) fetchNextPulse(0);
  }

  void pressStop() {
    if (recording) {
      saveRecordedTap();
      recording = false;
    }
    playing = false;
  }

  void rewind() {
    if (!isMounted()) return;
    if (recording) {
      saveRecordedTap();
      recording = false;
    }
    dataPos = 0;
    cyclesUntilPulse = 0;
    if (playing) fetchNextPulse(0);
  }

  // ==========================================================================
  //  ---- CYCLE-ACCURATE PULSE DECODING & RECORDING ----
  // ==========================================================================

  inline bool fetchNextPulse(int32_t overshoot) {
    if (!tapBuf || dataPos >= dataSize) {
      playing = false;
      return false;
    }
    uint8_t b = tapBuf[dataPos++];
    uint32_t pulseCycles = 0;
    if (b == 0) {
      if (tapVersion >= 1 && (dataPos + 3) <= dataSize) {
        pulseCycles = (uint32_t)tapBuf[dataPos] |
                      ((uint32_t)tapBuf[dataPos + 1] << 8) |
                      ((uint32_t)tapBuf[dataPos + 2] << 16);
        dataPos += 3;
      } else {
        pulseCycles = 256UL * 8UL;
      }
    } else {
      pulseCycles = (uint32_t)b * 8UL;
    }
    if (pulseCycles < 8) pulseCycles = 8;
    cyclesUntilPulse = (int32_t)pulseCycles - overshoot;
    return true;
  }

  inline void onWriteBit(uint8_t bitVal) {
    if (!recording || !motorOn || !tapBuf) return;
    if (bitVal != lastWriteBit) {
      lastWriteBit = bitVal;
      if (bitVal == 0 && writeCycleAccum > 0) {
        uint32_t units = writeCycleAccum / 8UL;
        if (units > 0 && units <= 255 && dataSize + 1 <= MAX_TAP_RAM) {
          tapBuf[dataSize++] = (uint8_t)units;
        } else if (units > 255 && dataSize + 4 <= MAX_TAP_RAM) {
          tapBuf[dataSize++] = 0x00;
          tapBuf[dataSize++] = (uint8_t)(writeCycleAccum & 0xFF);
          tapBuf[dataSize++] = (uint8_t)((writeCycleAccum >> 8) & 0xFF);
          tapBuf[dataSize++] = (uint8_t)((writeCycleAccum >> 16) & 0xFF);
        }
        writeCycleAccum = 0;
      }
    }
  }

  inline bool tick(uint8_t cycles) {
    if (!motorOn) return false;

    if (recording) {
      writeCycleAccum += cycles;
      return false;
    }

    if (!playing) return false;

    cyclesUntilPulse -= (int32_t)cycles;
    if (cyclesUntilPulse > 0) return false;

    int32_t overshoot = -cyclesUntilPulse;
    fetchNextPulse(overshoot);
    return true;
  }
};

extern PetDatasette tape1;

