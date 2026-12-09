#pragma once
#include <Arduino.h>
#include <EspUsbHost.h>

// External keyboard matrix & mode flags
extern volatile uint8_t kbdMatrix[10];
extern volatile bool    is80ColMode;
extern volatile bool    menuActive;
extern volatile bool    helpActive;
extern volatile uint8_t hardwareModel;
extern const uint8_t    pet_rom_edit80[2048] PROGMEM;

// Flag triggered when F12 is pressed to open the System Menu
volatile bool menuToggleRequested = false;
// Flag triggered when F1 is pressed to open the Help Screen
volatile bool helpToggleRequested = false;
// Flag triggered when F9 is pressed to Cold Reset the PET
volatile bool rebootRequested = false;

// --- PET Keyboard Matrix Helper ---
// Each matrix entry encodes: (row << 4) | col, or 0xFF if unmapped
#define PET_KEY(r, c) (((r) << 4) | (c))
#define PET_NONE      0xFF

// --- 1. Exact PET 4032 Graphics Keyboard Matrix (Verified from $E73E reverse scan) ---
// Left Shift = Row 8, Col 0 (0x80) | Right Shift = Row 8, Col 5 (0x85)
const uint8_t hidToPet40[128] = {
  PET_NONE, PET_NONE, PET_NONE, PET_NONE,
  PET_KEY(4,0), // 0x04: A
  PET_KEY(6,2), // 0x05: B
  PET_KEY(6,1), // 0x06: C
  PET_KEY(4,1), // 0x07: D
  PET_KEY(2,1), // 0x08: E
  PET_KEY(5,1), // 0x09: F
  PET_KEY(4,2), // 0x0A: G
  PET_KEY(5,2), // 0x0B: H
  PET_KEY(3,3), // 0x0C: I
  PET_KEY(4,3), // 0x0D: J
  PET_KEY(5,3), // 0x0E: K
  PET_KEY(4,4), // 0x0F: L
  PET_KEY(6,3), // 0x10: M
  PET_KEY(7,2), // 0x11: N
  PET_KEY(2,4), // 0x12: O
  PET_KEY(3,4), // 0x13: P
  PET_KEY(2,0), // 0x14: Q
  PET_KEY(3,1), // 0x15: R
  PET_KEY(5,0), // 0x16: S
  PET_KEY(2,2), // 0x17: T
  PET_KEY(2,3), // 0x18: U
  PET_KEY(7,1), // 0x19: V
  PET_KEY(3,0), // 0x1A: W
  PET_KEY(7,0), // 0x1B: X
  PET_KEY(3,2), // 0x1C: Y
  PET_KEY(6,0), // 0x1D: Z
  PET_KEY(6,6), // 0x1E: 1
  PET_KEY(7,6), // 0x1F: 2
  PET_KEY(6,7), // 0x20: 3
  PET_KEY(4,6), // 0x21: 4
  PET_KEY(5,6), // 0x22: 5
  PET_KEY(4,7), // 0x23: 6
  PET_KEY(2,6), // 0x24: 7
  PET_KEY(3,6), // 0x25: 8
  PET_KEY(2,7), // 0x26: 9
  PET_KEY(8,6), // 0x27: 0
  PET_KEY(6,5), // 0x28: Return
  PET_NONE,     // 0x29: Escape -> No function in 4032 mode (still exits System Menu / Help)
  PET_KEY(1,7), // 0x2A: Backspace -> DEL
  PET_KEY(9,0), // 0x2B: Tab -> RVS ON/OFF
  PET_KEY(9,2), // 0x2C: Space
  PET_KEY(8,7), // 0x2D: -
  PET_KEY(9,7), // 0x2E: =
  PET_KEY(9,1), // 0x2F: [
  PET_KEY(8,2), // 0x30: ]
  PET_KEY(1,3), // 0x31: Backslash
  PET_NONE,     // 0x32: Non-US #
  PET_KEY(6,4), // 0x33: ;
  PET_KEY(1,2), // 0x34: '
  PET_KEY(0,5), // 0x35: ` -> Left Arrow <-
  PET_KEY(7,3), // 0x36: ,
  PET_KEY(9,6), // 0x37: .
  PET_KEY(3,7), // 0x38: /
  PET_NONE,     // 0x39: Caps Lock
  PET_NONE, PET_NONE, PET_NONE, PET_NONE, PET_NONE, PET_NONE, // 0x3A-0x3F: F1-F6
  PET_NONE, PET_NONE, PET_NONE, PET_NONE, PET_NONE, PET_NONE, // 0x40-0x45: F7-F12
  PET_NONE, PET_NONE, PET_KEY(9,4), // 0x46-0x48: PrtSc, ScrLk, Pause -> RUN/STOP
  PET_KEY(1,7), // 0x49: Insert -> INST (auto-shifted)
  PET_KEY(0,6), // 0x4A: Home -> CLR/HOME
  PET_NONE,     // 0x4B: Page Up
  PET_KEY(1,7), // 0x4C: Delete -> DEL
  PET_NONE,     // 0x4D: End -> Unmapped
  PET_NONE,     // 0x4E: Page Down
  PET_KEY(0,7), // 0x4F: Right Arrow -> CRSR Right
  PET_KEY(0,7), // 0x50: Left Arrow -> CRSR Left (auto-shifted)
  PET_KEY(1,6), // 0x51: Down Arrow -> CRSR Down
  PET_KEY(1,6), // 0x52: Up Arrow -> CRSR Up (auto-shifted)
  PET_NONE,     // 0x53: Num Lock
  PET_KEY(3,7), // 0x54: Keypad /
  PET_KEY(5,7), // 0x55: Keypad *
  PET_KEY(8,7), // 0x56: Keypad -
  PET_KEY(7,7), // 0x57: Keypad +
  PET_KEY(6,5), // 0x58: Keypad Enter
  PET_KEY(6,6), PET_KEY(7,6), PET_KEY(6,7), // 0x59-0x5B: KP 1, 2, 3
  PET_KEY(4,6), PET_KEY(5,6), PET_KEY(4,7), // 0x5C-0x5E: KP 4, 5, 6
  PET_KEY(2,6), PET_KEY(3,6), PET_KEY(2,7), // 0x5F-0x61: KP 7, 8, 9
  PET_KEY(8,6), PET_KEY(9,6)                // 0x62-0x63: KP 0, KP .
};

// --- 2. PET 8032 / SuperPET Business Keyboard Matrix (Self-Calibrated from $E6D0) ---
uint8_t hidToPet80[128];
uint8_t pet80ShiftCode = PET_KEY(6,0);
uint8_t pet80Key1 = PET_NONE, pet80Key2 = PET_NONE, pet80Key6 = PET_NONE, pet80Key7 = PET_NONE;
uint8_t pet80Key8 = PET_NONE, pet80Key9 = PET_NONE, pet80Key0 = PET_NONE;
uint8_t pet80KeySemi = PET_NONE, pet80KeyColon = PET_NONE, pet80KeyMinus = PET_NONE;
uint8_t pet80KeyUpArrow = PET_NONE, pet80KeyLeftArrow = PET_NONE;

void buildPet80Keymap() {
  for (int i = 0; i < 128; i++) hidToPet80[i] = PET_NONE;

  pet80ShiftCode = PET_KEY(6, 0); // Left Shift / Lock (6,0); Right Shift is (6,6)

  // Letters A-Z
  hidToPet80[0x04] = PET_KEY(3, 0); // A
  hidToPet80[0x05] = PET_KEY(6, 2); // B
  hidToPet80[0x06] = PET_KEY(6, 1); // C
  hidToPet80[0x07] = PET_KEY(3, 1); // D
  hidToPet80[0x08] = PET_KEY(5, 1); // E
  hidToPet80[0x09] = PET_KEY(2, 2); // F
  hidToPet80[0x0A] = PET_KEY(3, 2); // G
  hidToPet80[0x0B] = PET_KEY(2, 3); // H
  hidToPet80[0x0C] = PET_KEY(4, 5); // I
  hidToPet80[0x0D] = PET_KEY(3, 3); // J
  hidToPet80[0x0E] = PET_KEY(2, 5); // K
  hidToPet80[0x0F] = PET_KEY(3, 5); // L
  hidToPet80[0x10] = PET_KEY(8, 3); // M
  hidToPet80[0x11] = PET_KEY(7, 2); // N
  hidToPet80[0x12] = PET_KEY(5, 5); // O
  hidToPet80[0x13] = PET_KEY(4, 6); // P
  hidToPet80[0x14] = PET_KEY(5, 0); // Q
  hidToPet80[0x15] = PET_KEY(4, 2); // R
  hidToPet80[0x16] = PET_KEY(2, 1); // S
  hidToPet80[0x17] = PET_KEY(5, 2); // T
  hidToPet80[0x18] = PET_KEY(5, 3); // U
  hidToPet80[0x19] = PET_KEY(7, 1); // V
  hidToPet80[0x1A] = PET_KEY(4, 1); // W
  hidToPet80[0x1B] = PET_KEY(8, 1); // X
  hidToPet80[0x1C] = PET_KEY(4, 3); // Y
  hidToPet80[0x1D] = PET_KEY(7, 0); // Z

  // Top Number Row (T1-T9, T0)
  hidToPet80[0x1E] = PET_KEY(1, 0); // 1 (T1)
  hidToPet80[0x1F] = PET_KEY(0, 0); // 2 (T2)
  hidToPet80[0x20] = PET_KEY(9, 1); // 3 (T3)
  hidToPet80[0x21] = PET_KEY(1, 1); // 4 (T4)
  hidToPet80[0x22] = PET_KEY(0, 1); // 5 (T5)
  hidToPet80[0x23] = PET_KEY(9, 2); // 6 (T6)
  hidToPet80[0x24] = PET_KEY(1, 2); // 7 (T7)
  hidToPet80[0x25] = PET_KEY(0, 2); // 8 (T8)
  hidToPet80[0x26] = PET_KEY(9, 3); // 9 (T9)
  hidToPet80[0x27] = PET_KEY(1, 3); // 0 (T0)

  pet80Key1         = hidToPet80[0x1E];
  pet80Key2         = hidToPet80[0x1F];
  pet80Key6         = hidToPet80[0x23];
  pet80Key7         = hidToPet80[0x24];
  pet80Key8         = hidToPet80[0x25];
  pet80Key9         = hidToPet80[0x26];
  pet80Key0         = hidToPet80[0x27];
  pet80KeySemi      = PET_KEY(2, 6); // ; (Shift+; = +)
  pet80KeyColon     = PET_KEY(9, 5); // : (Shift+: = *)
  pet80KeyMinus     = PET_KEY(0, 3); // - (Shift+- = =)
  pet80KeyUpArrow   = PET_KEY(1, 5); // ^ / Up Arrow
  pet80KeyLeftArrow = PET_KEY(9, 0); // <- / Left Arrow

  // Controls & Navigation
  hidToPet80[0x28] = PET_KEY(3, 4);  // Return
  hidToPet80[0x58] = PET_KEY(3, 4);  // KP Enter -> Return
  hidToPet80[0x29] = PET_KEY(2, 0);  // ESC
  hidToPet80[0x48] = PET_KEY(9, 4);  // Pause -> RUN/STOP
  hidToPet80[0x2A] = PET_KEY(4, 7);  // Backspace -> DEL
  hidToPet80[0x4C] = PET_KEY(4, 7);  // Delete -> DEL
  hidToPet80[0x49] = PET_KEY(4, 7);  // Insert -> INST (auto-shifted)
  hidToPet80[0x2B] = PET_KEY(4, 0);  // Tab
  hidToPet80[0x2C] = PET_KEY(8, 2);  // Space
  hidToPet80[0x4A] = PET_KEY(8, 4);  // Home -> CLR/HOME
  hidToPet80[0x4F] = PET_KEY(0, 5);  // Right Arrow -> CRSR Right
  hidToPet80[0x50] = PET_KEY(0, 5);  // Left Arrow -> CRSR Left (auto-shifted)
  hidToPet80[0x51] = PET_KEY(5, 4);  // Down Arrow -> CRSR Down
  hidToPet80[0x52] = PET_KEY(5, 4);  // Up Arrow -> CRSR Up (auto-shifted)

  // Punctuation & Symbols
  hidToPet80[0x2D] = PET_KEY(0, 3);  // -
  hidToPet80[0x2E] = PET_KEY(0, 3);  // = (shifted -)
  hidToPet80[0x34] = PET_KEY(1, 2);  // ' (shifted 7)
  hidToPet80[0x2F] = PET_KEY(5, 6);  // [
  hidToPet80[0x30] = PET_KEY(2, 4);  // ]
  hidToPet80[0x31] = PET_KEY(4, 4);  // Backslash
  hidToPet80[0x33] = PET_KEY(2, 6);  // ;
  hidToPet80[0x35] = PET_KEY(9, 0);  // ` -> Left Arrow <-
  hidToPet80[0x36] = PET_KEY(7, 3);  // ,
  hidToPet80[0x37] = PET_KEY(6, 3);  // .
  hidToPet80[0x38] = PET_KEY(8, 6);  // /

  // Dedicated Business Numeric Keypad:
  // - In SuperPET mode (hardwareModel == 3): dedicated keypad matrix for Waterloo Shift+KP PF commands
  // - In 8032 / 8096 modes: standard PC keypad digits & operators
  hidToPet80[0x54] = PET_KEY(8, 6);  // KP /
  hidToPet80[0x55] = PET_KEY(9, 5);  // KP * (shifted :)
  hidToPet80[0x56] = PET_KEY(0, 3);  // KP -
  hidToPet80[0x57] = PET_KEY(2, 6);  // KP + (shifted ;)

  if (hardwareModel == 3) {
    // SuperPET: dedicated keypad coordinates so Shift+KP0..9 / KP. trigger Waterloo PF keys
    hidToPet80[0x59] = PET_KEY(8, 7);  // KP 1
    hidToPet80[0x5A] = PET_KEY(7, 7);  // KP 2
    hidToPet80[0x5B] = PET_KEY(6, 7);  // KP 3
    hidToPet80[0x5C] = PET_KEY(5, 7);  // KP 4
    hidToPet80[0x5D] = PET_KEY(2, 7);  // KP 5
    hidToPet80[0x5E] = PET_KEY(3, 7);  // KP 6
    hidToPet80[0x5F] = PET_KEY(1, 4);  // KP 7
    hidToPet80[0x60] = PET_KEY(0, 4);  // KP 8
    hidToPet80[0x61] = PET_KEY(1, 7);  // KP 9
    hidToPet80[0x62] = PET_KEY(7, 4);  // KP 0  (Shift+KP0 = Insert Line)
    hidToPet80[0x63] = PET_KEY(6, 4);  // KP .  (Shift+KP. = Delete Line)
  } else {
    // PET 8032 / 8096: match PC keyboard legends (KP0..9 -> 0..9, KP. -> .)
    for (uint8_t i = 0; i < 9; i++) {
      hidToPet80[0x59 + i] = hidToPet80[0x1E + i];
    }
    hidToPet80[0x62] = hidToPet80[0x27]; // KP 0 -> 0
    hidToPet80[0x63] = hidToPet80[0x37]; // KP . -> .
  }

  // Extra PC Keys -> Business Keyboard Special Keys
  hidToPet80[0x4B] = PET_KEY(8, 0);  // Page Up -> OFF/RVS
  hidToPet80[0x4D] = PET_KEY(7, 6);  // End -> REPEAT
  hidToPet80[0x4E] = PET_KEY(3, 6);  // Page Down -> @
}

// Queue of recent HID keycodes & ASCII chars for navigating/typing in the F12 System Menu
volatile uint8_t menuLastKey  = 0;
volatile char    menuLastChar = 0;

char hidKeyToAscii(uint8_t key, uint8_t modifiers) {
  bool shift = (modifiers & 0x22) != 0;
  if (key >= 0x04 && key <= 0x1D) { // A-Z
    return (char)((shift ? 'A' : 'a') + (key - 0x04));
  }
  if (key >= 0x1E && key <= 0x27) { // 1-9, 0
    const char norm[10] = {'1','2','3','4','5','6','7','8','9','0'};
    const char shft[10] = {'!','@','#','$','%','^','&','*','(',')'};
    return shift ? shft[key - 0x1E] : norm[key - 0x1E];
  }
  switch (key) {
    case 0x2C: return ' ';
    case 0x2D: return shift ? '_' : '-';
    case 0x2E: return shift ? '+' : '=';
    case 0x2F: return shift ? '{' : '[';
    case 0x30: return shift ? '}' : ']';
    case 0x31: return shift ? '|' : '\\';
    case 0x33: return shift ? ':' : ';';
    case 0x34: return shift ? '"' : '\'';
    case 0x35: return shift ? '~' : '`';
    case 0x36: return shift ? '<' : ',';
    case 0x37: return shift ? '>' : '.';
    case 0x38: return shift ? '?' : '/';
    default:   return 0;
  }
}

EspUsbHost usbKbd;

void initUsbKeyboard() {
  buildPet80Keymap();

  usbKbd.onKeyboard([](const EspUsbHostKeyboardEvent& ev) {
    if (ev.pressed && ev.keycode != 0x3A && ev.keycode != 0x42 && ev.keycode != 0x45) {
      menuLastKey  = ev.keycode;
      menuLastChar = hidKeyToAscii(ev.keycode, ev.modifiers);
    }
  });

  usbKbd.onKeyboardState([](const EspUsbHostKeyboardState& st) {
    static bool f1WasDown = false;
    static bool f9WasDown = false;
    static bool f12WasDown = false;
    static uint32_t lastF1Ms = 0;
    static uint32_t lastF9Ms = 0;
    static uint32_t lastF12Ms = 0;

    bool f1Down = st.isDown(0x3A);
    if (f1Down && !f1WasDown) {
      uint32_t now = millis();
      if (now - lastF1Ms > 250) {
        lastF1Ms = now;
        helpToggleRequested = true;
      }
    }
    f1WasDown = f1Down;

    bool f9Down = st.isDown(0x42);
    if (f9Down && !f9WasDown) {
      uint32_t now = millis();
      if (now - lastF9Ms > 250) {
        lastF9Ms = now;
        rebootRequested = true;
      }
    }
    f9WasDown = f9Down;

    bool f12Down = st.isDown(0x45);
    if (f12Down && !f12WasDown) {
      uint32_t now = millis();
      if (now - lastF12Ms > 250) {
        lastF12Ms = now;
        menuToggleRequested = true;
      }
    }
    f12WasDown = f12Down;

    static bool numLockWasDown = false;
    static bool numLockOff = false;
    bool numLockDown = st.isDown(0x53);
    if (numLockDown && !numLockWasDown) {
      numLockOff = !numLockOff;
    }
    numLockWasDown = numLockDown;

    if (menuActive || helpActive) {
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      return;
    }

    for (int r = 0; r < 10; r++) {
      kbdMatrix[r] = 0xFF;
    }

    bool rawShift = (st.modifiers & 0x22) != 0;
    bool rawAlt   = (st.modifiers & 0x44) != 0;
    bool petShift = false;

    const uint8_t* activeMap = is80ColMode ? hidToPet80 : hidToPet40;
    bool anyNonModifierKey = false;

    for (uint8_t key = 0x04; key < 128; key++) {
      if (!st.isDown(key)) continue;
      anyNonModifierKey = true;

      uint8_t petCode = activeMap[key];

      if (!is80ColMode) {
        if (key >= 0x04 && key <= 0x1D) {
          petShift = (rawShift || rawAlt);
        } else if (rawShift) {
          petShift = rawAlt;
          switch (key) {
            case 0x1E: petCode = PET_KEY(0,0); break;
            case 0x1F: petCode = PET_KEY(8,1); break;
            case 0x20: petCode = PET_KEY(0,1); break;
            case 0x21: petCode = PET_KEY(1,1); break;
            case 0x22: petCode = PET_KEY(0,2); break;
            case 0x23: petCode = PET_KEY(2,5); break;
            case 0x24: petCode = PET_KEY(0,3); break;
            case 0x25: petCode = PET_KEY(5,7); break;
            case 0x26: petCode = PET_KEY(0,4); break;
            case 0x27: petCode = PET_KEY(1,4); break;
            case 0x2D: petCode = PET_KEY(0,5); break;
            case 0x2E: petCode = PET_KEY(7,7); break;
            case 0x33: petCode = PET_KEY(5,4); break;
            case 0x34: petCode = PET_KEY(1,0); break;
            case 0x36: petCode = PET_KEY(9,3); break;
            case 0x37: petCode = PET_KEY(8,4); break;
            case 0x38: petCode = PET_KEY(7,4); break;
            default:   petShift = true;        break;
          }
        } else {
          petShift = rawAlt;
        }

        if (key == 0x50 || key == 0x52 || key == 0x49) petShift = true;
        if (key == 0x4C) petShift = false;
        if (key == 0x4A && rawShift) petShift = true;
      } else {
        // --- PET 8032 / SUPERPET BUSINESS KEYBOARD MAPPING ---
        petShift = (rawShift || rawAlt);

        // In 8032 / 8096 modes (hardwareModel != 3):
        // Support secondary navigation functions on keypad keys when Shift is held OR NumLock is OFF
        if (hardwareModel != 3 && (rawShift || numLockOff)) {
          switch (key) {
            case 0x5F: petCode = PET_KEY(8, 4); petShift = false; break; // KP7 -> HOME
            case 0x60: petCode = PET_KEY(5, 4); petShift = true;  break; // KP8 -> CRSR UP
            case 0x5C: petCode = PET_KEY(0, 5); petShift = true;  break; // KP4 -> CRSR LEFT
            case 0x5E: petCode = PET_KEY(0, 5); petShift = false; break; // KP6 -> CRSR RIGHT
            case 0x5A: petCode = PET_KEY(5, 4); petShift = false; break; // KP2 -> CRSR DOWN
            case 0x62: petCode = PET_KEY(4, 7); petShift = true;  break; // KP0 -> INST
            case 0x63: petCode = PET_KEY(4, 7); petShift = false; break; // KP. -> DEL
            case 0x59: case 0x5B: case 0x5D: case 0x61:
            case 0x4B: case 0x4D: case 0x4E:
              petCode = PET_NONE; break; // Ignore KP1/KP3/KP5/KP9/End/PgDn/PgUp in 8032 mode
            default:
              break;
          }
        }

        // Standard shifted punctuation & symbols on 8032 / SuperPET Business Keyboard
        if (!rawShift && (key == 0x2E || key == 0x34 || key == 0x57 || key == 0x55)) {
          petShift = true;
        } else if (rawShift && !(hardwareModel != 3 && (key >= 0x59 && key <= 0x63))) {
          switch (key) {
            case 0x1F: petCode = PET_KEY(3, 6);     petShift = false; break; // Shift+2 -> @
            case 0x23: petCode = pet80KeyUpArrow;   petShift = false; break; // Shift+6 -> ^ (Up Arrow)
            case 0x24: petCode = pet80Key6;         petShift = true;  break; // Shift+7 -> &
            case 0x25: petCode = pet80KeyColon;     petShift = true;  break; // Shift+8 -> *
            case 0x26: petCode = pet80Key8;         petShift = true;  break; // Shift+9 -> (
            case 0x27: petCode = pet80Key9;         petShift = true;  break; // Shift+0 -> )
            case 0x2D: petCode = pet80KeyLeftArrow; petShift = false; break; // Shift+- -> <- (Left Arrow)
            case 0x2E: petCode = pet80KeySemi;      petShift = true;  break; // Shift+= -> +
            case 0x33: petCode = pet80KeyColon;     petShift = false; break; // Shift+; -> :
            case 0x34: petCode = pet80Key2;         petShift = true;  break; // Shift+' -> "
            default:   petShift = true; break;
          }
        }

        // Auto-shifted navigation keys (Left Arrow, Up Arrow, Insert, Shift+Home)
        if (key == 0x50 || key == 0x52 || key == 0x49) petShift = true;
        if (key == 0x4C) petShift = false; // Delete / KP Del -> unshifted DEL
        if (key == 0x4A && rawShift) petShift = true; // Shift+Home -> CLR
      }

      if (petCode != PET_NONE) {
        uint8_t row = (petCode >> 4) & 0x0F;
        uint8_t col = petCode & 0x07;
        kbdMatrix[row] &= ~(1 << col);
      }
    }

    if (!anyNonModifierKey && rawShift) petShift = true;

    if (petShift) {
      if (is80ColMode) {
        kbdMatrix[6] &= ~(1 << 0); // 8032 / 8096 / SuperPET Left Shift (Row 6, Col 0)
      } else {
        kbdMatrix[8] &= ~(1 << 0); // PET 4032 Left Shift (Row 8, Col 0)
      }
    }
  });

  // Force a 40ms USB SE0 bus reset (D- and D+ LOW) so any attached keyboard re-enumerates cleanly on boot
  pinMode(19, OUTPUT);
  pinMode(20, OUTPUT);
  digitalWrite(19, LOW);
  digitalWrite(20, LOW);
  delay(40);
  pinMode(19, INPUT);
  pinMode(20, INPUT);
  delay(10);

  usbKbd.begin();
}

