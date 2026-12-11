/*
 * ============================================================================
 *  COMMODORE PET & C64 ROM .TAP -> .PRG DECODER (PSRAM)
 *  Features relative pulse-pair comparison, +/- pulse phase re-lock, and
 *  Pass 1 + Pass 2 byte-level parity repair.
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & DATA STRUCTURES
// ============================================================================
#include <Arduino.h>
#include <LittleFS.h>

extern uint8_t sysRAM[32768];

struct DecodedTapChunk {
  uint16_t start;
  uint16_t expectedLen;
  uint16_t len;
  bool validCsum;
  uint8_t* data;
  uint8_t* okMask;
};

struct TapDecodeStats {
  bool success;
  char encoding[24];
  char title[17];
  uint8_t fileType;
  uint16_t startAddr;
  uint16_t endAddr;
  size_t prgBytes;
  int pass1Bad;
  int pass2Repaired;
  int remainingBad;
  bool pass1CsumOk;
  bool pass2CsumOk;
};

// ============================================================================
//  ---- CORE .TAP PULSE DECODER ----
// ============================================================================

inline bool decodeTapFileToPrg(const String& tapPath, uint8_t* outBuf, size_t maxOutSize,
                               size_t& outLen, TapDecodeStats* statsOut = nullptr) {
  outLen = 0;
  if (statsOut) {
    memset(statsOut, 0, sizeof(TapDecodeStats));
    strcpy(statsOut->encoding, "UNKNOWN");
    strcpy(statsOut->title, "NONE");
  }

  if (!outBuf || maxOutSize < 4) return false;

  File f = LittleFS.open(tapPath, "r");
  if (!f || f.size() < 24) {
    if (f) f.close();
    return false;
  }

  uint8_t hdr[20];
  if (f.read(hdr, 20) != 20) {
    f.close();
    return false;
  }

  bool magicOk = (memcmp(hdr, "C64-TAPE-RAW", 12) == 0 || memcmp(hdr, "C16-TAPE-RAW", 12) == 0);
  uint8_t tapVer = hdr[12];
  if (!magicOk) {
    f.close();
    return false;
  }

  size_t rawSize = f.size() - 20;
  uint8_t* raw = (uint8_t*)ps_malloc(rawSize);
  if (!raw) raw = (uint8_t*)malloc(rawSize);
  if (!raw) {
    f.close();
    return false;
  }

  size_t bytesRead = f.read(raw, rawSize);
  f.close();
  if (bytesRead < 4) {
    free(raw);
    return false;
  }

  uint8_t* blockBuf = (uint8_t*)ps_malloc(maxOutSize);
  uint8_t* blockOk  = (uint8_t*)ps_malloc(maxOutSize);
  if (!blockBuf) blockBuf = (uint8_t*)malloc(maxOutSize);
  if (!blockOk)  blockOk  = (uint8_t*)malloc(maxOutSize);
  if (!blockBuf || !blockOk) {
    if (blockBuf) free(blockBuf);
    if (blockOk)  free(blockOk);
    free(raw);
    return false;
  }

  for (int mode = 0; mode < 2; mode++) {
    bool petMode = (mode == 0);
    size_t pos = 0;

    auto nextRawPulse = [&]() -> uint8_t {
      if (pos >= bytesRead) return 0;
      uint8_t b = raw[pos++];
      if (b == 0) {
        if (tapVer >= 1 && (pos + 3) <= bytesRead) pos += 3;
        return 0;
      }
      return b;
    };

    auto pulseClass = [&](uint8_t b) -> char {
      if (b == 0) return 'G';
      if (b >= 0x14 && b <= 0x31) return 'S';
      if (b >= 0x32 && b <= 0x43) return 'M';
      if (b >= 0x44 && b <= 0x7A) return 'L';
      return 'G';
    };

    auto decodeBitPair = [&](uint8_t p1, uint8_t p2, uint8_t& bitOut) -> bool {
      if (p1 == 0 || p2 == 0) return false;
      if (petMode) {
        char c1 = pulseClass(p1);
        char c2 = pulseClass(p2);
        if ((c1 == 'M' || c1 == 'L') && (c2 == 'S' || c2 == 'M')) { bitOut = 0; return true; }
        if (c1 == 'S' && (c2 == 'M' || c2 == 'S')) { bitOut = 1; return true; }
        return false;
      }
      if (p1 < 0x10 || p2 < 0x10 || p1 > 0x7E || p2 > 0x7E) return false;
      bitOut = (p1 != p2) ? ((p1 > p2) ? 1 : 0) : ((p1 >= 0x36) ? 1 : 0);
      return true;
    };

    auto readCbmByte = [&](uint8_t& outByte, bool& frameOk) -> bool {
      uint8_t val = 0;
      uint8_t ones = 0;
      frameOk = true;
      for (int bit = 0; bit < 8; bit++) {
        uint8_t p1 = nextRawPulse();
        uint8_t p2 = nextRawPulse();
        uint8_t b = 0;
        if (!decodeBitPair(p1, p2, b)) { frameOk = false; return false; }
        if (b) { val |= (1 << bit); ones++; }
      }
      uint8_t pp1 = nextRawPulse();
      uint8_t pp2 = nextRawPulse();
      uint8_t pBit = 0;
      if (!decodeBitPair(pp1, pp2, pBit)) { frameOk = false; return false; }
      outByte = val;
      return ((ones + pBit) & 1) != 0;
    };

    DecodedTapChunk* chunks = (DecodedTapChunk*)calloc(8, sizeof(DecodedTapChunk));
    if (!chunks) break;
    int chunkCount = 0;

    uint16_t hdrStart = 0x0401;
    uint16_t hdrEnd   = 0x0401;
    uint8_t hdrType   = 0;
    char tapeName[17] = "UNKNOWN";
    bool gotHeader    = false;

    int pass1BadCount   = 0;
    int pass2Repaired   = 0;
    bool pass1CsumValid = false;
    bool pass2CsumValid = false;
    while (pos < bytesRead) {
      int pilotCount = 0;
      bool foundSync = false;
      while (pos < bytesRead) {
        char sym = pulseClass(nextRawPulse());
        if (sym == 'S') pilotCount++;
        else if ((sym == 'L' || sym == 'M') && pilotCount >= 12) { foundSync = true; break; }
        else pilotCount = 0;
      }
      if (!foundSync) break;

      char syncHalf2 = pulseClass(nextRawPulse());
      if (syncHalf2 != 'M' && syncHalf2 != 'S' && syncHalf2 != 'L') continue;

      uint8_t firstSync = 0;
      bool fOk = false;
      if (!readCbmByte(firstSync, fOk)) continue;

      bool isPass1 = (firstSync == 0x89);
      bool isPass2 = (firstSync == 0x09);
      if (!isPass1 && !isPass2) continue;

      bool syncOk = true;
      for (uint8_t exp = (isPass1 ? 0x88 : 0x08); exp >= (isPass1 ? 0x81 : 0x01); exp--) {
        char m1 = pulseClass(nextRawPulse());
        char m2 = pulseClass(nextRawPulse());
        uint8_t sb = 0;
        if ((m1 != 'L' && m2 != 'L') || !readCbmByte(sb, fOk) || sb != exp) {
          syncOk = false;
          break;
        }
      }
      if (!syncOk) continue;

      size_t targetBytes = (gotHeader && hdrEnd > hdrStart) ? (size_t)(hdrEnd - hdrStart) + 1 : 0;
      size_t bLen = 0;
      uint8_t xorSum = 0;

      while (pos < bytesRead && bLen < maxOutSize) {
        if (targetBytes > 0 && bLen >= targetBytes) break;
        size_t byteStartPos = pos;
        uint8_t rawM1 = nextRawPulse();
        if (rawM1 == 0) break;
        char c1 = pulseClass(rawM1);

        if (c1 == 'S') {
          if (targetBytes == 0) break;
          int sRun = 1;
          while (sRun < 8 && (byteStartPos + sRun) < bytesRead &&
                 pulseClass(raw[byteStartPos + sRun]) == 'S') {
            sRun++;
          }
          if (sRun >= 8) {
            pos = byteStartPos;
            break;
          }
        }

        uint8_t rawM2 = nextRawPulse();
        char c2 = pulseClass(rawM2);
        bool hasLong = (c1 == 'L' || c2 == 'L');
        uint8_t b = 0;
        bool frameOk = false;
        bool parityOk = hasLong ? readCbmByte(b, frameOk) : false;

        if (hasLong && frameOk) {
          blockBuf[bLen] = b;
          blockOk[bLen]  = parityOk ? 1 : 0;
          bLen++;
          xorSum ^= b;
        } else {
          if (targetBytes == 0) break;
          size_t nextFrame = byteStartPos + 20;
          if (byteStartPos + 16 < bytesRead) {
            for (int delta = -2; delta <= 3; delta++) {
              size_t cand = byteStartPos + 20 + delta;
              if (cand + 1 < bytesRead && pulseClass(raw[cand]) == 'L') {
                nextFrame = cand;
                break;
              }
            }
          }
          if (nextFrame < bytesRead) pos = nextFrame;
          else break;
          blockBuf[bLen] = 0x20;
          blockOk[bLen]  = 0;
          bLen++;
        }
      }

      if (bLen < 2) continue;
      size_t payloadLen = bLen - 1;
      bool csumOk = (xorSum == 0);

      if (payloadLen >= 191 && payloadLen <= 194 &&
          (blockBuf[0] == 0x01 || blockBuf[0] == 0x03 || blockBuf[0] == 0x04)) {
        if (!gotHeader || (isPass1 && csumOk)) {
          uint16_t s = blockBuf[1] | ((uint16_t)blockBuf[2] << 8);
          uint16_t e = blockBuf[3] | ((uint16_t)blockBuf[4] << 8);
          if (e > s) {
            hdrType  = blockBuf[0];
            hdrStart = s;
            hdrEnd   = e;
            gotHeader = true;
            for (int i = 0; i < 16; i++) {
              uint8_t ch = blockBuf[5 + i];
              tapeName[i] = (ch >= 0x20 && ch <= 0x7E) ? (char)ch : ' ';
            }
            tapeName[16] = '\0';
          }
        }
        continue;
      }

      if (gotHeader && payloadLen >= 2) {
        size_t fullExp = (hdrEnd > hdrStart) ? (size_t)(hdrEnd - hdrStart) : payloadLen;
        size_t copyLen = (payloadLen < fullExp) ? payloadLen : fullExp;

        int exIdx = -1;
        for (int c = 0; c < chunkCount; c++) {
          if (chunks[c].start == hdrStart) { exIdx = c; break; }
        }
        if (exIdx < 0 && isPass2) continue;

        if (exIdx >= 0) {
          DecodedTapChunk* dst = &chunks[exIdx];
          pass2CsumValid = csumOk;
          size_t maxM = (copyLen < dst->expectedLen) ? copyLen : dst->expectedLen;
          for (size_t i = 0; i < maxM; i++) {
            if (!dst->okMask[i] && blockOk[i]) {
              dst->data[i]   = blockBuf[i];
              dst->okMask[i] = 1;
              pass2Repaired++;
            }
          }
          gotHeader = false;
        } else if (chunkCount < 8) {
          pass1CsumValid = csumOk;
          size_t allocSz = (fullExp > copyLen) ? fullExp : copyLen;
          uint8_t* cData = (uint8_t*)ps_malloc(allocSz);
          uint8_t* cMask = (uint8_t*)ps_malloc(allocSz);
          if (!cData) cData = (uint8_t*)malloc(allocSz);
          if (!cMask) cMask = (uint8_t*)malloc(allocSz);
          if (cData && cMask) {
            memset(cData, 0, allocSz);
            memset(cMask, 0, allocSz);
            memcpy(cData, blockBuf, copyLen);
            memcpy(cMask, blockOk, copyLen);
            DecodedTapChunk* dst = &chunks[chunkCount];
            dst->start = hdrStart;
            dst->expectedLen = (uint16_t)fullExp;
            dst->len = (uint16_t)fullExp;
            dst->validCsum = csumOk;
            dst->data = cData;
            dst->okMask = cMask;
            chunkCount++;
            for (size_t i = 0; i < copyLen; i++) {
              if (!blockOk[i]) pass1BadCount++;
            }
          } else {
            if (cData) free(cData);
            if (cMask) free(cMask);
          }
        }
      }
    }

    if (chunkCount > 0) {
      int primaryIdx = 0;
      for (int c = 1; c < chunkCount; c++) {
        if (chunks[c].len > chunks[primaryIdx].len) primaryIdx = c;
      }

      for (int c = 0; c < chunkCount; c++) {
        if (c == primaryIdx) continue;
        DecodedTapChunk* aux = &chunks[c];
        uint32_t addr = aux->start;
        for (uint16_t i = 0; i < aux->len && (addr + i) < 0x8000; i++) {
          sysRAM[addr + i] = aux->data[i];
        }
      }

      DecodedTapChunk* pri = &chunks[primaryIdx];
      uint16_t pStart = pri->start;
      uint16_t pLen   = pri->len;
      bool ok = false;

      if ((size_t)pLen + 2 <= maxOutSize) {
        outBuf[0] = (uint8_t)(pStart & 0xFF);
        outBuf[1] = (uint8_t)((pStart >> 8) & 0xFF);
        memcpy(outBuf + 2, pri->data, pLen);
        outLen = (size_t)pLen + 2;
        ok = true;
      }

      if (statsOut) {
        statsOut->success = ok;
        strcpy(statsOut->encoding, petMode ? "PET ROM" : "C64/VIC ROM");
        strcpy(statsOut->title, tapeName);
        statsOut->fileType = hdrType;
        statsOut->startAddr = pStart;
        statsOut->endAddr = (uint16_t)(pStart + pLen);
        statsOut->prgBytes = outLen;
        statsOut->pass1Bad = pass1BadCount;
        statsOut->pass2Repaired = pass2Repaired;
        int remBad = 0;
        for (uint16_t i = 0; i < pLen; i++) {
          if (!pri->okMask[i]) remBad++;
        }
        statsOut->remainingBad = remBad;
        statsOut->pass1CsumOk = pass1CsumValid;
        statsOut->pass2CsumOk = pass2CsumValid;
      }

      for (int c = 0; c < chunkCount; c++) {
        free(chunks[c].data);
        free(chunks[c].okMask);
      }
      free(chunks);
      if (ok) {
        free(blockOk);
        free(blockBuf);
        free(raw);
        return true;
      }
    } else {
      free(chunks);
    }
  }

  free(blockOk);
  free(blockBuf);
  free(raw);
  return false;
}

// ============================================================================
//  ---- SAVE DECODED .TAP AS .PRG ON LITTLEFS ----
// ============================================================================

inline bool saveTapAsPrgFile(const String& tapPath, uint8_t* workBuf, size_t workBufSize,
                             String& outPrgPath, TapDecodeStats* statsOut = nullptr) {
  size_t prgLen = 0;
  if (!decodeTapFileToPrg(tapPath, workBuf, workBufSize, prgLen, statsOut) || prgLen < 4) {
    return false;
  }

  outPrgPath = tapPath;
  if (outPrgPath.endsWith(".tap") || outPrgPath.endsWith(".TAP")) {
    outPrgPath = outPrgPath.substring(0, outPrgPath.length() - 4) + ".prg";
  } else {
    outPrgPath += ".prg";
  }

  if (LittleFS.exists(outPrgPath)) LittleFS.remove(outPrgPath);
  File out = LittleFS.open(outPrgPath, "w");
  if (!out) return false;
  size_t written = out.write(workBuf, prgLen);
  out.flush();
  out.close();

  if (written != prgLen) {
    LittleFS.remove(outPrgPath);
    return false;
  }
  return true;
}
