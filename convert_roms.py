import os
import sys

RAW_DIR = "raw_roms"

# ==============================================================================
# ESPet ROM MAPPING CONFIGURATION
# Standard VICE / Zimmers.net filenames mapped to your exact ESPet arrays.
# ==============================================================================

# BASIC 4.0 consists of three 4KB ROMs concatenated into 12,288 bytes ($B000-$DFFF)
BASIC4_PARTS = [
    ("basic-4-b000.901465-23.bin", 4096),
    ("basic-4-c000.901465-20.bin", 4096),
    ("basic-4-d000.901465-21.bin", 4096),
]

PET_SINGLE_ROMS = [
    ("edit-4-40-n-60Hz.901499-01.bin", "pet_rom_edit40", 2048),
    ("edit-4-80-b-60Hz.901474-03.bin", "pet_rom_edit80", 2048),
    ("kernal-4.901465-22.bin",         "pet_rom_kernal", 4096),
]

SUPERPET_ROMS = [
    ("waterloo-a000.901898-01.bin", "superpet_rom_a000", 4096),
    ("waterloo-b000.901898-02.bin", "superpet_rom_b000", 4096),
    ("waterloo-c000.901898-03.bin", "superpet_rom_c000", 4096),
    ("waterloo-d000.901898-04.bin", "superpet_rom_d000", 4096),
    ("waterloo-e000.901897-01.bin", "superpet_rom_e000", 2048),
    ("waterloo-f000.901898-05.bin", "superpet_rom_f000", 4096),
]

FONT_ROM = ("characters.901640-01.bin", 4096)


def load_rom(filename, expected_size, errors):
    filepath = os.path.join(RAW_DIR, filename)
    if not os.path.isfile(filepath):
        errors.append(f"Missing file: {filepath}")
        return None
    with open(filepath, "rb") as f:
        data = f.read()
    if len(data) != expected_size:
        errors.append(f"Size mismatch for {filename}: expected {expected_size} bytes, got {len(data)} bytes")
        return None
    print(f"  [OK] {filename} ({len(data)} bytes)")
    return data


def format_1d_array(var_name, data):
    lines = [f"const uint8_t {var_name}[{len(data)}] PROGMEM = {{"]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        hex_bytes = ", ".join(f"0x{b:02X}" for b in chunk)
        lines.append(f"  {hex_bytes},")
    lines.append("};\n")
    return "\n".join(lines)


def build_pet_roms(errors):
    print("Building pet_roms.h...")
    basic_data = bytearray()
    for fname, size in BASIC4_PARTS:
        part = load_rom(fname, size, errors)
        if part:
            basic_data.extend(part)

    singles = {}
    for fname, var_name, size in PET_SINGLE_ROMS:
        singles[var_name] = load_rom(fname, size, errors)

    if len(basic_data) != 12288 or any(v is None for v in singles.values()):
        return False

    out = [
        "// Auto-generated for ESPet by convert_roms.py",
        "#pragma once",
        "#include <Arduino.h>\n",
        format_1d_array("pet_rom_basic4", basic_data),
        format_1d_array("pet_rom_edit40", singles["pet_rom_edit40"]),
        format_1d_array("pet_rom_edit80", singles["pet_rom_edit80"]),
        format_1d_array("pet_rom_kernal", singles["pet_rom_kernal"]),
    ]

    with open("pet_roms.h", "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    print("  -> Generated pet_roms.h\n")
    return True


def build_superpet_roms(errors):
    print("Building superpet_roms.h...")
    banks = {}
    for fname, var_name, size in SUPERPET_ROMS:
        banks[var_name] = load_rom(fname, size, errors)

    if any(v is None for v in banks.values()):
        return False

    out = [
        "// Auto-generated for ESPet by convert_roms.py",
        "#pragma once",
        "#include <Arduino.h>\n",
        "// Auto-generated SuperPET Waterloo 6809 ROMs (5 x 4KB + 1 x 2KB = 22KB)\n",
    ]

    for _, var_name, _ in SUPERPET_ROMS:
        out.append(format_1d_array(var_name, banks[var_name]))

    out.append("""inline uint8_t readSuperPetEmbeddedROM(uint16_t addr) {
  switch ((addr >> 12) & 0x0F) {
    case 0xA: return pgm_read_byte(&superpet_rom_a000[addr & 0x0FFF]);
    case 0xB: return pgm_read_byte(&superpet_rom_b000[addr & 0x0FFF]);
    case 0xC: return pgm_read_byte(&superpet_rom_c000[addr & 0x0FFF]);
    case 0xD: return pgm_read_byte(&superpet_rom_d000[addr & 0x0FFF]);
    case 0xE: return (addr < 0xE800) ? pgm_read_byte(&superpet_rom_e000[addr & 0x07FF]) : 0xFF;
    case 0xF: return pgm_read_byte(&superpet_rom_f000[addr & 0x0FFF]);
    default:  return 0xFF;
  }
}
""")

    with open("superpet_roms.h", "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    print("  -> Generated superpet_roms.h\n")
    return True
def build_font_rom(errors):
    print("Building font_rom.h...")
    fname, size = FONT_ROM
    data = load_rom(fname, size, errors)
    if data is None:
        return False

    out = [
        "// Auto-generated for ESPet by convert_roms.py",
        "#pragma once",
        "#include <Arduino.h>\n",
        "const uint8_t superpet_font_rom[4][128][8] PROGMEM = {",
    ]

    bank_labels = [
        "  // === BANK 0 ($000-$3FF): PET Uppercase / Graphics ===",
        "  // === BANK 1 ($400-$7FF): PET Business / Lowercase ===",
        "  // === BANK 2 ($800-$BFF): SuperPET True ASCII ===",
        "  // === BANK 3 ($C00-$FFF): SuperPET Waterloo APL ===",
    ]

    for bank in range(4):
        out.append(bank_labels[bank])
        out.append("  {")
        for ch in range(128):
            offset = (bank * 1024) + (ch * 8)
            glyph = data[offset : offset + 8]
            hex_bytes = ", ".join(f"0x{b:02X}" for b in glyph)
            out.append(f"    {{ {hex_bytes} }}, // 0x{ch:02X}")
        out.append("  },\n")

    out.append("};\n")

    with open("font_rom.h", "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    print("  -> Generated font_rom.h\n")
    return True


def main():
    print("=========================================")
    print("  ESPet ROM Header Generator")
    print("=========================================\n")

    if not os.path.isdir(RAW_DIR):
        os.makedirs(RAW_DIR)
        print(f"Created '{RAW_DIR}/' directory.")
        print("Place your Commodore PET, SuperPET, and Character .bin ROMs inside it and run this script again.")
        sys.exit(1)

    errors = []
    ok1 = build_pet_roms(errors)
    ok2 = build_superpet_roms(errors)
    ok3 = build_font_rom(errors)

    if not (ok1 and ok2 and ok3):
        print("-----------------------------------------")
        print("[ERROR] Could not generate all headers:")
        for err in errors:
            print(f"  * {err}")
        print("\nPlease check the files in 'raw_roms/' and run again.")
        sys.exit(1)

    print("Success! All three headers (pet_roms.h, superpet_roms.h, font_rom.h) are ready for Arduino IDE.")


if __name__ == "__main__":
    main()
