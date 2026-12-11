/*
 * ============================================================================
 *  COMMODORE PET WEB DISK MANAGER & WIFI PORTAL
 * ============================================================================
 */

#pragma once

// ============================================================================
//  INCLUDES & EXTERNAL STATE
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include "pet_bus.h"
#include "pet_tap_decoder.h"

extern Commodore2031 drive2031;
extern PetDatasette tape1;
extern volatile bool emuPaused;
extern volatile bool menuActive;
extern volatile bool screenDirty;
extern volatile bool fullRedrawNeeded;
extern int prgSelectIdx;
extern String statusBanner;
extern bool injectAndRunPRG(const char* path);
extern bool petBooted;
extern bool pendingAutoRun;
extern volatile uint8_t kbdMatrix[10];
extern void renderSystemMenu(bool clearFirst = true);
extern void saveMenuConfig();

// ============================================================================
//  WEB SERVER & WIFI GLOBALS
// ============================================================================
WebServer server(80);
bool wifiPortalActive = false;
int wifiModeSelect = 0;
String wifiSsid = "";
String wifiPass = "";
String tapReportHtml = "";
String lastMonOutput = "Type ? for Supermon commands...";
String basicViewHtml = "";
String screenViewHtml = "";

static bool lastUploadOk = false;
static String lastUploadMsg = "";
static bool prevPauseBeforeFlash = false;

// ============================================================================
//  FORWARD DECLARATIONS
// ============================================================================
void setupWebRoutes();
void startWifiMode(int mode);
void handleWebRoot();
void handleWebTree();
void handleWebClearReport();
void handleWebMount();
void handleWebMkdir();
void handleWebNewD64();
void handleWebDownload();
void handleWebUploadDone();
void handleWebUploadData();
void handleWebTapToPrg();
void handleWebDelete();
void handleWebWifi();
void handleWebTape();

// ============================================================================
//  ---- FLASH SAFETY & FILE ENUMERATION HELPERS ----
// ============================================================================

inline void beginSafeFlashOp() {
  prevPauseBeforeFlash = emuPaused;
  emuPaused = true;
}

inline void endSafeFlashOp() {
  fullRedrawNeeded = true;
  screenDirty = true;
  emuPaused = prevPauseBeforeFlash;
}

inline String cleanLeafName(String raw) {
  int s1 = raw.lastIndexOf('/');
  if (s1 >= 0) raw = raw.substring(s1 + 1);
  int s2 = raw.lastIndexOf('\\');
  if (s2 >= 0) raw = raw.substring(s2 + 1);
  raw.trim();
  return raw;
}

inline String getFileByIndex(const char* dirPath, int targetIdx, int& totalCount) {
  totalCount = 0;
  String found = "";
  File root = LittleFS.open(dirPath);
  if (!root || !root.isDirectory()) return found;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String fname = cleanLeafName(String(f.name()));
      if (totalCount == targetIdx) found = String(dirPath) + "/" + fname;
      totalCount++;
    }
    f = root.openNextFile();
  }
  root.close();
  return found;
}

inline String getFilteredFileByIndex(const char* dirPath, bool wantChr, int targetIdx, int& totalCount) {
  totalCount = 0;
  String found = "";
  File root = LittleFS.open(dirPath);
  if (!root || !root.isDirectory()) return found;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String fname = cleanLeafName(String(f.name()));
      String up = fname;
      up.toUpperCase();
      if (up.endsWith(".CHR") == wantChr) {
        if (totalCount == targetIdx) found = String(dirPath) + "/" + fname;
        totalCount++;
      }
    }
    f = root.openNextFile();
  }
  root.close();
  return found;
}
// ============================================================================
//  ---- DRIVE & D64 ENUMERATION HELPERS ----
// ============================================================================

inline int getAvailableDrives(String* list, int maxItems) {
  int count = 0;
  if (count < maxItems) list[count++] = "/prg";

  File root = LittleFS.open("/prg");
  if (root && root.isDirectory()) {
    File f = root.openNextFile();
    while (f && count < maxItems) {
      String name = cleanLeafName(String(f.name()));
      String full = "/prg/" + name;
      String up = name;
      up.toUpperCase();

      if (f.isDirectory()) {
        list[count++] = full;
        File sub = LittleFS.open(full);
        if (sub && sub.isDirectory()) {
          File sf = sub.openNextFile();
          while (sf && count < maxItems) {
            if (!sf.isDirectory()) {
              String sname = cleanLeafName(String(sf.name()));
              String sup = sname;
              sup.toUpperCase();
              if (sup.endsWith(".D64")) list[count++] = full + "/" + sname;
            }
            sf = sub.openNextFile();
          }
          sub.close();
        }
      } else if (up.endsWith(".D64")) {
        list[count++] = full;
      }
      f = root.openNextFile();
    }
    root.close();
  }
  return count;
}

inline String getActiveDrivePrgByIndex(int targetIdx, int& totalCount) {
  totalCount = 0;
  String found = "";

  if (drive2031.isD64Mounted()) {
    File img = LittleFS.open(drive2031.activeDrive, "r");
    if (!img) return found;
    uint8_t sec[256];
    uint8_t dirT = 18, dirS = 1;
    int guard = 0;
    while (dirT != 0 && guard++ < 32) {
      int32_t off = Commodore2031::d64SectorOffset(dirT, dirS);
      if (off < 0) break;
      img.seek(off);
      if (img.read(sec, 256) != 256) break;
      dirT = sec[0];
      dirS = sec[1];
      for (int e = 0; e < 8; e++) {
        uint8_t* ent = &sec[e * 32];
        if ((ent[2] & 0x07) != 2) continue;
        char fn[17];
        int fl = 0;
        for (int i = 0; i < 16; i++) {
          if (ent[5 + i] == 0xA0 || ent[5 + i] == 0x00) break;
          fn[fl++] = (char)ent[5 + i];
        }
        fn[fl] = '\0';
        if (totalCount == targetIdx) found = "D64:" + String(fn);
        totalCount++;
      }
    }
    img.close();
    return found;
  }

  File root = LittleFS.open(drive2031.activeDrive);
  if (!root || !root.isDirectory()) return found;
  File f = root.openNextFile();
  while (f) {
    if (!f.isDirectory()) {
      String fname = cleanLeafName(String(f.name()));
      String up = fname;
      up.toUpperCase();
      if (!up.endsWith(".D64")) {
        if (totalCount == targetIdx) found = drive2031.activeDrive + "/" + fname;
        totalCount++;
      }
    }
    f = root.openNextFile();
  }
  root.close();
  return found;
}

inline void cycleActiveDrive(int dir) {
  String drives[32];
  int drvCount = getAvailableDrives(drives, 32);
  if (drvCount <= 0) return;
  int curIdx = 0;
  for (int i = 0; i < drvCount; i++) {
    if (drives[i] == drive2031.activeDrive) {
      curIdx = i;
      break;
    }
  }
  int nextIdx = (curIdx + dir + drvCount) % drvCount;
  drive2031.activeDrive = drives[nextIdx];
  drive2031.reset();
  prgSelectIdx = 0;
  saveMenuConfig();
  statusBanner = "DRIVE: " + drive2031.activeDrive;
}

// ============================================================================
//  ---- WIFI CONFIGURATION & PORTAL CONTROL ----
// ============================================================================

inline void loadWifiConfig() {
  if (!LittleFS.exists("/wifi.cfg")) return;
  File f = LittleFS.open("/wifi.cfg", "r");
  if (!f) return;
  wifiSsid = f.readStringUntil('\n');
  wifiPass = f.readStringUntil('\n');
  String modeStr = f.readStringUntil('\n');
  wifiSsid.trim();
  wifiPass.trim();
  modeStr.trim();

  String cleanSsid = "";
  for (size_t i = 0; i < wifiSsid.length(); i++) {
    char c = wifiSsid[i];
    if (c >= 0x20 && c <= 0x7E) cleanSsid += c;
  }
  wifiSsid = cleanSsid;

  String cleanPass = "";
  for (size_t i = 0; i < wifiPass.length(); i++) {
    char c = wifiPass[i];
    if (c >= 0x20 && c <= 0x7E) cleanPass += c;
  }
  wifiPass = cleanPass;

  if (modeStr.length() > 0) {
    int m = modeStr.toInt();
    if (m >= 0 && m <= 2) wifiModeSelect = m;
  }
  f.close();
}

inline void saveWifiConfig(const String& ssid, const String& pass) {
  wifiSsid = ssid;
  wifiPass = pass;
  beginSafeFlashOp();
  File f = LittleFS.open("/wifi.cfg", "w");
  if (f) {
    f.println(wifiModeSelect);
    f.println(wifiSsid);
    f.println(wifiPass);
    f.close();
  }
  endSafeFlashOp();
}

inline void startWifiMode(int mode) {
  if (mode == 0) {
    if (wifiPortalActive) {
      server.stop();
      wifiPortalActive = false;
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    statusBanner = "WIFI OFF (VGA CLEAN)";
    return;
  }

  if (mode == 1) {
    WiFi.mode(WIFI_AP);
    WiFi.setSleep(false);
    delay(100);
    WiFi.softAP("PET-VGA-DISK");
    statusBanner = "AP: PET-VGA-DISK (192.168.4.1)";
  } else if (mode == 2) {
    loadWifiConfig();
    if (wifiSsid.length() == 0) {
      WiFi.mode(WIFI_AP);
      WiFi.setSleep(false);
      delay(100);
      WiFi.softAP("PET-VGA-DISK");
      statusBanner = "NO SSID! SET AT 192.168.4.1";
    } else {
      WiFi.mode(WIFI_STA);
      WiFi.setSleep(false);
      delay(100);
      WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
      uint32_t t0 = millis();
      while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 6000) delay(200);
      if (WiFi.status() == WL_CONNECTED) {
        statusBanner = "LAN IP: " + WiFi.localIP().toString();
      } else {
        WiFi.mode(WIFI_AP);
        delay(100);
        WiFi.softAP("PET-VGA-DISK");
        statusBanner = "STA FAIL -> AP 192.168.4.1";
      }
    }
  }

  if (!wifiPortalActive) {
    setupWebRoutes();
    server.begin();
    wifiPortalActive = true;
  }
}
// ============================================================================
//  ---- WEB HTML & COLLAPSIBLE TREE VIEW BUILDERS ----
// ============================================================================

inline String buildWebTapReport(bool success, const String& srcPath, size_t srcBytes,
                                const String& dstPath, const TapDecodeStats& st, const char* failReason) {
  char buf[768];
  String r = "<div style='background:#001a22;border:2px solid ";
  r += success ? "#55ff55" : "#ff5555";
  r += ";padding:10px;margin-bottom:14px'>";
  r += "<div style='display:flex;justify-content:space-between;align-items:center'>";
  r += "<b style='color:";
  r += success ? "#55ff55" : "#ff5555";
  r += "'>.TAP CONVERSION REPORT: ";
  r += success ? "SUCCESS" : "FAILED";
  r += "</b><a style='color:#ffff55' href='/clear_report'>[DISMISS]</a></div>";
  r += "<pre style='color:#ccffcc;margin:6px 0 0 0;white-space:pre-wrap'>";

  if (!success && failReason && failReason[0]) {
    snprintf(buf, sizeof(buf), "REASON        : %s\n", failReason);
    r += buf;
  }
  snprintf(buf, sizeof(buf), "SOURCE FILE   : %s (%u B)\n", srcPath.c_str(), (unsigned)srcBytes);
  r += buf;
  if (dstPath.length() > 0) {
    snprintf(buf, sizeof(buf), "OUTPUT FILE   : %s (%u B)\n", dstPath.c_str(), (unsigned)st.prgBytes);
    r += buf;
  }
  snprintf(buf, sizeof(buf), "ENCODING      : %s\n", st.encoding);
  r += buf;
  snprintf(buf, sizeof(buf), "TAPE HEADER   : \"%s\" (Type %u)\n", st.title, st.fileType);
  r += buf;

  if (st.prgBytes > 0) {
    uint16_t blks = (uint16_t)((st.prgBytes + 253) / 254);
    if (blks == 0) blks = 1;
    snprintf(buf, sizeof(buf),
             "LOAD RANGE    : $%04X - $%04X (%u payload B + 2B hdr = %u PRG B, ~%u blocks)\n"
             "PASS 1 ERRORS : %d bad parity bytes (Checksum: %s)\n"
             "PASS 2 REPAIR : %d bytes repaired (Checksum: %s)\n"
             "UNREPAIRED    : %d bytes",
             st.startAddr, st.endAddr, (unsigned)(st.prgBytes - 2), (unsigned)st.prgBytes, blks,
             st.pass1Bad, st.pass1CsumOk ? "OK" : "WARN",
             st.pass2Repaired, st.pass2CsumOk ? "OK" : "WARN",
             st.remainingBad);
    r += buf;
  }

  r += "</pre></div>";
  return r;
}

inline String buildStorageTreeHtml() {
  String drives[32];
  int drvCount = getAvailableDrives(drives, 32);
  String h = "<div class='tree'>";

  if (drive2031.isD64Mounted()) {
    h += "<details open><summary><b>[MOUNTED D64] " + drive2031.activeDrive + "</b> ";
    h += "<a style='color:#ffff55' href='#' onclick=\"return doAction('/mount?drive=/prg')\">[UNMOUNT -&gt; /prg]</a></summary><ul>";
    int dCount = 0;
    getActiveDrivePrgByIndex(0, dCount);
    if (dCount == 0) h += "<li style='color:#88aa88'>(Empty D64 image)</li>";
    for (int i = 0; i < dCount; i++) {
      String item = getActiveDrivePrgByIndex(i, dCount);
      String pName = item.substring(4);
      h += "<li>" + pName + " (PRG) ";
      h += "<a style='color:#55ff55' href='#' onclick=\"return doAction('/run?d64prg=" + pName + "')\">[RUN]</a> ";
      h += "<a style='color:#ffff55' href='/viewbasic?d64prg=" + pName + "'>[VIEW]</a> ";
      h += "<a style='color:#55ffff' href='/download?d64prg=" + pName + "'>[DOWNLOAD]</a> ";
      h += "<a style='color:#ffaa55' href='#' onclick=\"return doRename('/rename?d64prg=" + pName + "','" + pName + "')\">[RENAME]</a> ";
      h += "<a style='color:#ff5555' href='#' onclick=\"return doAction('/delete?d64prg=" + pName + "')\">[DELETE]</a></li>";
    }
    h += "</ul></details>";
  }

  for (int d = 0; d < drvCount; d++) {
    if (drives[d].endsWith(".D64") || drives[d].endsWith(".d64")) continue;
    bool isAct = (drives[d] == drive2031.activeDrive);
    h += "<details" + String(isAct ? " open" : "") + "><summary><b>[DIR] " + drives[d] + (isAct ? " (ACTIVE)" : "") + "</b> ";
    if (!isAct) {
      h += "<a style='color:#ffff55' href='#' onclick=\"return doAction('/mount?drive=" + drives[d] + "')\">[MOUNT]</a> ";
    }
    if (drives[d] != "/prg") {
      h += "<a style='color:#ff5555' href='#' onclick=\"return doAction('/delete?file=" + drives[d] + "')\">[DELETE DIR]</a>";
    }
    h += "</summary><ul>";

    File root = LittleFS.open(drives[d]);
    int itemCount = 0;
    if (root && root.isDirectory()) {
      File f = root.openNextFile();
      while (f) {
        if (!f.isDirectory()) {
          itemCount++;
          String fname = cleanLeafName(String(f.name()));
          String fullPath = drives[d] + "/" + fname;
          h += "<li>" + fname + " (" + String(f.size()) + " B) ";
          String up = fname;
          up.toUpperCase();
          if (up.endsWith(".D64")) {
            h += "<a style='color:#ffff55' href='#' onclick=\"return doAction('/mount?drive=" + fullPath + "')\">[MOUNT]</a> ";
          } else if (up.endsWith(".TAP")) {
            h += "<a style='color:#55ff55' href='#' onclick=\"return doAction('/run?file=" + fullPath + "')\">[RUN]</a> ";
            h += "<a style='color:#ffff55' href='#' onclick=\"return doAction('/tap2prg?file=" + fullPath + "')\">[-&gt; PRG]</a> ";
          } else if (up.endsWith(".PRG")) {
            h += "<a style='color:#55ff55' href='#' onclick=\"return doAction('/run?file=" + fullPath + "')\">[RUN]</a> ";
            h += "<a style='color:#ffff55' href='/viewbasic?file=" + fullPath + "'>[VIEW]</a> ";
          }
          h += "<a style='color:#55ffff' href='/download?file=" + fullPath + "'>[DOWNLOAD]</a> ";
          h += "<a style='color:#ffaa55' href='#' onclick=\"return doRename('/rename?file=" + fullPath + "','" + fname + "')\">[RENAME]</a> ";
          h += "<a style='color:#ff5555' href='#' onclick=\"return doAction('/delete?file=" + fullPath + "')\">[DELETE]</a></li>";
        }
        f = root.openNextFile();
      }
      root.close();
    }
    if (itemCount == 0) h += "<li style='color:#88aa88'>(Empty folder)</li>";
    h += "</ul></details>";
  }

  h += "<details><summary><b>[DIR] /roms (Option ROMs &amp; Charsets)</b></summary><ul>";
  File romRoot = LittleFS.open("/roms");
  int romCount = 0;
  if (romRoot && romRoot.isDirectory()) {
    File f = romRoot.openNextFile();
    while (f) {
      if (!f.isDirectory()) {
        romCount++;
        String fname = cleanLeafName(String(f.name()));
        String fullPath = "/roms/" + fname;
        h += "<li>" + fname + " (" + String(f.size()) + " B) ";
        h += "<a style='color:#55ffff' href='/download?file=" + fullPath + "'>[DOWNLOAD]</a> ";
        h += "<a style='color:#ffaa55' href='#' onclick=\"return doRename('/rename?file=" + fullPath + "','" + fname + "')\">[RENAME]</a> ";
        h += "<a style='color:#ff5555' href='#' onclick=\"return doAction('/delete?file=" + fullPath + "')\">[DELETE]</a></li>";
      }
      f = romRoot.openNextFile();
    }
    romRoot.close();
  }
  if (romCount == 0) h += "<li style='color:#88aa88'>(No ROMs or charsets installed)</li>";
  h += "</ul></details></div>";

  size_t totalB = LittleFS.totalBytes();
  size_t usedB = LittleFS.usedBytes();
  size_t freeB = (totalB > usedB) ? (totalB - usedB) : 0;
  uint32_t pctUsed = (totalB > 0) ? ((usedB * 100UL) / totalB) : 0;
  uint32_t freeBlks = freeB / 254UL;
  h += "<p><b>LittleFS Storage:</b> " + String(usedB) + " / " + String(totalB) + " B used (" + String(pctUsed) + "%) | <b>Free:</b> " + String(freeB) + " B (" + String(freeBlks) + " blocks)</p>";
  return h;
}

// ============================================================================
//  ---- CLIENT SCRIPT & HTTP ROUTE HANDLERS ----
// ============================================================================

inline void appendWebScriptAndFooter(String& html) {
  html += "<scr" "ipt>";
  html += "window.addEventListener('dragover',function(e){e.preventDefault();},false);";
  html += "window.addEventListener('drop',function(e){e.preventDefault();},false);";
  html += "var dz=document.getElementById('dropZone'),fi=document.getElementById('fileInput'),log=document.getElementById('uploadLog');";
  html += "dz.onclick=function(){fi.click();};";
  html += "dz.ondragover=function(e){e.preventDefault();e.stopPropagation();dz.classList.add('dragover');};";
  html += "dz.ondragleave=function(e){e.preventDefault();e.stopPropagation();dz.classList.remove('dragover');};";
  html += "dz.ondrop=function(e){e.preventDefault();e.stopPropagation();dz.classList.remove('dragover');if(e.dataTransfer&&e.dataTransfer.files)handleFiles(e.dataTransfer.files);};";
  html += "fi.onchange=function(){handleFiles(fi.files);fi.value='';};";
  html += "async function refreshTree(){";
  html += "var box=document.getElementById('treeContainer');";
  html += "var sy=window.scrollY;box.style.minHeight=box.offsetHeight+'px';";
  html += "var openMap={};box.querySelectorAll('details').forEach(function(d,i){openMap[i]=d.open;});";
  html += "var res=await fetch('/tree');if(!res.ok){box.style.minHeight='';return;}";
  html += "var tmp=document.createElement('div');tmp.innerHTML=await res.text();";
  html += "var st=tmp.querySelector('#statusText'),tc=tmp.querySelector('#treeContent');";
  html += "if(st)document.getElementById('statusBanner').innerHTML=st.innerHTML;";
  html += "if(tc){box.innerHTML=tc.innerHTML;";
  html += "box.querySelectorAll('details').forEach(function(d,i){if(openMap[i]!==undefined)d.open=openMap[i];});}";
  html += "box.style.minHeight='';window.scrollTo(0,sy);";
  html += "}";
  html += "function doAction(url){var sep=url.indexOf('?')>=0?'&':'?';fetch(url+sep+'ajax=1').then(function(){refreshTree();});return false;}";
  html += "function doRename(url,oldN){var nn=prompt('Rename '+oldN+' to:',oldN);if(!nn||nn===oldN)return false;fetch(url+'&to='+encodeURIComponent(nn)+'&ajax=1').then(function(){refreshTree();});return false;}";
  html += "var monHist=[],monHIdx=-1,monInp=document.getElementById('monCmd');";
  html += "monInp.addEventListener('keydown',function(e){if(e.key==='ArrowUp'&&monHist.length){e.preventDefault();if(monHIdx+1<monHist.length)monHIdx++;monInp.value=monHist[monHIdx];}else if(e.key==='ArrowDown'){e.preventDefault();if(monHIdx>0){monHIdx--;monInp.value=monHist[monHIdx];}else{monHIdx=-1;monInp.value='';}}});";
  html += "async function sendMon(cmd){var out=document.getElementById('monOut');var res=await fetch('/mon?cmd='+encodeURIComponent(cmd));out.textContent=await res.text();out.scrollTop=out.scrollHeight;}";
  html += "async function runMon(e){if(e)e.preventDefault();var cmd=monInp.value.trim();if(!cmd)return false;if(!monHist.length||monHist[0]!==cmd){monHist.unshift(cmd);if(monHist.length>20)monHist.pop();}monHIdx=-1;monInp.value='';await sendMon(cmd);return false;}";
  html += "async function clearMon(){var res=await fetch('/mon?clear=1');document.getElementById('monOut').textContent=await res.text();return false;}";
  html += "async function handleFiles(files){";
  html += "if(!files||!files.length)return;";
  html += "log.innerHTML='';";
  html += "var dir=document.getElementById('upDir').value;";
  html += "var t2p=document.getElementById('tap2prg').checked?'1':'0';";
  html += "for(var i=0;i<files.length;i++){";
  html += "var f=files[i];var row=document.createElement('div');row.textContent='Uploading '+f.name+'...';log.appendChild(row);log.scrollTop=log.scrollHeight;";
  html += "var fd=new FormData();fd.append('dir',dir);fd.append('tap2prg',t2p);fd.append('file',f);";
  html += "try{var res=await fetch('/upload',{method:'POST',body:fd});var txt=await res.text();";
  html += "if(res.ok){row.className='msg-ok';row.textContent='[OK] '+txt;}";
  html += "else{row.className='msg-err';row.textContent='[ERROR] '+txt;}";
  html += "}catch(err){row.className='msg-err';row.textContent='[ERROR] '+f.name+': '+err;}";
  html += "log.scrollTop=log.scrollHeight;}";
  html += "await refreshTree();}";
  html += "</scr" "ipt>";
  html += "</bo" "dy></ht" "ml>";
}

inline void sendAjaxOrRedirect() {
  if (server.hasArg("ajax")) server.send(200, "text/plain", statusBanner);
  else { server.sendHeader("Location", "/"); server.send(303); }
}

inline void handleWebClearReport() { tapReportHtml = ""; sendAjaxOrRedirect(); }

inline void handleWebTree() {
  String out = "<div id='statusText'><b>STATUS:</b> " + statusBanner + "</div>";
  out += "<div id='treeContent'>" + buildStorageTreeHtml() + "</div>";
  server.send(200, "text/html", out);
}

inline void handleWebRoot() {
  String drives[32];
  int drvCount = getAvailableDrives(drives, 32);

  String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'><style>";
  html += "html{overflow-y:scroll;}body{font-family:monospace;font-size:17px;line-height:1.5;background:#001122;color:#55ff55;padding:20px;max-width:980px;margin:0 auto;}";
  html += "h2{font-size:1.5em;margin-top:0;}h3{font-size:1.25em;margin-bottom:8px;}";
  html += "input,select,button{font-family:monospace;font-size:16px;padding:6px 10px;background:#002233;color:#55ff55;border:1px solid #55ff55;border-radius:4px;}";
  html += "input[type=submit],button{cursor:pointer;font-weight:bold;}input[type=submit]:hover,button:hover{background:#003344;}";
  html += "a{text-decoration:none;font-weight:bold;}a:hover{text-decoration:underline;}ul{margin:6px 0 10px 22px;padding:0;}li{margin:5px 0;}";
  html += ".tree details{margin:6px 0;padding:4px 8px;background:#001829;border:1px solid #225544;border-radius:4px;}.tree summary{cursor:pointer;padding:4px 0;user-select:none;}";
  html += "#dropZone{border:2px dashed #55ff55;background:#001a2e;padding:24px 16px;text-align:center;border-radius:6px;cursor:pointer;margin:10px 0;}";
  html += "#dropZone.dragover{background:#003344;border-color:#ffff55;color:#ffff55;}";
  html += "#uploadLog{height:96px;overflow-y:auto;background:#000d1a;border:1px solid #225544;padding:8px;border-radius:4px;font-size:15px;}";
  html += ".msg-ok{color:#55ff55;}.msg-err{color:#ff5555;font-weight:bold;}</style></head><body>";

  html += "<h2>COMMODORE PET ESP32-S3 DISK MANAGER</h2>";
  html += "<p id='statusBanner' style='color:#ffff55;font-size:1.1em'><b>STATUS:</b> " + statusBanner + "</p>";
  if (tapReportHtml.length() > 0) html += tapReportHtml;
  if (basicViewHtml.length() > 0) html += basicViewHtml;
  if (screenViewHtml.length() > 0) html += screenViewHtml;

  html += "<form method='POST' action='/mount' style='margin-bottom:14px'><b>Active Drive (Device 8):</b> <select name='drive'>";
  for (int i = 0; i < drvCount; i++) {
    String sel = (drives[i] == drive2031.activeDrive) ? " selected" : "";
    html += "<option value='" + drives[i] + "'" + sel + ">" + drives[i] + "</option>";
  }
  html += "</select> <input type='submit' value='Set Active Drive'></form>";

  html += "<form method='POST' action='/mkdir' style='display:inline-block;margin-right:16px;margin-bottom:10px'>New Subfolder: <input type='text' name='name' size='12' placeholder='GAMES' required> <input type='submit' value='Create Dir'></form>";
  html += "<form method='POST' action='/newd64' style='display:inline-block;margin-bottom:10px'>New .D64 Disk: <input type='text' name='name' size='12' placeholder='DISK1' required> <input type='submit' value='Create &amp; Mount D64'></form><hr>";

  String upTarget = drive2031.isD64Mounted() ? "/prg" : drive2031.activeDrive;
  html += "<h3>Upload Files (Drag &amp; Drop or Click to Select Multiple):</h3>";
  html += "<div style='margin-bottom:10px'><b>Destination Folder:</b> <select id='upDir'><option value='" + upTarget + "'>" + upTarget + " (Active Folder)</option>";
  if (upTarget != "/prg") html += "<option value='/prg'>/prg (Root Disk)</option>";
  html += "<option value='/roms'>/roms (Option ROMs / Charsets)</option></select> <label style='margin-left:12px'><input type='checkbox' id='tap2prg'> Convert .TAP to .PRG</label></div>";

  html += "<div id='dropZone'><div style='font-size:1.15em;font-weight:bold'>DRAG &amp; DROP FILES HERE OR CLICK TO BROWSE</div>";
  html += "<div style='color:#aaffaa;margin-top:6px'>Supports multiple files: .PRG &amp; .TAP written directly | .TXT tokenized to .PRG</div><input type='file' id='fileInput' multiple style='display:none'></div>";
  html += "<div id='uploadLog'><span style='color:#88aa88'>Ready for file uploads...</span></div><hr>";

  html += "<h3>Flash Storage &amp; Mounted Disk Contents:</h3><div id='treeContainer'>" + buildStorageTreeHtml() + "</div><hr>";
  html += "<h3>Live PET Screen Capture: ";
  html += "<a style='color:#55ffff;font-size:0.9em' href='/screen_txt'>[GRAB TEXT]</a> ";
  html += "<a style='color:#55ff55;font-size:0.9em' href='/screen.bmp'>[DOWNLOAD .BMP SCREENSHOT]</a></h3><hr>";


  html += "<h3>Web Supermon Console (6502 / 6809 Live Monitor): <a style='color:#ffff55;font-size:0.85em' href='#' onclick='return clearMon()'>[CLEAR]</a></h3>";
  html += "<div style='margin-bottom:8px'>";
  html += "<button type='button' onclick=\"sendMon('R')\">[R] Regs</button> ";
  html += "<button type='button' onclick=\"sendMon('M')\">[M] Mem</button> ";
  html += "<button type='button' onclick=\"sendMon('D')\">[D] Disasm</button> ";
  html += "<button type='button' onclick=\"sendMon('P')\">[P] Pause/Run</button> ";
  html += "<button type='button' onclick=\"sendMon('S')\">[S] Step</button> ";
  html += "<button type='button' onclick=\"sendMon('G')\">[G] Go</button> ";
  html += "<button type='button' onclick=\"sendMon('I')\">[I] Info</button> ";
  html += "<button type='button' onclick=\"sendMon('?')\">[?] Help</button>";
  html += "</div>";
  html += "<form onsubmit='return runMon(event)' style='margin-bottom:8px'><input type='text' id='monCmd' size='34' placeholder='Up/Down Arrow: History | e.g. M 0400 047F'> <button type='submit'>Execute</button></form>";
  html += "<pre id='monOut' style='font-family:Consolas,Monaco,\"Courier New\",monospace;background:#000d1a;border:1px solid #225544;padding:8px;border-radius:4px;max-height:220px;overflow-y:auto;color:#aaffaa;margin-top:0'>" + lastMonOutput + "</pre><hr>";

  html += "<h3>Local Wi-Fi Network (STA) Settings:</h3><form method='POST' action='/wifi'>SSID: <input type='text' name='ssid' value='" + wifiSsid + "'> PASS: <input type='password' name='pass' value='" + wifiPass + "'> <input type='submit' value='Save &amp; Connect'></form>";

  appendWebScriptAndFooter(html);
  server.send(200, "text/html", html);
}

inline void handleWebMount() {
  String drv = server.hasArg("drive") ? server.arg("drive") : "";
  drv.trim();
  if (drv.startsWith("/prg") && LittleFS.exists(drv)) {
    drive2031.activeDrive = drv;
    drive2031.reset();
    prgSelectIdx = 0;
    saveMenuConfig();
    statusBanner = "DRIVE: " + drv;
    if (menuActive) renderSystemMenu();
  }
  sendAjaxOrRedirect();
}

inline void handleWebMkdir() {
  if (server.hasArg("name")) {
    String sub = cleanLeafName(server.arg("name"));
    sub.replace(" ", "_");
    if (sub.length() > 0) {
      String path = "/prg/" + sub;
      beginSafeFlashOp();
      if (LittleFS.mkdir(path)) {
        drive2031.activeDrive = path;
        drive2031.reset();
        prgSelectIdx = 0;
        saveMenuConfig();
        statusBanner = "CREATED & MOUNTED: " + path;
      } else statusBanner = "MKDIR FAILED: " + path;
      endSafeFlashOp();
      if (menuActive) renderSystemMenu();
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

inline void handleWebNewD64() {
  if (server.hasArg("name")) {
    String dname = cleanLeafName(server.arg("name"));
    dname.replace(" ", "_");
    if (dname.length() > 0) {
      String baseDir = drive2031.isD64Mounted() ? "/prg" : drive2031.activeDrive;
      String fname = dname;
      if (!fname.endsWith(".d64") && !fname.endsWith(".D64")) fname += ".d64";
      String fullPath = baseDir + "/" + fname;
      beginSafeFlashOp();
      if (Commodore2031::createBlankD64(fullPath, dname.c_str())) {
        drive2031.activeDrive = fullPath;
        drive2031.reset();
        prgSelectIdx = 0;
        saveMenuConfig();
        statusBanner = "MOUNTED D64: " + fullPath;
      } else statusBanner = "D64 CREATE FAILED";
      endSafeFlashOp();
      if (menuActive) renderSystemMenu();
    }
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

inline void handleWebDownload() {
  if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
    String pName = server.arg("d64prg");
    pName.trim();
    if (drive2031.d64ReadPrg(pName, true) && drive2031.prgMemLen > 0) {
      String outName = pName;
      outName.toLowerCase();
      if (!outName.endsWith(".prg")) outName += ".prg";
      server.sendHeader("Content-Disposition", "attachment; filename=\"" + outName + "\"");
      server.setContentLength(drive2031.prgMemLen);
      server.send(200, "application/octet-stream", "");
      server.client().write(drive2031.prgMemBuf, drive2031.prgMemLen);
      drive2031.isMemPrg = false;
      return;
    }
    server.send(404, "text/plain", "D64 file not found");
    return;
  }
  if (server.hasArg("file")) {
    String srcPath = server.arg("file");
    if ((srcPath.startsWith("/prg/") || srcPath.startsWith("/roms/")) && LittleFS.exists(srcPath)) {
      File f = LittleFS.open(srcPath, "r");
      if (f && !f.isDirectory()) {
        server.sendHeader("Content-Disposition", "attachment; filename=\"" + cleanLeafName(srcPath) + "\"");
        server.streamFile(f, "application/octet-stream");
        f.close();
        return;
      }
      if (f) f.close();
    }
  }
  server.send(404, "text/plain", "File not found");
}

inline void handleWebUploadDone() {
  server.send(lastUploadOk ? 200 : 400, "text/plain", lastUploadMsg);
}

inline void handleWebUploadData() {
  HTTPUpload& upload = server.upload();
  static File upFile;
  static String targetPath = "", cleanName = "";
  static bool uploadOk = false, wasReplaced = false, usePsramBuf = false;
  static size_t psramLen = 0;

  if (upload.status == UPLOAD_FILE_START) {
    uploadOk = wasReplaced = usePsramBuf = lastUploadOk = false;
    psramLen = 0; lastUploadMsg = "";
    String dir = server.hasArg("dir") ? server.arg("dir") : "/prg";
    if (!dir.startsWith("/prg") && dir != "/roms") dir = "/prg";
    cleanName = cleanLeafName(upload.filename);
    if (cleanName.length() == 0) { lastUploadMsg = "Empty filename"; statusBanner = "UPLOAD ERR: EMPTY NAME"; return; }
    targetPath = dir + "/" + cleanName;
    wasReplaced = LittleFS.exists(targetPath);
    if (drive2031.ensurePrgBuf()) { usePsramBuf = true; uploadOk = true; }
    else {
      beginSafeFlashOp();
      if (!LittleFS.exists(dir)) LittleFS.mkdir(dir);
      if (wasReplaced) LittleFS.remove(targetPath);
      upFile = LittleFS.open(targetPath, "w");
      endSafeFlashOp();
      if (!upFile) { lastUploadMsg = cleanName + ": Failed to open flash"; statusBanner = "FS OPEN FAIL"; }
      else uploadOk = true;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE && uploadOk) {
    if (usePsramBuf) {
      if (psramLen + upload.currentSize < Commodore2031::PRG_BUF_SIZE) {
        memcpy(drive2031.prgMemBuf + psramLen, upload.buf, upload.currentSize);
        psramLen += upload.currentSize;
      } else {
        beginSafeFlashOp();
        if (wasReplaced) LittleFS.remove(targetPath);
        upFile = LittleFS.open(targetPath, "w");
        if (upFile) { upFile.write(drive2031.prgMemBuf, psramLen); upFile.write(upload.buf, upload.currentSize); usePsramBuf = false; }
        else { uploadOk = false; lastUploadMsg = cleanName + ": Flash open fail"; }
        endSafeFlashOp();
      }
    } else if (upFile) {
      beginSafeFlashOp();
      if (upFile.write(upload.buf, upload.currentSize) != upload.currentSize) { uploadOk = false; lastUploadMsg = cleanName + ": Flash full"; }
      endSafeFlashOp();
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    beginSafeFlashOp();
    if (upFile) { upFile.flush(); upFile.close(); }
    if (uploadOk) {
      String upLower = targetPath; upLower.toLowerCase();
      bool wantConvert = server.hasArg("tap2prg") && server.arg("tap2prg") == "1";
      if (upLower.endsWith(".txt")) {
        String basicSrc = "";
        if (usePsramBuf) { drive2031.prgMemBuf[psramLen] = '\0'; basicSrc = String((char*)drive2031.prgMemBuf); }
        else { File tf = LittleFS.open(targetPath, "r"); if (tf) { basicSrc = tf.readString(); tf.close(); } LittleFS.remove(targetPath); }
        String baseName = cleanName.substring(0, cleanName.length() - 4);
        bool prgExisted = wasReplaced || LittleFS.exists(drive2031.activeDrive + "/" + baseName + ".prg");
        String tokErr = "";
        if (saveBasicTextAsPrg(baseName, basicSrc, &tokErr)) {
          lastUploadOk = true;
          lastUploadMsg = prgExisted ? ("FILE REPLACED: " + baseName + ".prg") : (cleanName + " -> Tokenized as " + baseName + ".prg");
          statusBanner = prgExisted ? ("FILE REPLACED: " + baseName + ".prg") : ("TOKENIZED: " + baseName + ".prg");
        } else { lastUploadOk = false; lastUploadMsg = cleanName + " -> " + tokErr; statusBanner = "TOKENIZE ERR: " + cleanName; }
      } else {
        if (usePsramBuf) {
          if (wasReplaced) LittleFS.remove(targetPath);
          File wf = LittleFS.open(targetPath, "w");
          if (!wf || wf.write(drive2031.prgMemBuf, psramLen) != psramLen) { if (wf) wf.close(); uploadOk = false; lastUploadMsg = cleanName + ": Flash write error"; }
          else { wf.flush(); wf.close(); }
        }
        if (uploadOk) {
          if (upLower.endsWith(".tap") && wantConvert && drive2031.ensurePrgBuf()) {
            String prgPath = targetPath.substring(0, targetPath.length() - 4) + ".prg";
            bool prgExisted = wasReplaced || LittleFS.exists(prgPath);
            TapDecodeStats st;
            if (saveTapAsPrgFile(targetPath, drive2031.prgMemBuf, Commodore2031::PRG_BUF_SIZE, prgPath, &st)) {
              LittleFS.remove(targetPath); lastUploadOk = true;
              lastUploadMsg = prgExisted ? ("FILE REPLACED: " + cleanLeafName(prgPath)) : (cleanName + " -> Converted to " + cleanLeafName(prgPath));
              statusBanner = lastUploadMsg;
              tapReportHtml = buildWebTapReport(true, cleanName, upload.totalSize, prgPath, st, "");
            } else {
              lastUploadOk = false; lastUploadMsg = cleanName + " -> TAP conversion failed";
              tapReportHtml = buildWebTapReport(false, cleanName, upload.totalSize, "", st, "No valid CBM ROM pilot/sync blocks found");
            }
          } else {
            lastUploadOk = true;
            lastUploadMsg = wasReplaced ? ("FILE REPLACED: " + targetPath) : (targetPath + " (" + String(upload.totalSize) + " B)");
            statusBanner = wasReplaced ? ("FILE REPLACED: " + cleanName) : ("UPLOADED: " + lastUploadMsg);
          }
        }
      }
    }
    endSafeFlashOp();
    if (menuActive) renderSystemMenu();
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    beginSafeFlashOp();
    if (upFile) upFile.close();
    if (!usePsramBuf && targetPath.length() > 0 && LittleFS.exists(targetPath)) LittleFS.remove(targetPath);
    endSafeFlashOp();
    lastUploadOk = false; lastUploadMsg = cleanName + ": Upload aborted"; statusBanner = "UPLOAD ABORTED";
    if (menuActive) renderSystemMenu();
  }
}

inline void handleWebTapToPrg() {
  if (server.hasArg("file")) {
    String src = server.arg("file");
    if ((src.startsWith("/prg/") || src.startsWith("/roms/")) && LittleFS.exists(src) && drive2031.ensurePrgBuf()) {
      beginSafeFlashOp();
      String prgPath = ""; TapDecodeStats st;
      if (saveTapAsPrgFile(src, drive2031.prgMemBuf, Commodore2031::PRG_BUF_SIZE, prgPath, &st)) statusBanner = "CONVERTED TO PRG: " + cleanLeafName(prgPath);
      else statusBanner = "TAP->PRG CONVERSION FAILED: " + src;
      endSafeFlashOp();
    }
  }
  sendAjaxOrRedirect();
}

inline void handleWebDelete() {
  beginSafeFlashOp();
  if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
    String p = server.arg("d64prg");
    p.toUpperCase();
    if (drive2031.d64ScratchPrg(p) > 0) statusBanner = "SCRATCHED FROM D64: " + p;
  } else if (server.hasArg("file")) {
    String path = server.arg("file");
    if ((path.startsWith("/prg/") || path.startsWith("/roms/")) && LittleFS.exists(path)) {
      if (path == drive2031.activeDrive) {
        drive2031.activeDrive = "/prg";
        drive2031.reset();
        saveMenuConfig();
      }
      if (LittleFS.remove(path) || LittleFS.rmdir(path)) {
        statusBanner = "DELETED: " + path;
      }
    }
  }
  endSafeFlashOp();
  if (menuActive) renderSystemMenu();
  sendAjaxOrRedirect();
}

inline void handleWebWifi() {
  if (server.hasArg("ssid")) {
    wifiModeSelect = 2;
    saveWifiConfig(server.arg("ssid"), server.arg("pass"));
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
    statusBanner = "CONNECTING TO " + wifiSsid + "...";
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

inline void handleWebRename() {
  beginSafeFlashOp();
  String toName = server.hasArg("to") ? cleanLeafName(server.arg("to")) : "";
  toName.replace(" ", "_");
  if (toName.length() > 0) {
    if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
      String oldP = server.arg("d64prg");
      oldP.toUpperCase();
      String newP = toName;
      newP.toUpperCase();
      if (drive2031.d64RenamePrg(oldP, newP)) statusBanner = "RENAMED IN D64: " + oldP + " -> " + newP;
      else statusBanner = "D64 RENAME FAILED";
    } else if (server.hasArg("file")) {
      String oldPath = server.arg("file");
      int sl = oldPath.lastIndexOf('/');
      if (sl > 0 && (oldPath.startsWith("/prg/") || oldPath.startsWith("/roms/")) && LittleFS.exists(oldPath)) {
        String newPath = oldPath.substring(0, sl + 1) + toName;
        if (!LittleFS.exists(newPath) && LittleFS.rename(oldPath, newPath)) {
          statusBanner = "RENAMED: " + cleanLeafName(oldPath) + " -> " + toName;
        } else statusBanner = "RENAME FAILED";
      }
    }
  }
  endSafeFlashOp();
  if (menuActive) renderSystemMenu();
  sendAjaxOrRedirect();
}

inline void handleWebMon() {
  if (server.hasArg("clear")) {
    lastMonOutput = "Type ? for Supermon commands...";
    server.send(200, "text/plain", lastMonOutput);
    return;
  }
  String cmd = server.hasArg("cmd") ? server.arg("cmd") : "";
  cmd.trim();
  if (cmd.length() > 0) {
    String output = supermon.executeWebCommand(cmd);
    char statusLine[96];
    if (cpu6809Active) {
      snprintf(statusLine, sizeof(statusLine), "[6809|%s] PC=%04X CC=%02X A=%02X B=%02X DP=%02X X=%04X Y=%04X U=%04X S=%04X",
               emuPaused ? "PAUSED" : "RUN", cpu6809.PC, cpu6809.CC, cpu6809.A, cpu6809.B,
               cpu6809.DP, cpu6809.X, cpu6809.Y, cpu6809.U, cpu6809.S);
    } else {
      snprintf(statusLine, sizeof(statusLine), "[6502|%s] PC=%04X SR=%02X AC=%02X XR=%02X YR=%02X SP=%02X",
               emuPaused ? "PAUSED" : "RUN", cpu.PC, cpu.P, cpu.A, cpu.X, cpu.Y, cpu.SP);
    }
    String combined = "> " + cmd + "\n" + output + "\n\n" + statusLine;
    String htmlSafe = combined;
    htmlSafe.replace("&", "&amp;");
    htmlSafe.replace("<", "&lt;");
    htmlSafe.replace(">", "&gt;");
    lastMonOutput = htmlSafe;
    server.send(200, "text/plain", combined);
  } else {
    server.send(400, "text/plain", "Empty command");
  }
}

inline void handleWebClearBasic() {
  basicViewHtml = "";
  sendAjaxOrRedirect();
}

inline void handleWebRun() {
  String target = "";
  if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
    target = "D64:" + server.arg("d64prg");
  } else if (server.hasArg("file")) {
    String path = server.arg("file");
    if (path.startsWith("/prg/") && LittleFS.exists(path)) target = path;
  }

  if (target.length() > 0) {
    if (menuActive) {
      for (int r = 0; r < 10; r++) kbdMatrix[r] = 0xFF;
      menuActive = false;
      emuPaused = false;
      fullRedrawNeeded = true;
      screenDirty = true;
    }
    if (!petBooted) {
      pendingAutoRun = true;
      statusBanner = "QUEUED RUN: " + target;
    } else if (injectAndRunPRG(target.c_str())) {
      statusBanner = "RUNNING ON PET: " + target;
    } else {
      statusBanner = "RUN FAILED: " + target;
    }
  }
  sendAjaxOrRedirect();
}

inline void handleWebViewBasic() {
  if (!drive2031.ensurePrgBuf()) {
    server.send(500, "text/plain", "Out of PSRAM memory");
    return;
  }

  String title = "";
  size_t prgLen = 0;
  bool ok = false;

  if (server.hasArg("d64prg") && drive2031.isD64Mounted()) {
    title = server.arg("d64prg");
    if (drive2031.d64ReadPrg(title, true) && drive2031.prgMemLen > 0) {
      prgLen = drive2031.prgMemLen;
      drive2031.isMemPrg = false;
      ok = true;
    }
  } else if (server.hasArg("file")) {
    String path = server.arg("file");
    if ((path.startsWith("/prg/") || path.startsWith("/roms/")) && LittleFS.exists(path)) {
      title = cleanLeafName(path);
      beginSafeFlashOp();
      File f = LittleFS.open(path, "r");
      if (f && !f.isDirectory()) {
        prgLen = f.read(drive2031.prgMemBuf, Commodore2031::PRG_BUF_SIZE);
        f.close();
        ok = (prgLen > 0);
      } else if (f) f.close();
      endSafeFlashOp();
    }
  }

  if (ok) {
    String listing = detokenizeBasicPrg(drive2031.prgMemBuf, prgLen);
    listing.replace("&", "&amp;");
    listing.replace("<", "&lt;");
    listing.replace(">", "&gt;");

    basicViewHtml = "<div style='background:#001a22;border:2px solid #55ffff;padding:10px;margin-bottom:14px'>";
    basicViewHtml += "<div style='display:flex;justify-content:space-between;align-items:center'>";
    basicViewHtml += "<b style='color:#55ffff'>BASIC LISTING: " + title + " (" + String(prgLen) + " B)</b>";
    basicViewHtml += "<a style='color:#ffff55' href='/clear_basic'>[CLOSE]</a></div>";
    basicViewHtml += "<pre style='color:#ccffcc;margin:8px 0 0 0;max-height:280px;overflow-y:auto;white-space:pre-wrap'>" + listing + "</pre></div>";
  } else {
    statusBanner = "UNABLE TO READ PROGRAM";
  }

  server.sendHeader("Location", "/");
  server.send(303);
}

inline void handleWebClearScreen() {
  screenViewHtml = "";
  sendAjaxOrRedirect();
}

inline void handleWebScreenTxt() {
  int cols = is80ColMode ? 80 : 40;
  uint16_t crtcStart = ((crtcRegs[12] & 0x03) << 8) | crtcRegs[13];
  if (is80ColMode) crtcStart <<= 1;

  String txt = "";
  txt.reserve(cols * 25 + 64);

  for (int r = 0; r < 25; r++) {
    String rowStr = "";
    for (int c = 0; c < cols; c++) {
      uint8_t sc = vram[(crtcStart + r * cols + c) & 0x07FF] & 0x7F;
      char ch = ' ';
      if (sc == 0x00) ch = '@';
      else if (sc >= 0x01 && sc <= 0x1A) ch = (char)('A' + (sc - 1));
      else if (sc == 0x1B) ch = '[';
      else if (sc == 0x1C) ch = '\\';
      else if (sc == 0x1D) ch = ']';
      else if (sc == 0x1E) ch = '^';
      else if (sc == 0x1F) ch = '_';
      else if (sc >= 0x20 && sc <= 0x3F) ch = (char)sc;
      else if (sc >= 0x41 && sc <= 0x5A) ch = (char)('a' + (sc - 0x41));
      else ch = '#';
      rowStr += ch;
    }
    while (rowStr.endsWith(" ")) rowStr.remove(rowStr.length() - 1);
    txt += rowStr + "\n";
  }

  txt.replace("&", "&amp;");
  txt.replace("<", "&lt;");
  txt.replace(">", "&gt;");

  screenViewHtml = "<div style='background:#001a22;border:2px solid #55ff55;padding:10px;margin-bottom:14px'>";
  screenViewHtml += "<div style='display:flex;justify-content:space-between;align-items:center'>";
  screenViewHtml += "<b style='color:#55ff55'>LIVE PET SCREEN TEXT (" + String(cols) + "x25)</b>";
  screenViewHtml += "<a style='color:#ffff55' href='/clear_screen'>[CLOSE]</a></div>";
  screenViewHtml += "<pre style='font-family:Consolas,Monaco,\"Courier New\",monospace;color:#ccffcc;background:#000d1a;padding:8px;margin:8px 0 0 0;overflow-x:auto'>" + txt + "</pre></div>";

  server.sendHeader("Location", "/");
  server.send(303);
}

inline void handleWebScreenBmp() {
  if (!frameBuffer) {
    server.send(500, "text/plain", "Framebuffer unavailable");
    return;
  }

  const uint32_t w = 640;
  const uint32_t h = 400;
  const uint32_t rowBytes = w * 3;
  const uint32_t imgSize = rowBytes * h;
  const uint32_t fileSize = 54 + imgSize;

  uint8_t bmpHdr[54] = { 0 };
  bmpHdr[0] = 'B'; bmpHdr[1] = 'M';
  bmpHdr[2] = fileSize & 0xFF; bmpHdr[3] = (fileSize >> 8) & 0xFF;
  bmpHdr[4] = (fileSize >> 16) & 0xFF; bmpHdr[5] = (fileSize >> 24) & 0xFF;
  bmpHdr[10] = 54;
  bmpHdr[14] = 40;
  bmpHdr[18] = w & 0xFF; bmpHdr[19] = (w >> 8) & 0xFF;
  bmpHdr[22] = h & 0xFF; bmpHdr[23] = (h >> 8) & 0xFF;
  bmpHdr[26] = 1;
  bmpHdr[28] = 24;
  bmpHdr[34] = imgSize & 0xFF; bmpHdr[35] = (imgSize >> 8) & 0xFF;
  bmpHdr[36] = (imgSize >> 16) & 0xFF; bmpHdr[37] = (imgSize >> 24) & 0xFF;

  server.sendHeader("Content-Disposition", "attachment; filename=\"pet_screen.bmp\"");
  server.setContentLength(fileSize);
  server.send(200, "image/bmp", "");

  WiFiClient client = server.client();
  client.write(bmpHdr, 54);

  uint8_t rowBuf[640 * 3];
  for (int y = (int)h - 1; y >= 0; y--) {
    const uint16_t* srcRow = &frameBuffer[y * w];
    for (uint32_t x = 0; x < w; x++) {
      uint16_t px = srcRow[x];
      uint8_t r2 = ((px & 0x8000) ? 2 : 0) | ((px & 0x4000) ? 1 : 0);
      uint8_t g2 = ((px & 0x0400) ? 2 : 0) | ((px & 0x0200) ? 1 : 0);
      uint8_t b2 = ((px & 0x0010) ? 2 : 0) | ((px & 0x0008) ? 1 : 0);
      rowBuf[x * 3 + 0] = (uint8_t)(b2 * 85);
      rowBuf[x * 3 + 1] = (uint8_t)(g2 * 85);
      rowBuf[x * 3 + 2] = (uint8_t)(r2 * 85);
    }
    client.write(rowBuf, rowBytes);
  }
}

inline void setupWebRoutes() {
  server.on("/", HTTP_GET, handleWebRoot);
  server.on("/tree", HTTP_GET, handleWebTree);
  server.on("/mount", HTTP_ANY, handleWebMount);
  server.on("/mkdir", HTTP_POST, handleWebMkdir);
  server.on("/newd64", HTTP_POST, handleWebNewD64);
  server.on("/download", HTTP_GET, handleWebDownload);
  server.on("/copy", HTTP_GET, handleWebDownload);
  server.on("/upload", HTTP_POST, handleWebUploadDone, handleWebUploadData);
  server.on("/delete", HTTP_GET, handleWebDelete);
  server.on("/wifi", HTTP_POST, handleWebWifi);
  server.on("/tap2prg", HTTP_GET, handleWebTapToPrg);
  server.on("/clear_report", HTTP_GET, handleWebClearReport);
  server.on("/rename", HTTP_GET, handleWebRename);
  server.on("/mon", HTTP_GET, handleWebMon);
  server.on("/run", HTTP_GET, handleWebRun);
  server.on("/viewbasic", HTTP_GET, handleWebViewBasic);
  server.on("/clear_basic", HTTP_GET, handleWebClearBasic);
  server.on("/screen_txt", HTTP_GET, handleWebScreenTxt);
  server.on("/screen.bmp", HTTP_GET, handleWebScreenBmp);
  server.on("/clear_screen", HTTP_GET, handleWebClearScreen);  
}
