/*
 * ============================================================================
 *  CYCLE-ACCURATE NMOS MOS 6502 CPU EMULATOR
 *  Includes BCD Decimal Mode, Page-Crossing Penalties & NMOS JMP ($xxFF) Wrap
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & BUS HOOKS
// ============================================================================
#include <Arduino.h>

extern uint8_t pet_read(uint16_t addr);
extern void    pet_write(uint16_t addr, uint8_t val);

// ============================================================================
//  MOS 6502 CPU CLASS
// ============================================================================
class CPU6502 {
public:
  // --- CPU Registers & Interrupt State ---
  uint8_t  A  = 0x00;
  uint8_t  X  = 0x00;
  uint8_t  Y  = 0x00;
  uint8_t  SP = 0xFD;
  uint8_t  P  = 0x24;
  uint16_t PC = 0x0000;

  uint64_t totalCycles = 0;
  bool     irqPending  = false;
  bool     nmiPending  = false;

  enum Flags {
    FLAG_C = (1 << 0), FLAG_Z = (1 << 1), FLAG_I = (1 << 2), FLAG_D = (1 << 3),
    FLAG_B = (1 << 4), FLAG_U = (1 << 5), FLAG_V = (1 << 6), FLAG_N = (1 << 7)
  };

  // ==========================================================================
  //  ---- FLAG, STACK & RESET HELPERS ----
  // ==========================================================================

  inline void setFlag(uint8_t f, bool v) { if (v) P |= f; else P &= ~f; }
  inline bool getFlag(uint8_t f) const   { return (P & f) != 0; }
  inline void updateNZ(uint8_t val)      { setFlag(FLAG_Z, val == 0); setFlag(FLAG_N, (val & 0x80) != 0); }

  inline void push(uint8_t val)          { pet_write(0x0100 + SP, val); SP--; }
  inline uint8_t pop()                   { SP++; return pet_read(0x0100 + SP); }
  inline void push16(uint16_t val)       { push((val >> 8) & 0xFF); push(val & 0xFF); }
  inline uint16_t pop16()                { uint16_t lo = pop(); return (pop() << 8) | lo; }

  void reset() {
    A = X = Y = 0x00;
    SP = 0xFD;
    P = FLAG_U | FLAG_I;
    PC = pet_read(0xFFFC) | (pet_read(0xFFFD) << 8);
    irqPending = nmiPending = false;
    totalCycles = 7;
  }

  void triggerNMI() { nmiPending = true; }
  void triggerIRQ() { irqPending = true; }

  // ==========================================================================
  //  ---- SINGLE-INSTRUCTION STEP EXECUTION ----
  // ==========================================================================

  uint8_t step() {
    if (nmiPending) {
      nmiPending = false;
      push16(PC);
      push((P & ~FLAG_B) | FLAG_U);
      setFlag(FLAG_I, true);
      PC = pet_read(0xFFFA) | (pet_read(0xFFFB) << 8);
      totalCycles += 7;
      return 7;
    }

    if (irqPending && !getFlag(FLAG_I)) {
      irqPending = false;
      push16(PC);
      push((P & ~FLAG_B) | FLAG_U);
      setFlag(FLAG_I, true);
      PC = pet_read(0xFFFE) | (pet_read(0xFFFF) << 8);
      totalCycles += 7;
      return 7;
    }

    uint8_t op = pet_read(PC++);
    uint8_t cycles = 2;
    uint16_t addr = 0;

    // --- Addressing Mode Helpers ---
    auto addrImm = [&]() -> uint16_t { return PC++; };
    auto addrZP  = [&]() -> uint16_t { return pet_read(PC++); };
    auto addrZPX = [&]() -> uint16_t { return (pet_read(PC++) + X) & 0xFF; };
    auto addrZPY = [&]() -> uint16_t { return (pet_read(PC++) + Y) & 0xFF; };
    auto addrAbs = [&]() -> uint16_t {
      uint16_t lo = pet_read(PC++);
      uint16_t hi = pet_read(PC++);
      return (hi << 8) | lo;
    };
    auto addrAbsX = [&](bool pagePenalty) -> uint16_t {
      uint16_t base = addrAbs();
      uint16_t res  = base + X;
      if (pagePenalty && ((base & 0xFF00) != (res & 0xFF00))) cycles++;
      return res;
    };
    auto addrAbsY = [&](bool pagePenalty) -> uint16_t {
      uint16_t base = addrAbs();
      uint16_t res  = base + Y;
      if (pagePenalty && ((base & 0xFF00) != (res & 0xFF00))) cycles++;
      return res;
    };
    auto addrIndX = [&]() -> uint16_t {
      uint8_t zp = (pet_read(PC++) + X) & 0xFF;
      uint16_t lo = pet_read(zp);
      uint16_t hi = pet_read((zp + 1) & 0xFF);
      return (hi << 8) | lo;
    };
    auto addrIndY = [&](bool pagePenalty) -> uint16_t {
      uint8_t zp = pet_read(PC++);
      uint16_t lo = pet_read(zp);
      uint16_t hi = pet_read((zp + 1) & 0xFF);
      uint16_t base = (hi << 8) | lo;
      uint16_t res  = base + Y;
      if (pagePenalty && ((base & 0xFF00) != (res & 0xFF00))) cycles++;
      return res;
    };

    // --- ALU & Branch Helpers ---
    auto opADC = [&](uint8_t val) {
      uint8_t c = getFlag(FLAG_C) ? 1 : 0;
      if (getFlag(FLAG_D)) {
        uint16_t lo = (A & 0x0F) + (val & 0x0F) + c;
        if (lo > 9) lo += 6;
        uint16_t hi = (A >> 4) + (val >> 4) + (lo > 15 ? 1 : 0);
        setFlag(FLAG_Z, ((A + val + c) & 0xFF) == 0);
        setFlag(FLAG_N, (hi & 0x08) != 0);
        setFlag(FLAG_V, (~(A ^ val) & (A ^ (hi << 4)) & 0x80) != 0);
        if (hi > 9) hi += 6;
        setFlag(FLAG_C, hi > 15);
        A = ((hi << 4) | (lo & 0x0F)) & 0xFF;
      } else {
        uint16_t sum = A + val + c;
        setFlag(FLAG_C, sum > 0xFF);
        setFlag(FLAG_V, (~(A ^ val) & (A ^ sum) & 0x80) != 0);
        A = sum & 0xFF;
        updateNZ(A);
      }
    };

    auto opSBC = [&](uint8_t val) {
      uint8_t c = getFlag(FLAG_C) ? 0 : 1;
      if (getFlag(FLAG_D)) {
        int16_t lo = (A & 0x0F) - (val & 0x0F) - c;
        int16_t hi = (A >> 4) - (val >> 4);
        if (lo < 0) { lo += 10; hi--; }
        if (hi < 0) { hi += 10; }
        uint16_t diff = A - val - c;
        setFlag(FLAG_C, diff < 0x100);
        setFlag(FLAG_V, ((A ^ val) & (A ^ diff) & 0x80) != 0);
        A = ((hi << 4) | (lo & 0x0F)) & 0xFF;
        updateNZ(A);
      } else {
        uint16_t diff = A - val - c;
        setFlag(FLAG_C, diff < 0x100);
        setFlag(FLAG_V, ((A ^ val) & (A ^ diff) & 0x80) != 0);
        A = diff & 0xFF;
        updateNZ(A);
      }
    };

    auto opCMP = [&](uint8_t reg, uint8_t val) {
      uint16_t diff = reg - val;
      setFlag(FLAG_C, reg >= val);
      updateNZ(diff & 0xFF);
    };

    auto opBranch = [&](bool cond) {
      int8_t rel = (int8_t)pet_read(PC++);
      if (cond) {
        cycles++;
        uint16_t nextPC = PC + rel;
        if ((PC & 0xFF00) != (nextPC & 0xFF00)) cycles++;
        PC = nextPC;
      }
    };
    // --- Opcode Execution Dispatch ---
    switch (op) {
      // Load / Store
      case 0xA9: A = pet_read(addrImm()); updateNZ(A); cycles = 2; break;
      case 0xA5: A = pet_read(addrZP());  updateNZ(A); cycles = 3; break;
      case 0xB5: A = pet_read(addrZPX()); updateNZ(A); cycles = 4; break;
      case 0xAD: A = pet_read(addrAbs()); updateNZ(A); cycles = 4; break;
      case 0xBD: cycles = 4; A = pet_read(addrAbsX(true)); updateNZ(A); break;
      case 0xB9: cycles = 4; A = pet_read(addrAbsY(true)); updateNZ(A); break;
      case 0xA1: A = pet_read(addrIndX()); updateNZ(A); cycles = 6; break;
      case 0xB1: cycles = 5; A = pet_read(addrIndY(true)); updateNZ(A); break;

      case 0xA2: X = pet_read(addrImm()); updateNZ(X); cycles = 2; break;
      case 0xA6: X = pet_read(addrZP());  updateNZ(X); cycles = 3; break;
      case 0xB6: X = pet_read(addrZPY()); updateNZ(X); cycles = 4; break;
      case 0xAE: X = pet_read(addrAbs()); updateNZ(X); cycles = 4; break;
      case 0xBE: cycles = 4; X = pet_read(addrAbsY(true)); updateNZ(X); break;

      case 0xA0: Y = pet_read(addrImm()); updateNZ(Y); cycles = 2; break;
      case 0xA4: Y = pet_read(addrZP());  updateNZ(Y); cycles = 3; break;
      case 0xB4: Y = pet_read(addrZPX()); updateNZ(Y); cycles = 4; break;
      case 0xAC: Y = pet_read(addrAbs()); updateNZ(Y); cycles = 4; break;
      case 0xBC: cycles = 4; Y = pet_read(addrAbsX(true)); updateNZ(Y); break;

      case 0x85: pet_write(addrZP(),  A); cycles = 3; break;
      case 0x95: pet_write(addrZPX(), A); cycles = 4; break;
      case 0x8D: pet_write(addrAbs(), A); cycles = 4; break;
      case 0x9D: pet_write(addrAbsX(false), A); cycles = 5; break;
      case 0x99: pet_write(addrAbsY(false), A); cycles = 5; break;
      case 0x81: pet_write(addrIndX(), A); cycles = 6; break;
      case 0x91: pet_write(addrIndY(false), A); cycles = 6; break;

      case 0x86: pet_write(addrZP(),  X); cycles = 3; break;
      case 0x96: pet_write(addrZPY(), X); cycles = 4; break;
      case 0x8E: pet_write(addrAbs(), X); cycles = 4; break;

      case 0x84: pet_write(addrZP(),  Y); cycles = 3; break;
      case 0x94: pet_write(addrZPX(), Y); cycles = 4; break;
      case 0x8C: pet_write(addrAbs(), Y); cycles = 4; break;

      // Transfers & Stack
      case 0xAA: X = A; updateNZ(X); break;
      case 0xA8: Y = A; updateNZ(Y); break;
      case 0x8A: A = X; updateNZ(A); break;
      case 0x98: A = Y; updateNZ(A); break;
      case 0xBA: X = SP; updateNZ(X); break;
      case 0x9A: SP = X; break;

      case 0x48: push(A); cycles = 3; break;
      case 0x08: push(P | FLAG_B | FLAG_U); cycles = 3; break;
      case 0x68: A = pop(); updateNZ(A); cycles = 4; break;
      case 0x28: P = (pop() & ~FLAG_B) | FLAG_U; cycles = 4; break;

      // Logical (AND, ORA, EOR, BIT)
      case 0x29: A &= pet_read(addrImm()); updateNZ(A); cycles = 2; break;
      case 0x25: A &= pet_read(addrZP());  updateNZ(A); cycles = 3; break;
      case 0x35: A &= pet_read(addrZPX()); updateNZ(A); cycles = 4; break;
      case 0x2D: A &= pet_read(addrAbs()); updateNZ(A); cycles = 4; break;
      case 0x3D: cycles = 4; A &= pet_read(addrAbsX(true)); updateNZ(A); break;
      case 0x39: cycles = 4; A &= pet_read(addrAbsY(true)); updateNZ(A); break;
      case 0x21: A &= pet_read(addrIndX()); updateNZ(A); cycles = 6; break;
      case 0x31: cycles = 5; A &= pet_read(addrIndY(true)); updateNZ(A); break;

      case 0x09: A |= pet_read(addrImm()); updateNZ(A); cycles = 2; break;
      case 0x05: A |= pet_read(addrZP());  updateNZ(A); cycles = 3; break;
      case 0x15: A |= pet_read(addrZPX()); updateNZ(A); cycles = 4; break;
      case 0x0D: A |= pet_read(addrAbs()); updateNZ(A); cycles = 4; break;
      case 0x1D: cycles = 4; A |= pet_read(addrAbsX(true)); updateNZ(A); break;
      case 0x19: cycles = 4; A |= pet_read(addrAbsY(true)); updateNZ(A); break;
      case 0x01: A |= pet_read(addrIndX()); updateNZ(A); cycles = 6; break;
      case 0x11: cycles = 5; A |= pet_read(addrIndY(true)); updateNZ(A); break;

      case 0x49: A ^= pet_read(addrImm()); updateNZ(A); cycles = 2; break;
      case 0x45: A ^= pet_read(addrZP());  updateNZ(A); cycles = 3; break;
      case 0x55: A ^= pet_read(addrZPX()); updateNZ(A); cycles = 4; break;
      case 0x4D: A ^= pet_read(addrAbs()); updateNZ(A); cycles = 4; break;
      case 0x5D: cycles = 4; A ^= pet_read(addrAbsX(true)); updateNZ(A); break;
      case 0x59: cycles = 4; A ^= pet_read(addrAbsY(true)); updateNZ(A); break;
      case 0x41: A ^= pet_read(addrIndX()); updateNZ(A); cycles = 6; break;
      case 0x51: cycles = 5; A ^= pet_read(addrIndY(true)); updateNZ(A); break;

      case 0x24: { uint8_t v = pet_read(addrZP());  setFlag(FLAG_Z, (A & v) == 0); setFlag(FLAG_V, v & 0x40); setFlag(FLAG_N, v & 0x80); cycles = 3; break; }
      case 0x2C: { uint8_t v = pet_read(addrAbs()); setFlag(FLAG_Z, (A & v) == 0); setFlag(FLAG_V, v & 0x40); setFlag(FLAG_N, v & 0x80); cycles = 4; break; }

      // Arithmetic & Compares
      case 0x69: opADC(pet_read(addrImm())); cycles = 2; break;
      case 0x65: opADC(pet_read(addrZP()));  cycles = 3; break;
      case 0x75: opADC(pet_read(addrZPX())); cycles = 4; break;
      case 0x6D: opADC(pet_read(addrAbs())); cycles = 4; break;
      case 0x7D: cycles = 4; opADC(pet_read(addrAbsX(true))); break;
      case 0x79: cycles = 4; opADC(pet_read(addrAbsY(true))); break;
      case 0x61: opADC(pet_read(addrIndX())); cycles = 6; break;
      case 0x71: cycles = 5; opADC(pet_read(addrIndY(true))); break;

      case 0xE9: opSBC(pet_read(addrImm())); cycles = 2; break;
      case 0xE5: opSBC(pet_read(addrZP()));  cycles = 3; break;
      case 0xF5: opSBC(pet_read(addrZPX())); cycles = 4; break;
      case 0xED: opSBC(pet_read(addrAbs())); cycles = 4; break;
      case 0xFD: cycles = 4; opSBC(pet_read(addrAbsX(true))); break;
      case 0xF9: cycles = 4; opSBC(pet_read(addrAbsY(true))); break;
      case 0xE1: opSBC(pet_read(addrIndX())); cycles = 6; break;
      case 0xF1: cycles = 5; opSBC(pet_read(addrIndY(true))); break;

      case 0xC9: opCMP(A, pet_read(addrImm())); cycles = 2; break;
      case 0xC5: opCMP(A, pet_read(addrZP()));  cycles = 3; break;
      case 0xD5: opCMP(A, pet_read(addrZPX())); cycles = 4; break;
      case 0xCD: opCMP(A, pet_read(addrAbs())); cycles = 4; break;
      case 0xDD: cycles = 4; opCMP(A, pet_read(addrAbsX(true))); break;
      case 0xD9: cycles = 4; opCMP(A, pet_read(addrAbsY(true))); break;
      case 0xC1: opCMP(A, pet_read(addrIndX())); cycles = 6; break;
      case 0xD1: cycles = 5; opCMP(A, pet_read(addrIndY(true))); break;

      case 0xE0: opCMP(X, pet_read(addrImm())); cycles = 2; break;
      case 0xE4: opCMP(X, pet_read(addrZP()));  cycles = 3; break;
      case 0xEC: opCMP(X, pet_read(addrAbs())); cycles = 4; break;

      case 0xC0: opCMP(Y, pet_read(addrImm())); cycles = 2; break;
      case 0xC4: opCMP(Y, pet_read(addrZP()));  cycles = 3; break;
      case 0xCC: opCMP(Y, pet_read(addrAbs())); cycles = 4; break;

      // Increments / Decrements
      case 0xE6: addr = addrZP();  { uint8_t v = pet_read(addr) + 1; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0xF6: addr = addrZPX(); { uint8_t v = pet_read(addr) + 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0xEE: addr = addrAbs(); { uint8_t v = pet_read(addr) + 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0xFE: addr = addrAbsX(false); { uint8_t v = pet_read(addr) + 1; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      case 0xC6: addr = addrZP();  { uint8_t v = pet_read(addr) - 1; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0xD6: addr = addrZPX(); { uint8_t v = pet_read(addr) - 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0xCE: addr = addrAbs(); { uint8_t v = pet_read(addr) - 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0xDE: addr = addrAbsX(false); { uint8_t v = pet_read(addr) - 1; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      case 0xE8: X++; updateNZ(X); break;
      case 0xC8: Y++; updateNZ(Y); break;
      case 0xCA: X--; updateNZ(X); break;
      case 0x88: Y--; updateNZ(Y); break;

      // Shifts & Rotates
      case 0x0A: setFlag(FLAG_C, A & 0x80); A <<= 1; updateNZ(A); break;
      case 0x06: addr = addrZP();  { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x80); v <<= 1; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0x16: addr = addrZPX(); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x80); v <<= 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x0E: addr = addrAbs(); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x80); v <<= 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x1E: addr = addrAbsX(false); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x80); v <<= 1; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      case 0x4A: setFlag(FLAG_C, A & 0x01); A >>= 1; updateNZ(A); break;
      case 0x46: addr = addrZP();  { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x01); v >>= 1; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0x56: addr = addrZPX(); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x01); v >>= 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x4E: addr = addrAbs(); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x01); v >>= 1; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x5E: addr = addrAbsX(false); { uint8_t v = pet_read(addr); setFlag(FLAG_C, v & 0x01); v >>= 1; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      case 0x2A: { uint8_t c = getFlag(FLAG_C) ? 1 : 0; setFlag(FLAG_C, A & 0x80); A = (A << 1) | c; updateNZ(A); break; }
      case 0x26: addr = addrZP();  { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 1 : 0; setFlag(FLAG_C, v & 0x80); v = (v << 1) | c; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0x36: addr = addrZPX(); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 1 : 0; setFlag(FLAG_C, v & 0x80); v = (v << 1) | c; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x2E: addr = addrAbs(); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 1 : 0; setFlag(FLAG_C, v & 0x80); v = (v << 1) | c; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x3E: addr = addrAbsX(false); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 1 : 0; setFlag(FLAG_C, v & 0x80); v = (v << 1) | c; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      case 0x6A: { uint8_t c = getFlag(FLAG_C) ? 0x80 : 0; setFlag(FLAG_C, A & 0x01); A = (A >> 1) | c; updateNZ(A); break; }
      case 0x66: addr = addrZP();  { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 0x80 : 0; setFlag(FLAG_C, v & 0x01); v = (v >> 1) | c; pet_write(addr, v); updateNZ(v); cycles = 5; break; }
      case 0x76: addr = addrZPX(); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 0x80 : 0; setFlag(FLAG_C, v & 0x01); v = (v >> 1) | c; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x6E: addr = addrAbs(); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 0x80 : 0; setFlag(FLAG_C, v & 0x01); v = (v >> 1) | c; pet_write(addr, v); updateNZ(v); cycles = 6; break; }
      case 0x7E: addr = addrAbsX(false); { uint8_t v = pet_read(addr); uint8_t c = getFlag(FLAG_C) ? 0x80 : 0; setFlag(FLAG_C, v & 0x01); v = (v >> 1) | c; pet_write(addr, v); updateNZ(v); cycles = 7; break; }

      // Jumps & Calls
      case 0x4C: PC = addrAbs(); cycles = 3; break;
      case 0x6C: {
        uint16_t ptr = addrAbs();
        uint16_t lo = pet_read(ptr);
        uint16_t hi = pet_read((ptr & 0xFF00) | ((ptr + 1) & 0x00FF));
        PC = (hi << 8) | lo;
        cycles = 5;
        break;
      }
      case 0x20: { uint16_t target = addrAbs(); push16(PC - 1); PC = target; cycles = 6; break; }
      case 0x60: PC = pop16() + 1; cycles = 6; break;
      case 0x40: P = (pop() & ~FLAG_B) | FLAG_U; PC = pop16(); cycles = 6; break;

      // Branches
      case 0x10: opBranch(!getFlag(FLAG_N)); break;
      case 0x30: opBranch( getFlag(FLAG_N)); break;
      case 0x50: opBranch(!getFlag(FLAG_V)); break;
      case 0x70: opBranch( getFlag(FLAG_V)); break;
      case 0x90: opBranch(!getFlag(FLAG_C)); break;
      case 0xB0: opBranch( getFlag(FLAG_C)); break;
      case 0xD0: opBranch(!getFlag(FLAG_Z)); break;
      case 0xF0: opBranch( getFlag(FLAG_Z)); break;

      // Flags & System
      case 0x18: setFlag(FLAG_C, false); break;
      case 0x38: setFlag(FLAG_C, true);  break;
      case 0x58: setFlag(FLAG_I, false); break;
      case 0x78: setFlag(FLAG_I, true);  break;
      case 0xB8: setFlag(FLAG_V, false); break;
      case 0xD8: setFlag(FLAG_D, false); break;
      case 0xF8: setFlag(FLAG_D, true);  break;
      case 0xEA: break;

      case 0x00:
        PC++;
        push16(PC);
        push(P | FLAG_B | FLAG_U);
        setFlag(FLAG_I, true);
        PC = pet_read(0xFFFE) | (pet_read(0xFFFF) << 8);
        cycles = 7;
        break;

      default:
        break;
    }

    totalCycles += cycles;
    return cycles;
  }
};
