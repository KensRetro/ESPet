/*
 * ============================================================================
 *  SUPERMON INTERACTIVE monOut. MONITOR (115200 BAUD, ALWAYS AVAILABLE)
 * ============================================================================
 *  - Runs live over USB/UART monOut. (115200-8-N-1) without halting emulation.
 *  - Targets the active CPU (MOS 6502 or Motorola 6809) and accesses the live
 *    PET/SuperPET memory & I/O bus (pet_read / pet_write).
 *  - All addresses and values are hexadecimal ($ or 0x prefix is optional).
 *
 *  1. CPU EXECUTION, BREAKPOINTS & BANKING
 *  ---------------------------------------
 *    P                 : Toggle CPU Pause / Resume
 *    S                 : Single-step 1 instruction (must be paused with P first)
 *    G [addr]          : Go / Resume execution (optionally set PC to addr)
 *    B [addr] | BC     : Toggle breakpoint at addr, list BPs, or Clear all
 *    K [bank] [RW|WP]  : Switch RAM bank (SuperPET 0-F | 8096 0-3/OFF)
 *    I                 : Inspect hardware state (CPU, $EFFC/$EFFE, 6702, #8)
 *    ? or HELP         : Display quick command summary
 *
 *  2. REGISTER INSPECTION & EDITING
 *  --------------------------------
 *    R                 : Display active CPU registers and status flags
 *    ; <vals...>       : Edit registers positionally (matches R output order)
 *    ; REG=VAL [...]   : Edit one or more registers by name
 *
 *  3. MEMORY EXAMINATION, MODIFICATION & DISK I/O
 *  ----------------------------------------------
 *    M [start] [end]   : Hex + ASCII memory dump (defaults to 128 bytes)
 *    : addr b0 b1 ...  : Write hex bytes to memory
 *    F start end byte  : Fill inclusive range [start..end] with byte
 *    T start end dest  : Transfer (copy) block [start..end] to dest (overlap-safe)
 *    C start end dest  : Compare block [start..end] against dest, listing diffs
 *    H start end b0... : Hunt (search) for byte sequence in [start..end]
 *    L "name" [ad] [sk]: Load file (PRG header, or raw at ad skipping sk)
 *    W "name" st en[RW]: Save memory range [st..en] to active drive
 *
 *  4. NATIVE DISASSEMBLER & SINGLE-LINE ASSEMBLER
 *  ----------------------------------------------
 *    D [start] [end]   : Disassemble in active CPU's native assembly language
 *                          D65 [start] [end] : Force 6502 disassembly
 *                          D68 [start] [end] : Force 6809 disassembly
 *    A addr mnemonic   : Assemble 1 instruction in active CPU's native syntax
 * ============================================================================
 */



#pragma once
#include <Arduino.h>
#include "pet_bus.h"
#include "cpu6502.h"
#include "cpu6809.h"

extern CPU6502 cpu;
extern CPU6809 cpu6809;
extern volatile bool emuPaused;
extern volatile bool screenDirty;
extern void beginSafeFlashOp();
extern void endSafeFlashOp();

// Forward declarations for 6809 disassembler & assembler (in Part 2)
inline uint16_t disasm6809(uint16_t pc, char* outBuf, size_t outLen);
inline int asm6809(uint16_t pc, const String& inst, uint8_t* outBytes);

// ============================================================================
//  EXECUTION BREAKPOINTS (Checked by cpuTask on Core 0)
// ============================================================================
#define MAX_BREAKPOINTS 8
volatile uint16_t bpList[MAX_BREAKPOINTS] = { 0 };
volatile uint8_t  bpCount = 0;
volatile bool     bpJustHit = false;
volatile uint16_t bpHitAddr = 0;

inline bool checkBreakpoint(uint16_t pc) {
  if (bpCount == 0) return false;
  for (uint8_t i = 0; i < bpCount; i++) {
    if (bpList[i] == pc) return true;
  }
  return false;
}

// ============================================================================
//  SHARED 6502 OPCODE TABLE
// ============================================================================
enum Mode65 : uint8_t {
  IMP, ACC, IMM, ZP, ZPX, ZPY, ABS, ABX, ABY, IND, IZX, IZY, REL
};

struct Op65 {
  const char* m;
  uint8_t mode;
};

static const Op65 tbl65[256] = {
  { "BRK", IMP }, { "ORA", IZX }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ORA", ZP }, { "ASL", ZP }, { "???", IMP }, { "PHP", IMP }, { "ORA", IMM }, { "ASL", ACC }, { "???", IMP }, { "???", IMP }, { "ORA", ABS }, { "ASL", ABS }, { "???", IMP }, { "BPL", REL }, { "ORA", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ORA", ZPX }, { "ASL", ZPX }, { "???", IMP }, { "CLC", IMP }, { "ORA", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ORA", ABX }, { "ASL", ABX }, { "???", IMP }, { "JSR", ABS }, { "AND", IZX }, { "???", IMP }, { "???", IMP }, { "BIT", ZP }, { "AND", ZP }, { "ROL", ZP }, { "???", IMP }, { "PLP", IMP }, { "AND", IMM }, { "ROL", ACC }, { "???", IMP }, { "BIT", ABS }, { "AND", ABS }, { "ROL", ABS }, { "???", IMP }, { "BMI", REL }, { "AND", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "AND", ZPX }, { "ROL", ZPX }, { "???", IMP }, { "SEC", IMP }, { "AND", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "AND", ABX }, { "ROL", ABX }, { "???", IMP }, { "RTI", IMP }, { "EOR", IZX }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "EOR", ZP }, { "LSR", ZP }, { "???", IMP }, { "PHA", IMP }, { "EOR", IMM }, { "LSR", ACC }, { "???", IMP }, { "JMP", ABS }, { "EOR", ABS }, { "LSR", ABS }, { "???", IMP }, { "BVC", REL }, { "EOR", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "EOR", ZPX }, { "LSR", ZPX }, { "???", IMP }, { "CLI", IMP }, { "EOR", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "EOR", ABX }, { "LSR", ABX }, { "???", IMP }, { "RTS", IMP }, { "ADC", IZX }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ADC", ZP }, { "ROR", ZP }, { "???", IMP }, { "PLA", IMP }, { "ADC", IMM }, { "ROR", ACC }, { "???", IMP }, { "JMP", IND }, { "ADC", ABS }, { "ROR", ABS }, { "???", IMP }, { "BVS", REL }, { "ADC", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ADC", ZPX }, { "ROR", ZPX }, { "???", IMP }, { "SEI", IMP }, { "ADC", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "ADC", ABX }, { "ROR", ABX }, { "???", IMP }, { "???", IMP }, { "STA", IZX }, { "???", IMP }, { "???", IMP }, { "STY", ZP }, { "STA", ZP }, { "STX", ZP }, { "???", IMP }, { "DEY", IMP }, { "???", IMP }, { "TXA", IMP }, { "???", IMP }, { "STY", ABS }, { "STA", ABS }, { "STX", ABS }, { "???", IMP }, { "BCC", REL }, { "STA", IZY }, { "???", IMP }, { "???", IMP }, { "STY", ZPX }, { "STA", ZPX }, { "STX", ZPY }, { "???", IMP }, { "TYA", IMP }, { "STA", ABY }, { "TXS", IMP }, { "???", IMP }, { "???", IMP }, { "STA", ABX }, { "???", IMP }, { "???", IMP }, { "LDY", IMM }, { "LDA", IZX }, { "LDX", IMM }, { "???", IMP }, { "LDY", ZP }, { "LDA", ZP }, { "LDX", ZP }, { "???", IMP }, { "TAY", IMP }, { "LDA", IMM }, { "TAX", IMP }, { "???", IMP }, { "LDY", ABS }, { "LDA", ABS }, { "LDX", ABS }, { "???", IMP }, { "BCS", REL }, { "LDA", IZY }, { "???", IMP }, { "???", IMP }, { "LDY", ZPX }, { "LDA", ZPX }, { "LDX", ZPY }, { "???", IMP }, { "CLV", IMP }, { "LDA", ABY }, { "TSX", IMP }, { "???", IMP }, { "LDY", ABX }, { "LDA", ABX }, { "LDX", ABY }, { "???", IMP }, { "CPY", IMM }, { "CMP", IZX }, { "???", IMP }, { "???", IMP }, { "CPY", ZP }, { "CMP", ZP }, { "DEC", ZP }, { "???", IMP }, { "INY", IMP }, { "CMP", IMM }, { "DEX", IMP }, { "???", IMP }, { "CPY", ABS }, { "CMP", ABS }, { "DEC", ABS }, { "???", IMP }, { "BNE", REL }, { "CMP", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "CMP", ZPX }, { "DEC", ZPX }, { "???", IMP }, { "CLD", IMP }, { "CMP", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "CMP", ABX }, { "DEC", ABX }, { "???", IMP }, { "CPX", IMM }, { "SBC", IZX }, { "???", IMP }, { "???", IMP }, { "CPX", ZP }, { "SBC", ZP }, { "INC", ZP }, { "???", IMP }, { "INX", IMP }, { "SBC", IMM }, { "NOP", IMP }, { "???", IMP }, { "CPX", ABS }, { "SBC", ABS }, { "INC", ABS }, { "???", IMP }, { "BEQ", REL }, { "SBC", IZY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "SBC", ZPX }, { "INC", ZPX }, { "???", IMP }, { "SED", IMP }, { "SBC", ABY }, { "???", IMP }, { "???", IMP }, { "???", IMP }, { "SBC", ABX }, { "INC", ABX }, { "???", IMP }
};

// ============================================================================
//  DUAL-OUTPUT STREAM (Echoes to USB monOut. + Captures for Web Supermon)
// ============================================================================
struct MonStream : public Print {
  bool capture = false;
  String webBuf = "";

  size_t write(uint8_t c) override {
    Serial.write(c);
    if (capture && c != '\r' && webBuf.length() < 8192) {
      webBuf += (char)c;
    }
    return 1;
  }

  size_t write(const uint8_t* buffer, size_t size) override {
    Serial.write(buffer, size);
    if (capture && buffer) {
      for (size_t i = 0; i < size && webBuf.length() < 8192; i++) {
        char c = (char)buffer[i];
        if (c != '\r') webBuf += c;
      }
    }
    return size;
  }

  void beginCapture() {
    webBuf = "";
    capture = true;
  }

  String endCapture() {
    capture = false;
    String out = webBuf;
    webBuf = "";
    while (out.startsWith("\n") || out.startsWith("\r")) out.remove(0, 1);
    while (out.endsWith("\n") || out.endsWith("\r")) out.remove(out.length() - 1);
    return out;
  }
} monOut;

struct Supermon {
  static constexpr int HIST_SIZE = 16;
  String lineBuf = "";
  uint16_t lastAddr = 0x0401;
  String cmdHist[HIST_SIZE];
  int histCount = 0;
  int histPos = -1;
  uint8_t escState = 0;

  void addHistory(const String& cmd) {
    if (cmd.length() == 0) return;
    if (histCount > 0 && cmdHist[0] == cmd) {
      histPos = -1;
      return;
    }
    int limit = (histCount < HIST_SIZE) ? histCount : (HIST_SIZE - 1);
    for (int i = limit; i > 0; i--) {
      cmdHist[i] = cmdHist[i - 1];
    }
    cmdHist[0] = cmd;
    if (histCount < HIST_SIZE) histCount++;
    histPos = -1;
  }

  void replaceInputLine(const String& newText) {
    while (lineBuf.length() > 0) {
      lineBuf.remove(lineBuf.length() - 1);
      Serial.print("\b \b");
    }
    lineBuf = newText;
    Serial.print(lineBuf);
  }

  static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  }

  static bool parseHexToken(const String& tok, uint32_t& outVal) {
    String s = tok;
    s.trim();
    if (s.startsWith("$")) s = s.substring(1);
    else if (s.startsWith("0x") || s.startsWith("0X")) s = s.substring(2);
    if (s.length() == 0) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < s.length(); i++) {
      int hv = hexVal(s[i]);
      if (hv < 0) return false;
      v = (v << 4) | (uint32_t)hv;
    }
    outVal = v;
    return true;
  }

  static int splitTokens(const String& str, String* tokens, int maxTokens) {
    int count = 0;
    int i = 0, n = str.length();
    while (i < n && count < maxTokens) {
      while (i < n && (str[i] == ' ' || str[i] == '\t' || str[i] == ',')) i++;
      if (i >= n) break;
      int start = i;
      while (i < n && str[i] != ' ' && str[i] != '\t' && str[i] != ',') i++;
      tokens[count++] = str.substring(start, i);
    }
    return count;
  }

  void printPrompt() {
    monOut.printf("\r\n[%s|%s] . ",
                  cpu6809Active ? "6809" : "6502",
                  emuPaused ? "PAUSED" : "RUN");
  }

  void printHelp() {
    monOut.println("\r\n--- SUPERMON COMMANDS ---");
    monOut.println("  R                 : Show CPU registers");
    monOut.println("  ; <vals...>       : Edit regs (; PC SR AC XR YR SP | ; PC CC A B DP X Y U S)");
    monOut.println("  ; REG=VAL         : Edit single reg (e.g. ; PC=C000 A=41 X=1000)");
    monOut.println("  M [start] [end]   : Memory hex/ASCII dump");
    monOut.println("  : addr b0 b1 ...  : Write hex bytes to memory");
    monOut.println("  D [start] [end]   : Disassemble (native 6502 / 6809)");
    monOut.println("  A addr mnemonic   : Assemble instruction (native 6502 / 6809)");
    monOut.println("  F start end byte  : Fill memory range");
    monOut.println("  T start end dest  : Transfer (copy) memory range");
    monOut.println("  C start end dest  : Compare memory ranges");
    monOut.println("  H start end bytes : Hunt (search) for byte sequence");
    monOut.println("  L \"name\" [ad] [sk]: Load file (PRG header, or raw at ad skipping sk)");
    monOut.println("  W \"name\" st en[RW]: Save memory range [st..en] to active drive");
    monOut.println("  B [addr] | BC     : Toggle breakpoint at addr, list BPs, or Clear all");
    monOut.println("  K [bank] [RW|WP]  : Switch RAM bank (SuperPET 0-F | 8096 0-3/OFF)");
    monOut.println("  P                 : Toggle CPU Pause / Resume");
    monOut.println("  S                 : Single-step 1 instruction (when paused)");
    monOut.println("  G [addr]          : Go / Resume execution (optional PC)");
    monOut.println("  I                 : Info (SuperPET/8096 banks, 6702, IEEE-488 drive)");
  }

  void handleBreakpointCmd(const String& rest) {
    String arg = rest;
    arg.trim();
    arg.toUpperCase();

    if (arg == "C" || arg == "CLEAR") {
      bpCount = 0;
      monOut.println("ALL BREAKPOINTS CLEARED");
      return;
    }

    if (arg.length() == 0) {
      if (bpCount == 0) {
        monOut.println("NO ACTIVE BREAKPOINTS");
      } else {
        monOut.print("ACTIVE BREAKPOINTS: ");
        for (uint8_t i = 0; i < bpCount; i++) {
          monOut.printf("$%04X ", bpList[i]);
        }
        monOut.println();
      }
      return;
    }

    uint32_t addr = 0;
    if (!parseHexToken(arg, addr)) {
      monOut.println("?SYNTAX ERROR (B ADDR | B | BC)");
      return;
    }
    uint16_t target = (uint16_t)addr;

    for (uint8_t i = 0; i < bpCount; i++) {
      if (bpList[i] == target) {
        for (uint8_t j = i; j + 1 < bpCount; j++) {
          bpList[j] = bpList[j + 1];
        }
        bpCount = bpCount - 1;
        monOut.printf("BREAKPOINT REMOVED AT $%04X\r\n", target);
        return;
      }
    }

    if (bpCount >= MAX_BREAKPOINTS) {
      monOut.printf("?MAX %d BREAKPOINTS REACHED\r\n", MAX_BREAKPOINTS);
      return;
    }

    bpList[bpCount] = target;
    bpCount = bpCount + 1;
    monOut.printf("BREAKPOINT SET AT $%04X\r\n", target);
  }

  void handleBankCmd(const String& rest) {
    if (hardwareModel != MODEL_SUPERPET && hardwareModel != MODEL_PET_8096) {
      monOut.println("NO EXPANDED MEMORY IN CURRENT MODEL (4032/8032)");
      return;
    }

    String toks[4];
    int n = splitTokens(rest, toks, 4);

    if (hardwareModel == MODEL_SUPERPET) {
      if (n == 0) {
        monOut.printf("SUPERPET BANK($EFFC)=$%02X (BANK %X at $9000-$9FFF, %s)\r\n",
                      regSuperBank, regSuperBank & 0x0F,
                      (regSuperBank & 0x10) ? "WP/READ-ONLY" : "R/W");
        return;
      }
      uint32_t b = 0;
      if (!parseHexToken(toks[0], b) || b > 0x0F) {
        monOut.println("?INVALID BANK (SUPERPET: K 0..F [RW|WP])");
        return;
      }
      uint8_t newReg = (regSuperBank & 0xF0) | (uint8_t)(b & 0x0F);
      if (n >= 2) {
        toks[1].toUpperCase();
        if (toks[1] == "WP" || toks[1] == "RO") newReg |= 0x10;
        else if (toks[1] == "RW") newReg &= ~0x10;
      }
      regSuperBank = newReg;
      monOut.printf("SUPERPET BANK=$%02X (BANK %X at $9000-$9FFF, %s)\r\n",
                    regSuperBank, regSuperBank & 0x0F,
                    (regSuperBank & 0x10) ? "WP/READ-ONLY" : "R/W");
      return;
    }

    if (hardwareModel == MODEL_PET_8096) {
      if (n == 0) {
        bool enabled = (reg8096Ctrl & 0x80) != 0;
        uint8_t loBank = (reg8096Ctrl & 0x04) ? 1 : 0;
        uint8_t hiBank = (reg8096Ctrl & 0x08) ? 3 : 2;
        monOut.printf("8096 CTRL($FFF0)=$%02X (%s | $9000-$BFFF=BANK %d, $C000-$FFFF=BANK %d)\r\n",
                      reg8096Ctrl, enabled ? "ENABLED" : "OFF", loBank, hiBank);
        return;
      }
      toks[0].toUpperCase();
      if (toks[0] == "OFF") {
        reg8096Ctrl = 0x00;
        monOut.println("8096 EXPANSION RAM OFF ($FFF0=$00)");
        return;
      }
      uint32_t b = 0;
      if (!parseHexToken(toks[0], b) || b > 3) {
        monOut.println("?INVALID BANK (8096: K 0..3 | K OFF)");
        return;
      }
      uint8_t ctrl = 0xC0;
      if (b == 1 || b == 3) ctrl |= 0x04;
      if (b == 2 || b == 3) ctrl |= 0x08;
      reg8096Ctrl = ctrl;
      monOut.printf("8096 EXPANSION BANK %lu ACTIVE ($FFF0=$%02X)\r\n", (unsigned long)b, reg8096Ctrl);
    }
  }

  void printSystemInfo() {
    monOut.printf("\r\nMODEL=%d | CPU=%s | PAUSED=%d | 80COL=%d | BPs=%u\r\n",
                  hardwareModel, cpu6809Active ? "6809" : "6502",
                  emuPaused ? 1 : 0, is80ColMode ? 1 : 0, bpCount);
    if (hardwareModel == MODEL_SUPERPET) {
      monOut.printf("SUPERPET: BANK($EFFC)=$%02X  CTRL($EFFE)=$%02X  6702=$%02X\r\n",
                    regSuperBank, regSuperCtrl, dongle6702.val);
    } else if (hardwareModel == MODEL_PET_8096) {
      monOut.printf("PET 8096: CTRL($FFF0)=$%02X\r\n", reg8096Ctrl);
    } else {
      monOut.println("EXPANSION RAM: NONE (STANDARD 32K PET)");
    }
    monOut.printf("DRIVE #8: '%s' | STATUS: %s",
                  drive2031.activeDrive.c_str(), drive2031.statusMsg.c_str());
    monOut.printf("IEEE2031: SA=$%02X | SENT=%u B | D64STREAM=%d (T=%u S=%u POS=%u/%u)\r\n",
                  drive2031.secAddr, (unsigned)drive2031.talkByteCount,
                  drive2031.isD64Stream ? 1 : 0,
                  drive2031.d64CurT, drive2031.d64CurS,
                  (unsigned)drive2031.d64SecPos, (unsigned)drive2031.d64SecEnd);
  }

  void printRegisters() {
    if (cpu6809Active) {
      monOut.println("\r\n   PC  CC  A  B DP    X    Y    U    S  [EFHINZVC]");
      monOut.printf("; %04X %02X %02X %02X %02X %04X %04X %04X %04X   %c%c%c%c%c%c%c%c\r\n",
                    cpu6809.PC, cpu6809.CC, cpu6809.A, cpu6809.B, cpu6809.DP,
                    cpu6809.X, cpu6809.Y, cpu6809.U, cpu6809.S,
                    (cpu6809.CC & 0x80) ? '1' : '0',
                    (cpu6809.CC & 0x40) ? '1' : '0',
                    (cpu6809.CC & 0x20) ? '1' : '0',
                    (cpu6809.CC & 0x10) ? '1' : '0',
                    (cpu6809.CC & 0x08) ? '1' : '0',
                    (cpu6809.CC & 0x04) ? '1' : '0',
                    (cpu6809.CC & 0x02) ? '1' : '0',
                    (cpu6809.CC & 0x01) ? '1' : '0');
    } else {
      monOut.println("\r\n   PC  SR AC XR YR SP  [NV-BDIZC]");
      monOut.printf("; %04X %02X %02X %02X %02X %02X   %c%c%c%c%c%c%c%c\r\n",
                    cpu.PC, cpu.P, cpu.A, cpu.X, cpu.Y, cpu.SP,
                    (cpu.P & 0x80) ? '1' : '0',
                    (cpu.P & 0x40) ? '1' : '0',
                    (cpu.P & 0x20) ? '1' : '0',
                    (cpu.P & 0x10) ? '1' : '0',
                    (cpu.P & 0x08) ? '1' : '0',
                    (cpu.P & 0x04) ? '1' : '0',
                    (cpu.P & 0x02) ? '1' : '0',
                    (cpu.P & 0x01) ? '1' : '0');
    }
  }

  void editRegisters(const String& args) {
    String toks[12];
    int n = splitTokens(args, toks, 12);
    if (n == 0) {
      printRegisters();
      return;
    }

    // Named register assignment mode: e.g. "; PC=C000 A=41"
    if (toks[0].indexOf('=') > 0) {
      for (int i = 0; i < n; i++) {
        int eq = toks[i].indexOf('=');
        if (eq <= 0) continue;
        String rName = toks[i].substring(0, eq);
        rName.toUpperCase();
        uint32_t val = 0;
        if (!parseHexToken(toks[i].substring(eq + 1), val)) continue;

        if (cpu6809Active) {
          if (rName == "PC") cpu6809.PC = (uint16_t)val;
          else if (rName == "CC" || rName == "SR") cpu6809.CC = (uint8_t)val;
          else if (rName == "A") cpu6809.A = (uint8_t)val;
          else if (rName == "B") cpu6809.B = (uint8_t)val;
          else if (rName == "D") cpu6809.setD((uint16_t)val);
          else if (rName == "DP") cpu6809.DP = (uint8_t)val;
          else if (rName == "X") cpu6809.X = (uint16_t)val;
          else if (rName == "Y") cpu6809.Y = (uint16_t)val;
          else if (rName == "U") cpu6809.U = (uint16_t)val;
          else if (rName == "S" || rName == "SP") cpu6809.S = (uint16_t)val;
        } else {
          if (rName == "PC") cpu.PC = (uint16_t)val;
          else if (rName == "SR" || rName == "P") cpu.P = (uint8_t)val;
          else if (rName == "AC" || rName == "A") cpu.A = (uint8_t)val;
          else if (rName == "XR" || rName == "X") cpu.X = (uint8_t)val;
          else if (rName == "YR" || rName == "Y") cpu.Y = (uint8_t)val;
          else if (rName == "SP" || rName == "S") cpu.SP = (uint8_t)val;
        }
      }
      printRegisters();
      return;
    }

    // Positional Supermon format: "; PC SR AC XR YR SP" or "; PC CC A B DP X Y U S"
    uint32_t vals[12];
    for (int i = 0; i < n; i++) {
      if (!parseHexToken(toks[i], vals[i])) {
        monOut.println("?SYNTAX ERROR");
        return;
      }
    }

    if (cpu6809Active) {
      if (n >= 1) cpu6809.PC = (uint16_t)vals[0];
      if (n >= 2) cpu6809.CC = (uint8_t)vals[1];
      if (n >= 3) cpu6809.A = (uint8_t)vals[2];
      if (n >= 4) cpu6809.B = (uint8_t)vals[3];
      if (n >= 5) cpu6809.DP = (uint8_t)vals[4];
      if (n >= 6) cpu6809.X = (uint16_t)vals[5];
      if (n >= 7) cpu6809.Y = (uint16_t)vals[6];
      if (n >= 8) cpu6809.U = (uint16_t)vals[7];
      if (n >= 9) cpu6809.S = (uint16_t)vals[8];
    } else {
      if (n >= 1) cpu.PC = (uint16_t)vals[0];
      if (n >= 2) cpu.P = (uint8_t)vals[1];
      if (n >= 3) cpu.A = (uint8_t)vals[2];
      if (n >= 4) cpu.X = (uint8_t)vals[3];
      if (n >= 5) cpu.Y = (uint8_t)vals[4];
      if (n >= 6) cpu.SP = (uint8_t)vals[5];
    }
    printRegisters();
  }

  void dumpMemory(uint16_t start, uint16_t end) {
    uint32_t addr = start;
    while (addr <= end) {
      monOut.printf("\r\n: %04X ", (uint16_t)addr);
      char asc[17];
      for (int i = 0; i < 16; i++) {
        if (addr + i <= end) {
          uint8_t b = pet_read((uint16_t)(addr + i));
          monOut.printf("%02X ", b);
          uint8_t c = b & 0x7F;
          asc[i] = (c >= 0x20 && c <= 0x7E) ? (char)c : '.';
        } else {
          monOut.print("   ");
          asc[i] = ' ';
        }
      }
      asc[16] = '\0';
      monOut.print(" ");
      monOut.print(asc);
      addr += 16;
    }
    monOut.println();
    lastAddr = (uint16_t)(end + 1);
  }

  // --- Native 6502 Disassembler ---
  uint16_t disasm6502(uint16_t pc, char* outBuf, size_t outLen) {
    uint8_t op = pet_read(pc);
    uint8_t b1 = pet_read(pc + 1);
    uint8_t b2 = pet_read(pc + 2);
    uint16_t w = b1 | ((uint16_t)b2 << 8);
    const Op65& info = tbl65[op];
    switch (info.mode) {
      case IMP: snprintf(outBuf, outLen, "%04X  %02X        %s", pc, op, info.m); return 1;
      case ACC: snprintf(outBuf, outLen, "%04X  %02X        %s A", pc, op, info.m); return 1;
      case IMM: snprintf(outBuf, outLen, "%04X  %02X %02X     %s #$%02X", pc, op, b1, info.m, b1); return 2;
      case ZP:  snprintf(outBuf, outLen, "%04X  %02X %02X     %s $%02X", pc, op, b1, info.m, b1); return 2;
      case ZPX: snprintf(outBuf, outLen, "%04X  %02X %02X     %s $%02X,X", pc, op, b1, info.m, b1); return 2;
      case ZPY: snprintf(outBuf, outLen, "%04X  %02X %02X     %s $%02X,Y", pc, op, b1, info.m, b1); return 2;
      case ABS: snprintf(outBuf, outLen, "%04X  %02X %02X %02X  %s $%04X", pc, op, b1, b2, info.m, w); return 3;
      case ABX: snprintf(outBuf, outLen, "%04X  %02X %02X %02X  %s $%04X,X", pc, op, b1, b2, info.m, w); return 3;
      case ABY: snprintf(outBuf, outLen, "%04X  %02X %02X %02X  %s $%04X,Y", pc, op, b1, b2, info.m, w); return 3;
      case IND: snprintf(outBuf, outLen, "%04X  %02X %02X %02X  %s ($%04X)", pc, op, b1, b2, info.m, w); return 3;
      case IZX: snprintf(outBuf, outLen, "%04X  %02X %02X     %s ($%02X,X)", pc, op, b1, info.m, b1); return 2;
      case IZY: snprintf(outBuf, outLen, "%04X  %02X %02X     %s ($%02X),Y", pc, op, b1, info.m, b1); return 2;
      case REL: {
        uint16_t tgt = pc + 2 + (int8_t)b1;
        snprintf(outBuf, outLen, "%04X  %02X %02X     %s $%04X", pc, op, b1, info.m, tgt);
        return 2;
      }
    }
    return 1;
  }

    // --- Native 6502 Single-Line Assembler ---
  int asm6502(uint16_t pc, const String& inst, uint8_t* outBytes) {
    String s = inst;
    s.trim();
    s.toUpperCase();
    if (s.length() < 3) return -1;
    String mnem = s.substring(0, 3);
    String opnd = (s.length() > 3) ? s.substring(3) : "";
    opnd.trim();

    uint8_t mode = IMP;
    uint32_t val = 0;
    if (opnd.length() == 0) {
      mode = IMP;
    } else if (opnd == "A") {
      mode = ACC;
    } else if (opnd.startsWith("#")) {
      if (!parseHexToken(opnd.substring(1), val)) return -1;
      mode = IMM;
    } else if (opnd.startsWith("(") && opnd.endsWith(",X)")) {
      if (!parseHexToken(opnd.substring(1, opnd.length() - 3), val)) return -1;
      mode = IZX;
    } else if (opnd.startsWith("(") && opnd.endsWith("),Y")) {
      if (!parseHexToken(opnd.substring(1, opnd.length() - 3), val)) return -1;
      mode = IZY;
    } else if (opnd.startsWith("(") && opnd.endsWith(")")) {
      if (!parseHexToken(opnd.substring(1, opnd.length() - 1), val)) return -1;
      mode = IND;
    } else if (opnd.endsWith(",X")) {
      String num = opnd.substring(0, opnd.length() - 2);
      if (!parseHexToken(num, val)) return -1;
      mode = (num.length() <= 3 && val <= 0xFF) ? ZPX : ABX;
    } else if (opnd.endsWith(",Y")) {
      String num = opnd.substring(0, opnd.length() - 2);
      if (!parseHexToken(num, val)) return -1;
      mode = (num.length() <= 3 && val <= 0xFF) ? ZPY : ABY;
    } else {
      if (!parseHexToken(opnd, val)) return -1;
      if (mnem == "BPL" || mnem == "BMI" || mnem == "BVC" || mnem == "BVS" ||
          mnem == "BCC" || mnem == "BCS" || mnem == "BNE" || mnem == "BEQ") {
        mode = REL;
      } else {
        mode = (opnd.length() <= 3 && val <= 0xFF && mnem != "JMP" && mnem != "JSR") ? ZP : ABS;
      }
    }

    int foundOp = -1;
    for (int i = 0; i < 256; i++) {
      if (mnem == tbl65[i].m && tbl65[i].mode == mode) {
        foundOp = i;
        break;
      }
    }
    if (foundOp < 0 && (mode == ZP || mode == ZPX || mode == ZPY)) {
      uint8_t altMode = (mode == ZP) ? ABS : (mode == ZPX) ? ABX : ABY;
      for (int i = 0; i < 256; i++) {
        if (mnem == tbl65[i].m && tbl65[i].mode == altMode) {
          foundOp = i;
          mode = altMode;
          break;
        }
      }
    }
    if (foundOp < 0) return -1;

    outBytes[0] = (uint8_t)foundOp;
    switch (mode) {
      case IMP:
      case ACC:
        return 1;
      case IMM:
      case ZP:
      case ZPX:
      case ZPY:
      case IZX:
      case IZY:
        outBytes[1] = (uint8_t)(val & 0xFF);
        return 2;
      case REL: {
        int32_t rel = (int32_t)val - (int32_t)(pc + 2);
        if (rel < -128 || rel > 127) return -1;
        outBytes[1] = (uint8_t)(rel & 0xFF);
        return 2;
      }
      case ABS:
      case ABX:
      case ABY:
      case IND:
        outBytes[1] = (uint8_t)(val & 0xFF);
        outBytes[2] = (uint8_t)((val >> 8) & 0xFF);
        return 3;
    }
    return -1;
  }

  void writeBytes(uint16_t addr, const String& args) {
    String toks[32];
    int n = splitTokens(args, toks, 32);
    for (int i = 0; i < n; i++) {
      uint32_t v = 0;
      if (parseHexToken(toks[i], v)) {
        pet_write((uint16_t)(addr + i), (uint8_t)(v & 0xFF));
      }
    }
    lastAddr = (uint16_t)(addr + n);
  }

  void fillMemory(uint16_t start, uint16_t end, uint8_t val) {
    for (uint32_t a = start; a <= end; a++) {
      pet_write((uint16_t)a, val);
    }
    monOut.printf("FILLED $%04X-$%04X WITH $%02X\r\n", start, end, val);
  }

  void transferMemory(uint16_t start, uint16_t end, uint16_t dest) {
    uint32_t len = (uint32_t)end - start + 1;
    if (dest < start) {
      for (uint32_t i = 0; i < len; i++) {
        pet_write((uint16_t)(dest + i), pet_read((uint16_t)(start + i)));
      }
    } else {
      for (int32_t i = (int32_t)len - 1; i >= 0; i--) {
        pet_write((uint16_t)(dest + i), pet_read((uint16_t)(start + i)));
      }
    }
    monOut.printf("TRANSFERRED %lu BYTES TO $%04X\r\n", (unsigned long)len, dest);
  }

  void compareMemory(uint16_t start, uint16_t end, uint16_t dest) {
    int diffs = 0;
    uint32_t len = (uint32_t)end - start + 1;
    for (uint32_t i = 0; i < len; i++) {
      uint8_t b1 = pet_read((uint16_t)(start + i));
      uint8_t b2 = pet_read((uint16_t)(dest + i));
      if (b1 != b2) {
        monOut.printf("DIFF %04X (%02X) != %04X (%02X)\r\n",
                      (uint16_t)(start + i), b1, (uint16_t)(dest + i), b2);
        if (++diffs >= 32) {
          monOut.println("...MAX 32 DIFFS SHOWN");
          break;
        }
      }
    }
    if (diffs == 0) monOut.println("MATCH OK");
  }

  void huntMemory(uint16_t start, uint16_t end, const uint8_t* pat, int patLen) {
    if (patLen <= 0) return;
    int hits = 0;
    for (uint32_t a = start; a + patLen - 1 <= end; a++) {
      bool ok = true;
      for (int j = 0; j < patLen; j++) {
        if (pet_read((uint16_t)(a + j)) != pat[j]) {
          ok = false;
          break;
        }
      }
      if (ok) {
        monOut.printf("FOUND AT $%04X\r\n", (uint16_t)a);
        if (++hits >= 32) break;
      }
    }
    if (hits == 0) monOut.println("NOT FOUND");
  }

  void disassembleRange(uint16_t start, uint16_t end, bool use6809) {
    uint32_t pc = start;
    char line[80];
    while (pc <= end) {
      uint16_t len = use6809
                       ? disasm6809((uint16_t)pc, line, sizeof(line))
                       : disasm6502((uint16_t)pc, line, sizeof(line));
      monOut.printf("\r\n. %s", line);
      pc += len;
    }
    monOut.println();
    lastAddr = (uint16_t)pc;
  }

  void loadFileCmd(const String& rest) {
    String arg = rest;
    arg.trim();
    if (arg.length() == 0) {
      monOut.println("?SYNTAX ERROR (L \"NAME\" [ADDR] [SKIP])");
      return;
    }

    String fname = "";
    String tail = "";
    if (arg.startsWith("\"")) {
      int q2 = arg.indexOf('"', 1);
      if (q2 <= 1) {
        monOut.println("?SYNTAX ERROR (MISSING QUOTE)");
        return;
      }
      fname = arg.substring(1, q2);
      tail = arg.substring(q2 + 1);
    } else {
      int sp = arg.indexOf(' ');
      fname = (sp > 0) ? arg.substring(0, sp) : arg;
      tail = (sp > 0) ? arg.substring(sp + 1) : "";
    }
    fname.trim();
    tail.trim();

    String toks[4];
    int n = splitTokens(tail, toks, 4);
    bool hasCustomAddr = false;
    uint32_t customAddr = 0;
    uint32_t skipBytes = 0;

    if (n >= 1) {
      if (!parseHexToken(toks[0], customAddr) || customAddr > 0xFFFF) {
        monOut.println("?INVALID ADDRESS");
        return;
      }
      hasCustomAddr = true;
    }
    if (n >= 2) {
      if (!parseHexToken(toks[1], skipBytes)) {
        monOut.println("?INVALID SKIP COUNT");
        return;
      }
    }

    bool wasPaused = emuPaused;
    emuPaused = true;
    delay(10);

    if (drive2031.isD64Mounted()) {
      if (!drive2031.d64ReadPrg(fname, true) || drive2031.prgMemLen == 0) {
        monOut.printf("?FILE NOT FOUND IN D64: %s\r\n", fname.c_str());
        emuPaused = wasPaused;
        return;
      }
      size_t totalLen = drive2031.prgMemLen;
      size_t idx = (size_t)skipBytes;
      uint16_t startAddr = 0;

      if (hasCustomAddr) {
        startAddr = (uint16_t)customAddr;
      } else {
        if (idx + 2 > totalLen) {
          monOut.println("?FILE TOO SHORT FOR PRG HEADER");
          drive2031.isMemPrg = false;
          emuPaused = wasPaused;
          return;
        }
        startAddr = drive2031.prgMemBuf[idx] | ((uint16_t)drive2031.prgMemBuf[idx + 1] << 8);
        idx += 2;
      }

      uint32_t ptr = startAddr;
      uint32_t loaded = 0;
      while (idx < totalLen && ptr <= 0xFFFF) {
        pet_write((uint16_t)ptr, drive2031.prgMemBuf[idx]);
        ptr++;
        idx++;
        loaded++;
      }
      drive2031.isMemPrg = false;

      if (!cpu6809Active && !hasCustomAddr && startAddr == 0x0401) {
        finalizeBasicPointers(startAddr, (uint16_t)ptr);
      }
      lastAddr = (uint16_t)ptr;
      monOut.printf("LOADED %lu BYTES ($%04X-$%04X) FROM D64 '%s' (TOTAL FILE=%u B)\r\n",
                    (unsigned long)loaded, startAddr,
                    (uint16_t)(loaded > 0 ? ptr - 1 : startAddr),
                    fname.c_str(), (unsigned)totalLen);
      emuPaused = wasPaused;
      return;
    }

    String path = drive2031.resolvePath(fname);
    File f = LittleFS.open(path, "r");
    if (!f) {
      monOut.printf("?FILE NOT FOUND: %s\r\n", path.c_str());
      emuPaused = wasPaused;
      return;
    }

    size_t totalLen = f.size();
    if (skipBytes > 0) f.seek(skipBytes);

    uint16_t startAddr = 0;
    if (hasCustomAddr) {
      startAddr = (uint16_t)customAddr;
    } else {
      if (f.available() < 2) {
        monOut.println("?FILE TOO SHORT FOR PRG HEADER");
        f.close();
        emuPaused = wasPaused;
        return;
      }
      uint8_t lo = f.read();
      uint8_t hi = f.read();
      startAddr = ((uint16_t)hi << 8) | lo;
    }

    uint32_t ptr = startAddr;
    uint32_t loaded = 0;
    while (f.available() && ptr <= 0xFFFF) {
      pet_write((uint16_t)ptr, (uint8_t)f.read());
      ptr++;
      loaded++;
    }
    f.close();

    if (!cpu6809Active && !hasCustomAddr && startAddr == 0x0401) {
      finalizeBasicPointers(startAddr, (uint16_t)ptr);
    }
    lastAddr = (uint16_t)ptr;
    monOut.printf("LOADED %lu BYTES ($%04X-$%04X) FROM '%s' (TOTAL FILE=%u B)\r\n",
                  (unsigned long)loaded, startAddr,
                  (uint16_t)(loaded > 0 ? ptr - 1 : startAddr),
                  path.c_str(), (unsigned)totalLen);
    emuPaused = wasPaused;
  }

  void saveFileCmd(const String& rest) {
    if (!drive2031.ensurePrgBuf()) {
      monOut.println("?OUT OF MEMORY");
      return;
    }

    String arg = rest;
    arg.trim();
    if (arg.length() == 0) {
      monOut.println("?SYNTAX ERROR (W \"NAME\" START END [RAW])");
      return;
    }

    String fname = "";
    String tail = "";
    if (arg.startsWith("\"")) {
      int q2 = arg.indexOf('"', 1);
      if (q2 <= 1) {
        monOut.println("?SYNTAX ERROR (MISSING QUOTE)");
        return;
      }
      fname = arg.substring(1, q2);
      tail = arg.substring(q2 + 1);
    } else {
      int sp = arg.indexOf(' ');
      fname = (sp > 0) ? arg.substring(0, sp) : arg;
      tail = (sp > 0) ? arg.substring(sp + 1) : "";
    }
    fname.trim();
    tail.trim();

    String toks[4];
    int n = splitTokens(tail, toks, 4);
    uint32_t startAddr = 0, endAddr = 0;
    if (n < 2 || !parseHexToken(toks[0], startAddr) || !parseHexToken(toks[1], endAddr) ||
        startAddr > 0xFFFF || endAddr > 0xFFFF || endAddr < startAddr) {
      monOut.println("?SYNTAX ERROR (W \"NAME\" START END [RAW])");
      return;
    }

    bool rawMode = false;
    if (n >= 3) {
      toks[2].toUpperCase();
      if (toks[2] == "RAW") rawMode = true;
    }

    uint32_t dataLen = endAddr - startAddr + 1;
    uint32_t totalBytes = dataLen + (rawMode ? 0 : 2);
    if (totalBytes > Commodore2031::PRG_BUF_SIZE) {
      monOut.println("?RANGE TOO LARGE (MAX 32KB)");
      return;
    }

    size_t p = 0;
    if (!rawMode) {
      drive2031.prgMemBuf[p++] = (uint8_t)(startAddr & 0xFF);
      drive2031.prgMemBuf[p++] = (uint8_t)((startAddr >> 8) & 0xFF);
    }
    for (uint32_t a = startAddr; a <= endAddr; a++) {
      drive2031.prgMemBuf[p++] = pet_read((uint16_t)a);
    }

       beginSafeFlashOp();
    if (drive2031.isD64Mounted()) {
      String target = fname;
      if (!target.startsWith("@")) target = "@0:" + target;
      if (drive2031.d64WritePrg(target, drive2031.prgMemBuf, p)) {
        monOut.printf("SAVED %u BYTES ($%04X-$%04X) TO D64 '%s'\r\n",
                      (unsigned)p, (uint16_t)startAddr, (uint16_t)endAddr, fname.c_str());
      } else {
        monOut.println("?D64 WRITE ERROR / DISK FULL");
      }
      endSafeFlashOp();
      return;
    }

    String clean = fname;
    if (clean.startsWith("@")) clean = clean.substring(1);
    if (clean.length() >= 2 && isDigit(clean[0]) && clean[1] == ':') clean = clean.substring(2);
    clean.trim();
    if (!rawMode && !clean.endsWith(".prg") && !clean.endsWith(".PRG")) clean += ".prg";
    String fullPath = drive2031.activeDrive + "/" + clean;

    File f = LittleFS.open(fullPath, "w");
    if (!f) {
      monOut.printf("?FILE OPEN ERROR: %s\r\n", fullPath.c_str());
      endSafeFlashOp();
      return;
    }
    size_t written = f.write(drive2031.prgMemBuf, p);
    f.flush();
    f.close();
    endSafeFlashOp();
    monOut.printf("SAVED %u BYTES ($%04X-$%04X) TO '%s'\r\n",
                  (unsigned)written, (uint16_t)startAddr, (uint16_t)endAddr, fullPath.c_str());
  }

  void executeCommand(String rawLine) {
    rawLine.trim();
    if (rawLine.length() == 0) return;

    char cmd = toupper(rawLine[0]);
    String rest = rawLine.substring(1);
    rest.trim();

    if (cmd == '?' || rawLine.equalsIgnoreCase("HELP")) {
      printHelp();
      return;
    }

    if (cmd == 'L') {
      loadFileCmd(rest);
      return;
    }

    if (cmd == 'W') {
      saveFileCmd(rest);
      return;
    }

    if (cmd == 'B') {
      handleBreakpointCmd(rest);
      return;
    }

    if (cmd == 'K') {
      handleBankCmd(rest);
      return;
    }

    if (cmd == 'P') {
      emuPaused = !emuPaused;
      monOut.printf("\r\nCPU %s\r\n", emuPaused ? "PAUSED" : "RUNNING");
      if (emuPaused) printRegisters();
      return;
    }

    if (cmd == 'R') {
      printRegisters();
      return;
    }

    if (cmd == ';') {
      editRegisters(rest);
      return;
    }

    if (cmd == 'I') {
      printSystemInfo();
      return;
    }

    if (cmd == 'S') {
      if (!emuPaused) {
        monOut.println("?PRESS P TO PAUSE BEFORE STEPPING");
        return;
      }
      if (cpu6809Active) cpu6809.step();
      else cpu.step();
      printRegisters();
      char line[80];
      uint16_t pc = cpu6809Active ? cpu6809.PC : cpu.PC;
      if (cpu6809Active) disasm6809(pc, line, sizeof(line));
      else disasm6502(pc, line, sizeof(line));
      monOut.printf(". %s\r\n", line);
      return;
    }

    if (cmd == 'G') {
      if (rest.length() > 0) {
        uint32_t addr = 0;
        if (parseHexToken(rest, addr)) {
          if (cpu6809Active) cpu6809.PC = (uint16_t)addr;
          else cpu.PC = (uint16_t)addr;
        }
      }
      uint16_t curPC = cpu6809Active ? cpu6809.PC : cpu.PC;
      if (emuPaused && checkBreakpoint(curPC)) {
        if (cpu6809Active) cpu6809.step();
        else cpu.step();
      }
      emuPaused = false;
      monOut.println("GO");
      return;
    }

    if (cmd == ':') {
      String toks[34];
      int n = splitTokens(rest, toks, 34);
      uint32_t addr = 0;
      if (n >= 2 && parseHexToken(toks[0], addr)) {
        int idx = rest.indexOf(toks[0]) + toks[0].length();
        writeBytes((uint16_t)addr, rest.substring(idx));
        monOut.printf("WROTE %d BYTES AT $%04X\r\n", n - 1, (uint16_t)addr);
      } else {
        monOut.println("?SYNTAX ERROR");
      }
      return;
    }

    if (cmd == 'M') {
      String toks[4];
      int n = splitTokens(rest, toks, 4);
      uint32_t s = lastAddr, e = lastAddr + 0x7F;
      if (n >= 1 && !parseHexToken(toks[0], s)) { monOut.println("?SYNTAX ERROR"); return; }
      if (n >= 2 && !parseHexToken(toks[1], e)) { monOut.println("?SYNTAX ERROR"); return; }
      if (n == 1) e = s + 0x7F;
      dumpMemory((uint16_t)s, (uint16_t)e);
      return;
    }

    if (cmd == 'D') {
      bool use6809 = cpu6809Active;
      String dArgs = rest;
      if (dArgs.startsWith("65")) { use6809 = false; dArgs = dArgs.substring(2); dArgs.trim(); }
      else if (dArgs.startsWith("68")) { use6809 = true; dArgs = dArgs.substring(2); dArgs.trim(); }

      String toks[4];
      int n = splitTokens(dArgs, toks, 4);
      uint32_t s = lastAddr, e = lastAddr + 0x1F;
      if (n >= 1 && !parseHexToken(toks[0], s)) { monOut.println("?SYNTAX ERROR"); return; }
      if (n >= 2 && !parseHexToken(toks[1], e)) { monOut.println("?SYNTAX ERROR"); return; }
      if (n == 1) e = s + 0x1F;
      disassembleRange((uint16_t)s, (uint16_t)e, use6809);
      return;
    }

    if (cmd == 'A') {
      int sp = rest.indexOf(' ');
      if (sp <= 0) { monOut.println("?SYNTAX ERROR (A ADDR INST)"); return; }
      uint32_t addr = 0;
      if (!parseHexToken(rest.substring(0, sp), addr)) { monOut.println("?SYNTAX ERROR"); return; }
      String inst = rest.substring(sp + 1);
      uint8_t bytes[6];
      int len = cpu6809Active
                  ? asm6809((uint16_t)addr, inst, bytes)
                  : asm6502((uint16_t)addr, inst, bytes);
      if (len <= 0) {
        monOut.println("?ASSEMBLE ERROR");
        return;
      }
      for (int i = 0; i < len; i++) {
        pet_write((uint16_t)(addr + i), bytes[i]);
      }
      char line[80];
      if (cpu6809Active) disasm6809((uint16_t)addr, line, sizeof(line));
      else disasm6502((uint16_t)addr, line, sizeof(line));
      monOut.printf("A %s\r\nNEXT: $%04X\r\n", line, (uint16_t)(addr + len));
      lastAddr = (uint16_t)(addr + len);
      return;
    }

    if (cmd == 'F' || cmd == 'T' || cmd == 'C') {
      String toks[4];
      int n = splitTokens(rest, toks, 4);
      uint32_t a1 = 0, a2 = 0, a3 = 0;
      if (n < 3 || !parseHexToken(toks[0], a1) || !parseHexToken(toks[1], a2) || !parseHexToken(toks[2], a3)) {
        monOut.println("?SYNTAX ERROR");
        return;
      }
      if (cmd == 'F') fillMemory((uint16_t)a1, (uint16_t)a2, (uint8_t)a3);
      else if (cmd == 'T') transferMemory((uint16_t)a1, (uint16_t)a2, (uint16_t)a3);
      else compareMemory((uint16_t)a1, (uint16_t)a2, (uint16_t)a3);
      return;
    }

    if (cmd == 'H') {
      String toks[20];
      int n = splitTokens(rest, toks, 20);
      uint32_t s = 0, e = 0;
      if (n < 3 || !parseHexToken(toks[0], s) || !parseHexToken(toks[1], e)) {
        monOut.println("?SYNTAX ERROR");
        return;
      }
      uint8_t pat[16];
      int pLen = 0;
      for (int i = 2; i < n && pLen < 16; i++) {
        uint32_t b = 0;
        if (!parseHexToken(toks[i], b)) { monOut.println("?SYNTAX ERROR"); return; }
        pat[pLen++] = (uint8_t)b;
      }
      huntMemory((uint16_t)s, (uint16_t)e, pat, pLen);
      return;
    }

    monOut.println("?UNKNOWN COMMAND (TYPE ? FOR HELP)");
  }

  String executeWebCommand(const String& rawLine) {
    monOut.beginCapture();
    executeCommand(rawLine);
    String res = monOut.endCapture();
    if (res.length() == 0) res = "OK";
    return res;
  }

  void poll() {
    if (bpJustHit) {
      bpJustHit = false;
      monOut.printf("\r\n*** BREAKPOINT HIT AT $%04X ***", bpHitAddr);
      printRegisters();
      char line[80];
      if (cpu6809Active) disasm6809(bpHitAddr, line, sizeof(line));
      else disasm6502(bpHitAddr, line, sizeof(line));
      monOut.printf(". %s\r\n", line);
      printPrompt();
    }

    while (Serial.available() > 0) {
      char c = (char)Serial.read();

      if (escState == 1) {
        escState = (c == '[') ? 2 : 0;
        continue;
      }
      if (escState == 2) {
        escState = 0;
        if (c == 'A' && histCount > 0) {
          if (histPos + 1 < histCount) histPos++;
          replaceInputLine(cmdHist[histPos]);
        } else if (c == 'B') {
          if (histPos > 0) {
            histPos--;
            replaceInputLine(cmdHist[histPos]);
          } else if (histPos == 0) {
            histPos = -1;
            replaceInputLine("");
          }
        }
        continue;
      }

      if (c == 0x1B) {
        escState = 1;
      } else if (c == '\r' || c == '\n') {
        if (lineBuf.length() > 0) {
          Serial.println();
          addHistory(lineBuf);
          executeCommand(lineBuf);
          lineBuf = "";
          histPos = -1;
          printPrompt();
        }
      } else if (c == 0x08 || c == 0x7F) {
        if (lineBuf.length() > 0) {
          lineBuf.remove(lineBuf.length() - 1);
          Serial.print("\b \b");
        }
      } else if (c >= 0x20 && c <= 0x7E) {
        if (lineBuf.length() < 96) {
          lineBuf += c;
          Serial.print(c);
        }
      }
    }
  }

};
// ============================================================================
//  NATIVE MOTOROLA 6809 DISASSEMBLER & SINGLE-LINE ASSEMBLER
// ============================================================================

inline uint16_t format6809Indexed(uint16_t pc, uint16_t& idxBytes, char* opBuf, size_t opLen) {
  static const char regNames[4] = { 'X', 'Y', 'U', 'S' };
  uint8_t pb = pet_read(pc);
  idxBytes = 1;
  char r = regNames[(pb >> 5) & 0x03];

  if ((pb & 0x80) == 0) {
    int8_t off5 = (pb & 0x10) ? (int8_t)(pb | 0xE0) : (int8_t)(pb & 0x0F);
    snprintf(opBuf, opLen, "%d,%c", off5, r);
    return 1;
  }

  bool ind = (pb & 0x10) != 0;
  char inner[32];
  switch (pb & 0x0F) {
    case 0x00: snprintf(inner, sizeof(inner), ",%c+", r); break;
    case 0x01: snprintf(inner, sizeof(inner), ",%c++", r); break;
    case 0x02: snprintf(inner, sizeof(inner), ",-%c", r); break;
    case 0x03: snprintf(inner, sizeof(inner), ",--%c", r); break;
    case 0x04: snprintf(inner, sizeof(inner), ",%c", r); break;
    case 0x05: snprintf(inner, sizeof(inner), "B,%c", r); break;
    case 0x06: snprintf(inner, sizeof(inner), "A,%c", r); break;
    case 0x08:
      {
        int8_t d = (int8_t)pet_read(pc + 1);
        idxBytes = 2;
        snprintf(inner, sizeof(inner), "$%02X,%c", (uint8_t)d, r);
        break;
      }
    case 0x09:
      {
        uint16_t d = ((uint16_t)pet_read(pc + 1) << 8) | pet_read(pc + 2);
        idxBytes = 3;
        snprintf(inner, sizeof(inner), "$%04X,%c", d, r);
        break;
      }
    case 0x0B: snprintf(inner, sizeof(inner), "D,%c", r); break;
    case 0x0C:
      {
        int8_t d = (int8_t)pet_read(pc + 1);
        idxBytes = 2;
        snprintf(inner, sizeof(inner), "$%04X,PCR", (uint16_t)(pc + 2 + d));
        break;
      }
    case 0x0D:
      {
        int16_t d = (int16_t)(((uint16_t)pet_read(pc + 1) << 8) | pet_read(pc + 2));
        idxBytes = 3;
        snprintf(inner, sizeof(inner), "$%04X,PCR", (uint16_t)(pc + 3 + d));
        break;
      }
    case 0x0F:
      {
        uint16_t d = ((uint16_t)pet_read(pc + 1) << 8) | pet_read(pc + 2);
        idxBytes = 3;
        snprintf(inner, sizeof(inner), "$%04X", d);
        break;
      }
    default: snprintf(inner, sizeof(inner), "?%02X", pb); break;
  }

  if (ind) snprintf(opBuf, opLen, "[%s]", inner);
  else snprintf(opBuf, opLen, "%s", inner);
  return idxBytes;
}

inline void format6809RegList(uint8_t mask, bool isU, char* buf, size_t len) {
  const char* names[8] = { "CC", "A", "B", "DP", "X", "Y", isU ? "S" : "U", "PC" };
  buf[0] = '\0';
  bool first = true;
  for (int i = 0; i < 8; i++) {
    if (mask & (1 << i)) {
      if (!first) strncat(buf, ",", len - strlen(buf) - 1);
      strncat(buf, names[i], len - strlen(buf) - 1);
      first = false;
    }
  }
}

inline uint16_t disasm6809(uint16_t pc, char* outBuf, size_t outLen) {
  enum M68 { INH,
             IMM8,
             IMM16,
             DIR,
             IDX,
             EXT,
             REL8,
             REL16,
             REG8,
             PSHS,
             PSHU };
  struct Op68 {
    const char* m;
    uint8_t mode;
  };

  static const Op68 page1[256] = {
    { "NEG", DIR }, { "???", INH }, { "???", INH }, { "COM", DIR }, { "LSR", DIR }, { "???", INH }, { "ROR", DIR }, { "ASR", DIR }, { "ASL", DIR }, { "ROL", DIR }, { "DEC", DIR }, { "???", INH }, { "INC", DIR }, { "TST", DIR }, { "JMP", DIR }, { "CLR", DIR }, { "PG2", INH }, { "PG3", INH }, { "NOP", INH }, { "SYNC", INH }, { "???", INH }, { "???", INH }, { "LBRA", REL16 }, { "LBSR", REL16 }, { "???", INH }, { "DAA", INH }, { "ORCC", IMM8 }, { "???", INH }, { "ANDCC", IMM8 }, { "SEX", INH }, { "EXG", REG8 }, { "TFR", REG8 }, { "BRA", REL8 }, { "BRN", REL8 }, { "BHI", REL8 }, { "BLS", REL8 }, { "BCC", REL8 }, { "BCS", REL8 }, { "BNE", REL8 }, { "BEQ", REL8 }, { "BVC", REL8 }, { "BVS", REL8 }, { "BPL", REL8 }, { "BMI", REL8 }, { "BGE", REL8 }, { "BLT", REL8 }, { "BGT", REL8 }, { "BLE", REL8 }, { "LEAX", IDX }, { "LEAY", IDX }, { "LEAS", IDX }, { "LEAU", IDX }, { "PSHS", PSHS }, { "PULS", PSHS }, { "PSHU", PSHU }, { "PULU", PSHU }, { "???", INH }, { "RTS", INH }, { "ABX", INH }, { "RTI", INH }, { "CWAI", IMM8 }, { "MUL", INH }, { "???", INH }, { "SWI", INH }, { "NEGA", INH }, { "???", INH }, { "???", INH }, { "COMA", INH }, { "LSRA", INH }, { "???", INH }, { "RORA", INH }, { "ASRA", INH }, { "ASLA", INH }, { "ROLA", INH }, { "DECA", INH }, { "???", INH }, { "INCA", INH }, { "TSTA", INH }, { "???", INH }, { "CLRA", INH }, { "NEGB", INH }, { "???", INH }, { "???", INH }, { "COMB", INH }, { "LSRB", INH }, { "???", INH }, { "RORB", INH }, { "ASRB", INH }, { "ASLB", INH }, { "ROLB", INH }, { "DECB", INH }, { "???", INH }, { "INCB", INH }, { "TSTB", INH }, { "???", INH }, { "CLRB", INH }, { "NEG", IDX }, { "???", INH }, { "???", INH }, { "COM", IDX }, { "LSR", IDX }, { "???", INH }, { "ROR", IDX }, { "ASR", IDX }, { "ASL", IDX }, { "ROL", IDX }, { "DEC", IDX }, { "???", INH }, { "INC", IDX }, { "TST", IDX }, { "JMP", IDX }, { "CLR", IDX }, { "NEG", EXT }, { "???", INH }, { "???", INH }, { "COM", EXT }, { "LSR", EXT }, { "???", INH }, { "ROR", EXT }, { "ASR", EXT }, { "ASL", EXT }, { "ROL", EXT }, { "DEC", EXT }, { "???", INH }, { "INC", EXT }, { "TST", EXT }, { "JMP", EXT }, { "CLR", EXT }, { "SUBA", IMM8 }, { "CMPA", IMM8 }, { "SBCA", IMM8 }, { "SUBD", IMM16 }, { "ANDA", IMM8 }, { "BITA", IMM8 }, { "LDA", IMM8 }, { "???", INH }, { "EORA", IMM8 }, { "ADCA", IMM8 }, { "ORA", IMM8 }, { "ADDA", IMM8 }, { "CMPX", IMM16 }, { "BSR", REL8 }, { "LDX", IMM16 }, { "???", INH }, { "SUBA", DIR }, { "CMPA", DIR }, { "SBCA", DIR }, { "SUBD", DIR }, { "ANDA", DIR }, { "BITA", DIR }, { "LDA", DIR }, { "STA", DIR }, { "EORA", DIR }, { "ADCA", DIR }, { "ORA", DIR }, { "ADDA", DIR }, { "CMPX", DIR }, { "JSR", DIR }, { "LDX", DIR }, { "STX", DIR }, { "SUBA", IDX }, { "CMPA", IDX }, { "SBCA", IDX }, { "SUBD", IDX }, { "ANDA", IDX }, { "BITA", IDX }, { "LDA", IDX }, { "STA", IDX }, { "EORA", IDX }, { "ADCA", IDX }, { "ORA", IDX }, { "ADDA", IDX }, { "CMPX", IDX }, { "JSR", IDX }, { "LDX", IDX }, { "STX", IDX }, { "SUBA", EXT }, { "CMPA", EXT }, { "SBCA", EXT }, { "SUBD", EXT }, { "ANDA", EXT }, { "BITA", EXT }, { "LDA", EXT }, { "STA", EXT }, { "EORA", EXT }, { "ADCA", EXT }, { "ORA", EXT }, { "ADDA", EXT }, { "CMPX", EXT }, { "JSR", EXT }, { "LDX", EXT }, { "STX", EXT }, { "SUBB", IMM8 }, { "CMPB", IMM8 }, { "SBCB", IMM8 }, { "ADDD", IMM16 }, { "ANDB", IMM8 }, { "BITB", IMM8 }, { "LDB", IMM8 }, { "???", INH }, { "EORB", IMM8 }, { "ADCB", IMM8 }, { "ORB", IMM8 }, { "ADDB", IMM8 }, { "LDD", IMM16 }, { "???", INH }, { "LDU", IMM16 }, { "???", INH }, { "SUBB", DIR }, { "CMPB", DIR }, { "SBCB", DIR }, { "ADDD", DIR }, { "ANDB", DIR }, { "BITB", DIR }, { "LDB", DIR }, { "STB", DIR }, { "EORB", DIR }, { "ADCB", DIR }, { "ORB", DIR }, { "ADDB", DIR }, { "LDD", DIR }, { "STD", DIR }, { "LDU", DIR }, { "STU", DIR }, { "SUBB", IDX }, { "CMPB", IDX }, { "SBCB", IDX }, { "ADDD", IDX }, { "ANDB", IDX }, { "BITB", IDX }, { "LDB", IDX }, { "STB", IDX }, { "EORB", IDX }, { "ADCB", IDX }, { "ORB", IDX }, { "ADDB", IDX }, { "LDD", IDX }, { "STD", IDX }, { "LDU", IDX }, { "STU", IDX }, { "SUBB", EXT }, { "CMPB", EXT }, { "SBCB", EXT }, { "ADDD", EXT }, { "ANDB", EXT }, { "BITB", EXT }, { "LDB", EXT }, { "STB", EXT }, { "EORB", EXT }, { "ADCB", EXT }, { "ORB", EXT }, { "ADDB", EXT }, { "LDD", EXT }, { "STD", EXT }, { "LDU", EXT }, { "STU", EXT }
  };

  uint8_t op = pet_read(pc);
  uint16_t cur = pc + 1;
  const char* mnem = page1[op].m;
  uint8_t mode = page1[op].mode;

  if (op == 0x10 || op == 0x11) {
    uint8_t op2 = pet_read(cur++);
    mnem = "???";
    mode = INH;
    if (op == 0x10) {
      static const char* lbr[16] = {
        "LBRA", "LBRN", "LBHI", "LBLS", "LBCC", "LBCS", "LBNE", "LBEQ",
        "LBVC", "LBVS", "LBPL", "LBMI", "LBGE", "LBLT", "LBGT", "LBLE"
      };
      if (op2 >= 0x20 && op2 <= 0x2F) {
        mnem = lbr[op2 & 0x0F];
        mode = REL16;
      } else if (op2 == 0x3F) {
        mnem = "SWI2";
        mode = INH;
      } else if (op2 == 0x83) {
        mnem = "CMPD";
        mode = IMM16;
      } else if (op2 == 0x93) {
        mnem = "CMPD";
        mode = DIR;
      } else if (op2 == 0xA3) {
        mnem = "CMPD";
        mode = IDX;
      } else if (op2 == 0xB3) {
        mnem = "CMPD";
        mode = EXT;
      } else if (op2 == 0x8C) {
        mnem = "CMPY";
        mode = IMM16;
      } else if (op2 == 0x9C) {
        mnem = "CMPY";
        mode = DIR;
      } else if (op2 == 0xAC) {
        mnem = "CMPY";
        mode = IDX;
      } else if (op2 == 0xBC) {
        mnem = "CMPY";
        mode = EXT;
      } else if (op2 == 0x8E) {
        mnem = "LDY";
        mode = IMM16;
      } else if (op2 == 0x9E) {
        mnem = "LDY";
        mode = DIR;
      } else if (op2 == 0xAE) {
        mnem = "LDY";
        mode = IDX;
      } else if (op2 == 0xBE) {
        mnem = "LDY";
        mode = EXT;
      } else if (op2 == 0x9F) {
        mnem = "STY";
        mode = DIR;
      } else if (op2 == 0xAF) {
        mnem = "STY";
        mode = IDX;
      } else if (op2 == 0xBF) {
        mnem = "STY";
        mode = EXT;
      } else if (op2 == 0xCE) {
        mnem = "LDS";
        mode = IMM16;
      } else if (op2 == 0xDE) {
        mnem = "LDS";
        mode = DIR;
      } else if (op2 == 0xEE) {
        mnem = "LDS";
        mode = IDX;
      } else if (op2 == 0xFE) {
        mnem = "LDS";
        mode = EXT;
      } else if (op2 == 0xDF) {
        mnem = "STS";
        mode = DIR;
      } else if (op2 == 0xEF) {
        mnem = "STS";
        mode = IDX;
      } else if (op2 == 0xFF) {
        mnem = "STS";
        mode = EXT;
      }
    } else {
      if (op2 == 0x3F) {
        mnem = "SWI3";
        mode = INH;
      } else if (op2 == 0x83) {
        mnem = "CMPU";
        mode = IMM16;
      } else if (op2 == 0x93) {
        mnem = "CMPU";
        mode = DIR;
      } else if (op2 == 0xA3) {
        mnem = "CMPU";
        mode = IDX;
      } else if (op2 == 0xB3) {
        mnem = "CMPU";
        mode = EXT;
      } else if (op2 == 0x8C) {
        mnem = "CMPS";
        mode = IMM16;
      } else if (op2 == 0x9C) {
        mnem = "CMPS";
        mode = DIR;
      } else if (op2 == 0xAC) {
        mnem = "CMPS";
        mode = IDX;
      } else if (op2 == 0xBC) {
        mnem = "CMPS";
        mode = EXT;
      }
    }
  }

  char opStr[40] = "";
  uint16_t totalLen = cur - pc;

  switch (mode) {
    case INH:
      break;
    case IMM8:
      {
        uint8_t v = pet_read(cur++);
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "#$%02X", v);
        break;
      }
    case IMM16:
      {
        uint16_t v = ((uint16_t)pet_read(cur) << 8) | pet_read(cur + 1);
        cur += 2;
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "#$%04X", v);
        break;
      }
    case DIR:
      {
        uint8_t v = pet_read(cur++);
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "<$%02X", v);
        break;
      }
    case EXT:
      {
        uint16_t v = ((uint16_t)pet_read(cur) << 8) | pet_read(cur + 1);
        cur += 2;
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "$%04X", v);
        break;
      }
    case REL8:
      {
        int8_t d = (int8_t)pet_read(cur++);
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "$%04X", (uint16_t)(cur + d));
        break;
      }
    case REL16:
      {
        int16_t d = (int16_t)(((uint16_t)pet_read(cur) << 8) | pet_read(cur + 1));
        cur += 2;
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "$%04X", (uint16_t)(cur + d));
        break;
      }
    case IDX:
      {
        uint16_t idxB = 0;
        format6809Indexed(cur, idxB, opStr, sizeof(opStr));
        cur += idxB;
        totalLen = cur - pc;
        break;
      }
    case REG8:
      {
        static const char* rN[16] = {
          "D", "X", "Y", "U", "S", "PC", "?", "?", "A", "B", "CC", "DP", "?", "?", "?", "?"
        };
        uint8_t pb = pet_read(cur++);
        totalLen = cur - pc;
        snprintf(opStr, sizeof(opStr), "%s,%s", rN[pb >> 4], rN[pb & 0x0F]);
        break;
      }
    case PSHS:
    case PSHU:
      {
        uint8_t mask = pet_read(cur++);
        totalLen = cur - pc;
        format6809RegList(mask, mode == PSHU, opStr, sizeof(opStr));
        break;
      }
  }

  char hexCol[24] = "";
  for (uint16_t i = 0; i < totalLen && i < 5; i++) {
    char bHex[6];
    snprintf(bHex, sizeof(bHex), "%02X ", pet_read(pc + i));
    strncat(hexCol, bHex, sizeof(hexCol) - strlen(hexCol) - 1);
  }
  snprintf(outBuf, outLen, "%04X  %-15s %-5s %s", pc, hexCol, mnem, opStr);
  return totalLen;
}

// --- Native 6809 Single-Line Assembler ---
inline int asm6809(uint16_t pc, const String& inst, uint8_t* outBytes) {
  String s = inst;
  s.trim();
  s.toUpperCase();
  if (s.length() < 3) return -1;

  int sp = s.indexOf(' ');
  String mnem = (sp > 0) ? s.substring(0, sp) : s;
  String opnd = (sp > 0) ? s.substring(sp + 1) : "";
  mnem.trim();
  opnd.trim();

  struct Inh68 {
    const char* m;
    uint8_t pre;
    uint8_t op;
  };
  static const Inh68 inhTbl[] = {
    { "NOP", 0, 0x12 }, { "SYNC", 0, 0x13 }, { "DAA", 0, 0x19 }, { "SEX", 0, 0x1D }, { "RTS", 0, 0x39 }, { "ABX", 0, 0x3A }, { "RTI", 0, 0x3B }, { "MUL", 0, 0x3D }, { "SWI", 0, 0x3F }, { "SWI2", 0x10, 0x3F }, { "SWI3", 0x11, 0x3F }, { "NEGA", 0, 0x40 }, { "COMA", 0, 0x43 }, { "LSRA", 0, 0x44 }, { "RORA", 0, 0x46 }, { "ASRA", 0, 0x47 }, { "ASLA", 0, 0x48 }, { "LSLA", 0, 0x48 }, { "ROLA", 0, 0x49 }, { "DECA", 0, 0x4A }, { "INCA", 0, 0x4C }, { "TSTA", 0, 0x4D }, { "CLRA", 0, 0x4F }, { "NEGB", 0, 0x50 }, { "COMB", 0, 0x53 }, { "LSRB", 0, 0x54 }, { "RORB", 0, 0x56 }, { "ASRB", 0, 0x57 }, { "ASLB", 0, 0x58 }, { "LSLB", 0, 0x58 }, { "ROLB", 0, 0x59 }, { "DECB", 0, 0x5A }, { "INCB", 0, 0x5C }, { "TSTB", 0, 0x5D }, { "CLRB", 0, 0x5F }
  };
  if (opnd.length() == 0) {
    for (const auto& e : inhTbl) {
      if (mnem == e.m) {
        int idx = 0;
        if (e.pre) outBytes[idx++] = e.pre;
        outBytes[idx++] = e.op;
        return idx;
      }
    }
    return -1;
  }

  if (mnem == "TFR" || mnem == "EXG") {
    int cm = opnd.indexOf(',');
    if (cm <= 0) return -1;
    auto regCode = [](String r) -> int {
      r.trim();
      if (r == "D") return 0x0;
      if (r == "X") return 0x1;
      if (r == "Y") return 0x2;
      if (r == "U") return 0x3;
      if (r == "S") return 0x4;
      if (r == "PC") return 0x5;
      if (r == "A") return 0x8;
      if (r == "B") return 0x9;
      if (r == "CC") return 0xA;
      if (r == "DP") return 0xB;
      return -1;
    };
    int r1 = regCode(opnd.substring(0, cm));
    int r2 = regCode(opnd.substring(cm + 1));
    if (r1 < 0 || r2 < 0) return -1;
    outBytes[0] = (mnem == "EXG") ? 0x1E : 0x1F;
    outBytes[1] = (uint8_t)((r1 << 4) | r2);
    return 2;
  }

  if (mnem == "PSHS" || mnem == "PULS" || mnem == "PSHU" || mnem == "PULU") {
    uint8_t mask = 0;
    int start = 0;
    while (start < (int)opnd.length()) {
      int cm = opnd.indexOf(',', start);
      String r = (cm >= 0) ? opnd.substring(start, cm) : opnd.substring(start);
      r.trim();
      if (r == "CC") mask |= 0x01;
      else if (r == "A") mask |= 0x02;
      else if (r == "B") mask |= 0x04;
      else if (r == "D") mask |= 0x06;
      else if (r == "DP") mask |= 0x08;
      else if (r == "X") mask |= 0x10;
      else if (r == "Y") mask |= 0x20;
      else if (r == "U" || r == "S") mask |= 0x40;
      else if (r == "PC") mask |= 0x80;
      else return -1;
      if (cm < 0) break;
      start = cm + 1;
    }
    outBytes[0] = (mnem == "PSHS") ? 0x34 : (mnem == "PULS") ? 0x35
                                          : (mnem == "PSHU") ? 0x36
                                                             : 0x37;
    outBytes[1] = mask;
    return 2;
  }

  struct Br68 {
    const char* m;
    uint8_t op8;
    uint8_t pre16;
    uint8_t op16;
  };
  static const Br68 brTbl[] = {
    { "BRA", 0x20, 0x00, 0x16 }, { "BRN", 0x21, 0x10, 0x21 }, { "BHI", 0x22, 0x10, 0x22 }, { "BLS", 0x23, 0x10, 0x23 }, { "BCC", 0x24, 0x10, 0x24 }, { "BHS", 0x24, 0x10, 0x24 }, { "BCS", 0x25, 0x10, 0x25 }, { "BLO", 0x25, 0x10, 0x25 }, { "BNE", 0x26, 0x10, 0x26 }, { "BEQ", 0x27, 0x10, 0x27 }, { "BVC", 0x28, 0x10, 0x28 }, { "BVS", 0x29, 0x10, 0x29 }, { "BPL", 0x2A, 0x10, 0x2A }, { "BMI", 0x2B, 0x10, 0x2B }, { "BGE", 0x2C, 0x10, 0x2C }, { "BLT", 0x2D, 0x10, 0x2D }, { "BGT", 0x2E, 0x10, 0x2E }, { "BLE", 0x2F, 0x10, 0x2F }, { "BSR", 0x8D, 0x00, 0x17 }
  };
  for (const auto& b : brTbl) {
    if (mnem == b.m) {
      uint32_t tgt = 0;
      if (!Supermon::parseHexToken(opnd, tgt)) return -1;
      int32_t rel = (int32_t)tgt - (int32_t)(pc + 2);
      if (rel < -128 || rel > 127) return -1;
      outBytes[0] = b.op8;
      outBytes[1] = (uint8_t)(rel & 0xFF);
      return 2;
    }
    String lName = String("L") + b.m;
    if (mnem == lName) {
      uint32_t tgt = 0;
      if (!Supermon::parseHexToken(opnd, tgt)) return -1;
      int idx = 0;
      if (b.pre16) outBytes[idx++] = b.pre16;
      outBytes[idx++] = b.op16;
      int32_t rel = (int32_t)tgt - (int32_t)(pc + idx + 2);
      outBytes[idx++] = (uint8_t)((rel >> 8) & 0xFF);
      outBytes[idx++] = (uint8_t)(rel & 0xFF);
      return idx;
    }
  }

  struct Alu68 {
    const char* m;
    uint8_t pre;
    uint8_t imm;
    uint8_t dir;
    uint8_t idx;
    uint8_t ext;
    bool is16;
  };
  static const Alu68 aluTbl[] = {
    { "NEG", 0, 0x00, 0x00, 0x60, 0x70, false }, { "COM", 0, 0x00, 0x03, 0x63, 0x73, false }, { "LSR", 0, 0x00, 0x04, 0x64, 0x74, false }, { "ROR", 0, 0x00, 0x06, 0x66, 0x76, false }, { "ASR", 0, 0x00, 0x07, 0x67, 0x77, false }, { "ASL", 0, 0x00, 0x08, 0x68, 0x78, false }, { "LSL", 0, 0x00, 0x08, 0x68, 0x78, false }, { "ROL", 0, 0x00, 0x09, 0x69, 0x79, false }, { "DEC", 0, 0x00, 0x0A, 0x6A, 0x7A, false }, { "INC", 0, 0x00, 0x0C, 0x6C, 0x7C, false }, { "TST", 0, 0x00, 0x0D, 0x6D, 0x7D, false }, { "JMP", 0, 0x00, 0x0E, 0x6E, 0x7E, false }, { "CLR", 0, 0x00, 0x0F, 0x6F, 0x7F, false }, { "ORCC", 0, 0x1A, 0x00, 0x00, 0x00, false }, { "ANDCC", 0, 0x1C, 0x00, 0x00, 0x00, false }, { "CWAI", 0, 0x3C, 0x00, 0x00, 0x00, false }, { "LEAX", 0, 0x00, 0x00, 0x30, 0x00, false }, { "LEAY", 0, 0x00, 0x00, 0x31, 0x00, false }, { "LEAS", 0, 0x00, 0x00, 0x32, 0x00, false }, { "LEAU", 0, 0x00, 0x00, 0x33, 0x00, false }, { "SUBA", 0, 0x80, 0x90, 0xA0, 0xB0, false }, { "CMPA", 0, 0x81, 0x91, 0xA1, 0xB1, false }, { "SBCA", 0, 0x82, 0x92, 0xA2, 0xB2, false }, { "SUBD", 0, 0x83, 0x93, 0xA3, 0xB3, true }, { "ANDA", 0, 0x84, 0x94, 0xA4, 0xB4, false }, { "BITA", 0, 0x85, 0x95, 0xA5, 0xB5, false }, { "LDA", 0, 0x86, 0x96, 0xA6, 0xB6, false }, { "STA", 0, 0x00, 0x97, 0xA7, 0xB7, false }, { "EORA", 0, 0x88, 0x98, 0xA8, 0xB8, false }, { "ADCA", 0, 0x89, 0x99, 0xA9, 0xB9, false }, { "ORA", 0, 0x8A, 0x9A, 0xAA, 0xBA, false }, { "ADDA", 0, 0x8B, 0x9B, 0xAB, 0xBB, false }, { "CMPX", 0, 0x8C, 0x9C, 0xAC, 0xBC, true }, { "JSR", 0, 0x00, 0x9D, 0xAD, 0xBD, false }, { "LDX", 0, 0x8E, 0x9E, 0xAE, 0xBE, true }, { "STX", 0, 0x00, 0x9F, 0xAF, 0xBF, true }, { "SUBB", 0, 0xC0, 0xD0, 0xE0, 0xF0, false }, { "CMPB", 0, 0xC1, 0xD1, 0xE1, 0xF1, false }, { "SBCB", 0, 0xC2, 0xD2, 0xE2, 0xF2, false }, { "ADDD", 0, 0xC3, 0xD3, 0xE3, 0xF3, true }, { "ANDB", 0, 0xC4, 0xD4, 0xE4, 0xF4, false }, { "BITB", 0, 0xC5, 0xD5, 0xE5, 0xF5, false }, { "LDB", 0, 0xC6, 0xD6, 0xE6, 0xF6, false }, { "STB", 0, 0x00, 0xD7, 0xE7, 0xF7, false }, { "EORB", 0, 0xC8, 0xD8, 0xE8, 0xF8, false }, { "ADCB", 0, 0xC9, 0xD9, 0xE9, 0xF9, false }, { "ORB", 0, 0xCA, 0xDA, 0xEA, 0xFA, false }, { "ADDB", 0, 0xCB, 0xDB, 0xEB, 0xFB, false }, { "LDD", 0, 0xCC, 0xDC, 0xEC, 0xFC, true }, { "STD", 0, 0x00, 0xDD, 0xED, 0xFD, true }, { "LDU", 0, 0xCE, 0xDE, 0xEE, 0xFE, true }, { "STU", 0, 0x00, 0xDF, 0xEF, 0xFF, true }, { "CMPD", 0x10, 0x83, 0x93, 0xA3, 0xB3, true }, { "CMPY", 0x10, 0x8C, 0x9C, 0xAC, 0xBC, true }, { "LDY", 0x10, 0x8E, 0x9E, 0xAE, 0xBE, true }, { "STY", 0x10, 0x00, 0x9F, 0xAF, 0xBF, true }, { "LDS", 0x10, 0xCE, 0xDE, 0xEE, 0xFE, true }, { "STS", 0x10, 0x00, 0xDF, 0xEF, 0xFF, true }, { "CMPU", 0x11, 0x83, 0x93, 0xA3, 0xB3, true }, { "CMPS", 0x11, 0x8C, 0x9C, 0xAC, 0xBC, true }
  };

  const Alu68* entry = nullptr;
  for (const auto& e : aluTbl) {
    if (mnem == e.m) {
      entry = &e;
      break;
    }
  }
  if (!entry) return -1;

  int p = 0;
  if (entry->pre) outBytes[p++] = entry->pre;

  if (opnd.startsWith("#")) {
    if (entry->imm == 0) return -1;
    uint32_t val = 0;
    if (!Supermon::parseHexToken(opnd.substring(1), val)) return -1;
    outBytes[p++] = entry->imm;
    if (entry->is16) {
      outBytes[p++] = (uint8_t)((val >> 8) & 0xFF);
      outBytes[p++] = (uint8_t)(val & 0xFF);
    } else {
      outBytes[p++] = (uint8_t)(val & 0xFF);
    }
    return p;
  }

  int cm = opnd.indexOf(',');
  if (cm >= 0) {
    if (entry->idx == 0) return -1;
    bool ind = false;
    String expr = opnd;
    if (expr.startsWith("[") && expr.endsWith("]")) {
      ind = true;
      expr = expr.substring(1, expr.length() - 1);
      cm = expr.indexOf(',');
    }
    String left = expr.substring(0, cm);
    String right = expr.substring(cm + 1);
    left.trim();
    right.trim();

    uint8_t rBits = 0xFF;
    uint8_t subMode = 0x04;
    if (right.startsWith("X")) rBits = 0x00;
    else if (right.startsWith("Y")) rBits = 0x20;
    else if (right.startsWith("U")) rBits = 0x40;
    else if (right.startsWith("S")) rBits = 0x60;
    else if (right.startsWith("-X")) {
      rBits = 0x00;
      subMode = 0x02;
    } else if (right.startsWith("-Y")) {
      rBits = 0x20;
      subMode = 0x02;
    } else if (right.startsWith("-U")) {
      rBits = 0x40;
      subMode = 0x02;
    } else if (right.startsWith("-S")) {
      rBits = 0x60;
      subMode = 0x02;
    }
    if (rBits == 0xFF) return -1;

    if (right.endsWith("++")) subMode = 0x01;
    else if (right.endsWith("+")) subMode = 0x00;
    if (right.startsWith("--")) subMode = 0x03;

    outBytes[p++] = entry->idx;
    uint8_t indBit = ind ? 0x10 : 0x00;

    if (left.length() == 0) {
      outBytes[p++] = (uint8_t)(0x80 | rBits | indBit | subMode);
      return p;
    }
    if (left == "A") {
      outBytes[p++] = (uint8_t)(0x86 | rBits | indBit);
      return p;
    }
    if (left == "B") {
      outBytes[p++] = (uint8_t)(0x85 | rBits | indBit);
      return p;
    }
    if (left == "D") {
      outBytes[p++] = (uint8_t)(0x8B | rBits | indBit);
      return p;
    }

    uint32_t off = 0;
    if (!Supermon::parseHexToken(left, off)) return -1;
    if (!ind && off <= 15) {
      outBytes[p++] = (uint8_t)(rBits | (off & 0x0F));
      return p;
    }
    if (off <= 0xFF) {
      outBytes[p++] = (uint8_t)(0x88 | rBits | indBit);
      outBytes[p++] = (uint8_t)(off & 0xFF);
      return p;
    }
    outBytes[p++] = (uint8_t)(0x89 | rBits | indBit);
    outBytes[p++] = (uint8_t)((off >> 8) & 0xFF);
    outBytes[p++] = (uint8_t)(off & 0xFF);
    return p;
  }
  bool forceDir = opnd.startsWith("<");
  bool forceExt = opnd.startsWith(">");
  if (forceDir || forceExt) opnd = opnd.substring(1);
  uint32_t addr = 0;
  if (!Supermon::parseHexToken(opnd, addr)) return -1;
  if (forceDir && entry->dir != 0) {
    outBytes[p++] = entry->dir;
    outBytes[p++] = (uint8_t)(addr & 0xFF);
    return p;
  }
  if (entry->ext != 0) {
    outBytes[p++] = entry->ext;
    outBytes[p++] = (uint8_t)((addr >> 8) & 0xFF);
    outBytes[p++] = (uint8_t)(addr & 0xFF);
    return p;
  }
  if (entry->dir != 0 && addr <= 0xFF) {
    outBytes[p++] = entry->dir;
    outBytes[p++] = (uint8_t)(addr & 0xFF);
    return p;
  }
  return -1;
}
Supermon supermon;