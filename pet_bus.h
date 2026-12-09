#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include "pet_ieee2031.h"
#include "superpet_roms.h"

// External ROM arrays defined in pet_roms.h
extern const uint8_t pet_rom_basic4[12288] PROGMEM;  // $B000 - $DFFF (12 KB)
extern const uint8_t pet_rom_edit40[2048] PROGMEM;   // $E000 - $E7FF (2 KB: 4032)
extern const uint8_t pet_rom_edit80[2048] PROGMEM;   // $E000 - $E7FF (2 KB: 8032)
extern const uint8_t pet_rom_kernal[4096] PROGMEM;   // $F000 - $FFFF (4 KB: 901465-22)

// --- External Commodore PET User Port GPIO Mapping (6522 VIA Port A) ---
const uint8_t USER_PORT_PINS[8] = { 4, 5, 6, 7, 15, 16, 17, 18 };  // PA0 - PA7
#define PIN_USER_CA1 8                                             // VIA CA1 Input Handshake
#define PIN_AUDIO_CB2 9                                            // VIA CB2 Sound / Serial Out
#define PIN_ACIA_TX 21                                             // 6551 ACIA Serial TX (3.3V TTL)
#define PIN_ACIA_RX 47                                             // 6551 ACIA Serial RX (3.3V TTL)

// --- Custom Extension Registers in Unused I/O Space ($E8B0 - $E8B2) ---
#define REG_BORDER_ADDR 0xE8B0     // 59568: Bits 0-2: Border Color (0-7)
#define REG_MODE_ADDR 0xE8B1       // 59569: Bit 0: 0=40-Col, 1=80-Col | Bit 1: 0=Border, 1=Borderless
#define REG_CHAR_CTRL_ADDR 0xE8B2  // 59570: Bits 0-1: Bank (0-3) | Bit 2: Lock Bank | Bit 3: Map $8C00-$8FFF to Char RAM

// --- System Hardware Model Enum ---
enum PetHardwareModel {
  MODEL_PET_4032 = 0,
  MODEL_PET_8032 = 1,
  MODEL_PET_8096 = 2,
  MODEL_SUPERPET = 3
};

// --- Shared System State ---
uint8_t sysRAM[32768];           // $0000 - $7FFF: 32 KB Base RAM
uint8_t* expRAM64K = nullptr;    // 64 KB PSRAM for PET 8096 / SuperPET / MTU K-1008-6 (8 KB)
uint8_t* superRom24K = nullptr;  // Optional PSRAM override for custom SuperPET ROMs

uint8_t optROM9[4096];  // $9000 - $9FFF: Loadable Option ROM Socket 1
uint8_t optROMA[4096];  // $A000 - $AFFF: Loadable Option ROM Socket 2
bool optROM9Loaded = false;
bool optROMLoadedA = false;
bool superRomLoaded = true;   // Embedded superpet_roms.h is always available by default
bool superRomCustom = false;  // True only if an external ROM file overrides embedded ROMs

volatile uint8_t hardwareModel = MODEL_PET_4032;
volatile bool mtuGfxEnabled = false;   // MTU K-1008-6 Visible Memory option
volatile uint8_t regMtuCtrl = 0x02;    // $BFFF write-only: Bit0=Gfx, Bit1=Text, Bit2=Invert (default Text ON)
volatile uint8_t reg8096Ctrl = 0x00;   // $FFF0 write-only: 8096 expansion RAM control
volatile uint8_t regSuperBank = 0x00;  // $EFFC: SuperPET 64KB RAM bank (bits 0-3) + WP (bit 4)
volatile uint8_t regSuperCtrl = 0x01;  // $EFFE: Bit0 (1=6502, 0=6809), Bit1 (1=RAM R/W enable)
volatile bool cpu6809Active = false;   // Live CPU selector driven by $EFFE bit 0

volatile uint8_t vram[2048];  // $8000 - $87FF: Character Screen RAM
volatile uint8_t cram[2048];  // $8800 - $8FFF: Color Attribute RAM ([BG:3][0][FG:3])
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
extern CPU6809 cpu6809;
extern volatile bool emuPaused;

// --- Programmable & Loadable Character RAM (4 Banks x 128 Chars x 8 Bytes = 4 KB) ---
// Bank 0: PET Graphics/Uppercase | Bank 1: PET Business/Lowercase
// Bank 2: SuperPET APL           | Bank 3: Custom Loaded .CHR / User Programmable
uint8_t charRAM[4][128][8];
volatile uint8_t regCharCtrl = 0x00;
bool customChrLoaded = false;

// Authentic 8x8 SuperPET 901640-01 Waterloo APL Glyphs
const uint8_t apl_glyphs_override[][9] PROGMEM = {
  // { screenCode, row0, row1, row2, row3, row4, row5, row6, row7 }

  // --- PETSCII Control / Bracket Positions ($00, $1B-$1F) ---
  { 0x00, 0x00, 0x24, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00 },  // @ -> ¨ (Diaeresis)
  { 0x1B, 0x00, 0x08, 0x10, 0x7E, 0x10, 0x08, 0x00, 0x00 },  // [ -> ← (Assign)
  { 0x1C, 0x20, 0x20, 0x20, 0x3E, 0x20, 0x20, 0x20, 0x00 },  // \ -> ⊢ (Right Tack)
  { 0x1D, 0x00, 0x10, 0x08, 0x7E, 0x08, 0x10, 0x00, 0x00 },  // ] -> → (Branch)
  { 0x1E, 0x08, 0x1C, 0x2A, 0x08, 0x08, 0x08, 0x08, 0x00 },  // ^ -> ↑ (Take)
  { 0x1F, 0x08, 0x08, 0x08, 0x08, 0x2A, 0x1C, 0x08, 0x00 },  // _ -> ↓ (Drop)

  // --- Shifted Number & Punctuation APL Operators ($21-$40) ---
  { 0x21, 0x00, 0x24, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00 },  // ! -> ¨ (Diaeresis)
  { 0x22, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 },  // " -> ¯ (High Minus)
  { 0x23, 0x06, 0x18, 0x60, 0x18, 0x06, 0x00, 0x00, 0x00 },  // # -> < (Less Than)
  { 0x24, 0x06, 0x18, 0x60, 0x18, 0x06, 0x00, 0x7E, 0x00 },  // $ -> ≤ (Less or Equal)
  { 0x25, 0x00, 0x00, 0x7E, 0x00, 0x7E, 0x00, 0x00, 0x00 },  // % -> = (Equal)
  { 0x26, 0x60, 0x18, 0x06, 0x18, 0x60, 0x00, 0x7E, 0x00 },  // & -> ≥ (Greater or Equal)
  { 0x27, 0x60, 0x18, 0x06, 0x18, 0x60, 0x00, 0x00, 0x00 },  // ' -> > (Greater Than)
  { 0x28, 0x04, 0x08, 0x7E, 0x10, 0x7E, 0x20, 0x40, 0x00 },  // ( -> ≠ (Not Equal)
  { 0x29, 0x00, 0x42, 0x42, 0x24, 0x24, 0x18, 0x00, 0x00 },  // ) -> ∨ (Logical Or)
  { 0x2A, 0x00, 0x42, 0x24, 0x18, 0x24, 0x42, 0x00, 0x00 },  // * -> × (Multiply)
  { 0x2B, 0x00, 0x08, 0x00, 0x7E, 0x00, 0x08, 0x00, 0x00 },  // + -> ÷ (Divide)
  { 0x2D, 0x00, 0x08, 0x08, 0x7E, 0x08, 0x08, 0x00, 0x00 },  // - -> + (Plus)
  { 0x3C, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 },  // < -> - (Minus)
  { 0x3D, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 },  // = -> - (Minus)
  { 0x3E, 0x00, 0x18, 0x24, 0x42, 0x24, 0x18, 0x00, 0x00 },  // > -> ⋄ (Diamond Statement Sep)
  { 0x3F, 0x3C, 0x42, 0x04, 0x08, 0x08, 0x00, 0x08, 0x00 },  // ? -> ? (Roll/Deal)
  { 0x40, 0x00, 0x18, 0x24, 0x42, 0x42, 0x00, 0x00, 0x00 },  // @ -> ∧ (Logical And)

  // --- Primary 26 APL Operator Glyphs ($41-$5A, A-Z keys in microAPL) ---
  { 0x41, 0x00, 0x00, 0x36, 0x49, 0x49, 0x49, 0x36, 0x00 },  // A -> ⍺ (Alpha)
  { 0x42, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x7E, 0x00 },  // B -> ⊥ (Decode / Up Tack)
  { 0x43, 0x00, 0x3C, 0x42, 0x42, 0x42, 0x42, 0x42, 0x00 },  // C -> ∩ (Cap / Intersection)
  { 0x44, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7E, 0x00 },  // D -> ⌊ (Floor / Minimum)
  { 0x45, 0x1C, 0x20, 0x40, 0x7C, 0x40, 0x20, 0x1C, 0x00 },  // E -> ∈ (Epsilon / Membership)
  { 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x00 },  // F -> _ (Underscore)
  { 0x47, 0x7E, 0x42, 0x24, 0x24, 0x18, 0x18, 0x00, 0x00 },  // G -> ∇ (Del / Function Def)
  { 0x48, 0x00, 0x18, 0x18, 0x24, 0x24, 0x42, 0x7E, 0x00 },  // H -> ∆ (Delta / Trace)
  { 0x49, 0x00, 0x18, 0x08, 0x08, 0x08, 0x0C, 0x00, 0x00 },  // I -> ⍳ (Iota / Index Gen)
  { 0x4A, 0x00, 0x00, 0x18, 0x24, 0x24, 0x18, 0x00, 0x00 },  // J -> ∘ (Jot / Outer Prod)
  { 0x4B, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00 },  // K -> ' (Single Quote)
  { 0x4C, 0x7E, 0x42, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00 },  // L -> ⎕ (Quad / I/O)
  { 0x4D, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x00 },  // M -> ∣ (Stile / Magnitude)
  { 0x4E, 0x7E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x00 },  // N -> ⊤ (Encode / Down Tack)
  { 0x4F, 0x00, 0x3C, 0x42, 0x42, 0x42, 0x3C, 0x00, 0x00 },  // O -> ○ (Circle / Trig)
  { 0x50, 0x08, 0x2A, 0x1C, 0x3E, 0x1C, 0x2A, 0x08, 0x00 },  // P -> ⋆ (Star / Power)
  { 0x51, 0x3C, 0x42, 0x04, 0x08, 0x08, 0x00, 0x08, 0x00 },  // Q -> ? (Query / Roll)
  { 0x52, 0x00, 0x38, 0x44, 0x44, 0x38, 0x40, 0x40, 0x00 },  // R -> ⍴ (Rho / Shape)
  { 0x53, 0x7E, 0x40, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00 },  // S -> ⌈ (Ceiling / Maximum)
  { 0x54, 0x00, 0x00, 0x36, 0x49, 0x00, 0x00, 0x00, 0x00 },  // T -> ∼ (Tilde / Logical Not)
  { 0x55, 0x08, 0x08, 0x08, 0x08, 0x49, 0x2A, 0x1C, 0x08 },  // U -> ↓ (Down Arrow / Drop)
  { 0x56, 0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x18, 0x00 },  // V -> ∪ (Cup / Union)
  { 0x57, 0x00, 0x00, 0x49, 0x49, 0x49, 0x49, 0x36, 0x00 },  // W -> ⍵ (Omega)
  { 0x58, 0x38, 0x04, 0x04, 0x04, 0x04, 0x04, 0x38, 0x00 },  // X -> ⊃ (Right Shoe / Disclose)
  { 0x59, 0x08, 0x1C, 0x2A, 0x49, 0x08, 0x08, 0x08, 0x00 },  // Y -> ↑ (Up Arrow / Take)
  { 0x5A, 0x1C, 0x20, 0x40, 0x40, 0x40, 0x20, 0x1C, 0x00 },  // Z -> ⊂ (Left Shoe / Enclose)

  // --- Upper Bracket & Brace APL Operators ($5B-$5F) ---
  { 0x5B, 0x00, 0x08, 0x10, 0x7E, 0x10, 0x08, 0x00, 0x00 },  // { -> ← (Left Arrow / Assign)
  { 0x5C, 0x20, 0x20, 0x20, 0x3E, 0x20, 0x20, 0x20, 0x00 },  // | -> ⊢ (Right Tack)
  { 0x5D, 0x00, 0x10, 0x08, 0x7E, 0x08, 0x10, 0x00, 0x00 },  // } -> → (Right Arrow / Branch)
  { 0x5E, 0x04, 0x04, 0x04, 0x7C, 0x04, 0x04, 0x04, 0x00 },  // ~ -> ⊣ (Left Tack)
  { 0x5F, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x7E, 0x00, 0x00 }   //   -> ≡ (Match / Depth)
};

void initCharacterSets() {
  memcpy_P(charRAM[0], cbm_font[0], 1024);
  memcpy_P(charRAM[1], cbm_font[1], 1024);
  memcpy_P(charRAM[2], cbm_font[0], 1024);
  const int numApl = sizeof(apl_glyphs_override) / sizeof(apl_glyphs_override[0]);
  for (int i = 0; i < numApl; i++) {
    uint8_t sc = pgm_read_byte(&apl_glyphs_override[i][0]) & 0x7F;
    for (int r = 0; r < 8; r++) {
      charRAM[2][sc][r] = pgm_read_byte(&apl_glyphs_override[i][1 + r]);
    }
  }
  if (!customChrLoaded) {
    memcpy_P(charRAM[3], cbm_font[0], 1024);
  }
}

bool loadCharacterSetFile(const char* path) {
  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 1024) {
    if (f) f.close();
    return false;
  }
  f.read((uint8_t*)charRAM[3], 1024);
  if (f.size() >= 2048) {
    f.read((uint8_t*)charRAM[1], 1024);
  }
  f.close();
  customChrLoaded = true;
  activeFontBank = 3;
  regCharCtrl = 0x07;  // Bank 3 + Bank Lock ON
  fullRedrawNeeded = true;
  screenDirty = true;
  return true;
}

void unloadCustomCharacterSet() {
  customChrLoaded = false;
  regCharCtrl = 0x00;
  activeFontBank = is80ColMode ? 1 : 0;
  initCharacterSets();
  fullRedrawNeeded = true;
  screenDirty = true;
}
// --- 10x8 PET Keyboard Matrix (Active LOW) ---
volatile uint8_t kbdMatrix[10] = {
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
};

// --- Emulated 6551 ACIA ($EFF0 - $EFF3: Available in ALL modes on GPIO 21/47) ---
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
        if (Serial1.available() > 0) {
          rxData = (uint8_t)Serial1.read();
        }
        status &= ~0x88;
        return rxData;
      case 1:
        {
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
        if (cmd & 0x10) {
          rxData = val;
        }
        break;
      case 1:
        cmd &= 0xE0;
        status &= ~0x04;
        break;
      case 2:
        cmd = val;
        break;
      case 3:
        ctrl = val;
        setBaudFromCtrl(val);
        break;
    }
  }
} acia;

// --- Emulated SuperPET MOS 6702 Hardware Protection Dongle ($EFE0 - $EFE3) ---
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
      if ((1 << i) & (DONGLE_MAGIC | 1)) {
        shift[i] = leftmost[i];
      } else {
        shift[i] = 0;
      }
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
          if (changed & mask) {
            shift[i] ^= leftmost[i];
          }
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
  uint8_t sr = 0, acr = 0, pcr = 0x0C, ifr = 0, ier = 0;
  uint32_t currentToneHz = 0;
} via;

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
  } else {
    if (via.currentToneHz != 0) {
      via.currentToneHz = 0;
      ledcWriteTone(PIN_AUDIO_CB2, 0);
      digitalWrite(PIN_AUDIO_CB2, LOW);
    }
  }
}

Commodore2031 drive2031;

uint8_t crtcReg = 0;
uint8_t crtcRegs[18] = { 0 };

void updateUserPortHardware() {
  for (int bit = 0; bit < 8; bit++) {
    if (via.ddra & (1 << bit)) {
      pinMode(USER_PORT_PINS[bit], OUTPUT);
      digitalWrite(USER_PORT_PINS[bit], (via.ora & (1 << bit)) ? HIGH : LOW);
    } else {
      pinMode(USER_PORT_PINS[bit], INPUT_PULLUP);
    }
  }
}

uint8_t readUserPortHardware() {
  uint8_t val = 0x80;
  for (int bit = 0; bit < 7; bit++) {
    if (via.ddra & (1 << bit)) {
      if (via.ora & (1 << bit)) val |= (1 << bit);
    } else {
      if (digitalRead(USER_PORT_PINS[bit]) == HIGH) val |= (1 << bit);
    }
  }
  if (digitalRead(PIN_USER_CA1) == LOW) {
    val &= ~0x80;
  }
  return val;
}
bool loadOptionROM(uint8_t slot, const char* path) {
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

void unloadOptionROM(uint8_t slot) {
  if (slot == 9) optROM9Loaded = false;
  if (slot == 0xA) optROMLoadedA = false;
}

void finalizeBasicPointers(uint16_t loadAddr, uint16_t endPtr) {
  if (loadAddr == 0x0401) {
    sysRAM[0x28] = 0x01;
    sysRAM[0x29] = 0x04;
    sysRAM[0x2A] = endPtr & 0xFF;
    sysRAM[0x2B] = endPtr >> 8;
    sysRAM[0x2C] = endPtr & 0xFF;
    sysRAM[0x2D] = endPtr >> 8;
    sysRAM[0x2E] = endPtr & 0xFF;
    sysRAM[0x2F] = endPtr >> 8;
    sysRAM[0x30] = 0x00;
    sysRAM[0x31] = 0x80;
    sysRAM[0x32] = 0x00;
    sysRAM[0x33] = 0x80;
    sysRAM[0x3E] = 0x00;
    sysRAM[0x3F] = 0x04;
  }
}

bool injectPRG(const char* path) {
  if (strncmp(path, "D64:", 4) == 0) {
    String entryName = String(path + 4);
    if (!drive2031.d64ReadPrg(entryName, true) || drive2031.prgMemLen < 3) return false;

    bool wasPaused = emuPaused;
    emuPaused = true;
    delay(20);

    uint16_t loadAddr = drive2031.prgMemBuf[0] | (drive2031.prgMemBuf[1] << 8);
    uint16_t ptr = loadAddr;
    for (size_t i = 2; i < drive2031.prgMemLen && ptr < 0x8000; i++) {
      sysRAM[ptr++] = drive2031.prgMemBuf[i];
    }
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

  uint8_t lo = f.read();
  uint8_t hi = f.read();
  uint16_t loadAddr = (hi << 8) | lo;
  uint16_t ptr = loadAddr;

  while (f.available() && ptr < 0x8000) {
    sysRAM[ptr++] = f.read();
  }
  f.close();
  finalizeBasicPointers(loadAddr, ptr);
  emuPaused = wasPaused;
  return true;
}

bool injectAndRunPRG(const char* path) {
  if (!injectPRG(path)) return false;
  bool wasPaused = emuPaused;
  emuPaused = true;
  delay(20);
  for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
  const char* runCmd = "RUN\r";
  for (int i = 0; i < 4; i++) {
    sysRAM[0x026F + i] = (uint8_t)runCmd[i];
  }
  sysRAM[0x009E] = 4;
  emuPaused = wasPaused;
  return true;
}

bool saveBasicTextAsPrg(const String& rawName, const String& basicText) {
  if (!drive2031.ensurePrgBuf()) return false;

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
  uint16_t addr = 0x0401;
  outBuf[p++] = addr & 0xFF;
  outBuf[p++] = addr >> 8;
  int pos = 0;
  int len = basicText.length();
  while (pos < len && p < maxBuf - 260) {
    int eol = basicText.indexOf('\n', pos);
    String line = (eol >= 0) ? basicText.substring(pos, eol) : basicText.substring(pos);
    pos = (eol >= 0) ? (eol + 1) : len;
    line.trim();
    if (line.length() == 0) continue;
    int idx = 0;
    uint32_t lineNum = 0;
    bool hasNum = false;
    while (idx < (int)line.length() && isDigit(line[idx])) {
      lineNum = lineNum * 10 + (line[idx] - '0');
      idx++;
      hasNum = true;
    }
    if (!hasNum || lineNum > 63999) continue;
    while (idx < (int)line.length() && line[idx] == ' ') idx++;
    size_t linkPos = p;
    outBuf[p++] = 0x00;
    outBuf[p++] = 0x00;
    outBuf[p++] = lineNum & 0xFF;
    outBuf[p++] = (lineNum >> 8) & 0xFF;
    bool inQuotes = false;
    bool inRem = false;
    while (idx < (int)line.length() && p < maxBuf - 4) {
      char c = line[idx];
      if (c == '"') {
        inQuotes = !inQuotes;
        outBuf[p++] = '"';
        idx++;
        continue;
      }
      if (inQuotes || inRem) {
        char uc = toUpperCase(c);
        outBuf[p++] = (uint8_t)uc;
        idx++;
        continue;
      }
      if (c == '?') {
        outBuf[p++] = 0x99;
        idx++;
        continue;
      }
      int matchedTok = -1;
      int matchedLen = 0;
      for (int t = 0; t < numTokens; t++) {
        int tLen = strlen(tokens[t]);
        if (tLen > matchedLen && idx + tLen <= (int)line.length()) {
          bool ok = true;
          for (int k = 0; k < tLen; k++) {
            if (toUpperCase(line[idx + k]) != tokens[t][k]) {
              ok = false;
              break;
            }
          }
          if (ok) {
            matchedTok = t;
            matchedLen = tLen;
          }
        }
      }
      if (matchedTok >= 0) {
        uint8_t tokByte = (uint8_t)(0x80 + matchedTok);
        outBuf[p++] = tokByte;
        idx += matchedLen;
        if (tokByte == 0x8F) inRem = true;
      } else {
        outBuf[p++] = (uint8_t)toUpperCase(c);
        idx++;
      }
    }
    outBuf[p++] = 0x00;
    uint16_t nextAddr = 0x0401 + (p - 2);
    outBuf[linkPos] = nextAddr & 0xFF;
    outBuf[linkPos + 1] = nextAddr >> 8;
  }
  outBuf[p++] = 0x00;
  outBuf[p++] = 0x00;
  if (p <= 4) return false;
  if (drive2031.isD64Mounted()) {
    return drive2031.d64WritePrg("@0:" + rawName, outBuf, p);
  }
  String clean = rawName;
  clean.trim();
  if (clean.length() == 0) return false;
  if (!clean.endsWith(".prg") && !clean.endsWith(".PRG")) clean += ".prg";
  String fullPath = drive2031.activeDrive + "/" + clean;
  File f = LittleFS.open(fullPath, "w");
  if (!f) return false;
  size_t w = f.write(outBuf, p);
  f.flush();
  f.close();
  return (w == p);
}

inline void syncIeee2031Bus() {
  bool petATN = (via.orb & 0x04) == 0;
  bool petNRFD = ((via.orb & 0x02) == 0) || (((pia1.cra >> 3) & 0x07) == 0x06);
  bool petNDAC = (((pia2.cra >> 3) & 0x07) != 0x06);
  bool petDAV = (((pia2.crb >> 3) & 0x07) == 0x06);
  uint8_t petData = (uint8_t)(~pia2.orb);
  drive2031.updateBus(petATN, petDAV, petNRFD, petNDAC, petData);
}

// --- Slow-Path I/O Space Read Handler ($E800 - $EFFF) ---
uint8_t pet_io_read(uint16_t addr) {
  if ((addr & 0xFFF0) == 0xE810) {
    switch (addr & 0x03) {
      case 0:
        if (pia1.cra & 0x04) {
          syncIeee2031Bus();
          uint8_t pa = pia1.ora | 0x80;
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
      case 0x0:
        {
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
  if ((addr & 0xFFFC) == 0xEFF0) {
    return acia.read(addr & 0x03);
  }
  if (hardwareModel == MODEL_SUPERPET) {
    if (addr >= 0xEFE0 && addr <= 0xEFE3) {
      return dongle6702.read(addr);
    }
    if (addr == 0xEFFC || addr == 0xEFFD) return regSuperBank;
    if (addr == 0xEFFE || addr == 0xEFFF) return regSuperCtrl;
  }
  return 0xFF;
}

// --- Fast-Path RAM / ROM Read Handler (Pinned in Internal IRAM) ---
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

void ensureExpansionPSRAM() {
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

bool loadSuperPetROM(const char* path) {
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
    size_t offset = 24576 - sz;
    f.read(superRom24K + offset, sz);
  }
  f.close();
  superRomCustom = true;
  superRomLoaded = true;
  return true;
}

void unloadSuperPetROM() {
  superRomCustom = false;
  superRomLoaded = true;
}

void pet_bus_reset() {
  ensureExpansionPSRAM();
  initCharacterSets();
  memset(sysRAM, 0, sizeof(sysRAM));
  sysRAM[0x28] = 0x01;
  sysRAM[0x29] = 0x04;
  sysRAM[0x2A] = 0x03;
  sysRAM[0x2B] = 0x04;
  sysRAM[0x2C] = 0x03;
  sysRAM[0x2D] = 0x04;
  sysRAM[0x2E] = 0x03;
  sysRAM[0x2F] = 0x04;
  sysRAM[0x30] = 0x00;
  sysRAM[0x31] = 0x80;
  sysRAM[0x32] = 0x00;
  sysRAM[0x33] = 0x80;
  sysRAM[0x34] = 0x00;
  sysRAM[0x35] = 0x80;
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
    activeFontBank = is80ColMode ? 1 : 0;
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
  acia.reset();
  dongle6702.reset();
  via = VIA6522();
  via.pcr = is80ColMode ? 0x0E : 0x0C;
  pinMode(PIN_USER_CA1, INPUT_PULLUP);
  ledcAttach(PIN_AUDIO_CB2, 1000, 8);
  ledcWriteTone(PIN_AUDIO_CB2, 0);
  updateUserPortHardware();
  fullRedrawNeeded = true;
  screenDirty = true;
}

// --- Slow-Path I/O Space Write Handler ($E800 - $EFFF) ---
void pet_io_write(uint16_t addr, uint8_t val) {
  if ((addr & 0xFFF0) == 0xE810) {
    switch (addr & 0x03) {
      case 0:
        if (pia1.cra & 0x04) pia1.ora = val;
        else pia1.ddra = val;
        break;
      case 1: pia1.cra = val & 0x3F; break;
      case 2:
        if (pia1.crb & 0x04) pia1.orb = val;
        else pia1.ddrb = val;
        break;
      case 3: pia1.crb = val & 0x3F; break;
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
      case 0x0:
        via.orb = val;
        syncIeee2031Bus();
        break;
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
        via.t2c = (via.t2c & 0xFF00) | val;
        updateViaHardwareAudio();
        break;
      case 0x9:
        via.t2c = (via.t2c & 0x00FF) | (val << 8);
        via.ifr &= ~0x20;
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
      case 0xC:
        {
          via.pcr = val;
          uint8_t ca2Mode = (val >> 1) & 0x07;
          if (!cpu6809Active && !(regCharCtrl & 0x04)) {
            if (ca2Mode == 0x06) {
              if (activeFontBank != 0) {
                activeFontBank = 0;
                fullRedrawNeeded = true;
                screenDirty = true;
              }
            } else if (ca2Mode == 0x07) {
              if (activeFontBank != 1) {
                activeFontBank = 1;
                fullRedrawNeeded = true;
                screenDirty = true;
              }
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
            activeFontBank = (val & 0x10) ? 2 : 1;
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
    uint8_t nb = val & 0x07;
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
      bool want6809 = ((val & 0x01) == 0);
      if (want6809 != cpu6809Active) {
        cpu6809Active = want6809;
      }
      return;
    }
  }
}

// --- Fast-Path RAM / Video Write Handler (Pinned in Internal IRAM) ---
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
    } else {
      if (cram[idx] != val) {
        cram[idx] = val;
        cellDirty[idx] = 1;
        screenDirty = true;
      }
    }
    return;
  }
  if (hardwareModel == MODEL_SUPERPET && addr < 0xA000 && expRAM64K) {
    if (regSuperBank & 0x10) {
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

