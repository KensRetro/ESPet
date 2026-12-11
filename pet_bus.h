/*
 * ============================================================================
 *  COMMODORE PET / SUPERPET SYSTEM BUS, MEMORY MAP & I/O CHIP EMULATION
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & EXTERNAL ROMS
// ============================================================================
#include <Arduino.h>
#include <LittleFS.h>
#include "cpu6502.h"
#include "cpu6809.h"
#include "pet_ieee2031.h"
#include "superpet_roms.h"
#include "pet_tape.h"

extern const uint8_t pet_rom_basic4[12288] PROGMEM;  // $B000 - $DFFF (12 KB)
extern const uint8_t pet_rom_edit40[2048] PROGMEM;   // $E000 - $E7FF (2 KB: 4032)
extern const uint8_t pet_rom_edit80[2048] PROGMEM;   // $E000 - $E7FF (2 KB: 8032)
extern const uint8_t pet_rom_kernal[4096] PROGMEM;   // $F000 - $FFFF (4 KB: 901465-22)

// ============================================================================
//  USER PORT & SERIAL GPIO PIN DEFINITIONS
// ============================================================================
#define PIN_USER_CA1 4                                              // User Port Pin B (CA1 Input Handshake)
const uint8_t USER_PORT_PINS[8] = { 5, 6, 7, 15, 16, 17, 18, 8 };   // User Port Pins C..L (PA0 - PA7)
#define PIN_AUDIO_CB2 9                                             // User Port Pin M (CB2 Sound / Line-Out)
#define PIN_ACIA_TX 14                                              // 6551 ACIA Serial TX (3.3V TTL / MAX3232 T1IN)
#define PIN_ACIA_RX 21                                              // 6551 ACIA Serial RX (3.3V TTL / MAX3232 R1OUT)

// ============================================================================
//  CUSTOM EXTENSION REGISTERS ($E8B0 - $E8B2) & HARDWARE MODELS
// ============================================================================
#define REG_BORDER_ADDR    0xE8B0  // 59568: Bits 0-3: Border Color (0-15)
#define REG_MODE_ADDR      0xE8B1  // 59569: Bit 0: 0=40-Col, 1=80-Col | Bit 1: 0=Border, 1=Borderless
#define REG_CHAR_CTRL_ADDR 0xE8B2  // 59570: Bits 0-1: Bank (0-3) | Bit 2: Lock Bank | Bit 3: Map $8C00-$8FFF

enum PetHardwareModel {
  MODEL_PET_4032 = 0,
  MODEL_PET_8032 = 1,
  MODEL_PET_8096 = 2,
  MODEL_SUPERPET = 3
};

// ============================================================================
//  SHARED SYSTEM MEMORY & REGISTER STATE
// ============================================================================
uint8_t sysRAM[32768];           // $0000 - $7FFF: 32 KB Base RAM
uint8_t* expRAM64K = nullptr;    // 64 KB PSRAM for PET 8096 / SuperPET / MTU K-1008-6 (8 KB)
uint8_t* superRom24K = nullptr;  // Optional PSRAM override for custom SuperPET ROMs

uint8_t optROM9[4096];  // $9000 - $9FFF: Loadable Option ROM Socket 1
uint8_t optROMA[4096];  // $A000 - $AFFF: Loadable Option ROM Socket 2
bool optROM9Loaded = false;
bool optROMLoadedA = false;
bool superRomLoaded = true;
bool superRomCustom = false;

volatile uint8_t hardwareModel = MODEL_PET_4032;
volatile bool mtuGfxEnabled = false;
volatile uint8_t regMtuCtrl = 0x02;    // $BFFF write-only: Bit0=Gfx, Bit1=Text, Bit2=Invert
volatile uint8_t reg8096Ctrl = 0x00;   // $FFF0 write-only: 8096 expansion RAM control
volatile uint8_t regSuperBank = 0x00;  // $EFFC: SuperPET 64KB RAM bank (bits 0-3) + WP (bit 4)
volatile uint8_t regSuperCtrl = 0x01;  // $EFFE: Bit0 (1=6502, 0=6809), Bit1 (1=RAM R/W enable)
volatile bool cpu6809Active = false;

volatile uint8_t vram[2048];  // $8000 - $87FF: Character Screen RAM
volatile uint8_t cram[2048];  // $8800 - $8FFF: Color Attribute RAM ([BG:4][FG:4])
volatile uint8_t regBorder = 2;
volatile bool is80ColMode = false;
volatile bool isBorderlessMode = false;
volatile uint8_t defaultBorderCol = 0;
volatile uint8_t defaultTextAttr = 0x02;

volatile uint8_t activeFontBank = 0;
volatile bool screenDirty = true;
volatile uint8_t cellDirty[2048];
volatile bool fullRedrawNeeded = true;
volatile bool gfxDirty = false;
volatile bool vblankActive = false;

volatile uint8_t kbdMatrix[10] = {
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};

extern CPU6502 cpu;
extern CPU6809 cpu6809;
extern volatile bool emuPaused;
extern bool menuColorMode;

// ============================================================================
//  ---- PROGRAMMABLE & LOADABLE CHARACTER RAM (4 BANKS x 128 CHARS) ----
// ============================================================================
// Bank 0: PET Graphics/Uppercase | Bank 1: PET Business/Lowercase
// Bank 2: SuperPET APL           | Bank 3: Custom Loaded .CHR / User RAM
uint8_t charRAM[4][128][8];
volatile uint8_t regCharCtrl = 0x00;
bool customChrLoaded = false;

inline void initCharacterSets() {
  if (!customChrLoaded) {
    memcpy_P(charRAM, superpet_font_rom, 4096);
  } else {
    memcpy_P(charRAM, superpet_font_rom, 3072);
  }
}

inline bool loadCharacterSetFile(const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 1024) {
    if (f) f.close();
    return false;
  }
  size_t sz = f.size();
  if (sz >= 4096) {
    f.read((uint8_t*)charRAM, 4096);
    activeFontBank = is80ColMode ? 1 : 0;
    regCharCtrl = 0x00;
  } else {
    f.read((uint8_t*)charRAM, 1024);
    if (sz >= 2048) {
      f.read((uint8_t*)charRAM, 1024);
    }
    activeFontBank = 3;
    regCharCtrl = 0x07;  // Bank 3 + Bank Lock ON
  }
  f.close();
  customChrLoaded = true;
  fullRedrawNeeded = true;
  screenDirty = true;
  return true;
}

inline void unloadCustomCharacterSet() {
  customChrLoaded = false;
  regCharCtrl = 0x00;
  activeFontBank = is80ColMode ? 1 : 0;
  initCharacterSets();
  fullRedrawNeeded = true;
  screenDirty = true;
}
// ============================================================================
//  ---- I/O CHIPS: 6551 ACIA, 6702 DONGLE, PIA1/PIA2, 6522 VIA & CRTC ----
// ============================================================================

struct ACIA6551 {
  uint8_t rxData = 0x00;
  uint8_t status = 0x10;
  uint8_t cmd = 0x00;
  uint8_t ctrl = 0x00;
  uint32_t baud = 9600;

  void setBaudFromCtrl(uint8_t c) {
    static const uint32_t baudTable[16] = {
      115200, 50, 75, 110, 135, 150, 300, 600,
      1200, 1800, 2400, 3600, 4800, 7200, 9600, 19200
    };
    uint32_t newBaud = baudTable[c & 0x0F];
    if (newBaud != baud) {
      baud = newBaud;
      Serial1.updateBaudRate(baud);
    }
  }

  void reset() {
    status = 0x10;
    cmd = 0x00;
    ctrl = 0x00;
  }

  uint8_t read(uint8_t reg) {
    switch (reg & 0x03) {
      case 0:
        if (Serial1.available() > 0) rxData = (uint8_t)Serial1.read();
        status &= ~0x88;
        return rxData;
      case 1: {
        uint8_t st = 0x10;
        if (Serial1.available() > 0) {
          st |= 0x08;
          if ((cmd & 0x02) == 0) st |= 0x80;
        }
        status = st;
        return st;
      }
      case 2: return cmd;
      case 3: return ctrl;
    }
    return 0xFF;
  }

  void write(uint8_t reg, uint8_t val) {
    switch (reg & 0x03) {
      case 0:
        Serial1.write(val);
        if (cmd & 0x10) rxData = val;
        break;
      case 1:
        cmd &= 0xE0;
        status &= ~0x04;
        break;
      case 2: cmd = val; break;
      case 3:
        ctrl = val;
        setBaudFromCtrl(val);
        break;
    }
  }
} acia;

struct Dongle6702 {
  static constexpr uint8_t DONGLE_MAGIC = 0xD6;
  static constexpr int leftmost[8] = {
    1 << (6 - 1), 1 << (3 - 1), 1 << (7 - 1), 1 << (8 - 1),
    1 << (1 - 1), 1 << (3 - 1), 1 << (5 - 1), 1 << (2 - 1)
  };

  uint8_t val = DONGLE_MAGIC;
  uint8_t prevodd = 1;
  uint8_t wantodd = 0;
  int shift[8];

  void reset() {
    for (int i = 0; i < 8; i++) {
      shift[i] = ((1 << i) & (DONGLE_MAGIC | 1)) ? leftmost[i] : 0;
    }
    val = DONGLE_MAGIC;
    prevodd = 1;
    wantodd = 0;
  }

  uint8_t read(uint16_t addr) {
    (void)addr;
    return val;
  }

  void write(uint16_t addr, uint8_t input) {
    (void)addr;
    if ((input & 1) == wantodd) {
      if (wantodd) {
        int v = val;
        int changed = prevodd ^ input;
        int mask = 0x80;
        for (int i = 7; i >= 0; i--, mask >>= 1) {
          if (changed & mask) shift[i] ^= leftmost[i];
          if (shift[i] & 1) {
            v ^= mask;
            shift[i] |= leftmost[i] << 1;
          }
          shift[i] >>= 1;
        }
        prevodd = input;
        val = (uint8_t)v;
      }
      wantodd ^= 1;
    }
  }
} dongle6702;

struct PIA1 {
  uint8_t ora = 0, ddra = 0, cra = 0;
  uint8_t orb = 0, ddrb = 0, crb = 0;
} pia1;

struct PIA2 {
  uint8_t ora = 0, ddra = 0, cra = 0;
  uint8_t orb = 0, ddrb = 0, crb = 0;
} pia2;

struct VIA6522 {
  uint8_t orb = 0xFF, ora = 0x00;
  uint8_t ddrb = 0x00, ddra = 0x00;
  uint16_t t1c = 0xFFFF, t1l = 0xFFFF;
  uint16_t t2c = 0xFFFF;
  uint8_t t2l_lo = 0xFF;
  bool t2Armed = false;
  uint8_t sr = 0, acr = 0, pcr = 0x0C, ifr = 0, ier = 0;
  uint32_t currentToneHz = 0;
} via;

Commodore2031 drive2031;

uint8_t crtcReg = 0;
uint8_t crtcRegs[18] = { 0 };

inline uint8_t countSrCycles(uint8_t sr) {
  if (sr == 0x00 || sr == 0xFF) return 0;
  uint8_t transitions = 0;
  for (int i = 0; i < 8; i++) {
    uint8_t b0 = (sr >> i) & 1;
    uint8_t b1 = (sr >> ((i + 1) & 7)) & 1;
    if (b0 != b1) transitions++;
  }
  return transitions >> 1;
}

inline void updateViaHardwareAudio() {
  uint8_t srMode = (via.acr >> 2) & 0x07;
  uint8_t cyclesPerByte = countSrCycles(via.sr);

  if (srMode == 0x04 && cyclesPerByte > 0) {
    uint32_t periodTicks = (uint32_t)via.t2l_lo + 2;
    uint32_t freqHz = (1000000UL * cyclesPerByte) / (8UL * periodTicks);
    if (freqHz < 20) freqHz = 20;
    if (freqHz > 20000) freqHz = 20000;

    if (via.currentToneHz != freqHz) {
      via.currentToneHz = freqHz;
      ledcWriteTone(PIN_AUDIO_CB2, freqHz);
    }
  } else if (via.currentToneHz != 0) {
    via.currentToneHz = 0;
    ledcWriteTone(PIN_AUDIO_CB2, 0);
    digitalWrite(PIN_AUDIO_CB2, LOW);
  }
}

inline void updateUserPortHardware() {
  for (int bit = 0; bit < 8; bit++) {
    if (via.ddra & (1 << bit)) {
      pinMode(USER_PORT_PINS[bit], OUTPUT);
      digitalWrite(USER_PORT_PINS[bit], (via.ora & (1 << bit)) ? HIGH : LOW);
    } else {
      pinMode(USER_PORT_PINS[bit], INPUT_PULLUP);
    }
  }
}

inline uint8_t readUserPortHardware() {
  uint8_t val = 0x00;
  for (int bit = 0; bit < 8; bit++) {
    if (via.ddra & (1 << bit)) {
      if (via.ora & (1 << bit)) val |= (1 << bit);
    } else if (digitalRead(USER_PORT_PINS[bit]) == HIGH) {
      val |= (1 << bit);
    }
  }
  return val;
}

inline void syncIeee2031Bus() {
  bool petATN = (via.orb & 0x04) == 0;
  bool petNRFD = ((via.orb & 0x02) == 0) || (((pia1.cra >> 3) & 0x07) == 0x06);
  bool petNDAC = (((pia2.cra >> 3) & 0x07) != 0x06);
  bool petDAV = (((pia2.crb >> 3) & 0x07) == 0x06);
  uint8_t petData = (uint8_t)(~pia2.orb);
  drive2031.updateBus(petATN, petDAV, petNRFD, petNDAC, petData);
}
// ============================================================================
//  ---- OPTION ROMS, PRG/TAP INJECTION & BASIC 4.0 TOKENIZER ----
// ============================================================================

inline void ensureExpansionPSRAM() {
  if (!expRAM64K) {
    expRAM64K = (uint8_t*)ps_malloc(65536);
    if (!expRAM64K) expRAM64K = (uint8_t*)malloc(65536);
    if (expRAM64K) memset(expRAM64K, 0, 65536);
  }
  if (!superRom24K) {
    superRom24K = (uint8_t*)ps_malloc(24576);
    if (!superRom24K) superRom24K = (uint8_t*)malloc(24576);
    if (superRom24K) memset(superRom24K, 0xFF, 24576);
  }
}

inline bool loadOptionROM(uint8_t slot, const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  if (slot == 9) {
    memset(optROM9, 0xFF, 4096);
    f.read(optROM9, 4096);
    optROM9Loaded = true;
  } else if (slot == 0xA) {
    memset(optROMA, 0xFF, 4096);
    f.read(optROMA, 4096);
    optROMLoadedA = true;
  }
  f.close();
  return true;
}

inline void unloadOptionROM(uint8_t slot) {
  if (slot == 9) optROM9Loaded = false;
  if (slot == 0xA) optROMLoadedA = false;
}

inline bool loadSuperPetROM(const char* path) {
  ensureExpansionPSRAM();
  if (!superRom24K) return false;
  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 4096) {
    if (f) f.close();
    return false;
  }
  memset(superRom24K, 0xFF, 24576);
  size_t sz = f.size();
  if (sz >= 32768) {
    f.seek(8192);
    f.read(superRom24K, 24576);
  } else if (sz >= 28672) {
    if (expRAM64K) f.read(expRAM64K, 4096);
    else f.seek(4096);
    f.read(superRom24K, 24576);
  } else {
    f.read(superRom24K + (24576 - sz), sz);
  }
  f.close();
  superRomCustom = true;
  superRomLoaded = true;
  return true;
}

inline void unloadSuperPetROM() {
  superRomCustom = false;
  superRomLoaded = true;
}

inline void finalizeBasicPointers(uint16_t loadAddr, uint16_t endPtr) {
  if (loadAddr == 0x0401) {
    sysRAM[0x28] = 0x01; sysRAM[0x29] = 0x04;
    sysRAM[0x2A] = endPtr & 0xFF; sysRAM[0x2B] = endPtr >> 8;
    sysRAM[0x2C] = endPtr & 0xFF; sysRAM[0x2D] = endPtr >> 8;
    sysRAM[0x2E] = endPtr & 0xFF; sysRAM[0x2F] = endPtr >> 8;
    sysRAM[0x30] = 0x00; sysRAM[0x31] = 0x80;
    sysRAM[0x32] = 0x00; sysRAM[0x33] = 0x80;
    sysRAM[0x3E] = 0x00; sysRAM[0x3F] = 0x04;
  }
}

inline bool injectPRG(const char* path) {
  if (strncmp(path, "D64:", 4) == 0) {
    if (!drive2031.d64ReadPrg(String(path + 4), true) || drive2031.prgMemLen < 3) return false;
    bool wasPaused = emuPaused;
    emuPaused = true;
    delay(20);
    uint16_t loadAddr = drive2031.prgMemBuf[0] | (drive2031.prgMemBuf[1] << 8);
    uint16_t ptr = loadAddr;
    for (size_t i = 2; i < drive2031.prgMemLen && ptr < 0x8000; i++) sysRAM[ptr++] = drive2031.prgMemBuf[i];
    finalizeBasicPointers(loadAddr, ptr);
    drive2031.isMemPrg = false;
    emuPaused = wasPaused;
    return true;
  }

  String upperPath = String(path);
  upperPath.toUpperCase();
  if (upperPath.endsWith(".TAP")) {
    if (!drive2031.ensurePrgBuf() ||
        !decodeTapFileToPrg(String(path), drive2031.prgMemBuf, Commodore2031::PRG_BUF_SIZE, drive2031.prgMemLen) ||
        drive2031.prgMemLen < 3) {
      return false;
    }
    bool wasPaused = emuPaused;
    emuPaused = true;
    delay(20);
    uint16_t loadAddr = drive2031.prgMemBuf[0] | (drive2031.prgMemBuf[1] << 8);
    uint16_t ptr = loadAddr;
    for (size_t i = 2; i < drive2031.prgMemLen && ptr < 0x8000; i++) sysRAM[ptr++] = drive2031.prgMemBuf[i];
    finalizeBasicPointers(loadAddr, ptr);
    drive2031.isMemPrg = false;
    emuPaused = wasPaused;
    return true;
  }

  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 3) {
    if (f) f.close();
    return false;
  }
  bool wasPaused = emuPaused;
  emuPaused = true;
  delay(20);
  uint16_t loadAddr = f.read() | (f.read() << 8);
  uint16_t ptr = loadAddr;
  while (f.available() && ptr < 0x8000) sysRAM[ptr++] = f.read();
  f.close();
  finalizeBasicPointers(loadAddr, ptr);
  emuPaused = wasPaused;
  return true;
}

inline bool injectAndRunPRG(const char* path) {
  if (!injectPRG(path)) return false;
  bool wasPaused = emuPaused;
  emuPaused = true;
  delay(20);
  for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
  const char* runCmd = "RUN\r";
  for (int i = 0; i < 4; i++) sysRAM[0x026F + i] = (uint8_t)runCmd[i];
  sysRAM[0x009E] = 4;
  emuPaused = wasPaused;
  return true;
}

inline String detokenizeBasicPrg(const uint8_t* buf, size_t len) {
  if (!buf || len < 4) return "File too short to be a valid .PRG";

  uint16_t loadAddr = buf[0] | ((uint16_t)buf[1] << 8);
  if (loadAddr != 0x0401) {
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "Machine-Language / Non-BASIC PRG (Load Address: $%04X, %u bytes)",
             loadAddr, (unsigned)(len - 2));
    return String(hdr);
  }

  static const char* const tokens[] = {
    "END", "FOR", "NEXT", "DATA", "INPUT#", "INPUT", "DIM", "READ", "LET", "GOTO",
    "RUN", "IF", "RESTORE", "GOSUB", "RETURN", "REM", "STOP", "ON", "WAIT", "LOAD",
    "SAVE", "VERIFY", "DEF", "POKE", "PRINT#", "PRINT", "CONT", "LIST", "CLR", "CMD",
    "SYS", "OPEN", "CLOSE", "GET", "NEW", "TAB(", "TO", "FN", "SPC(", "THEN",
    "NOT", "STEP", "+", "-", "*", "/", "^", "AND", "OR", ">",
    "=", "<", "SGN", "INT", "ABS", "USR", "FRES", "POS", "SQR", "RND",
    "LOG", "EXP", "COS", "SIN", "TAN", "ATN", "PEEK", "LEN", "STR$", "VAL",
    "ASC", "CHR$", "LEFT$", "RIGHT$", "MID$", "GO", "CONCAT", "DOPEN", "DCLOSE", "RECORD",
    "HEADER", "COLLECT", "BACKUP", "COPY", "APPEND", "DSAVE", "DLOAD", "CATALOG", "RENAME", "SCRATCH",
    "DIRECTORY"
  };
  const int numTokens = sizeof(tokens) / sizeof(tokens[0]);

  String out = "";
  out.reserve(len * 2);
  size_t p = 2;

  while (p + 4 <= len) {
    uint16_t nextLink = buf[p] | ((uint16_t)buf[p + 1] << 8);
    if (nextLink == 0x0000) break;

    uint16_t lineNum = buf[p + 2] | ((uint16_t)buf[p + 3] << 8);
    p += 4;

    out += String(lineNum) + " ";
    bool inQuotes = false;

    while (p < len && buf[p] != 0x00) {
      uint8_t b = buf[p++];
      if (b == '"') {
        inQuotes = !inQuotes;
        out += '"';
      } else if (!inQuotes && b >= 0x80 && (b - 0x80) < numTokens) {
        out += tokens[b - 0x80];
      } else if (b >= 0x20 && b <= 0x7E) {
        out += (char)b;
      } else {
        char esc[8];
        snprintf(esc, sizeof(esc), "{%02X}", b);
        out += esc;
      }
    }
    if (p < len && buf[p] == 0x00) p++;
    out += "\n";
  }

  return (out.length() > 0) ? out : "Empty BASIC program";
}

inline bool saveBasicTextAsPrg(const String& rawName, const String& basicText, String* errOut = nullptr) {
  if (!drive2031.ensurePrgBuf()) {
    if (errOut) *errOut = "Out of PSRAM/heap memory";
    return false;
  }

  static const char* const tokens[] = {
    "END", "FOR", "NEXT", "DATA", "INPUT#", "INPUT", "DIM", "READ", "LET", "GOTO",
    "RUN", "IF", "RESTORE", "GOSUB", "RETURN", "REM", "STOP", "ON", "WAIT", "LOAD",
    "SAVE", "VERIFY", "DEF", "POKE", "PRINT#", "PRINT", "CONT", "LIST", "CLR", "CMD",
    "SYS", "OPEN", "CLOSE", "GET", "NEW", "TAB(", "TO", "FN", "SPC(", "THEN",
    "NOT", "STEP", "+", "-", "*", "/", "^", "AND", "OR", ">",
    "=", "<", "SGN", "INT", "ABS", "USR", "FRES", "POS", "SQR", "RND",
    "LOG", "EXP", "COS", "SIN", "TAN", "ATN", "PEEK", "LEN", "STR$", "VAL",
    "ASC", "CHR$", "LEFT$", "RIGHT$", "MID$", "GO", "CONCAT", "DOPEN", "DCLOSE", "RECORD",
    "HEADER", "COLLECT", "BACKUP", "COPY", "APPEND", "DSAVE", "DLOAD", "CATALOG", "RENAME", "SCRATCH",
    "DIRECTORY"
  };
  const int numTokens = sizeof(tokens) / sizeof(tokens[0]);
  uint8_t* outBuf = drive2031.prgMemBuf;
  const size_t maxBuf = Commodore2031::PRG_BUF_SIZE;
  size_t p = 0;
  outBuf[p++] = 0x01;
  outBuf[p++] = 0x04;

  int pos = 0, len = basicText.length(), textLineNo = 0, validLines = 0;
  int32_t prevLineNum = -1;

  while (pos < len) {
    int eol = basicText.indexOf('\n', pos);
    String line = (eol >= 0) ? basicText.substring(pos, eol) : basicText.substring(pos);
    pos = (eol >= 0) ? (eol + 1) : len;
    textLineNo++;
    line.trim();
    if (line.length() == 0) continue;

    if (p >= maxBuf - 260) {
      if (errOut) *errOut = "Line " + String(textLineNo) + ": Program exceeds 32KB limit";
      return false;
    }

    int idx = 0;
    uint32_t lineNum = 0;
    bool hasNum = false;
    while (idx < (int)line.length() && isDigit(line[idx])) {
      lineNum = lineNum * 10 + (line[idx++] - '0');
      hasNum = true;
    }
    if (!hasNum || lineNum > 63999) {
      if (errOut) *errOut = "Line " + String(textLineNo) + ": Missing or invalid BASIC line number (0-63999)";
      return false;
    }
    if ((int32_t)lineNum <= prevLineNum) {
      if (errOut) *errOut = "Line " + String(textLineNo) + ": Line number " + String(lineNum) + " out of order";
      return false;
    }
    prevLineNum = (int32_t)lineNum;

    while (idx < (int)line.length() && line[idx] == ' ') idx++;
    if (idx >= (int)line.length()) {
      if (errOut) *errOut = "Line " + String(textLineNo) + ": Empty statement after line number " + String(lineNum);
      return false;
    }

    size_t linkPos = p;
    outBuf[p++] = 0x00; outBuf[p++] = 0x00;
    outBuf[p++] = lineNum & 0xFF; outBuf[p++] = (lineNum >> 8) & 0xFF;

    bool inQuotes = false, inRem = false, inData = false, atStmtStart = true, expectTargetLine = false;
    int parenDepth = 0;

    while (idx < (int)line.length()) {
      if (p >= maxBuf - 4) {
        if (errOut) *errOut = "Line " + String(textLineNo) + ": Program exceeds 32KB limit";
        return false;
      }
      char c = line[idx];
      if ((uint8_t)c < 0x20 || (uint8_t)c > 0x7E) {
        if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Invalid control character";
        return false;
      }
      if (c == '"') {
        inQuotes = !inQuotes; atStmtStart = false; expectTargetLine = false;
        outBuf[p++] = '"'; idx++; continue;
      }
      if (inQuotes || inRem || inData) {
        if (!inQuotes && inData && c == ':') { inData = false; atStmtStart = true; }
        outBuf[p++] = (uint8_t)toUpperCase(c); idx++; continue;
      }
      if (c == ' ') { outBuf[p++] = ' '; idx++; continue; }
      if (c == ':') {
        if (atStmtStart || expectTargetLine) {
          if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unexpected ':'";
          return false;
        }
        atStmtStart = true; expectTargetLine = false; outBuf[p++] = ':'; idx++; continue;
      }
      if (c == '?') { outBuf[p++] = 0x99; atStmtStart = false; idx++; continue; }
      if (c == '(') { parenDepth++; outBuf[p++] = '('; atStmtStart = false; idx++; continue; }
      if (c == ')') {
        if (--parenDepth < 0) {
          if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unmatched ')'";
          return false;
        }
        outBuf[p++] = ')'; atStmtStart = false; idx++; continue;
      }

      int matchedTok = -1, matchedLen = 0;
      for (int t = 0; t < numTokens; t++) {
        int tLen = strlen(tokens[t]);
        if (tLen > matchedLen && idx + tLen <= (int)line.length()) {
          bool ok = true;
          for (int k = 0; k < tLen; k++) {
            if (toUpperCase(line[idx + k]) != tokens[t][k]) { ok = false; break; }
          }
          if (ok) { matchedTok = t; matchedLen = tLen; }
        }
      }
      if (matchedTok >= 0) {
        uint8_t tokByte = (uint8_t)(0x80 + matchedTok);
        if (tokByte == 0xA3 || tokByte == 0xA6) parenDepth++;
        outBuf[p++] = tokByte; idx += matchedLen;
        atStmtStart = (tokByte == 0xA7);
        expectTargetLine = (tokByte == 0x89 || tokByte == 0x8D || tokByte == 0xA7);
        if (tokByte == 0x8F) inRem = true;
        if (tokByte == 0x83) inData = true;
        continue;
      }
      if (isDigit(c) || c == '.') {
        bool seenDot = (c == '.');
        outBuf[p++] = c; idx++;
        while (idx < (int)line.length() && (isDigit(line[idx]) || line[idx] == '.')) {
          if (line[idx] == '.') {
            if (seenDot) {
              if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Malformed number";
              return false;
            }
            seenDot = true;
          }
          outBuf[p++] = line[idx++];
        }
        if (idx < (int)line.length() && isAlpha(line[idx])) {
          if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unexpected identifier after number";
          return false;
        }
        atStmtStart = false; expectTargetLine = false; continue;
      }
      if (isAlpha(c)) {
        int idStart = idx;
        while (idx < (int)line.length() && isAlphaNumeric(line[idx])) idx++;
        if (idx < (int)line.length() && (line[idx] == '$' || line[idx] == '%')) idx++;
        int idLen = idx - idStart;
        int look = idx;
        while (look < (int)line.length() && line[look] == ' ') look++;
        char nextCh = (look < (int)line.length()) ? line[look] : '\0';

        if (atStmtStart && nextCh != '=' && nextCh != '(') {
          if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unknown command '" + line.substring(idStart, idx) + "'";
          return false;
        }
        int coreLen = idLen - ((line[idx - 1] == '$' || line[idx - 1] == '%') ? 1 : 0);
        if (!atStmtStart && coreLen > 2 && nextCh != '(' && nextCh != '=' && nextCh != ',' && nextCh != ';' && nextCh != ':' && nextCh != ')' && nextCh != '\0') {
          if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Syntax error near '" + line.substring(idStart, idx) + "'";
          return false;
        }
        for (int k = idStart; k < idx; k++) outBuf[p++] = (uint8_t)toUpperCase(line[k]);
        atStmtStart = false; expectTargetLine = false; continue;
      }
      if (c == ',' || c == ';') { outBuf[p++] = c; idx++; continue; }
      if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Invalid character '" + String(c) + "'";
      return false;
    }

    if (inQuotes) { if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unclosed quotation mark"; return false; }
    if (parenDepth != 0) { if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Unbalanced parentheses"; return false; }
    if (expectTargetLine) { if (errOut) *errOut = "Line " + String(textLineNo) + " (BASIC " + String(lineNum) + "): Missing target line number"; return false; }

    outBuf[p++] = 0x00;
    uint16_t nextAddr = 0x0401 + (p - 2);
    outBuf[linkPos] = nextAddr & 0xFF;
    outBuf[linkPos + 1] = nextAddr >> 8;
    validLines++;
  }

  outBuf[p++] = 0x00; outBuf[p++] = 0x00;
  if (validLines == 0 || p <= 4) {
    if (errOut) *errOut = "Text file contains no valid BASIC lines";
    return false;
  }
  if (drive2031.isD64Mounted()) {
    if (!drive2031.d64WritePrg("@0:" + rawName, outBuf, p)) {
      if (errOut) *errOut = "D64 image write failed or disk is full";
      return false;
    }
    return true;
  }

  String clean = rawName;
  clean.trim();
  if (clean.length() == 0) {
    if (errOut) *errOut = "Invalid output filename";
    return false;
  }
  if (!clean.endsWith(".prg") && !clean.endsWith(".PRG")) clean += ".prg";
  String fullPath = drive2031.activeDrive + "/" + clean;
  File f = LittleFS.open(fullPath, "w");
  if (!f) {
    if (errOut) *errOut = "Failed to open " + fullPath + " for writing";
    return false;
  }
  size_t w = f.write(outBuf, p);
  f.flush();
  f.close();
  if (w != p) {
    if (errOut) *errOut = "Flash storage full while writing " + fullPath;
    return false;
  }
  return true;
}

// ============================================================================
//  ---- SYSTEM BUS RESET & MEMORY-MAPPED READ DECODERS ----
// ============================================================================

inline void pet_bus_reset() {
  ensureExpansionPSRAM();
  initCharacterSets();
  memset(sysRAM, 0, sizeof(sysRAM));
  sysRAM[0x28] = 0x01; sysRAM[0x29] = 0x04;
  sysRAM[0x2A] = 0x03; sysRAM[0x2B] = 0x04;
  sysRAM[0x2C] = 0x03; sysRAM[0x2D] = 0x04;
  sysRAM[0x2E] = 0x03; sysRAM[0x2F] = 0x04;
  sysRAM[0x30] = 0x00; sysRAM[0x31] = 0x80;
  sysRAM[0x32] = 0x00; sysRAM[0x33] = 0x80;
  sysRAM[0x34] = 0x00; sysRAM[0x35] = 0x80;
  if (expRAM64K) memset(expRAM64K, 0, 65536);

  for (int i = 0; i < 2048; i++) {
    vram[i] = 0x20;
    cram[i] = defaultTextAttr;
    cellDirty[i] = 1;
  }

  regBorder = defaultBorderCol;
  is80ColMode = (hardwareModel != MODEL_PET_4032);
  if (customChrLoaded) {
    regCharCtrl = 0x07;
    activeFontBank = 3;
  } else {
    regCharCtrl = 0x00;
    activeFontBank = (hardwareModel == MODEL_SUPERPET) ? 2 : (is80ColMode ? 1 : 0);
  }

  regMtuCtrl = 0x02;
  reg8096Ctrl = 0x00;
  regSuperBank = 0x00;
  if (hardwareModel == MODEL_SUPERPET) {
    regSuperCtrl = 0x00;
    cpu6809Active = true;
  } else {
    regSuperCtrl = 0x01;
    cpu6809Active = false;
  }

  pia1 = PIA1();
  pia1.ora = 0x80;
  pia2 = PIA2();
  drive2031.reset();
  tapeMotorOn = false;
  physicalTapePulse = false;
  acia.reset();
  dongle6702.reset();

  via = VIA6522();
  via.pcr = (hardwareModel == MODEL_SUPERPET) ? 0x0C : (is80ColMode ? 0x0E : 0x0C);
  pinMode(PIN_USER_CA1, INPUT_PULLUP);
  ledcAttach(PIN_AUDIO_CB2, 1000, 8);
  ledcWriteTone(PIN_AUDIO_CB2, 0);
  updateUserPortHardware();

  pinMode(PIN_TAPE_MOTOR, OUTPUT);
  digitalWrite(PIN_TAPE_MOTOR, LOW);
  pinMode(PIN_TAPE_WRITE, OUTPUT);
  digitalWrite(PIN_TAPE_WRITE, LOW);
  pinMode(PIN_TAPE_READ, INPUT_PULLUP);
  pinMode(PIN_TAPE_SENSE, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_TAPE_READ), onPhysicalTapeReadISR, FALLING);

  fullRedrawNeeded = true;
  screenDirty = true;
}

inline uint8_t pet_io_read(uint16_t addr) {
  if ((addr & 0xFFF0) == 0xE810) {
    switch (addr & 0x03) {
      case 0:
        if (pia1.cra & 0x04) {
          pia1.cra &= ~0x80;
          if (tapeMotorOn) {
            cpu.irqPending = false;
            cpu6809.irqPending = false;
          }
          syncIeee2031Bus();
          uint8_t pa = pia1.ora | 0x90;
          if (digitalRead(PIN_TAPE_SENSE) == LOW) pa &= ~0x10;
          if (drive2031.eoiIn) pa |= 0x40;
          else pa &= ~0x40;
          return pa;
        }
        return pia1.ddra;
      case 1: return pia1.cra;
      case 2:
        if (pia1.crb & 0x04) {
          pia1.crb &= ~0x80;
          uint8_t row = pia1.ora & 0x0F;
          return (row < 10) ? kbdMatrix[row] : 0xFF;
        }
        return pia1.ddrb;
      case 3: return pia1.crb;
    }
  }
  if ((addr & 0xFFF0) == 0xE820) {
    switch (addr & 0x03) {
      case 0:
        if (pia2.cra & 0x04) {
          syncIeee2031Bus();
          uint8_t d = drive2031.dataIn;
          drive2031.confirmByteRead();
          return d;
        }
        return pia2.ddra;
      case 1: return pia2.cra;
      case 2: return (pia2.crb & 0x04) ? pia2.orb : pia2.ddrb;
      case 3: return pia2.crb;
    }
  }
  if ((addr & 0xFFF0) == 0xE840) {
    switch (addr & 0x0F) {
      case 0x0: {
        syncIeee2031Bus();
        uint8_t pb = (via.orb & via.ddrb);
        if (drive2031.ndacIn) pb |= 0x01;
        if (drive2031.nrfdIn) pb |= 0x40;
        if (drive2031.davIn) pb |= 0x80;
        if (!vblankActive) pb |= 0x20;
        return pb;
      }
      case 0x1:
      case 0xF: return readUserPortHardware();
      case 0x2: return via.ddrb;
      case 0x3: return via.ddra;
      case 0x4: via.ifr &= ~0x40; return via.t1c & 0xFF;
      case 0x5: return via.t1c >> 8;
      case 0x6: return via.t1l & 0xFF;
      case 0x7: return via.t1l >> 8;
      case 0x8: via.ifr &= ~0x20; return via.t2c & 0xFF;
      case 0x9: return via.t2c >> 8;
      case 0xA: return via.sr;
      case 0xB: return via.acr;
      case 0xC: return via.pcr;
      case 0xD: return via.ifr | ((via.ifr & via.ier) ? 0x80 : 0x00);
      case 0xE: return via.ier | 0x80;
    }
  }
  if (addr == 0xE880) return 0x00;
  if (addr == 0xE881) return (crtcReg < 18) ? crtcRegs[crtcReg] : 0x00;
  if (addr == REG_BORDER_ADDR) return regBorder;
  if (addr == REG_MODE_ADDR) return (is80ColMode ? 0x01 : 0x00) | (isBorderlessMode ? 0x02 : 0x00);
  if (addr == REG_CHAR_CTRL_ADDR) return (regCharCtrl & 0xFC) | (activeFontBank & 0x03);
  if ((addr & 0xFFFC) == 0xEFF0) return acia.read(addr & 0x03);

  if (hardwareModel == MODEL_SUPERPET) {
    if (addr >= 0xEFE0 && addr <= 0xEFE3) return dongle6702.read(addr);
    if (addr == 0xEFFC || addr == 0xEFFD) return regSuperBank;
    if (addr == 0xEFFE || addr == 0xEFFF) return regSuperCtrl;
  }
  return 0xFF;
}

uint8_t IRAM_ATTR pet_read(uint16_t addr) {
  if (addr < 0x8000) return sysRAM[addr];
  if (hardwareModel == MODEL_PET_8096 && (reg8096Ctrl & 0x80) && addr >= 0x9000 && expRAM64K) {
    if (!((reg8096Ctrl & 0x40) && addr >= 0xE800 && addr < 0xF000)) {
      uint32_t bankOff = (addr < 0xC000)
                           ? ((reg8096Ctrl & 0x04) ? 0x4000 : 0x0000)
                           : ((reg8096Ctrl & 0x08) ? 0xC000 : 0x8000);
      return expRAM64K[bankOff + (addr - 0x9000)];
    }
  }
  if (addr < 0x9000) {
    if ((regCharCtrl & 0x08) && addr >= 0x8C00) {
      uint16_t off = addr - 0x8C00;
      return charRAM[activeFontBank & 0x03][(off >> 3) & 0x7F][off & 0x07];
    }
    uint16_t vMask = is80ColMode ? 0x07FF : 0x03FF;
    return (addr < 0x8800) ? vram[addr & vMask] : cram[addr & vMask];
  }
  if (hardwareModel == MODEL_SUPERPET && addr < 0xA000 && expRAM64K) {
    return expRAM64K[((regSuperBank & 0x0F) << 12) + (addr - 0x9000)];
  }
  if (mtuGfxEnabled && addr < 0xB000 && expRAM64K) {
    return expRAM64K[addr - 0x9000];
  }
  if (hardwareModel == MODEL_SUPERPET && cpu6809Active) {
    if (addr < 0xE800 || addr >= 0xF000) {
      if (superRomCustom && superRom24K) return superRom24K[addr - 0xA000];
      return readSuperPetEmbeddedROM(addr);
    }
  }
  if (addr < 0xA000) return optROM9Loaded ? optROM9[addr - 0x9000] : 0xFF;
  if (addr < 0xB000) return optROMLoadedA ? optROMA[addr - 0xA000] : 0xFF;
  if (addr < 0xE000) return pgm_read_byte(&pet_rom_basic4[addr - 0xB000]);
  if (addr < 0xE800) {
    return is80ColMode
             ? pgm_read_byte(&pet_rom_edit80[addr - 0xE000])
             : pgm_read_byte(&pet_rom_edit40[addr - 0xE000]);
  }
  if (addr < 0xF000) return pet_io_read(addr);
  return pgm_read_byte(&pet_rom_kernal[addr - 0xF000]);
}
// ============================================================================
//  ---- MEMORY-MAPPED WRITE DECODERS ----
// ============================================================================

inline void pet_io_write(uint16_t addr, uint8_t val) {
  if ((addr & 0xFFF0) == 0xE810) {
    switch (addr & 0x03) {
      case 0:
        if (pia1.cra & 0x04) pia1.ora = val;
        else pia1.ddra = val;
        break;
      case 1:
        pia1.cra = (pia1.cra & 0x80) | (val & 0x3F);
        break;
      case 2:
        if (pia1.crb & 0x04) pia1.orb = val;
        else pia1.ddrb = val;
        break;
      case 3: {
        pia1.crb = (pia1.crb & 0x80) | (val & 0x3F);
        bool motor = ((val & 0x38) == 0x30);
        tapeMotorOn = motor;
        digitalWrite(PIN_TAPE_MOTOR, motor ? HIGH : LOW);
        break;
      }
    }
    return;
  }
  if ((addr & 0xFFF0) == 0xE820) {
    switch (addr & 0x03) {
      case 0:
        if (pia2.cra & 0x04) pia2.ora = val;
        else pia2.ddra = val;
        break;
      case 1:
        pia2.cra = val & 0x3F;
        syncIeee2031Bus();
        break;
      case 2:
        if (pia2.crb & 0x04) pia2.orb = val;
        else pia2.ddrb = val;
        syncIeee2031Bus();
        break;
      case 3:
        pia2.crb = val & 0x3F;
        syncIeee2031Bus();
        break;
    }
    return;
  }
  if ((addr & 0xFFF0) == 0xE840) {
    switch (addr & 0x0F) {
      case 0x0: {
        via.orb = val;
        uint8_t wrBit = (val >> 3) & 0x01;
        digitalWrite(PIN_TAPE_WRITE, wrBit ? HIGH : LOW);
        syncIeee2031Bus();
        break;
      }
      case 0x1:
      case 0xF:
        via.ora = val;
        updateUserPortHardware();
        break;
      case 0x2: via.ddrb = val; break;
      case 0x3:
        via.ddra = val;
        updateUserPortHardware();
        break;
      case 0x4:
      case 0x6: via.t1l = (via.t1l & 0xFF00) | val; break;
      case 0x5:
        via.t1l = (via.t1l & 0x00FF) | (val << 8);
        via.t1c = via.t1l;
        via.ifr &= ~0x40;
        break;
      case 0x7:
        via.t1l = (via.t1l & 0x00FF) | (val << 8);
        via.ifr &= ~0x40;
        break;
      case 0x8:
        via.t2l_lo = val;
        updateViaHardwareAudio();
        break;
      case 0x9:
        via.t2c = ((uint16_t)val << 8) | via.t2l_lo;
        via.ifr &= ~0x20;
        via.t2Armed = true;
        break;
      case 0xA:
        via.sr = val;
        via.ifr &= ~0x04;
        updateViaHardwareAudio();
        break;
      case 0xB:
        via.acr = val;
        updateViaHardwareAudio();
        break;
      case 0xC: {
        via.pcr = val;
        uint8_t ca2Mode = (val >> 1) & 0x07;
        if (!(regCharCtrl & 0x04) && (ca2Mode == 0x06 || ca2Mode == 0x07)) {
          uint8_t bankOffset = (ca2Mode == 0x07) ? 1 : 0;
          uint8_t newBank = (cpu6809Active ? 2 : 0) + bankOffset;
          if (activeFontBank != newBank) {
            activeFontBank = newBank;
            fullRedrawNeeded = true;
            screenDirty = true;
          }
        }
        uint8_t cb2Mode = (val >> 5) & 0x07;
        if (via.currentToneHz == 0 && (cb2Mode == 0x06 || cb2Mode == 0x07)) {
          digitalWrite(PIN_AUDIO_CB2, (cb2Mode == 0x07) ? HIGH : LOW);
        }
        break;
      }
      case 0xD: via.ifr &= ~(val & 0x7F); break;
      case 0xE:
        if (val & 0x80) via.ier |= (val & 0x7F);
        else via.ier &= ~(val & 0x7F);
        break;
    }
    return;
  }
  if (addr == 0xE880) {
    crtcReg = val;
    return;
  }
  if (addr == 0xE881 && crtcReg < 18) {
    if (crtcRegs[crtcReg] != val) {
      crtcRegs[crtcReg] = val;
      if (crtcReg == 12) {
        if (!(regCharCtrl & 0x04)) {
          if (cpu6809Active) {
            activeFontBank = (regSuperCtrl & 0x04) ? 3 : 2;
          } else if (is80ColMode) {
            activeFontBank = (val & 0x10) ? 1 : 0;
          }
        }
        fullRedrawNeeded = true;
        screenDirty = true;
      } else if (crtcReg == 13) {
        fullRedrawNeeded = true;
        screenDirty = true;
      }
    }
    return;
  }
  if (addr == REG_BORDER_ADDR) {
    uint8_t nb = val & 0x0F;
    if (regBorder != nb) {
      regBorder = nb;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
    return;
  }
  if (addr == REG_MODE_ADDR) {
    bool new80 = (val & 0x01) != 0;
    bool newBdr = (val & 0x02) != 0;
    if (is80ColMode != new80 || isBorderlessMode != newBdr) {
      is80ColMode = new80;
      isBorderlessMode = newBdr;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
    return;
  }
  if (addr == REG_CHAR_CTRL_ADDR) {
    regCharCtrl = val & 0x0F;
    uint8_t newBank = val & 0x03;
    if (activeFontBank != newBank) {
      activeFontBank = newBank;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
    return;
  }
  if ((addr & 0xFFFC) == 0xEFF0) {
    acia.write(addr & 0x03, val);
    return;
  }
  if (hardwareModel == MODEL_SUPERPET) {
    if (addr >= 0xEFE0 && addr <= 0xEFE3) {
      dongle6702.write(addr, val);
      return;
    }
    if (addr == 0xEFFC || addr == 0xEFFD) {
      regSuperBank = val;
      return;
    }
    if (addr == 0xEFFE || addr == 0xEFFF) {
      regSuperCtrl = val;
      cpu6809Active = ((val & 0x01) == 0);
      if (!(regCharCtrl & 0x04) && cpu6809Active) {
        uint8_t targetBank = (val & 0x04) ? 3 : 2;
        if (activeFontBank != targetBank) {
          activeFontBank = targetBank;
          fullRedrawNeeded = true;
          screenDirty = true;
        }
      }
      return;
    }
  }
}

void IRAM_ATTR pet_write(uint16_t addr, uint8_t val) {
  if (addr < 0x8000) {
    sysRAM[addr] = val;
    return;
  }
  if (hardwareModel == MODEL_PET_8096 && addr == 0xFFF0) {
    reg8096Ctrl = val;
    return;
  }
  if (hardwareModel == MODEL_PET_8096 && (reg8096Ctrl & 0x80) && addr >= 0x9000 && expRAM64K) {
    if (!((reg8096Ctrl & 0x40) && addr >= 0xE800 && addr < 0xF000)) {
      uint32_t bankOff = (addr < 0xC000)
                           ? ((reg8096Ctrl & 0x04) ? 0x4000 : 0x0000)
                           : ((reg8096Ctrl & 0x08) ? 0xC000 : 0x8000);
      expRAM64K[bankOff + (addr - 0x9000)] = val;
      return;
    }
  }
  if (addr < 0x9000) {
    if ((regCharCtrl & 0x08) && addr >= 0x8C00) {
      uint16_t off = addr - 0x8C00;
      uint8_t bank = activeFontBank & 0x03;
      uint8_t ch = (off >> 3) & 0x7F;
      uint8_t row = off & 0x07;
      if (charRAM[bank][ch][row] != val) {
        charRAM[bank][ch][row] = val;
        fullRedrawNeeded = true;
        screenDirty = true;
      }
      return;
    }
    uint16_t vMask = is80ColMode ? 0x07FF : 0x03FF;
    uint16_t idx = addr & vMask;
    if (addr < 0x8800) {
      if (vram[idx] != val) {
        vram[idx] = val;
        cellDirty[idx] = 1;
        screenDirty = true;
      }
    } else if (menuColorMode) {
      if (cram[idx] != val) {
        cram[idx] = val;
        cellDirty[idx] = 1;
        screenDirty = true;
      }
    }
    return;
  }
  if (hardwareModel == MODEL_SUPERPET && addr < 0xA000 && expRAM64K) {
    if ((regSuperBank & 0x10) == 0) {
      expRAM64K[((regSuperBank & 0x0F) << 12) + (addr - 0x9000)] = val;
    }
    return;
  }
  if (mtuGfxEnabled) {
    if (addr < 0xB000 && expRAM64K) {
      if (expRAM64K[addr - 0x9000] != val) {
        expRAM64K[addr - 0x9000] = val;
        gfxDirty = true;
      }
      return;
    }
    if (addr == 0xBFFF) {
      if (regMtuCtrl != val) {
        regMtuCtrl = val;
        fullRedrawNeeded = true;
        screenDirty = true;
        gfxDirty = true;
      }
      return;
    }
  }
  if (addr >= 0xE800 && addr < 0xF000) {
    pet_io_write(addr, val);
  }
}

