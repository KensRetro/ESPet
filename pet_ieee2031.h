/*
 * ============================================================================
 *  COMMODORE 2031 IEEE-488 SINGLE DISK DRIVE EMULATOR (CBM DOS V2.6 2031)
 *  Supports LittleFS folders (/prg, /prg/SUBDIR) and .D64 Disk Images
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES
// ============================================================================
#include <Arduino.h>
#include <LittleFS.h>
#include "pet_tap_decoder.h"

// ============================================================================
//  COMMODORE 2031 DRIVE STRUCT
// ============================================================================
struct Commodore2031 {
  static constexpr size_t PRG_BUF_SIZE = 32768;

  // --- Device & Channel State ---
  uint8_t deviceNum = 8;
  uint8_t busDevice = 0;
  uint8_t secAddr = 0;
  bool listening = false;
  bool talking = false;

  String activeDrive = "/prg";
  char cmdBuf[128] = { 0 };
  size_t cmdLen = 0;
  String statusMsg = "73,CBM DOS V2.6 2031,00,00\r";
  bool hasError = false;
  size_t statusPos = 0;

  // --- File & PSRAM Stream Buffers ---
  File activeFile;
  uint8_t* prgMemBuf = nullptr;
  size_t prgMemLen = 0;
  size_t prgMemPos = 0;
  bool isMemPrg = false;
  bool isMemWrite = false;
  String memWriteName = "";

  // --- D64 Sector Streaming State ---
  bool isD64Stream = false;
  File d64StreamImg;
  uint8_t d64CurT = 0, d64CurS = 0;
  uint8_t d64SecBuf[256];
  size_t d64SecPos = 0, d64SecEnd = 0;
  size_t talkByteCount = 0;

  // --- Directory Listing Buffer ---
  uint8_t dirBuf[2048];
  size_t dirLen = 0;
  size_t dirPos = 0;
  bool isDir = false;

  // --- IEEE-488 Bus Lines (Active-LOW, inverted by MC3446) ---
  uint8_t dataIn = 0xFF;
  bool davIn = true;
  bool nrfdIn = true;
  bool ndacIn = true;
  bool eoiIn = true;

  bool davLatched = false;
  bool byteReady = false;
  uint8_t talkState = 0;
  uint8_t latchedByte = 0x00;
  bool latchedIsLast = false;

  // ==========================================================================
  //  ---- BUFFER & D64 GEOMETRY HELPERS ----
  // ==========================================================================

  bool ensurePrgBuf() {
    if (!prgMemBuf) {
      prgMemBuf = (uint8_t*)ps_malloc(PRG_BUF_SIZE);
      if (!prgMemBuf) prgMemBuf = (uint8_t*)malloc(PRG_BUF_SIZE);
    }
    return prgMemBuf != nullptr;
  }

  bool isD64Mounted() const {
    String u = activeDrive;
    u.toUpperCase();
    return u.endsWith(".D64");
  }

  static int32_t d64SectorOffset(uint8_t track, uint8_t sector) {
    if (track < 1 || track > 40) return -1;
    static const uint8_t spt[41] = {
      0,
      21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21,  // 1-17
      19, 19, 19, 19, 19, 19, 19,                                          // 18-24
      18, 18, 18, 18, 18, 18,                                              // 25-30
      17, 17, 17, 17, 17,                                                  // 31-35
      17, 17, 17, 17, 17                                                   // 36-40 (extended)
    };
    if (sector >= spt[track]) return -1;
    uint32_t lba = 0;
    for (uint8_t t = 1; t < track; t++) lba += spt[t];
    lba += sector;
    return (int32_t)(lba * 256UL);
  }

  static uint8_t d64SectorsPerTrack(uint8_t track) {
    if (track <= 17) return 21;
    if (track <= 24) return 19;
    if (track <= 30) return 18;
    return 17;
  }

  void reset() {
    if (activeFile) activeFile.close();
    if (d64StreamImg) d64StreamImg.close();
    busDevice = 0;
    secAddr = 0;
    listening = false;
    talking = false;
    cmdBuf[0] = '\0';
    cmdLen = 0;
    statusMsg = "73,CBM DOS V2.6 2031,00,00\r";
    hasError = false;
    statusPos = 0;
    prgMemLen = 0;
    prgMemPos = 0;
    isMemPrg = false;
    isMemWrite = false;
    memWriteName = "";
    isD64Stream = false;
    d64CurT = 0;
    d64CurS = 0;
    d64SecPos = 0;
    d64SecEnd = 0;
    talkByteCount = 0;
    dirLen = 0;
    dirPos = 0;
    isDir = false;
    dataIn = 0xFF;
    davIn = true;
    nrfdIn = true;
    ndacIn = true;
    eoiIn = true;
    davLatched = false;
    byteReady = false;
    talkState = 0;
  }

  void setStatus(const String& msg) {
    statusMsg = msg + "\r";
    statusPos = 0;
    int code = msg.toInt();
    hasError = (code >= 20 && code != 73);
  }

  static bool createBlankD64(const String& path, const char* diskName = "PET FLASH DISK") {
    File f = LittleFS.open(path, "w");
    if (!f) return false;
    uint8_t sec[256];
    memset(sec, 0, 256);
    for (int i = 0; i < 683; i++) {
      if (f.write(sec, 256) != 256) {
        f.close();
        return false;
      }
    }

    // Track 18, Sector 0: BAM
    memset(sec, 0, 256);
    sec[0] = 18;
    sec[1] = 1;
    sec[2] = 0x41;
    for (uint8_t t = 1; t <= 35; t++) {
      uint8_t spt = d64SectorsPerTrack(t);
      int off = 4 + (t - 1) * 4;
      sec[off] = (t == 18) ? (spt - 2) : spt;
      uint32_t mask = (1UL << spt) - 1;
      if (t == 18) mask &= ~0x03UL;
      sec[off + 1] = mask & 0xFF;
      sec[off + 2] = (mask >> 8) & 0xFF;
      sec[off + 3] = (mask >> 16) & 0xFF;
    }
    memset(&sec[0x90], 0xA0, 27);
    String dn = String(diskName);
    dn.toUpperCase();
    for (size_t i = 0; i < dn.length() && i < 16; i++) sec[0x90 + i] = dn[i];
    sec[0xA2] = '0';
    sec[0xA3] = '1';
    sec[0xA5] = '2';
    sec[0xA6] = 'A';
    f.seek(d64SectorOffset(18, 0));
    f.write(sec, 256);

    // Track 18, Sector 1: Empty first directory sector
    memset(sec, 0, 256);
    sec[1] = 0xFF;
    f.seek(d64SectorOffset(18, 1));
    f.write(sec, 256);
    f.flush();
    f.close();
    return true;
  }
  // ==========================================================================
  //  ---- D64 FILE READ, WRITE & SCRATCH OPERATIONS ----
  // ==========================================================================

  bool d64ReadPrg(String rawName, bool loadToMemBuf = false) {
    if (d64StreamImg) d64StreamImg.close();
    isD64Stream = false;
    isMemPrg = false;

    if (loadToMemBuf && !ensurePrgBuf()) return false;

    rawName.trim();
    if (rawName.startsWith("@")) rawName = rawName.substring(1);
    if (rawName.length() >= 7 && (rawName.startsWith("disk/0.") || rawName.startsWith("DISK/0.") ||
                                  rawName.startsWith("disk/1.") || rawName.startsWith("DISK/1."))) {
      rawName = rawName.substring(7);
    } else if (rawName.length() >= 2 && isDigit(rawName[0]) && rawName[1] == ':') {
      rawName = rawName.substring(2);
    }
    int commaIdx = rawName.indexOf(',');
    if (commaIdx >= 0) rawName = rawName.substring(0, commaIdx);
    rawName.trim();

    String targetUpper = rawName;
    targetUpper.toUpperCase();
    if (targetUpper.endsWith(".PRG") || targetUpper.endsWith(".SEQ") || targetUpper.endsWith(".USR")) {
      targetUpper = targetUpper.substring(0, targetUpper.length() - 4);
    }
    bool hasWild = (targetUpper.indexOf('*') >= 0 || targetUpper.indexOf('?') >= 0);

    File img = LittleFS.open(activeDrive, "r");
    if (!img) return false;

    uint8_t sec[256];
    uint8_t dirT = 18, dirS = 1;
    int guard = 0;

    while (dirT != 0 && guard++ < 32) {
      int32_t off = d64SectorOffset(dirT, dirS);
      if (off < 0) break;
      img.seek(off);
      if (img.read(sec, 256) != 256) break;
      dirT = sec[0];
      dirS = sec[1];

      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &sec[e * 32];
        uint8_t ftype = ent[2] & 0x07;
        if (ftype < 1 || ftype > 3) continue;

        char fname[17];
        int flen = 0;
        for (int i = 0; i < 16; i++) {
          uint8_t ch = ent[5 + i];
          if (ch == 0xA0 || ch == 0x00) break;
          fname[flen++] = (char)ch;
        }
        fname[flen] = '\0';

        String cand = String(fname);
        cand.toUpperCase();
        bool match = hasWild ? cbmWildcardMatch(targetUpper, cand) : (cand == targetUpper);
        if (match) {
          d64StreamImg = img;
          d64CurT = ent[3];
          d64CurS = ent[4];
          d64SecPos = 0;
          d64SecEnd = 0;
          isD64Stream = true;

          if (loadToMemBuf) {
            prgMemLen = 0;
            uint8_t t = ent[3], s = ent[4];
            int sGuard = 0;
            while (t != 0 && sGuard++ < 140 && prgMemLen < PRG_BUF_SIZE) {
              int32_t dOff = d64SectorOffset(t, s);
              if (dOff < 0) break;
              d64StreamImg.seek(dOff);
              uint8_t dSec[256];
              if (d64StreamImg.read(dSec, 256) != 256) break;
              uint8_t nextT = dSec[0], nextS = dSec[1];
              int bytesInSec = (nextT == 0) ? (nextS > 1 ? nextS - 1 : 0) : 254;
              for (int b = 0; b < bytesInSec && prgMemLen < PRG_BUF_SIZE; b++) {
                prgMemBuf[prgMemLen++] = dSec[2 + b];
              }
              t = nextT;
              s = nextS;
            }
            prgMemPos = 0;
            d64StreamImg.close();
            isD64Stream = false;
            isMemPrg = true;
          }
          return true;
        }
      }
    }
    img.close();
    return false;
  }

  bool d64WritePrg(String rawName, const uint8_t* data, size_t len) {
    bool overwrite = false;
    rawName.trim();
    if (rawName.startsWith("@")) {
      overwrite = true;
      rawName = rawName.substring(1);
    }
    if (rawName.length() >= 2 && isDigit(rawName[0]) && rawName[1] == ':') {
      rawName = rawName.substring(2);
    }
    int commaIdx = rawName.indexOf(',');
    if (commaIdx >= 0) rawName = rawName.substring(0, commaIdx);
    rawName.trim();

    String targetUpper = rawName;
    targetUpper.toUpperCase();
    if (targetUpper.endsWith(".PRG")) targetUpper = targetUpper.substring(0, targetUpper.length() - 4);
    if (targetUpper.length() == 0 || len == 0) return false;

    if (overwrite) d64ScratchPrg(targetUpper);

    File img = LittleFS.open(activeDrive, "r+");
    if (!img) return false;

    uint8_t bam[256];
    img.seek(d64SectorOffset(18, 0));
    if (img.read(bam, 256) != 256) {
      img.close();
      return false;
    }

    auto allocSector = [&](uint8_t& outT, uint8_t& outS) -> bool {
      for (uint8_t t = 1; t <= 35; t++) {
        if (t == 18) continue;
        int off = 4 + (t - 1) * 4;
        if (bam[off] == 0) continue;
        uint8_t spt = d64SectorsPerTrack(t);
        for (uint8_t s = 0; s < spt; s++) {
          uint8_t byteIdx = 1 + (s >> 3);
          uint8_t bitMask = 1 << (s & 7);
          if (bam[off + byteIdx] & bitMask) {
            bam[off + byteIdx] &= ~bitMask;
            bam[off]--;
            outT = t;
            outS = s;
            return true;
          }
        }
      }
      return false;
    };

    uint16_t blocksNeeded = (len + 253) / 254;
    if (blocksNeeded == 0) blocksNeeded = 1;
    uint8_t trkList[680], secList[680];

    for (uint16_t b = 0; b < blocksNeeded; b++) {
      if (!allocSector(trkList[b], secList[b])) {
        img.close();
        return false;
      }
    }

    size_t pos = 0;
    for (uint16_t b = 0; b < blocksNeeded; b++) {
      uint8_t dSec[256];
      memset(dSec, 0, 256);
      size_t chunk = len - pos;
      if (chunk > 254) chunk = 254;
      if (b + 1 < blocksNeeded) {
        dSec[0] = trkList[b + 1];
        dSec[1] = secList[b + 1];
      } else {
        dSec[0] = 0x00;
        dSec[1] = (uint8_t)(chunk + 1);
      }
      memcpy(&dSec[2], &data[pos], chunk);
      pos += chunk;
      img.seek(d64SectorOffset(trkList[b], secList[b]));
      img.write(dSec, 256);
    }

    uint8_t dirT = 18, dirS = 1;
    bool entryWritten = false;
    while (dirT != 0 && !entryWritten) {
      int32_t dOff = d64SectorOffset(dirT, dirS);
      uint8_t dSec[256];
      img.seek(dOff);
      img.read(dSec, 256);

      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &dSec[e * 32];
        if ((ent[2] & 0x07) == 0) {
          memset(ent, 0, 32);
          ent[2] = 0x82;
          ent[3] = trkList[0];
          ent[4] = secList[0];
          memset(&ent[5], 0xA0, 16);
          for (size_t i = 0; i < targetUpper.length() && i < 16; i++) ent[5 + i] = targetUpper[i];
          ent[30] = blocksNeeded & 0xFF;
          ent[31] = blocksNeeded >> 8;
          img.seek(dOff);
          img.write(dSec, 256);
          entryWritten = true;
          break;
        }
      }

      if (!entryWritten) {
        if (dSec[0] == 0) {
          int off18 = 4 + 17 * 4;
          uint8_t newS = 0;
          for (uint8_t s = 2; s < 19; s++) {
            uint8_t bIdx = 1 + (s >> 3), bMsk = 1 << (s & 7);
            if (bam[off18 + bIdx] & bMsk) {
              bam[off18 + bIdx] &= ~bMsk;
              bam[off18]--;
              newS = s;
              break;
            }
          }
          if (newS == 0) break;
          dSec[0] = 18;
          dSec[1] = newS;
          img.seek(dOff);
          img.write(dSec, 256);

          uint8_t blankDir[256];
          memset(blankDir, 0, 256);
          blankDir[1] = 0xFF;
          img.seek(d64SectorOffset(18, newS));
          img.write(blankDir, 256);
          dirT = 18;
          dirS = newS;
        } else {
          dirT = dSec[0];
          dirS = dSec[1];
        }
      }
    }

    img.seek(d64SectorOffset(18, 0));
    img.write(bam, 256);
    img.flush();
    img.close();
    return entryWritten;
  }

  int d64ScratchPrg(String patternUpper) {
    if (patternUpper.endsWith(".PRG")) patternUpper = patternUpper.substring(0, patternUpper.length() - 4);
    File img = LittleFS.open(activeDrive, "r+");
    if (!img) return 0;

    uint8_t bam[256];
    img.seek(d64SectorOffset(18, 0));
    if (img.read(bam, 256) != 256) {
      img.close();
      return 0;
    }

    int scratched = 0;
    uint8_t dirT = 18, dirS = 1;
    int guard = 0;

    while (dirT != 0 && guard++ < 32) {
      int32_t dOff = d64SectorOffset(dirT, dirS);
      uint8_t dSec[256];
      img.seek(dOff);
      if (img.read(dSec, 256) != 256) break;

      bool dirModified = false;
      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &dSec[e * 32];
        if ((ent[2] & 0x07) == 0) continue;

        char fname[17];
        int flen = 0;
        for (int i = 0; i < 16; i++) {
          if (ent[5 + i] == 0xA0 || ent[5 + i] == 0x00) break;
          fname[flen++] = (char)ent[5 + i];
        }
        fname[flen] = '\0';

        String cand = String(fname);
        cand.toUpperCase();
        if (cbmWildcardMatch(patternUpper, cand)) {
          uint8_t t = ent[3], s = ent[4];
          int sGuard = 0;
          while (t != 0 && sGuard++ < 700) {
            int32_t bOff = d64SectorOffset(t, s);
            if (bOff < 0) break;
            if (t >= 1 && t <= 35) {
              int off = 4 + (t - 1) * 4;
              uint8_t bIdx = 1 + (s >> 3), bMsk = 1 << (s & 7);
              if (!(bam[off + bIdx] & bMsk)) {
                bam[off + bIdx] |= bMsk;
                bam[off]++;
              }
            }
            uint8_t tmp[2];
            img.seek(bOff);
            img.read(tmp, 2);
            t = tmp[0];
            s = tmp[1];
          }
          ent[2] = 0x00;
          dirModified = true;
          scratched++;
        }
      }

      if (dirModified) {
        img.seek(dOff);
        img.write(dSec, 256);
      }
      dirT = dSec[0];
      dirS = dSec[1];
    }

    if (scratched > 0) {
      img.seek(d64SectorOffset(18, 0));
      img.write(bam, 256);
    }
    img.flush();
    img.close();
    return scratched;
  }

  bool d64RenamePrg(String oldUpper, String newUpper) {
    if (oldUpper.endsWith(".PRG")) oldUpper = oldUpper.substring(0, oldUpper.length() - 4);
    if (newUpper.endsWith(".PRG")) newUpper = newUpper.substring(0, newUpper.length() - 4);
    oldUpper.trim();
    newUpper.trim();
    if (oldUpper.length() == 0 || newUpper.length() == 0 || oldUpper == newUpper) return false;

    File img = LittleFS.open(activeDrive, "r+");
    if (!img) return false;

    uint8_t dirT = 18, dirS = 1;
    int guard = 0;
    while (dirT != 0 && guard++ < 32) {
      int32_t dOff = d64SectorOffset(dirT, dirS);
      if (dOff < 0) break;
      uint8_t dSec[256];
      img.seek(dOff);
      if (img.read(dSec, 256) != 256) break;

      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &dSec[e * 32];
        if ((ent[2] & 0x07) == 0) continue;

        char fname[17];
        int flen = 0;
        for (int i = 0; i < 16; i++) {
          if (ent[5 + i] == 0xA0 || ent[5 + i] == 0x00) break;
          fname[flen++] = (char)ent[5 + i];
        }
        fname[flen] = '\0';

        String cand = String(fname);
        cand.toUpperCase();
        if (cand == oldUpper) {
          memset(&ent[5], 0xA0, 16);
          for (size_t i = 0; i < newUpper.length() && i < 16; i++) {
            ent[5 + i] = newUpper[i];
          }
          img.seek(dOff);
          img.write(dSec, 256);
          img.flush();
          img.close();
          return true;
        }
      }
      dirT = dSec[0];
      dirS = dSec[1];
    }
    img.close();
    return false;
  }

  // ==========================================================================
  //  ---- DIRECTORY BUILDER, PATH RESOLVER & CBM DOS COMMANDS ----
  // ==========================================================================

  void buildDirectory(String dirSpec = "$") {
    dirSpec.trim();
    if (dirSpec.startsWith("$")) dirSpec = dirSpec.substring(1);
    if (dirSpec.length() >= 2 && isDigit(dirSpec[0]) && dirSpec[1] == ':') dirSpec = dirSpec.substring(2);
    else if (dirSpec.startsWith("0")) dirSpec = dirSpec.substring(1);
    if (dirSpec.startsWith(":")) dirSpec = dirSpec.substring(1);
    int commaIdx = dirSpec.indexOf(',');
    if (commaIdx >= 0) dirSpec = dirSpec.substring(0, commaIdx);
    dirSpec.trim();

    String filterUpper = dirSpec;
    filterUpper.toUpperCase();
    bool hasFilter = (filterUpper.length() > 0);
    String filterBase = filterUpper;
    if (filterBase.endsWith(".PRG") || filterBase.endsWith(".TAP")) {
      filterBase = filterBase.substring(0, filterBase.length() - 4);
    }

    size_t p = 0;
    auto pushByte = [&](uint8_t b) {
      if (p < sizeof(dirBuf)) dirBuf[p++] = b;
    };
    auto pushWord = [&](uint16_t w) {
      pushByte(w & 0xFF);
      pushByte(w >> 8);
    };
    auto patchLink = [&](size_t off, uint16_t addr) {
      dirBuf[off] = addr & 0xFF;
      dirBuf[off + 1] = addr >> 8;
    };

    const uint16_t baseAddr = 0x0401;
    pushWord(baseAddr);

    char hdrLabel[17];
    memset(hdrLabel, ' ', 16);
    hdrLabel[16] = '\0';

    uint32_t fsFree = (LittleFS.totalBytes() > LittleFS.usedBytes())
                        ? ((LittleFS.totalBytes() - LittleFS.usedBytes()) / 254UL)
                        : 0;
    uint16_t freeBlocks = (fsFree > 65535UL) ? 65535 : (uint16_t)fsFree;

    if (isD64Mounted()) {
      File img = LittleFS.open(activeDrive, "r");
      if (img) {
        uint8_t bam[256];
        img.seek(d64SectorOffset(18, 0));
        if (img.read(bam, 256) == 256) {
          for (int i = 0; i < 16; i++) {
            uint8_t c = bam[0x90 + i];
            hdrLabel[i] = (c == 0xA0 || c == 0x00) ? ' ' : (char)c;
          }
          freeBlocks = 0;
          for (int t = 1; t <= 35; t++) {
            if (t != 18) freeBlocks += bam[4 + (t - 1) * 4];
          }
        }
        img.close();
      }
    } else {
      String lbl = activeDrive;
      int sl = lbl.lastIndexOf('/');
      if (sl >= 0) lbl = lbl.substring(sl + 1);
      lbl.toUpperCase();
      if (lbl.length() == 0) lbl = "CBM 2031 FLASH";
      for (size_t i = 0; i < lbl.length() && i < 16; i++) hdrLabel[i] = lbl[i];
    }

    size_t linkPos = p;
    pushWord(0x0000);
    pushWord(0);
    pushByte(' ');
    pushByte(0x12);
    pushByte('"');
    for (int i = 0; i < 16; i++) pushByte((uint8_t)hdrLabel[i]);
    pushByte('"');
    pushByte(' ');
    pushByte('0');
    pushByte('0');
    pushByte(' ');
    pushByte('2');
    pushByte('A');
    pushByte(0x92);
    pushByte(0x00);
    patchLink(linkPos, baseAddr + (p - 2));

    auto addEntryLine = [&](uint16_t blocks, const String& name, const char* typeStr) {
      linkPos = p;
      pushWord(0x0000);
      pushWord(blocks);
      if (blocks < 10) {
        pushByte(' ');
        pushByte(' ');
        pushByte(' ');
      } else if (blocks < 100) {
        pushByte(' ');
        pushByte(' ');
      } else {
        pushByte(' ');
      }
      pushByte('"');
      for (size_t i = 0; i < name.length() && i < 16; i++) pushByte((uint8_t)name[i]);
      pushByte('"');
      for (int s = name.length(); s < 16; s++) pushByte(' ');
      pushByte(' ');
      for (int i = 0; i < 3; i++) pushByte((uint8_t)typeStr[i]);
      pushByte(0x00);
      patchLink(linkPos, baseAddr + (p - 2));
    };

    if (isD64Mounted()) {
      File img = LittleFS.open(activeDrive, "r");
      if (img) {
        uint8_t sec[256];
        uint8_t dirT = 18, dirS = 1;
        int guard = 0;
        while (dirT != 0 && guard++ < 32) {
          int32_t off = d64SectorOffset(dirT, dirS);
          if (off < 0) break;
          img.seek(off);
          if (img.read(sec, 256) != 256) break;
          dirT = sec[0];
          dirS = sec[1];

          for (int e = 0; e < 8; e++) {
            uint8_t* ent = &sec[e * 32];
            uint8_t ft = ent[2] & 0x07;
            if (ft == 0) continue;
            char fn[17];
            int fl = 0;
            for (int i = 0; i < 16; i++) {
              if (ent[5 + i] == 0xA0 || ent[5 + i] == 0x00) break;
              fn[fl++] = (char)ent[5 + i];
            }
            fn[fl] = '\0';
            String cand = String(fn);
            cand.toUpperCase();
            if (!hasFilter || cbmWildcardMatch(filterBase, cand)) {
              uint16_t blks = ent[30] | (ent[31] << 8);
              const char* tStr = (ft == 2) ? "PRG" : (ft == 1) ? "SEQ" : (ft == 3) ? "USR" : "REL";
              addEntryLine(blks, cand, tStr);
            }
          }
        }
        img.close();
      }
    } else {
      File root = LittleFS.open(activeDrive);
      if (root && root.isDirectory()) {
        File f = root.openNextFile();
        while (f) {
          String rawFname = String(f.name());
          int slashIdx = rawFname.lastIndexOf('/');
          if (slashIdx >= 0) rawFname = rawFname.substring(slashIdx + 1);
          String upperFname = rawFname;
          upperFname.toUpperCase();

          if (f.isDirectory()) {
            if (!hasFilter || cbmWildcardMatch(filterBase, upperFname)) {
              addEntryLine(0, upperFname, "DIR");
            }
          } else {
            String baseFname = upperFname;
            bool isD64 = baseFname.endsWith(".D64");
            bool isTap = baseFname.endsWith(".TAP");
            if (baseFname.endsWith(".PRG") || isTap) {
              baseFname = baseFname.substring(0, baseFname.length() - 4);
            }
            if (!hasFilter || cbmWildcardMatch(filterBase, baseFname) || cbmWildcardMatch(filterUpper, upperFname)) {
              size_t estSize = isTap ? (f.size() / 18) : f.size();
              uint16_t blocks = (estSize + 253) / 254;
              if (blocks == 0) blocks = 1;
              const char* typeStr = isD64 ? "D64" : (isTap ? "TAP" : "PRG");
              addEntryLine(blocks, isD64 ? upperFname : baseFname, typeStr);
            }
          }
          f = root.openNextFile();
        }
        root.close();
      }
    }

    linkPos = p;
    pushWord(0x0000);
    pushWord(freeBlocks);
    pushByte(' ');
    const char* ftr = "BLOCKS FREE.";
    for (int i = 0; ftr[i]; i++) pushByte(ftr[i]);
    pushByte(0x00);
    patchLink(linkPos, baseAddr + (p - 2));
    pushWord(0x0000);

    dirLen = p;
    dirPos = 0;
    isDir = true;
    setStatus("00, OK,00,00");
  }

  bool cbmWildcardMatch(const String& pattern, const String& candidate) {
    size_t pLen = pattern.length();
    size_t cLen = candidate.length();
    size_t i = 0;
    while (i < pLen) {
      char pc = pattern[i];
      if (pc == '*') return true;
      if (i >= cLen) return false;
      if (pc != '?' && pc != candidate[i]) return false;
      i++;
    }
    return (i == cLen);
  }

  String resolvePath(String rawName) {
    rawName.trim();
    if (rawName.startsWith("@")) rawName = rawName.substring(1);
    if (rawName.length() >= 7 && (rawName.startsWith("disk/0.") || rawName.startsWith("DISK/0.") ||
                                  rawName.startsWith("disk/1.") || rawName.startsWith("DISK/1."))) {
      rawName = rawName.substring(7);
    } else if (rawName.length() >= 2 && isDigit(rawName[0]) && rawName[1] == ':') {
      rawName = rawName.substring(2);
    }
    int commaIdx = rawName.indexOf(',');
    if (commaIdx >= 0) rawName = rawName.substring(0, commaIdx);
    rawName.trim();

    String targetUpper = rawName;
    targetUpper.toUpperCase();
    bool hasWildcard = (targetUpper.indexOf('*') >= 0 || targetUpper.indexOf('?') >= 0);
    String targetBase = targetUpper;
    if (targetBase.endsWith(".PRG") || targetBase.endsWith(".TAP")) {
      targetBase = targetBase.substring(0, targetBase.length() - 4);
    }

    String baseDir = isD64Mounted() ? "/prg" : activeDrive;
    File root = LittleFS.open(baseDir);
    if (root && root.isDirectory()) {
      File f = root.openNextFile();
      while (f) {
        if (!f.isDirectory()) {
          String existing = String(f.name());
          int slashIdx = existing.lastIndexOf('/');
          if (slashIdx >= 0) existing = existing.substring(slashIdx + 1);
          String existingUpper = existing;
          existingUpper.toUpperCase();
          String existingBase = existingUpper;
          if (existingBase.endsWith(".PRG") || existingBase.endsWith(".TAP")) {
            existingBase = existingBase.substring(0, existingBase.length() - 4);
          }
          bool matched = hasWildcard
                           ? (cbmWildcardMatch(targetBase, existingBase) || cbmWildcardMatch(targetUpper, existingUpper))
                           : (existingBase == targetBase || existingUpper == targetUpper);
          if (matched) {
            f.close();
            root.close();
            return baseDir + "/" + existing;
          }
        }
        f = root.openNextFile();
      }
      root.close();
    }

    if (!rawName.endsWith(".prg") && !rawName.endsWith(".PRG") &&
        !rawName.endsWith(".tap") && !rawName.endsWith(".TAP")) {
      rawName += ".prg";
    }
    return baseDir + "/" + rawName;
  }

  void executeDosCommand(String cmd) {
    cmd.trim();
    if (cmd.length() == 0) return;

    if (cmd.startsWith("I")) {
      if (activeFile) activeFile.close();
      if (d64StreamImg) d64StreamImg.close();
      isDir = false;
      isMemPrg = false;
      isD64Stream = false;
      setStatus("00, OK,00,00");
    } else if (cmd.startsWith("S:") || cmd.startsWith("S0:")) {
      String target = cmd.substring(cmd.indexOf(':') + 1);
      target.trim();
      if (target.length() >= 2 && isDigit(target[0]) && target[1] == ':') target = target.substring(2);
      int commaIdx = target.indexOf(',');
      if (commaIdx >= 0) target = target.substring(0, commaIdx);
      target.trim();

      String targetUpper = target;
      targetUpper.toUpperCase();

      if (isD64Mounted()) {
        int scratched = d64ScratchPrg(targetUpper);
        if (scratched > 0) {
          char statBuf[32];
          snprintf(statBuf, sizeof(statBuf), "01,FILES SCRATCHED,%02d,00", scratched);
          setStatus(statBuf);
        } else {
          setStatus("62, FILE NOT FOUND,00,00");
        }
        return;
      }

      bool hasWildcard = (targetUpper.indexOf('*') >= 0 || targetUpper.indexOf('?') >= 0);
      if (!hasWildcard) {
        String path = resolvePath(target);
        if (LittleFS.exists(path) && LittleFS.remove(path)) setStatus("01,FILES SCRATCHED,01,00");
        else setStatus("62, FILE NOT FOUND,00,00");
      } else {
        String targetBase = targetUpper;
        if (targetBase.endsWith(".PRG")) targetBase = targetBase.substring(0, targetBase.length() - 4);
        String toDelete[64];
        int delCount = 0;

        File root = LittleFS.open(activeDrive);
        if (root && root.isDirectory()) {
          File f = root.openNextFile();
          while (f) {
            if (!f.isDirectory()) {
              String existing = String(f.name());
              int slashIdx = existing.lastIndexOf('/');
              if (slashIdx >= 0) existing = existing.substring(slashIdx + 1);
              String existingUpper = existing;
              existingUpper.toUpperCase();
              String existingBase = existingUpper;
              if (existingBase.endsWith(".PRG")) existingBase = existingBase.substring(0, existingBase.length() - 4);
              if ((cbmWildcardMatch(targetBase, existingBase) || cbmWildcardMatch(targetUpper, existingUpper)) && delCount < 64) {
                toDelete[delCount++] = activeDrive + "/" + existing;
              }
            }
            f = root.openNextFile();
          }
          root.close();
        }

        int scratched = 0;
        for (int i = 0; i < delCount; i++) {
          if (LittleFS.remove(toDelete[i])) scratched++;
        }
        if (scratched > 0) {
          char statBuf[32];
          snprintf(statBuf, sizeof(statBuf), "01,FILES SCRATCHED,%02d,00", scratched);
          setStatus(statBuf);
        } else {
          setStatus("62, FILE NOT FOUND,00,00");
        }
      }
    } else if (cmd.startsWith("R:") || cmd.startsWith("R0:")) {
      if (isD64Mounted()) {
        setStatus("31,SYNTAX ERROR,00,00");
        return;
      }
      String args = cmd.substring(cmd.indexOf(':') + 1);
      int eqIdx = args.indexOf('=');
      if (eqIdx > 0) {
        String newPath = resolvePath(args.substring(0, eqIdx));
        String oldPath = resolvePath(args.substring(eqIdx + 1));
        if (LittleFS.exists(oldPath) && LittleFS.rename(oldPath, newPath)) setStatus("00, OK,00,00");
        else setStatus("62, FILE NOT FOUND,00,00");
      } else {
        setStatus("30,SYNTAX ERROR,00,00");
      }
    } else if (cmd.startsWith("C:") || cmd.startsWith("C0:")) {
      if (isD64Mounted()) {
        setStatus("31,SYNTAX ERROR,00,00");
        return;
      }
      String args = cmd.substring(cmd.indexOf(':') + 1);
      int eqIdx = args.indexOf('=');
      if (eqIdx > 0) {
        String dstPath = resolvePath(args.substring(0, eqIdx));
        String srcList = args.substring(eqIdx + 1);
        File dst = LittleFS.open(dstPath, "w");
        if (!dst) {
          setStatus("26,WRITE PROTECT ON,00,00");
          return;
        }
        bool ok = false;
        int start = 0;
        while (start < (int)srcList.length()) {
          int comma = srcList.indexOf(',', start);
          String part = (comma >= 0) ? srcList.substring(start, comma) : srcList.substring(start);
          File src = LittleFS.open(resolvePath(part), "r");
          if (src) {
            while (src.available()) dst.write(src.read());
            src.close();
            ok = true;
          }
          if (comma < 0) break;
          start = comma + 1;
        }
        dst.close();
        setStatus(ok ? "00, OK,00,00" : "62, FILE NOT FOUND,00,00");
      } else {
        setStatus("30,SYNTAX ERROR,00,00");
      }
    } else if (cmd.startsWith("N:") || cmd.startsWith("N0:")) {
      if (isD64Mounted()) {
        String dname = cmd.substring(cmd.indexOf(':') + 1);
        int comma = dname.indexOf(',');
        if (comma >= 0) dname = dname.substring(0, comma);
        createBlankD64(activeDrive, dname.c_str());
      }
      setStatus("00, OK,00,00");
    } else {
      setStatus("00, OK,00,00");
    }
  }

  // ==========================================================================
  //  ---- CHANNEL OPEN & IEEE-488 BUS HANDSHAKE STATE MACHINE ----
  // ==========================================================================

  void openChannel() {
    cmdBuf[cmdLen] = '\0';
    String name = String(cmdBuf);
    cmdBuf[0] = '\0';
    cmdLen = 0;
    talkByteCount = 0;

    uint8_t ch = secAddr & 0x0F;
    if (ch == 15) {
      executeDosCommand(name);
      return;
    }
    if (name.length() == 0) return;

    if (activeFile) activeFile.close();
    if (d64StreamImg) d64StreamImg.close();
    isDir = false;
    isMemPrg = false;
    isMemWrite = false;
    isD64Stream = false;

    bool isWrite = (ch == 1 || name.indexOf(",W") >= 0);
    if (!isWrite) {
      if (name.startsWith("$")) {
        buildDirectory(name);
      } else if (isD64Mounted()) {
        if (d64ReadPrg(name, false)) {
          Serial.printf("\r\n[2031 OPEN D64] '%s' SA=$%02X T=%u S=%u\r\n",
                        name.c_str(), secAddr, d64CurT, d64CurS);
          setStatus("00, OK,00,00");
        } else {
          Serial.printf("\r\n[2031 OPEN D64 FAIL] '%s'\r\n", name.c_str());
          setStatus("62, FILE NOT FOUND,00,00");
        }
      } else {
        String path = resolvePath(name);
        String upperPath = path;
        upperPath.toUpperCase();
        if (upperPath.endsWith(".TAP")) {
          if (ensurePrgBuf() && decodeTapFileToPrg(path, prgMemBuf, PRG_BUF_SIZE, prgMemLen)) {
            prgMemPos = 0;
            isMemPrg = true;
            Serial.printf("\r\n[2031 OPEN TAP->PSRAM] '%s' -> '%s' (%u bytes)\r\n",
                          name.c_str(), path.c_str(), (unsigned)prgMemLen);
            setStatus("00, OK,00,00");
          } else {
            Serial.printf("\r\n[2031 OPEN TAP FAIL] '%s' -> '%s'\r\n",
                          name.c_str(), path.c_str());
            setStatus("62, FILE NOT FOUND,00,00");
          }
        } else {
          activeFile = LittleFS.open(path, "r");
          if (activeFile) {
            Serial.printf("\r\n[2031 OPEN FS] '%s' -> '%s' (%u bytes)\r\n",
                          name.c_str(), path.c_str(), (unsigned)activeFile.size());
            setStatus("00, OK,00,00");
          } else {
            Serial.printf("\r\n[2031 OPEN FS FAIL] '%s' -> '%s'\r\n",
                          name.c_str(), path.c_str());
            setStatus("62, FILE NOT FOUND,00,00");
          }
        }
      }
    } else {
      if (isD64Mounted()) {
        if (!ensurePrgBuf()) {
          setStatus("72,DISK FULL,00,00");
          return;
        }
        isMemWrite = true;
        memWriteName = name;
        prgMemLen = 0;
        setStatus("00, OK,00,00");
      } else {
        String path = resolvePath(name);
        activeFile = LittleFS.open(path, "w");
        if (activeFile) setStatus("00, OK,00,00");
        else setStatus("26,WRITE PROTECT ON,00,00");
      }
    }
  }

  void updateBus(bool petATN, bool petDAV, bool petNRFD, bool petNDAC, uint8_t petData) {
    if (petATN) {
      byteReady = false;
      davIn = true;
      eoiIn = true;
      talkState = 0;

      if (petDAV) {
        if (!davLatched) {
          davLatched = true;
          if (petData == 0x3F) {
            if (listening && busDevice == deviceNum) {
              if ((secAddr & 0xF0) == 0xF0 || (secAddr & 0x0F) == 15) {
                openChannel();
              } else if (isMemWrite) {
                if (prgMemBuf && d64WritePrg(memWriteName, prgMemBuf, prgMemLen)) setStatus("00, OK,00,00");
                else setStatus("72,DISK FULL,00,00");
                isMemWrite = false;
              } else if (activeFile) {
                activeFile.flush();
                activeFile.close();
              }
            }
            listening = false;
            ndacIn = true;
            nrfdIn = true;
          } else if (petData == 0x5F) {
            talking = false;
            talkState = 0;
            ndacIn = true;
            nrfdIn = true;
          } else if ((petData & 0x60) == 0x20) {
            busDevice = petData & 0x1F;
            listening = (busDevice == deviceNum);
            talking = false;
            talkState = 0;
            ndacIn = (busDevice == deviceNum);
            nrfdIn = true;
          } else if ((petData & 0x60) == 0x40) {
            busDevice = petData & 0x1F;
            talking = (busDevice == deviceNum);
            listening = false;
            talkState = 0;
            ndacIn = (busDevice == deviceNum);
            nrfdIn = true;
          } else if ((petData & 0xF0) == 0x60 || (petData & 0xF0) == 0xE0 || (petData & 0xF0) == 0xF0) {
            if (busDevice == deviceNum) {
              secAddr = petData;
              talkState = 0;
              if ((petData & 0xF0) == 0x60 && (petData & 0x0F) == 15) {
                statusPos = 0;
              } else if ((petData & 0xF0) == 0xF0 || (petData & 0x0F) == 15) {
                cmdBuf[0] = '\0';
                cmdLen = 0;
              } else if ((petData & 0xF0) == 0xE0 && (petData & 0x0F) != 15) {
                if (activeFile) activeFile.close();
                if (d64StreamImg) d64StreamImg.close();
                isDir = false;
                isMemPrg = false;
                isMemWrite = false;
                isD64Stream = false;
                dirLen = 0;
              }
              ndacIn = true;
              nrfdIn = true;
            }
          }
        }
      } else {
        davLatched = false;
        ndacIn = false;
        nrfdIn = true;
      }
      return;
    }

    if (listening && busDevice == deviceNum) {
      if (petDAV) {
        if (!davLatched) {
          davLatched = true;
          if ((secAddr & 0xF0) == 0xF0 || (secAddr & 0x0F) == 15) {
            if (cmdLen + 1 < sizeof(cmdBuf)) {
              cmdBuf[cmdLen++] = (char)petData;
              cmdBuf[cmdLen] = '\0';
            }
          } else if (isMemWrite) {
            if (prgMemBuf && prgMemLen < PRG_BUF_SIZE) prgMemBuf[prgMemLen++] = petData;
          } else if (activeFile) {
            activeFile.write(petData);
          }
          ndacIn = true;
          nrfdIn = true;
        }
      } else {
        davLatched = false;
        ndacIn = false;
        nrfdIn = true;
      }
      return;
    }

    if (talking && busDevice == deviceNum) {
      if (talkState == 1) {
        if (petNDAC) {
          davIn = true;
          eoiIn = true;
          byteReady = false;
          talkState = 2;
        }
      } else if (talkState == 2) {
        if (!petNDAC) {
          talkState = 0;
          if (!petNRFD) latchNextTalkByte();
        }
      } else if (!petNRFD && !petNDAC) {
        latchNextTalkByte();
      }
      return;
    }

    davLatched = false;
    byteReady = false;
    talkState = 0;
    davIn = true;
    eoiIn = true;
    ndacIn = true;
    nrfdIn = true;
  }
  void confirmByteRead() {
    if (!talking || busDevice != deviceNum || !byteReady) return;

    if ((secAddr & 0x0F) == 15) {
      if (statusPos < statusMsg.length()) {
        statusPos++;
        if (statusPos >= statusMsg.length()) {
          statusPos = 0;
          if (hasError) setStatus("00, OK,00,00");
        }
      }
    } else if (isDir) {
      if (dirPos < dirLen) dirPos++;
    } else if (isD64Stream && d64StreamImg) {
      if (d64SecPos < d64SecEnd) d64SecPos++;
    } else if (isMemPrg) {
      if (prgMemPos < prgMemLen) prgMemPos++;
    } else if (activeFile && activeFile.available()) {
      activeFile.read();
    }
    if ((secAddr & 0x0F) != 15) talkByteCount++;
  }

  void latchNextTalkByte() {
    if (!talking || busDevice != deviceNum || byteReady) return;

    uint8_t b = 0x00;
    bool isLast = false;
    bool hasByte = false;

    if ((secAddr & 0x0F) == 15) {
      if (statusPos < statusMsg.length()) {
        b = (uint8_t)statusMsg[statusPos];
        hasByte = true;
        isLast = false;
      }
    } else if (isDir) {
      if (dirPos < dirLen) {
        b = dirBuf[dirPos];
        hasByte = true;
        if (dirPos + 1 >= dirLen) isLast = true;
      }
    } else if (isD64Stream && d64StreamImg) {
      if (d64SecPos >= d64SecEnd && d64CurT != 0) {
        int32_t dOff = d64SectorOffset(d64CurT, d64CurS);
        if (dOff >= 0) {
          d64StreamImg.seek(dOff);
          if (d64StreamImg.read(d64SecBuf, 256) == 256) {
            d64CurT = d64SecBuf[0];
            d64CurS = d64SecBuf[1];
            d64SecPos = 2;
            d64SecEnd = (d64CurT == 0) ? (d64CurS > 1 ? d64CurS + 1 : 2) : 256;
          } else {
            d64CurT = 0;
          }
        } else {
          d64CurT = 0;
        }
      }
      if (d64SecPos < d64SecEnd) {
        b = d64SecBuf[d64SecPos];
        hasByte = true;
        if (d64SecPos + 1 >= d64SecEnd && d64CurT == 0) isLast = true;
      }
    } else if (isMemPrg) {
      if (prgMemPos < prgMemLen) {
        b = prgMemBuf[prgMemPos];
        hasByte = true;
        if (prgMemPos + 1 >= prgMemLen) isLast = true;
      }
    } else if (activeFile && activeFile.available()) {
      int peekVal = activeFile.peek();
      if (peekVal >= 0) {
        b = (uint8_t)peekVal;
        hasByte = true;
        if (activeFile.available() <= 1) isLast = true;
      }
    }

    if (hasByte) {
      latchedByte = b;
      latchedIsLast = isLast;
      dataIn = (uint8_t)(~b);
      eoiIn = !isLast;
      davIn = false;
      byteReady = true;
      talkState = 1;
    } else {
      dataIn = 0xFF;
      eoiIn = true;
      davIn = true;
      byteReady = false;
      talkState = 0;
    }
  }
};
