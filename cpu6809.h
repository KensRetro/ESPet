#pragma once
#include <Arduino.h>

extern uint8_t pet_read(uint16_t addr);
extern void    pet_write(uint16_t addr, uint8_t val);
extern volatile bool traceAfterHeader;
extern volatile uint8_t regSuperBank;
extern volatile bool emuPaused;

class CPU6809 {
public:
  uint8_t A = 0x00;
  uint8_t B = 0x00;
  uint8_t DP = 0x00;
  uint8_t CC = 0x50;
  uint16_t X = 0x0000;
  uint16_t Y = 0x0000;
  uint16_t U = 0x0000;
  uint16_t S = 0x0000;
  uint16_t PC = 0x0000;

  uint64_t totalCycles = 0;
  bool irqPending = false;
  bool firqPending = false;
  bool nmiPending = false;
  bool cwaiWaiting = false;
  bool syncWaiting = false;

  enum CCFlags {
    CC_C = (1 << 0),
    CC_V = (1 << 1),
    CC_Z = (1 << 2),
    CC_N = (1 << 3),
    CC_I = (1 << 4),
    CC_H = (1 << 5),
    CC_F = (1 << 6),
    CC_E = (1 << 7)
  };

  inline uint16_t getD() const {
    return ((uint16_t)A << 8) | B;
  }
  inline void setD(uint16_t v) {
    A = (v >> 8) & 0xFF;
    B = v & 0xFF;
  }
  inline void setFlag(uint8_t f, bool v) {
    if (v) CC |= f;
    else CC &= ~f;
  }
  inline bool getFlag(uint8_t f) const {
    return (CC & f) != 0;
  }

  inline void updateNZ8(uint8_t v) {
    setFlag(CC_Z, v == 0);
    setFlag(CC_N, (v & 0x80) != 0);
  }
  inline void updateNZ16(uint16_t v) {
    setFlag(CC_Z, v == 0);
    setFlag(CC_N, (v & 0x8000) != 0);
  }

  inline uint8_t fetch8() {
    return pet_read(PC++);
  }
  inline uint16_t fetch16() {
    uint16_t hi = fetch8();
    return (hi << 8) | fetch8();
  }
  inline uint16_t read16(uint16_t a) {
    return ((uint16_t)pet_read(a) << 8) | pet_read(a + 1);
  }
  inline void write16(uint16_t a, uint16_t v) {
    pet_write(a, v >> 8);
    pet_write(a + 1, v & 0xFF);
  }

  inline void pushS8(uint8_t v) {
    pet_write(--S, v);
  }
  inline void pushS16(uint16_t v) {
    pushS8(v & 0xFF);
    pushS8(v >> 8);
  }
  inline uint8_t popS8() {
    return pet_read(S++);
  }
  inline uint16_t popS16() {
    uint16_t hi = popS8();
    return (hi << 8) | popS8();
  }

  inline void pushU8(uint8_t v) {
    pet_write(--U, v);
  }
  inline void pushU16(uint16_t v) {
    pushU8(v & 0xFF);
    pushU8(v >> 8);
  }
  inline uint8_t popU8() {
    return pet_read(U++);
  }
  inline uint16_t popU16() {
    uint16_t hi = popU8();
    return (hi << 8) | popU8();
  }

  void reset() {
    A = B = DP = 0x00;
    X = Y = U = S = 0x0000;
    CC = CC_I | CC_F;
    PC = read16(0xFFFE);
    irqPending = firqPending = nmiPending = false;
    cwaiWaiting = syncWaiting = false;
    totalCycles = 7;
  }

  void triggerIRQ() {
    irqPending = true;
  }
  void triggerFIRQ() {
    firqPending = true;
  }
  void triggerNMI() {
    nmiPending = true;
  }

  uint16_t* getRegPtr(uint8_t code) {
    switch (code & 0x03) {
      case 0: return &X;
      case 1: return &Y;
      case 2: return &U;
      default: return &S;
    }
  }

  uint16_t evalIndexed(uint8_t& cycles) {
    uint8_t pb = fetch8();
    uint16_t* r = getRegPtr((pb >> 5) & 0x03);
    if ((pb & 0x80) == 0) {
      int8_t off5 = (pb & 0x10) ? (int8_t)(pb | 0xE0) : (int8_t)(pb & 0x0F);
      cycles += 1;
      return *r + off5;
    }
    uint16_t addr = 0;
    bool indirect = (pb & 0x10) != 0;
    switch (pb & 0x0F) {
      case 0x00:
        addr = *r;
        (*r) += 1;
        cycles += 2;
        break;
      case 0x01:
        addr = *r;
        (*r) += 2;
        cycles += 3;
        break;
      case 0x02:
        (*r) -= 1;
        addr = *r;
        cycles += 2;
        break;
      case 0x03:
        (*r) -= 2;
        addr = *r;
        cycles += 3;
        break;
      case 0x04: addr = *r; break;
      case 0x05:
        addr = *r + (int8_t)B;
        cycles += 1;
        break;
      case 0x06:
        addr = *r + (int8_t)A;
        cycles += 1;
        break;
      case 0x08:
        addr = *r + (int8_t)fetch8();
        cycles += 1;
        break;
      case 0x09:
        addr = *r + (int16_t)fetch16();
        cycles += 4;
        break;
      case 0x0B:
        addr = *r + (int16_t)getD();
        cycles += 4;
        break;
      case 0x0C:
        {
          int8_t d = (int8_t)fetch8();
          addr = PC + d;
          cycles += 1;
          break;
        }
      case 0x0D:
        {
          int16_t d = (int16_t)fetch16();
          addr = PC + d;
          cycles += 5;
          break;
        }
      case 0x0F:
        addr = fetch16();
        cycles += 5;
        break;
      default: addr = *r; break;
    }
    if (indirect) {
      addr = read16(addr);
      cycles += 3;
    }
    return addr;
  }

  uint8_t aluAdd8(uint8_t a, uint8_t b, uint8_t c, bool affectH) {
    uint16_t res = a + b + c;
    if (affectH) setFlag(CC_H, ((a ^ b ^ res) & 0x10) != 0);
    setFlag(CC_C, res > 0xFF);
    setFlag(CC_V, (~(a ^ b) & (a ^ res) & 0x80) != 0);
    uint8_t r8 = res & 0xFF;
    updateNZ8(r8);
    return r8;
  }

  uint8_t aluSub8(uint8_t a, uint8_t b, uint8_t c) {
    uint16_t res = a - b - c;
    setFlag(CC_C, res > 0xFF);
    setFlag(CC_V, ((a ^ b) & (a ^ res) & 0x80) != 0);
    uint8_t r8 = res & 0xFF;
    updateNZ8(r8);
    return r8;
  }

  uint16_t aluAdd16(uint16_t a, uint16_t b) {
    uint32_t res = (uint32_t)a + b;
    setFlag(CC_C, res > 0xFFFF);
    setFlag(CC_V, (~(a ^ b) & (a ^ res) & 0x8000) != 0);
    uint16_t r16 = res & 0xFFFF;
    updateNZ16(r16);
    return r16;
  }

  uint16_t aluSub16(uint16_t a, uint16_t b) {
    uint32_t res = (uint32_t)a - b;
    setFlag(CC_C, res > 0xFFFF);
    setFlag(CC_V, ((a ^ b) & (a ^ res) & 0x8000) != 0);
    uint16_t r16 = res & 0xFFFF;
    updateNZ16(r16);
    return r16;
  }

  uint16_t readTfrReg(uint8_t code) {
    switch (code & 0x0F) {
      case 0x0: return getD();
      case 0x1: return X;
      case 0x2: return Y;
      case 0x3: return U;
      case 0x4: return S;
      case 0x5: return PC;
      case 0x8: return 0xFF00 | A;
      case 0x9: return 0xFF00 | B;
      case 0xA: return 0xFF00 | CC;
      case 0xB: return 0xFF00 | DP;
      default: return 0xFFFF;
    }
  }

  void writeTfrReg(uint8_t code, uint16_t v) {
    switch (code & 0x0F) {
      case 0x0: setD(v); break;
      case 0x1: X = v; break;
      case 0x2: Y = v; break;
      case 0x3: U = v; break;
      case 0x4: S = v; break;
      case 0x5: PC = v; break;
      case 0x8: A = v & 0xFF; break;
      case 0x9: B = v & 0xFF; break;
      case 0xA: CC = v & 0xFF; break;
      case 0xB: DP = v & 0xFF; break;
    }
  }

  void execPsh(bool useU, uint8_t mask, uint8_t& cycles) {
    auto p8 = [&](uint8_t v) {
      if (useU) pushU8(v);
      else pushS8(v);
      cycles += 1;
    };
    auto p16 = [&](uint16_t v) {
      if (useU) pushU16(v);
      else pushS16(v);
      cycles += 2;
    };
    if (mask & 0x80) p16(PC);
    if (mask & 0x40) p16(useU ? S : U);
    if (mask & 0x20) p16(Y);
    if (mask & 0x10) p16(X);
    if (mask & 0x08) p8(DP);
    if (mask & 0x04) p8(B);
    if (mask & 0x02) p8(A);
    if (mask & 0x01) p8(CC);
  }

  void execPul(bool useU, uint8_t mask, uint8_t& cycles) {
    auto g8 = [&]() -> uint8_t {
      cycles += 1;
      return useU ? popU8() : popS8();
    };
    auto g16 = [&]() -> uint16_t {
      cycles += 2;
      return useU ? popU16() : popS16();
    };
    if (mask & 0x01) CC = g8();
    if (mask & 0x02) A = g8();
    if (mask & 0x04) B = g8();
    if (mask & 0x08) DP = g8();
    if (mask & 0x10) X = g16();
    if (mask & 0x20) Y = g16();
    if (mask & 0x40) {
      if (useU) S = g16();
      else U = g16();
    }
    if (mask & 0x80) PC = g16();
  }

  void pushEntireState() {
    setFlag(CC_E, true);
    pushS16(PC);
    pushS16(U);
    pushS16(Y);
    pushS16(X);
    pushS8(DP);
    pushS8(B);
    pushS8(A);
    pushS8(CC);
  }

  uint8_t step() {
    if (nmiPending) {
      nmiPending = false;
      cwaiWaiting = syncWaiting = false;
      pushEntireState();
      setFlag(CC_I, true);
      setFlag(CC_F, true);
      PC = read16(0xFFFC);
      totalCycles += 19;
      return 19;
    }
    if (firqPending && !getFlag(CC_F)) {
      firqPending = false;
      syncWaiting = false;
      if (cwaiWaiting) {
        cwaiWaiting = false;
      } else {
        setFlag(CC_E, false);
        pushS16(PC);
        pushS8(CC);
      }
      setFlag(CC_I, true);
      setFlag(CC_F, true);
      PC = read16(0xFFF6);
      totalCycles += 10;
      return 10;
    }
    if (irqPending && !getFlag(CC_I)) {
      irqPending = false;
      syncWaiting = false;
      if (cwaiWaiting) {
        cwaiWaiting = false;
      } else {
        pushEntireState();
      }
      setFlag(CC_I, true);
      PC = read16(0xFFF8);
      totalCycles += 19;
      return 19;
    }
    if (cwaiWaiting || syncWaiting) {
      totalCycles += 2;
      return 2;
    }

    uint8_t op = fetch8();
    uint16_t instPC = PC - 1;
    static uint16_t prevPC = 0;
    uint8_t cycles = 2;

    auto addrDir = [&]() -> uint16_t {
      return ((uint16_t)DP << 8) | fetch8();
    };
    auto addrExt = [&]() -> uint16_t {
      return fetch16();
    };
    auto addrIdx = [&]() -> uint16_t {
      return evalIndexed(cycles);
    };

    auto opNeg = [&](uint8_t v) -> uint8_t {
      uint8_t r = (uint8_t)(0 - v);
      setFlag(CC_C, v != 0);
      setFlag(CC_V, v == 0x80);
      updateNZ8(r);
      return r;
    };
    auto opCom = [&](uint8_t v) -> uint8_t {
      uint8_t r = ~v;
      setFlag(CC_C, true);
      setFlag(CC_V, false);
      updateNZ8(r);
      return r;
    };
    auto opLsr = [&](uint8_t v) -> uint8_t {
      setFlag(CC_C, v & 0x01);
      uint8_t r = v >> 1;
      updateNZ8(r);
      return r;
    };
    auto opRor = [&](uint8_t v) -> uint8_t {
      uint8_t c = getFlag(CC_C) ? 0x80 : 0;
      setFlag(CC_C, v & 0x01);
      uint8_t r = (v >> 1) | c;
      updateNZ8(r);
      return r;
    };
    auto opAsr = [&](uint8_t v) -> uint8_t {
      setFlag(CC_C, v & 0x01);
      uint8_t r = (v >> 1) | (v & 0x80);
      updateNZ8(r);
      return r;
    };
    auto opAsl = [&](uint8_t v) -> uint8_t {
      setFlag(CC_C, v & 0x80);
      setFlag(CC_V, ((v ^ (v << 1)) & 0x80) != 0);
      uint8_t r = v << 1;
      updateNZ8(r);
      return r;
    };
    auto opRol = [&](uint8_t v) -> uint8_t {
      uint8_t c = getFlag(CC_C) ? 1 : 0;
      setFlag(CC_C, v & 0x80);
      setFlag(CC_V, ((v ^ (v << 1)) & 0x80) != 0);
      uint8_t r = (v << 1) | c;
      updateNZ8(r);
      return r;
    };
    auto opDec = [&](uint8_t v) -> uint8_t {
      setFlag(CC_V, v == 0x80);
      uint8_t r = v - 1;
      updateNZ8(r);
      return r;
    };
    auto opInc = [&](uint8_t v) -> uint8_t {
      setFlag(CC_V, v == 0x7F);
      uint8_t r = v + 1;
      updateNZ8(r);
      return r;
    };
    auto opTst = [&](uint8_t v) {
      setFlag(CC_V, false);
      updateNZ8(v);
    };
    auto opLog8 = [&](uint8_t r) -> uint8_t {
      setFlag(CC_V, false);
      updateNZ8(r);
      return r;
    };

    auto branch8 = [&](bool cond) {
      int8_t d = (int8_t)fetch8();
      cycles = 3;
      if (cond) PC += d;
    };
    auto branch16 = [&](bool cond) {
      int16_t d = (int16_t)fetch16();
      cycles = 5;
      if (cond) {
        PC += d;
        cycles = 6;
      }
    };
    auto condOK = [&](uint8_t ccCode) -> bool {
      bool C = getFlag(CC_C), V = getFlag(CC_V), Z = getFlag(CC_Z), N = getFlag(CC_N);
      switch (ccCode & 0x0F) {
        case 0x0: return true;
        case 0x1: return false;
        case 0x2: return !C && !Z;
        case 0x3: return C || Z;
        case 0x4: return !C;
        case 0x5: return C;
        case 0x6: return !Z;
        case 0x7: return Z;
        case 0x8: return !V;
        case 0x9: return V;
        case 0xA: return !N;
        case 0xB: return N;
        case 0xC: return N == V;
        case 0xD: return N != V;
        case 0xE: return !Z && (N == V);
        default: return Z || (N != V);
      }
    };

    switch (op) {
      case 0x00:
        {
          uint16_t a = addrDir();
          pet_write(a, opNeg(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x03:
        {
          uint16_t a = addrDir();
          pet_write(a, opCom(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x04:
        {
          uint16_t a = addrDir();
          pet_write(a, opLsr(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x06:
        {
          uint16_t a = addrDir();
          pet_write(a, opRor(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x07:
        {
          uint16_t a = addrDir();
          pet_write(a, opAsr(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x08:
        {
          uint16_t a = addrDir();
          pet_write(a, opAsl(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x09:
        {
          uint16_t a = addrDir();
          pet_write(a, opRol(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x0A:
        {
          uint16_t a = addrDir();
          pet_write(a, opDec(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x0C:
        {
          uint16_t a = addrDir();
          pet_write(a, opInc(pet_read(a)));
          cycles = 6;
          break;
        }
      case 0x0D:
        {
          uint16_t a = addrDir();
          opTst(pet_read(a));
          cycles = 6;
          break;
        }
      case 0x0E:
        {
          PC = addrDir();
          cycles = 3;
          break;
        }
      case 0x0F:
        {
          uint16_t a = addrDir();
          pet_write(a, opLog8(0));
          cycles = 6;
          break;
        }

      case 0x10:
        {
          uint8_t op2 = fetch8();
          if (op2 >= 0x20 && op2 <= 0x2F) {
            branch16(condOK(op2));
            break;
          }
          switch (op2) {
            case 0x3F:
              pushEntireState();
              setFlag(CC_I, true);
              setFlag(CC_F, true);
              PC = read16(0xFFF4);
              cycles = 20;
              break;
            case 0x83:
              {
                uint16_t v = fetch16();
                aluSub16(getD(), v);
                cycles = 5;
                break;
              }
            case 0x93:
              {
                uint16_t a = addrDir();
                aluSub16(getD(), read16(a));
                cycles = 7;
                break;
              }
            case 0xA3:
              {
                uint16_t a = addrIdx();
                aluSub16(getD(), read16(a));
                cycles += 5;
                break;
              }
            case 0xB3:
              {
                uint16_t a = addrExt();
                aluSub16(getD(), read16(a));
                cycles = 8;
                break;
              }
            case 0x8C:
              {
                uint16_t v = fetch16();
                aluSub16(Y, v);
                cycles = 5;
                break;
              }
            case 0x9C:
              {
                uint16_t a = addrDir();
                aluSub16(Y, read16(a));
                cycles = 7;
                break;
              }
            case 0xAC:
              {
                uint16_t a = addrIdx();
                aluSub16(Y, read16(a));
                cycles += 5;
                break;
              }
            case 0xBC:
              {
                uint16_t a = addrExt();
                aluSub16(Y, read16(a));
                cycles = 8;
                break;
              }
            case 0x8E:
              Y = fetch16();
              setFlag(CC_V, false);
              updateNZ16(Y);
              cycles = 4;
              break;
            case 0x9E:
              {
                uint16_t a = addrDir();
                Y = read16(a);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles = 6;
                break;
              }
            case 0xAE:
              {
                uint16_t a = addrIdx();
                Y = read16(a);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles += 4;
                break;
              }
            case 0xBE:
              {
                uint16_t a = addrExt();
                Y = read16(a);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles = 7;
                break;
              }
            case 0x9F:
              {
                uint16_t a = addrDir();
                write16(a, Y);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles = 6;
                break;
              }
            case 0xAF:
              {
                uint16_t a = addrIdx();
                write16(a, Y);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles += 4;
                break;
              }
            case 0xBF:
              {
                uint16_t a = addrExt();
                write16(a, Y);
                setFlag(CC_V, false);
                updateNZ16(Y);
                cycles = 7;
                break;
              }
            case 0xCE:
              S = fetch16();
              setFlag(CC_V, false);
              updateNZ16(S);
              cycles = 4;
              break;
            case 0xDE:
              {
                uint16_t a = addrDir();
                S = read16(a);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles = 6;
                break;
              }
            case 0xEE:
              {
                uint16_t a = addrIdx();
                S = read16(a);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles += 4;
                break;
              }
            case 0xFE:
              {
                uint16_t a = addrExt();
                S = read16(a);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles = 7;
                break;
              }
            case 0xDF:
              {
                uint16_t a = addrDir();
                write16(a, S);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles = 6;
                break;
              }
            case 0xEF:
              {
                uint16_t a = addrIdx();
                write16(a, S);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles += 4;
                break;
              }
            case 0xFF:
              {
                uint16_t a = addrExt();
                write16(a, S);
                setFlag(CC_V, false);
                updateNZ16(S);
                cycles = 7;
                break;
              }
            default: Serial.printf("6809 unknown op $10 $%02X at PC=$%04X\n", op2, (uint16_t)(PC - 2)); break;
          }
          break;
        }
      case 0x11:
        {
          uint8_t op3 = fetch8();
          switch (op3) {
            case 0x3F:
              pushEntireState();
              setFlag(CC_I, true);
              setFlag(CC_F, true);
              PC = read16(0xFFF2);
              cycles = 20;
              break;
            case 0x83:
              {
                uint16_t v = fetch16();
                aluSub16(U, v);
                cycles = 5;
                break;
              }
            case 0x93:
              {
                uint16_t a = addrDir();
                aluSub16(U, read16(a));
                cycles = 7;
                break;
              }
            case 0xA3:
              {
                uint16_t a = addrIdx();
                aluSub16(U, read16(a));
                cycles += 5;
                break;
              }
            case 0xB3:
              {
                uint16_t a = addrExt();
                aluSub16(U, read16(a));
                cycles = 8;
                break;
              }
            case 0x8C:
              {
                uint16_t v = fetch16();
                aluSub16(S, v);
                cycles = 5;
                break;
              }
            case 0x9C:
              {
                uint16_t a = addrDir();
                aluSub16(S, read16(a));
                cycles = 7;
                break;
              }
            case 0xAC:
              {
                uint16_t a = addrIdx();
                aluSub16(S, read16(a));
                cycles += 5;
                break;
              }
            case 0xBC:
              {
                uint16_t a = addrExt();
                aluSub16(S, read16(a));
                cycles = 8;
                break;
              }
            default: Serial.printf("6809 unknown op $11 $%02X at PC=$%04X\n", op3, (uint16_t)(PC - 2)); break;
          }
          break;
        }
      case 0x12: cycles = 2; break;
      case 0x13:
        syncWaiting = true;
        cycles = 4;
        break;
      case 0x16: branch16(true); break;
      case 0x17:
        {
          int16_t d = (int16_t)fetch16();
          pushS16(PC);
          PC += d;
          cycles = 9;
          break;
        }
      case 0x19:
        {
          uint8_t cf = 0;
          uint8_t msn = A & 0xF0, lsn = A & 0x0F;
          if (lsn > 9 || getFlag(CC_H)) cf |= 0x06;
          if (msn > 0x80 && lsn > 9) cf |= 0x60;
          if (msn > 0x90 || getFlag(CC_C)) cf |= 0x60;
          uint16_t r = A + cf;
          if (r > 0xFF) setFlag(CC_C, true);
          A = r & 0xFF;
          updateNZ8(A);
          cycles = 2;
          break;
        }
      case 0x1A:
        CC |= fetch8();
        cycles = 3;
        break;
      case 0x1C:
        CC &= fetch8();
        cycles = 3;
        break;
      case 0x1D:
        {
          uint16_t dVal = (B & 0x80) ? (0xFF00 | B) : B;
          setD(dVal);
          updateNZ16(dVal);
          cycles = 2;
          break;
        }
      case 0x1E:
        {
          uint8_t pb = fetch8();
          uint16_t v1 = readTfrReg(pb >> 4), v2 = readTfrReg(pb & 0x0F);
          writeTfrReg(pb >> 4, v2);
          writeTfrReg(pb & 0x0F, v1);
          cycles = 8;
          break;
        }
      case 0x1F:
        {
          uint8_t pb = fetch8();
          writeTfrReg(pb & 0x0F, readTfrReg(pb >> 4));
          cycles = 6;
          break;
        }

      case 0x20:
      case 0x21:
      case 0x22:
      case 0x23:
      case 0x24:
      case 0x25:
      case 0x26:
      case 0x27:
      case 0x28:
      case 0x29:
      case 0x2A:
      case 0x2B:
      case 0x2C:
      case 0x2D:
      case 0x2E:
      case 0x2F:
        branch8(condOK(op));
        break;
      case 0x30:
        X = addrIdx();
        setFlag(CC_Z, X == 0);
        cycles += 2;
        break;
      case 0x31:
        Y = addrIdx();
        setFlag(CC_Z, Y == 0);
        cycles += 2;
        break;
      case 0x32:
        S = addrIdx();
        cycles += 2;
        break;
      case 0x33:
        U = addrIdx();
        cycles += 2;
        break;
      case 0x34:
        execPsh(false, fetch8(), cycles);
        cycles += 3;
        break;
      case 0x35:
        execPul(false, fetch8(), cycles);
        cycles += 3;
        break;
      case 0x36:
        execPsh(true, fetch8(), cycles);
        cycles += 3;
        break;
      case 0x37:
        execPul(true, fetch8(), cycles);
        cycles += 3;
        break;
      case 0x39:
        PC = popS16();
        cycles = 5;
        break;
      case 0x3A:
        X += B;
        cycles = 3;
        break;
      case 0x3B:
        {
          CC = popS8();
          if (getFlag(CC_E)) {
            A = popS8();
            B = popS8();
            DP = popS8();
            X = popS16();
            Y = popS16();
            U = popS16();
            cycles = 15;
          } else {
            cycles = 6;
          }
          PC = popS16();
          break;
        }
      case 0x3C:
        CC &= fetch8();
        pushEntireState();
        cwaiWaiting = true;
        cycles = 20;
        break;
      case 0x3D:
        {
          uint16_t m = (uint16_t)A * B;
          setD(m);
          setFlag(CC_Z, m == 0);
          setFlag(CC_C, (B & 0x80) != 0);
          cycles = 11;
          break;
        }
      case 0x3F:
        pushEntireState();
        setFlag(CC_I, true);
        setFlag(CC_F, true);
        PC = read16(0xFFFA);
        cycles = 19;
        break;
      case 0x40: A = opNeg(A); break;
      case 0x43: A = opCom(A); break;
      case 0x44: A = opLsr(A); break;
      case 0x46: A = opRor(A); break;
      case 0x47: A = opAsr(A); break;
      case 0x48: A = opAsl(A); break;
      case 0x49: A = opRol(A); break;
      case 0x4A: A = opDec(A); break;
      case 0x4C: A = opInc(A); break;
      case 0x4D: opTst(A); break;
      case 0x4F: A = opLog8(0); break;
      case 0x50: B = opNeg(B); break;
      case 0x53: B = opCom(B); break;
      case 0x54: B = opLsr(B); break;
      case 0x56: B = opRor(B); break;
      case 0x57: B = opAsr(B); break;
      case 0x58: B = opAsl(B); break;
      case 0x59: B = opRol(B); break;
      case 0x5A: B = opDec(B); break;
      case 0x5C: B = opInc(B); break;
      case 0x5D: opTst(B); break;
      case 0x5F: B = opLog8(0); break;
      case 0x60:
        {
          uint16_t a = addrIdx();
          pet_write(a, opNeg(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x63:
        {
          uint16_t a = addrIdx();
          pet_write(a, opCom(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x64:
        {
          uint16_t a = addrIdx();
          pet_write(a, opLsr(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x66:
        {
          uint16_t a = addrIdx();
          pet_write(a, opRor(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x67:
        {
          uint16_t a = addrIdx();
          pet_write(a, opAsr(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x68:
        {
          uint16_t a = addrIdx();
          pet_write(a, opAsl(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x69:
        {
          uint16_t a = addrIdx();
          pet_write(a, opRol(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x6A:
        {
          uint16_t a = addrIdx();
          pet_write(a, opDec(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x6C:
        {
          uint16_t a = addrIdx();
          pet_write(a, opInc(pet_read(a)));
          cycles += 4;
          break;
        }
      case 0x6D:
        {
          uint16_t a = addrIdx();
          opTst(pet_read(a));
          cycles += 4;
          break;
        }
      case 0x6E:
        {
          PC = addrIdx();
          cycles += 1;
          break;
        }
      case 0x6F:
        {
          uint16_t a = addrIdx();
          pet_write(a, opLog8(0));
          cycles += 4;
          break;
        }
      case 0x70:
        {
          uint16_t a = addrExt();
          pet_write(a, opNeg(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x73:
        {
          uint16_t a = addrExt();
          pet_write(a, opCom(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x74:
        {
          uint16_t a = addrExt();
          pet_write(a, opLsr(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x76:
        {
          uint16_t a = addrExt();
          pet_write(a, opRor(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x77:
        {
          uint16_t a = addrExt();
          pet_write(a, opAsr(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x78:
        {
          uint16_t a = addrExt();
          pet_write(a, opAsl(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x79:
        {
          uint16_t a = addrExt();
          pet_write(a, opRol(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x7A:
        {
          uint16_t a = addrExt();
          pet_write(a, opDec(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x7C:
        {
          uint16_t a = addrExt();
          pet_write(a, opInc(pet_read(a)));
          cycles = 7;
          break;
        }
      case 0x7D:
        {
          uint16_t a = addrExt();
          opTst(pet_read(a));
          cycles = 7;
          break;
        }
      case 0x7E:
        {
          PC = addrExt();
          cycles = 4;
          break;
        }
      case 0x7F:
        {
          uint16_t a = addrExt();
          pet_write(a, opLog8(0));
          cycles = 7;
          break;
        }
      case 0x80: A = aluSub8(A, fetch8(), 0); break;
      case 0x81: aluSub8(A, fetch8(), 0); break;
      case 0x82: A = aluSub8(A, fetch8(), getFlag(CC_C) ? 1 : 0); break;
      case 0x83:
        {
          uint16_t v = fetch16();
          setD(aluSub16(getD(), v));
          cycles = 4;
          break;
        }
      case 0x84: A = opLog8(A & fetch8()); break;
      case 0x85: opLog8(A & fetch8()); break;
      case 0x86: A = opLog8(fetch8()); break;
      case 0x88: A = opLog8(A ^ fetch8()); break;
      case 0x89: A = aluAdd8(A, fetch8(), getFlag(CC_C) ? 1 : 0, true); break;
      case 0x8A: A = opLog8(A | fetch8()); break;
      case 0x8B: A = aluAdd8(A, fetch8(), 0, true); break;
      case 0x8C:
        {
          uint16_t v = fetch16();
          aluSub16(X, v);
          cycles = 4;
          break;
        }
      case 0x8D:
        {
          int8_t d = (int8_t)fetch8();
          pushS16(PC);
          PC += d;
          cycles = 7;
          break;
        }
      case 0x8E:
        X = fetch16();
        setFlag(CC_V, false);
        updateNZ16(X);
        cycles = 3;
        break;

      case 0x90:
        {
          uint16_t a = addrDir();
          A = aluSub8(A, pet_read(a), 0);
          cycles = 4;
          break;
        }
      case 0x91:
        {
          uint16_t a = addrDir();
          aluSub8(A, pet_read(a), 0);
          cycles = 4;
          break;
        }
      case 0x92:
        {
          uint16_t a = addrDir();
          A = aluSub8(A, pet_read(a), getFlag(CC_C) ? 1 : 0);
          cycles = 4;
          break;
        }
      case 0x93:
        {
          uint16_t a = addrDir();
          setD(aluSub16(getD(), read16(a)));
          cycles = 6;
          break;
        }
      case 0x94:
        {
          uint16_t a = addrDir();
          A = opLog8(A & pet_read(a));
          cycles = 4;
          break;
        }
      case 0x95:
        {
          uint16_t a = addrDir();
          opLog8(A & pet_read(a));
          cycles = 4;
          break;
        }
      case 0x96:
        {
          uint16_t a = addrDir();
          A = opLog8(pet_read(a));
          cycles = 4;
          break;
        }
      case 0x97:
        {
          uint16_t a = addrDir();
          pet_write(a, opLog8(A));
          cycles = 4;
          break;
        }
      case 0x98:
        {
          uint16_t a = addrDir();
          A = opLog8(A ^ pet_read(a));
          cycles = 4;
          break;
        }
      case 0x99:
        {
          uint16_t a = addrDir();
          A = aluAdd8(A, pet_read(a), getFlag(CC_C) ? 1 : 0, true);
          cycles = 4;
          break;
        }
      case 0x9A:
        {
          uint16_t a = addrDir();
          A = opLog8(A | pet_read(a));
          cycles = 4;
          break;
        }
      case 0x9B:
        {
          uint16_t a = addrDir();
          A = aluAdd8(A, pet_read(a), 0, true);
          cycles = 4;
          break;
        }
      case 0x9C:
        {
          uint16_t a = addrDir();
          aluSub16(X, read16(a));
          cycles = 6;
          break;
        }
      case 0x9D:
        {
          uint16_t a = addrDir();
          pushS16(PC);
          PC = a;
          cycles = 7;
          break;
        }
      case 0x9E:
        {
          uint16_t a = addrDir();
          X = read16(a);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles = 5;
          break;
        }
      case 0x9F:
        {
          uint16_t a = addrDir();
          write16(a, X);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles = 5;
          break;
        }

      case 0xA0:
        {
          uint16_t a = addrIdx();
          A = aluSub8(A, pet_read(a), 0);
          cycles += 2;
          break;
        }
      case 0xA1:
        {
          uint16_t a = addrIdx();
          aluSub8(A, pet_read(a), 0);
          cycles += 2;
          break;
        }
      case 0xA2:
        {
          uint16_t a = addrIdx();
          A = aluSub8(A, pet_read(a), getFlag(CC_C) ? 1 : 0);
          cycles += 2;
          break;
        }
      case 0xA3:
        {
          uint16_t a = addrIdx();
          setD(aluSub16(getD(), read16(a)));
          cycles += 4;
          break;
        }
      case 0xA4:
        {
          uint16_t a = addrIdx();
          A = opLog8(A & pet_read(a));
          cycles += 2;
          break;
        }
      case 0xA5:
        {
          uint16_t a = addrIdx();
          opLog8(A & pet_read(a));
          cycles += 2;
          break;
        }
      case 0xA6:
        {
          uint16_t a = addrIdx();
          A = opLog8(pet_read(a));
          cycles += 2;
          break;
        }
      case 0xA7:
        {
          uint16_t a = addrIdx();
          pet_write(a, opLog8(A));
          cycles += 2;
          break;
        }
      case 0xA8:
        {
          uint16_t a = addrIdx();
          A = opLog8(A ^ pet_read(a));
          cycles += 2;
          break;
        }
      case 0xA9:
        {
          uint16_t a = addrIdx();
          A = aluAdd8(A, pet_read(a), getFlag(CC_C) ? 1 : 0, true);
          cycles += 2;
          break;
        }
      case 0xAA:
        {
          uint16_t a = addrIdx();
          A = opLog8(A | pet_read(a));
          cycles += 2;
          break;
        }
      case 0xAB:
        {
          uint16_t a = addrIdx();
          A = aluAdd8(A, pet_read(a), 0, true);
          cycles += 2;
          break;
        }
      case 0xAC:
        {
          uint16_t a = addrIdx();
          aluSub16(X, read16(a));
          cycles += 4;
          break;
        }
      case 0xAD:
        {
          uint16_t a = addrIdx();
          pushS16(PC);
          PC = a;
          cycles += 5;
          break;
        }
      case 0xAE:
        {
          uint16_t a = addrIdx();
          X = read16(a);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles += 3;
          break;
        }
      case 0xAF:
        {
          uint16_t a = addrIdx();
          write16(a, X);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles += 3;
          break;
        }

      case 0xB0:
        {
          uint16_t a = addrExt();
          A = aluSub8(A, pet_read(a), 0);
          cycles = 5;
          break;
        }
      case 0xB1:
        {
          uint16_t a = addrExt();
          aluSub8(A, pet_read(a), 0);
          cycles = 5;
          break;
        }
      case 0xB2:
        {
          uint16_t a = addrExt();
          A = aluSub8(A, pet_read(a), getFlag(CC_C) ? 1 : 0);
          cycles = 5;
          break;
        }
      case 0xB3:
        {
          uint16_t a = addrExt();
          setD(aluSub16(getD(), read16(a)));
          cycles = 7;
          break;
        }
      case 0xB4:
        {
          uint16_t a = addrExt();
          A = opLog8(A & pet_read(a));
          cycles = 5;
          break;
        }
      case 0xB5:
        {
          uint16_t a = addrExt();
          opLog8(A & pet_read(a));
          cycles = 5;
          break;
        }
      case 0xB6:
        {
          uint16_t a = addrExt();
          A = opLog8(pet_read(a));
          cycles = 5;
          break;
        }
      case 0xB7:
        {
          uint16_t a = addrExt();
          pet_write(a, opLog8(A));
          cycles = 5;
          break;
        }
      case 0xB8:
        {
          uint16_t a = addrExt();
          A = opLog8(A ^ pet_read(a));
          cycles = 5;
          break;
        }
      case 0xB9:
        {
          uint16_t a = addrExt();
          A = aluAdd8(A, pet_read(a), getFlag(CC_C) ? 1 : 0, true);
          cycles = 5;
          break;
        }
      case 0xBA:
        {
          uint16_t a = addrExt();
          A = opLog8(A | pet_read(a));
          cycles = 5;
          break;
        }
      case 0xBB:
        {
          uint16_t a = addrExt();
          A = aluAdd8(A, pet_read(a), 0, true);
          cycles = 5;
          break;
        }
      case 0xBC:
        {
          uint16_t a = addrExt();
          aluSub16(X, read16(a));
          cycles = 7;
          break;
        }
      case 0xBD:
        {
          uint16_t a = addrExt();
          pushS16(PC);
          PC = a;
          cycles = 8;
          break;
        }
      case 0xBE:
        {
          uint16_t a = addrExt();
          X = read16(a);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles = 6;
          break;
        }
      case 0xBF:
        {
          uint16_t a = addrExt();
          write16(a, X);
          setFlag(CC_V, false);
          updateNZ16(X);
          cycles = 6;
          break;
        }

      case 0xC0: B = aluSub8(B, fetch8(), 0); break;
      case 0xC1: aluSub8(B, fetch8(), 0); break;
      case 0xC2: B = aluSub8(B, fetch8(), getFlag(CC_C) ? 1 : 0); break;
      case 0xC3:
        {
          uint16_t v = fetch16();
          setD(aluAdd16(getD(), v));
          cycles = 4;
          break;
        }
      case 0xC4: B = opLog8(B & fetch8()); break;
      case 0xC5: opLog8(B & fetch8()); break;
      case 0xC6: B = opLog8(fetch8()); break;
      case 0xC8: B = opLog8(B ^ fetch8()); break;
      case 0xC9: B = aluAdd8(B, fetch8(), getFlag(CC_C) ? 1 : 0, true); break;
      case 0xCA: B = opLog8(B | fetch8()); break;
      case 0xCB: B = aluAdd8(B, fetch8(), 0, true); break;
      case 0xCC:
        {
          uint16_t v = fetch16();
          setD(v);
          setFlag(CC_V, false);
          updateNZ16(v);
          cycles = 3;
          break;
        }
      case 0xCE:
        U = fetch16();
        setFlag(CC_V, false);
        updateNZ16(U);
        cycles = 3;
        break;

      case 0xD0:
        {
          uint16_t a = addrDir();
          B = aluSub8(B, pet_read(a), 0);
          cycles = 4;
          break;
        }
      case 0xD1:
        {
          uint16_t a = addrDir();
          aluSub8(B, pet_read(a), 0);
          cycles = 4;
          break;
        }
      case 0xD2:
        {
          uint16_t a = addrDir();
          B = aluSub8(B, pet_read(a), getFlag(CC_C) ? 1 : 0);
          cycles = 4;
          break;
        }
      case 0xD3:
        {
          uint16_t a = addrDir();
          setD(aluAdd16(getD(), read16(a)));
          cycles = 6;
          break;
        }
      case 0xD4:
        {
          uint16_t a = addrDir();
          B = opLog8(B & pet_read(a));
          cycles = 4;
          break;
        }
      case 0xD5:
        {
          uint16_t a = addrDir();
          opLog8(B & pet_read(a));
          cycles = 4;
          break;
        }
      case 0xD6:
        {
          uint16_t a = addrDir();
          B = opLog8(pet_read(a));
          cycles = 4;
          break;
        }
      case 0xD7:
        {
          uint16_t a = addrDir();
          pet_write(a, opLog8(B));
          cycles = 4;
          break;
        }
      case 0xD8:
        {
          uint16_t a = addrDir();
          B = opLog8(B ^ pet_read(a));
          cycles = 4;
          break;
        }
      case 0xD9:
        {
          uint16_t a = addrDir();
          B = aluAdd8(B, pet_read(a), getFlag(CC_C) ? 1 : 0, true);
          cycles = 4;
          break;
        }
      case 0xDA:
        {
          uint16_t a = addrDir();
          B = opLog8(B | pet_read(a));
          cycles = 4;
          break;
        }
      case 0xDB:
        {
          uint16_t a = addrDir();
          B = aluAdd8(B, pet_read(a), 0, true);
          cycles = 4;
          break;
        }
      case 0xDC:
        {
          uint16_t a = addrDir();
          uint16_t v = read16(a);
          setD(v);
          setFlag(CC_V, false);
          updateNZ16(v);
          cycles = 5;
          break;
        }
      case 0xDD:
        {
          uint16_t a = addrDir();
          write16(a, getD());
          setFlag(CC_V, false);
          updateNZ16(getD());
          cycles = 5;
          break;
        }
      case 0xDE:
        {
          uint16_t a = addrDir();
          U = read16(a);
          setFlag(CC_V, false);
          updateNZ16(U);
          cycles = 5;
          break;
        }
      case 0xDF:
        {
          uint16_t a = addrDir();
          write16(a, U);
          setFlag(CC_V, false);
          updateNZ16(U);
          cycles = 5;
          break;
        }

      case 0xE0:
        {
          uint16_t a = addrIdx();
          B = aluSub8(B, pet_read(a), 0);
          cycles += 2;
          break;
        }
      case 0xE1:
        {
          uint16_t a = addrIdx();
          aluSub8(B, pet_read(a), 0);
          cycles += 2;
          break;
        }
      case 0xE2:
        {
          uint16_t a = addrIdx();
          B = aluSub8(B, pet_read(a), getFlag(CC_C) ? 1 : 0);
          cycles += 2;
          break;
        }
      case 0xE3:
        {
          uint16_t a = addrIdx();
          setD(aluAdd16(getD(), read16(a)));
          cycles += 4;
          break;
        }
      case 0xE4:
        {
          uint16_t a = addrIdx();
          B = opLog8(B & pet_read(a));
          cycles += 2;
          break;
        }
      case 0xE5:
        {
          uint16_t a = addrIdx();
          opLog8(B & pet_read(a));
          cycles += 2;
          break;
        }
      case 0xE6:
        {
          uint16_t a = addrIdx();
          B = opLog8(pet_read(a));
          cycles += 2;
          break;
        }
      case 0xE7:
        {
          uint16_t a = addrIdx();
          pet_write(a, opLog8(B));
          cycles += 2;
          break;
        }
      case 0xE8:
        {
          uint16_t a = addrIdx();
          B = opLog8(B ^ pet_read(a));
          cycles += 2;
          break;
        }
      case 0xE9:
        {
          uint16_t a = addrIdx();
          B = aluAdd8(B, pet_read(a), getFlag(CC_C) ? 1 : 0, true);
          cycles += 2;
          break;
        }
      case 0xEA:
        {
          uint16_t a = addrIdx();
          B = opLog8(B | pet_read(a));
          cycles += 2;
          break;
        }
      case 0xEB:
        {
          uint16_t a = addrIdx();
          B = aluAdd8(B, pet_read(a), 0, true);
          cycles += 2;
          break;
        }
      case 0xEC:
        {
          uint16_t a = addrIdx();
          uint16_t v = read16(a);
          setD(v);
          setFlag(CC_V, false);
          updateNZ16(v);
          cycles += 3;
          break;
        }
      case 0xED:
        {
          uint16_t a = addrIdx();
          write16(a, getD());
          setFlag(CC_V, false);
          updateNZ16(getD());
          cycles += 3;
          break;
        }
      case 0xEE:
        {
          uint16_t a = addrIdx();
          U = read16(a);
          setFlag(CC_V, false);
          updateNZ16(U);
          cycles += 3;
          break;
        }
      case 0xEF:
        {
          uint16_t a = addrIdx();
          write16(a, U);
          setFlag(CC_V, false);
          updateNZ16(U);
          cycles += 3;
          break;
        }
      case 0xF0: { uint16_t a = addrExt(); B = aluSub8(B, pet_read(a), 0); cycles = 5; break; }
      case 0xF1: { uint16_t a = addrExt(); aluSub8(B, pet_read(a), 0); cycles = 5; break; }
      case 0xF2: { uint16_t a = addrExt(); B = aluSub8(B, pet_read(a), getFlag(CC_C) ? 1 : 0); cycles = 5; break; }
      case 0xF3: { uint16_t a = addrExt(); setD(aluAdd16(getD(), read16(a))); cycles = 7; break; }
      case 0xF4: { uint16_t a = addrExt(); B = opLog8(B & pet_read(a)); cycles = 5; break; }
      case 0xF5: { uint16_t a = addrExt(); opLog8(B & pet_read(a)); cycles = 5; break; }
      case 0xF6: { uint16_t a = addrExt(); B = opLog8(pet_read(a)); cycles = 5; break; }
      case 0xF7: { uint16_t a = addrExt(); pet_write(a, opLog8(B)); cycles = 5; break; }
      case 0xF8: { uint16_t a = addrExt(); B = opLog8(B ^ pet_read(a)); cycles = 5; break; }
      case 0xF9: { uint16_t a = addrExt(); B = aluAdd8(B, pet_read(a), getFlag(CC_C) ? 1 : 0, true); cycles = 5; break; }
      case 0xFA: { uint16_t a = addrExt(); B = opLog8(B | pet_read(a)); cycles = 5; break; }
      case 0xFB: { uint16_t a = addrExt(); B = aluAdd8(B, pet_read(a), 0, true); cycles = 5; break; }
      case 0xFC: { uint16_t a = addrExt(); uint16_t v = read16(a); setD(v); setFlag(CC_V, false); updateNZ16(v); cycles = 6; break; }
      case 0xFD: { uint16_t a = addrExt(); write16(a, getD()); setFlag(CC_V, false); updateNZ16(getD()); cycles = 6; break; }
      case 0xFE: { uint16_t a = addrExt(); U = read16(a); setFlag(CC_V, false); updateNZ16(U); cycles = 6; break; }
      case 0xFF: { uint16_t a = addrExt(); write16(a, U); setFlag(CC_V, false); updateNZ16(U); cycles = 6; break; }

      default:
        Serial.printf("\r\n[6809 HALT] unknown op $%02X at PC=$%04X (from prevPC=$%04X) S=$%04X U=$%04X X=$%04X Y=$%04X D=$%04X BANK=$%02X\r\n",
                      op, instPC, prevPC, S, U, X, Y, getD(), regSuperBank);
        emuPaused = true;
        return 2;
    }

    prevPC = instPC;
    totalCycles += cycles;
    return cycles;
  }
};
