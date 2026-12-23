// Linklemo cam flashing jig: ESP32 drives CEN and talks to the BK7252 UART bootROM itself.
//
// Batch mode (default): reset the cam through its shell, link once, write all sectors, read
// them back and compare. No checksum request after a write, because the bootloader resets
// itself about 20 ms after one. With batch off, the sequence per sector copies what bk7231tools did in all our good
// flashes: link @115200 -> set baud -> CRC(0..256) bootloader check -> link check ->
// erase 4K -> write 4K -> CRC verify -> link check. Flash addresses are sent with the
// +0x200000 offset (2 MB mirror, bypasses the bootloader protection), like bk7231tools.
//
// Control: serial only (USB, 921600). Type `help`. jig.py on the PC uploads sectors and
// runs things. BOOT button = flash every stored sector.
//
// Wiring (defaults, change with `set` + `save`):
//   GPIO25 -> cam C (CEN)  open drain, only ever pulls low
//   GPIO16 (RX2) <- cam TX, GPIO17 (TX2) -> cam RX, GND <-> cam B-

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>

// ---------------------------------------------------------------- config
struct Cfg {
  uint32_t magic;
  int8_t cen_pin, rx_pin, tx_pin, led_pin, btn_pin;
  uint16_t tap_ms;       // CEN held low per tap
  uint16_t window_ms;    // link-check blast after each release
  uint8_t max_taps;      // taps per connect before giving up
  uint8_t attempts;      // connects per sector
  uint32_t baud;         // bootROM baud after link (115200 = no switch)
  uint32_t offset;       // added to flash addresses sent to the bootROM
  uint8_t boot_check;    // check bootloader CRC = BK7252 0.1.3 after link
  uint8_t skip_same;     // skip sectors whose chip CRC already matches
  uint8_t reboot_after;  // one CEN tap after a run so the cam boots the new firmware
  uint32_t msh_baud;     // RT-Thread console baud for term / sh
  uint8_t term_pace_ms;  // gap after each byte typed into the cam (msh drops fast input)
  uint8_t reset_mode;    // 0 = CEN tap, 1 = type `reboot` into msh, 2 = both
  uint8_t chase;         // after a write, catch the chip's own reset instead of resetting it
  uint8_t batch;         // all sectors in one link, verify by read-back
};
static const uint32_t CFG_MAGIC = 0x4A494735;  // "JIG5"
static Cfg cfg;

static void cfgDefaults() {
  cfg = Cfg{CFG_MAGIC, 25, 16, 17, 2, 0, 200, 1500, 6, 8, 921600, 0x200000, 1, 1, 1, 115200, 2, 1, 0, 1};
}

struct CfgKey { const char *name; void *p; uint8_t size; bool is_signed; const char *help; };
static const CfgKey KEYS[] = {
  {"cen_pin", &cfg.cen_pin, 1, true, "GPIO to cam CEN (open drain)"},
  {"rx_pin", &cfg.rx_pin, 1, true, "GPIO from cam TX"},
  {"tx_pin", &cfg.tx_pin, 1, true, "GPIO to cam RX"},
  {"led_pin", &cfg.led_pin, 1, true, "status LED, -1 = none"},
  {"btn_pin", &cfg.btn_pin, 1, true, "start button to GND, -1 = none"},
  {"tap_ms", &cfg.tap_ms, 2, false, "CEN low time per tap"},
  {"window_ms", &cfg.window_ms, 2, false, "link listen time after each tap"},
  {"max_taps", &cfg.max_taps, 1, false, "taps per connect"},
  {"attempts", &cfg.attempts, 1, false, "connects per sector"},
  {"baud", &cfg.baud, 4, false, "bootROM baud after link"},
  {"offset", &cfg.offset, 4, false, "address offset sent to bootROM"},
  {"boot_check", &cfg.boot_check, 1, false, "1 = refuse unless bootloader is BK7252 0.1.3"},
  {"skip_same", &cfg.skip_same, 1, false, "1 = skip sectors already matching"},
  {"reboot_after", &cfg.reboot_after, 1, false, "1 = CEN tap at the end to boot the cam"},
  {"msh_baud", &cfg.msh_baud, 4, false, "RT-Thread console baud (term / sh)"},
  {"term_pace_ms", &cfg.term_pace_ms, 1, false, "gap after each byte sent in term"},
  {"batch", &cfg.batch, 1, false, "1 = all sectors in one link, read-back verify"},
  {"chase", &cfg.chase, 1, false, "1 = after a write, catch the chip's self-reset (no CEN/msh)"},
  {"reset_mode", &cfg.reset_mode, 1, false, "0 = CEN tap, 1 = msh reboot (no CEN), 2 = both"},
};

static long cfgGet(const CfgKey &k) {
  switch (k.size) {
    case 1: return k.is_signed ? (long)*(int8_t *)k.p : (long)*(uint8_t *)k.p;
    case 2: return *(uint16_t *)k.p;
    default: return (long)*(uint32_t *)k.p;
  }
}
static void cfgSet(const CfgKey &k, long v) {
  switch (k.size) {
    case 1: if (k.is_signed) *(int8_t *)k.p = v; else *(uint8_t *)k.p = v; break;
    case 2: *(uint16_t *)k.p = v; break;
    default: *(uint32_t *)k.p = v; break;
  }
}

// ---------------------------------------------------------------- hardware
static HardwareSerial &cam = Serial2;
static Preferences prefs;
static const uint32_t LINK_BAUD = 115200;
static const uint32_t BOOT_CRC_BK7252_013 = 0x39F9B50C;

static void ledSet(bool on) { if (cfg.led_pin >= 0) digitalWrite(cfg.led_pin, on); }
static void cenRelease() { digitalWrite(cfg.cen_pin, HIGH); }  // open drain: high = let go
static void cenLow() { digitalWrite(cfg.cen_pin, LOW); }

static int8_t pinsCen = -1, pinsRx = -1, pinsTx = -1;
static void applyPins() {
  if (pinsCen >= 0 && pinsCen != cfg.cen_pin) pinMode(pinsCen, INPUT);
  digitalWrite(cfg.cen_pin, HIGH);
  pinMode(cfg.cen_pin, OUTPUT_OPEN_DRAIN);
  digitalWrite(cfg.cen_pin, HIGH);
  pinsCen = cfg.cen_pin;
  if (cfg.led_pin >= 0) { pinMode(cfg.led_pin, OUTPUT); ledSet(false); }
  if (cfg.btn_pin >= 0) pinMode(cfg.btn_pin, INPUT_PULLUP);
  if (pinsRx != cfg.rx_pin || pinsTx != cfg.tx_pin) {
    cam.end();
    cam.setRxBufferSize(8192);
    cam.begin(LINK_BAUD, SERIAL_8N1, cfg.rx_pin, cfg.tx_pin);
    pinsRx = cfg.rx_pin; pinsTx = cfg.tx_pin;
  }
}

// ---------------------------------------------------------------- helpers
static uint32_t crc32buf(const uint8_t *d, size_t n, uint32_t crc = 0) {  // = Python binascii.crc32
  crc = ~crc;
  while (n--) {
    crc ^= *d++;
    for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
  }
  return ~crc;
}
static void le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool addrAllowed(uint32_t a, const char **why) {
  if (a & 0xFFF) { *why = "not 4K aligned"; return false; }
  if (a < 0x2D000) { *why = "bootloader area (< 0x2D000)"; return false; }
  if (a >= 0x1E3000 && a < 0x1F6000) { *why = "config / Wi-Fi / identity area"; return false; }
  if (a + 0x1000 > 0x200000) { *why = "past the 2 MB flash"; return false; }
  return true;
}

static bool abortRequested() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'x' || c == 'X' || c == 27) return true;
  }
  return false;
}

static void drainCam() { while (cam.available()) cam.read(); }

// ---------------------------------------------------------------- bootROM protocol
static uint8_t txbuf[4 + 4096];
static uint8_t rxbuf[1 + 4 + 4096];
static uint8_t secbuf[4096];

static void bkSend(uint8_t code, const uint8_t *data, size_t n, bool isLong) {
  uint8_t h[8] = {0x01, 0xE0, 0xFC};
  size_t hl = 3, size = n + 1;
  if (isLong || size >= 0xFF) { h[hl++] = 0xFF; h[hl++] = 0xF4; h[hl++] = size; h[hl++] = size >> 8; }
  else h[hl++] = size;
  h[hl++] = code;
  cam.write(h, hl);
  if (n) cam.write(data, n);
  cam.flush();  // wait until really on the wire (matters before a baud switch)
}

static int rb(uint32_t until) {
  while ((int32_t)(millis() - until) < 0) {
    int c = cam.read();
    if (c >= 0) return c;
  }
  return -1;
}

// Wait for a response with the given code. Returns payload length, -1 timeout.
static int bkResp(uint8_t code, bool isLong, uint8_t *out, int maxLen, uint32_t tmo) {
  uint32_t until = millis() + tmo;
  for (;;) {
    int c, prev = -1;
    for (;;) {  // 04 0e
      if ((c = rb(until)) < 0) return -1;
      if (prev == 0x04 && c == 0x0E) break;
      prev = c;
    }
    int size = rb(until);
    if (size < 0) return -1;
    if (isLong != (size == 0xFF)) continue;
    if (rb(until) != 0x01 || rb(until) != 0xE0 || rb(until) != 0xFC) continue;
    int len, rcode;
    if (isLong) {
      if (rb(until) != 0xF4) continue;
      int lo = rb(until), hi = rb(until);
      rcode = rb(until);
      if (lo < 0 || hi < 0 || rcode < 0) return -1;
      len = (lo | hi << 8) - 1;
    } else {
      if ((rcode = rb(until)) < 0) return -1;
      len = size - 4;
    }
    if (len < 0) continue;
    if (rcode != code || len > maxLen) {
      for (int i = 0; i < len; i++) if (rb(until) < 0) return -1;
      continue;
    }
    for (int i = 0; i < len; i++) {
      if ((c = rb(until)) < 0) return -1;
      out[i] = c;
    }
    return len;
  }
}

static bool bkLinkCheck(uint32_t tmo) {
  drainCam();
  bkSend(0x00, nullptr, 0, false);
  uint8_t r[4];
  return bkResp(0x01, false, r, sizeof r, tmo) == 1 && r[0] == 0;
}

static bool bkRelink() {  // after a CRC the BK7252 locks flash until the next link check
  for (int i = 0; i < 20; i++) if (bkLinkCheck(50)) return true;
  return false;
}

static bool bkSetBaud(uint32_t b) {
  uint8_t d[5];
  le32(d, b); d[4] = 20;
  drainCam();
  bkSend(0x0F, d, 5, false);
  delay(10);
  cam.updateBaudRate(b);
  uint8_t r[8];
  return bkResp(0x0F, false, r, sizeof r, 1000) >= 5 && memcmp(r, d, 5) == 0;
}

static bool bkCrc(uint32_t start, uint32_t end, uint32_t *crc) {  // end exclusive
  uint8_t d[8];
  le32(d, start); le32(d + 4, end);
  drainCam();
  bkSend(0x10, d, 8, false);
  uint8_t r[8];
  if (bkResp(0x10, false, r, sizeof r, 2000) != 4) return false;
  *crc = rd32(r) ^ 0xFFFFFFFF;
  return true;
}

static bool bkErase4k(uint32_t a) {
  uint8_t d[5] = {0x20};
  le32(d + 1, a);
  drainCam();
  bkSend(0x0F, d, 5, true);
  uint8_t r[16];
  return bkResp(0x0F, true, r, sizeof r, 3000) >= 6 && memcmp(r + 1, d, 5) == 0;
}

static bool bkWrite4k(uint32_t a, const uint8_t *data) {
  le32(txbuf, a);
  memcpy(txbuf + 4, data, 4096);
  drainCam();
  bkSend(0x07, txbuf, sizeof txbuf, true);
  uint8_t r[8];
  return bkResp(0x07, true, r, sizeof r, 3000) >= 5 && r[0] == 0 && rd32(r + 1) == a;
}

static bool bkRead4k(uint32_t a, uint8_t *out) {
  uint8_t d[4];
  le32(d, a);
  drainCam();
  bkSend(0x09, d, 4, true);
  if (bkResp(0x09, true, rxbuf, sizeof rxbuf, 3000) != (int)sizeof rxbuf) return false;
  if (rxbuf[0] != 0 || rd32(rxbuf + 1) != a) return false;
  memcpy(out, rxbuf + 5, 4096);
  return true;
}

// Reset the cam the configured way. Ends at LINK_BAUD, ready to blast link checks.
static void resetCam() {
  if (cfg.reset_mode != 1) { cenLow(); delay(cfg.tap_ms); cenRelease(); }
  if (cfg.reset_mode != 0) {
    // chip may still sit in the bootloader from an earlier link: its own reboot command first
    static const uint8_t BL_REBOOT[6] = {0x01, 0xE0, 0xFC, 0x02, 0x0E, 0xA5};
    cam.updateBaudRate(cfg.baud);  // in case it was left at the fast flashing baud
    cam.write(BL_REBOOT, sizeof BL_REBOOT);
    cam.flush();
    cam.updateBaudRate(LINK_BAUD);
    cam.write(BL_REBOOT, sizeof BL_REBOOT);
    cam.flush();
    // then the app shell, the sh.py way (CR, leading space, paced)
    if (cfg.msh_baud != LINK_BAUD) cam.updateBaudRate(cfg.msh_baud);
    cam.write('\r'); cam.flush(); delay(100);
    for (const char *p = " reboot"; *p; p++) { cam.write((uint8_t)*p); cam.flush(); delay(50); }
    cam.write('\r'); cam.flush();
    if (cfg.msh_baud != LINK_BAUD) cam.updateBaudRate(LINK_BAUD);
  }
}

// Tap CEN and catch the bootROM. 1 = linked and ready, 0 = no link, -1 = stop (wrong chip / abort).
// Blast link checks back to back for up to ms, look for 04 0e ?? 01 e0 fc 01 00.
static bool blastLink(uint32_t ms, uint32_t *took) {
  static const uint8_t PKT[5] = {0x01, 0xE0, 0xFC, 0x01, 0x00};
  uint32_t t0 = millis();
  uint8_t w[8] = {0};
  while (millis() - t0 < ms) {
    if (cam.availableForWrite() >= (int)sizeof PKT) cam.write(PKT, sizeof PKT);
    while (cam.available()) {
      memmove(w, w + 1, 7);
      w[7] = cam.read();
      if (w[0] == 0x04 && w[1] == 0x0E && w[3] == 0x01 && w[4] == 0xE0 && w[5] == 0xFC &&
          w[6] == 0x01 && w[7] == 0x00) { *took = millis() - t0; return true; }
    }
  }
  return false;
}

// After the first answer: resync, switch baud, check the bootloader. 1 ok, 0 retry, -1 stop.
static int finishLink() {
  delay(30);  // let our queued link checks drain out
  drainCam();
  if (!bkRelink()) { Serial.println("  link lost right after linking"); return 0; }
  if (cfg.baud != LINK_BAUD && !bkSetBaud(cfg.baud)) { Serial.printf("  baud switch to %lu failed\n", (unsigned long)cfg.baud); return 0; }
  if (cfg.boot_check) {
    uint32_t crc;
    if (!bkCrc(0, 256, &crc)) { Serial.println("  bootloader CRC read failed"); return 0; }
    if (crc != BOOT_CRC_BK7252_013) {
      Serial.printf("STOP: bootloader CRC %08lX is not BK7252 0.1.3 (%08lX). Wrong chip? set boot_check 0 to override\n",
                    (unsigned long)crc, (unsigned long)BOOT_CRC_BK7252_013);
      return -1;
    }
    if (!bkRelink()) { Serial.println("  link lost after bootloader check"); return 0; }
  }
  return 1;
}

// Set after a write: the chip resets itself shortly after, and its bootloader comes back up.
static bool chasePending = false;

// Catch the bootROM. 1 = linked and ready, 0 = no link, -1 = stop (wrong chip / abort).
static int bkConnect() {
  uint32_t took;
  if (cfg.chase && chasePending) {
    chasePending = false;
    // still in the old session: wait until it stops answering (= the self-reset), then catch the new boot
    uint32_t t0 = millis();
    cam.updateBaudRate(cfg.baud);
    while (millis() - t0 < 2000 && bkLinkCheck(15)) {}
    uint32_t gone = millis() - t0;
    cam.updateBaudRate(LINK_BAUD);
    drainCam();
    if (blastLink(cfg.window_ms, &took)) {
      Serial.printf("  caught the self-reset: old link gone after %lu ms, new link %lu ms later\n", (unsigned long)gone, (unsigned long)took);
      int r = finishLink();
      if (r) return r;
    } else Serial.printf("  self-reset not caught (old link gone after %lu ms), resetting\n", (unsigned long)gone);
  }
  for (int tap = 1; tap <= cfg.max_taps; tap++) {
    if (abortRequested()) { Serial.println("aborted"); return -1; }
    cam.updateBaudRate(LINK_BAUD);
    drainCam();
    ledSet(true);
    resetCam();
    ledSet(false);
    if (!blastLink(cfg.window_ms, &took)) { Serial.printf("  tap %d: no answer\n", tap); continue; }
    Serial.printf("  tap %d: linked %lu ms after release\n", tap, (unsigned long)took);
    int r = finishLink();
    if (r) return r;
  }
  Serial.printf("  no link after %d taps\n", cfg.max_taps);
  return 0;
}

// ---------------------------------------------------------------- sector store
static String secPath(uint32_t a) { char p[24]; snprintf(p, sizeof p, "/s/%06lx.bin", (unsigned long)a); return p; }

static bool loadSector(uint32_t a, uint8_t *buf) {
  File f = LittleFS.open(secPath(a), "r");
  if (!f) return false;
  bool ok = f.size() == 4096 && f.read(buf, 4096) == 4096;
  f.close();
  return ok;
}

static int listSectors(uint32_t *out, int max) {
  int n = 0;
  File dir = LittleFS.open("/s");
  if (!dir) return 0;
  for (File f = dir.openNextFile(); f && n < max; f = dir.openNextFile()) {
    uint32_t a = strtoul(f.name(), nullptr, 16);
    const char *why;
    if (f.size() == 4096 && addrAllowed(a, &why)) out[n++] = a;
  }
  for (int i = 1; i < n; i++)  // sort
    for (int j = i; j > 0 && out[j - 1] > out[j]; j--) { uint32_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return n;
}

// ---------------------------------------------------------------- jobs
// 1 = written or already up to date, 0 = failed (retry), -1 = stop
static int flashSector(uint32_t a, const uint8_t *data) {
  uint32_t want = crc32buf(data, 4096), got, fa = a + cfg.offset;
  bool empty = true;
  for (int i = 0; i < 4096 && empty; i++) empty = data[i] == 0xFF;
  int c = bkConnect();
  if (c <= 0) return c;
  if (cfg.skip_same) {
    if (bkCrc(fa, fa + 4096, &got) && got == want) { Serial.printf("  0x%06lX already up to date\n", (unsigned long)a); bkRelink(); return 1; }
    if (!bkRelink()) { Serial.println("  link lost after compare"); return 0; }
  }
  ledSet(true);
  bool ok = bkErase4k(fa);
  if (!ok) Serial.println("  erase failed");
  if (ok && !empty && !(ok = bkWrite4k(fa, data))) Serial.println("  write failed");
  if (ok && !(ok = bkCrc(fa, fa + 4096, &got) && got == want)) Serial.printf("  verify failed (chip %08lX, want %08lX)\n", (unsigned long)got, (unsigned long)want);
  ledSet(false);
  if (ok) { bkRelink(); chasePending = true; }
  return ok ? 1 : 0;
}

static void endRun() {
  cam.updateBaudRate(LINK_BAUD);
  if (cfg.reboot_after) { resetCam(); Serial.println("cam reset, booting"); }
}

// Leave the bootloader: its own reboot command (no answer), at the current baud.
static void bkReboot() {
  static const uint8_t R[6] = {0x01, 0xE0, 0xFC, 0x02, 0x0E, 0xA5};
  cam.write(R, sizeof R);
  cam.flush();
  delay(5);
  cam.updateBaudRate(LINK_BAUD);
}

// Batch: one link writes every sector back to back, then reads each back and compares
// byte for byte (no CRC: a CRC after a write makes this bootloader reset ~20 ms later).
// Sectors missing or different get another round on a fresh link.
static uint8_t rbbuf[4096];
static void runFlashBatch(uint32_t *addrs, int n) {
  static bool good[512];
  for (int i = 0; i < n; i++) {
    good[i] = false;
    if (!loadSector(addrs[i], secbuf)) { Serial.printf("ERR no stored sector 0x%06lX\n", (unsigned long)addrs[i]); Serial.println("DONE flash"); return; }
  }
  Serial.printf("plan: %d sectors, batch mode\n", n);
  int left = n;
  bool stop = false;
  for (int round = 1; round <= cfg.attempts && left && !stop; round++) {
    Serial.printf("round %d: %d sectors to go\n", round, left);
    int c = bkConnect();
    if (c < 0) { stop = true; break; }
    if (c == 0) continue;
    static bool tried[512];
    uint32_t t0 = millis();
    int wrote = 0;
    ledSet(true);
    for (int i = 0; i < n; i++) {
      tried[i] = false;
      if (good[i]) continue;
      uint32_t fa = addrs[i] + cfg.offset;
      loadSector(addrs[i], secbuf);
      bool empty = true;
      for (int k = 0; k < 4096 && empty; k++) empty = secbuf[k] == 0xFF;
      tried[i] = true;
      if (!bkErase4k(fa) || (!empty && !bkWrite4k(fa, secbuf))) {
        Serial.printf("  link lost at 0x%06lX after %d writes\n", (unsigned long)addrs[i], wrote);
        break;
      }
      wrote++;
    }
    Serial.printf("  wrote %d sectors in %lu ms\n", wrote, (unsigned long)(millis() - t0));
    t0 = millis();
    int match = 0, checked = 0;
    for (int i = 0; i < n; i++) {
      if (!tried[i]) continue;
      if (!bkRead4k(addrs[i] + cfg.offset, rbbuf)) { Serial.printf("  read-back failed at 0x%06lX\n", (unsigned long)addrs[i]); break; }
      checked++;
      loadSector(addrs[i], secbuf);
      if (memcmp(secbuf, rbbuf, 4096) == 0) { good[i] = true; left--; match++; }
      else Serial.printf("  0x%06lX DIFFERS after write\n", (unsigned long)addrs[i]);
    }
    ledSet(false);
    Serial.printf("  read back %d, %d match (%lu ms), %d left\n", checked, match, (unsigned long)(millis() - t0), left);
    bkReboot();
    Serial.println("  sent bootloader reboot");
    if (left) delay(3000);  // let the app come up so msh reboot can work for the next round
  }
  if (left) {
    Serial.print("STOPPED. Not written:");
    for (int i = 0; i < n; i++) if (!good[i]) Serial.printf(" 0x%06lX", (unsigned long)addrs[i]);
    Serial.println("\nA half-flashed set is not a brick, the bootloader is separate: just run it again.");
  } else Serial.printf("ALL %d SECTORS WRITTEN + VERIFIED (byte compare)\n", n);
  Serial.println("DONE flash");
}

static void runFlash(uint32_t *addrs, int n) {
  if (n && cfg.batch) { runFlashBatch(addrs, n); return; }
  if (!n) { Serial.println("ERR nothing to flash (put sectors first)"); return; }
  Serial.printf("plan: %d sectors\n", n);
  int done = 0;
  bool stopped = false;
  for (int i = 0; i < n && !stopped; i++) {
    uint32_t a = addrs[i];
    if (!loadSector(a, secbuf)) { Serial.printf("ERR no stored sector 0x%06lX\n", (unsigned long)a); stopped = true; break; }
    int r = 0;
    for (int at = 1; at <= cfg.attempts && r == 0; at++) {
      Serial.printf("0x%06lX attempt %d\n", (unsigned long)a, at);
      r = flashSector(a, secbuf);
    }
    if (r == 1) { done++; Serial.printf("OK 0x%06lX (%d/%d)\n", (unsigned long)a, done, n); }
    else stopped = true;
  }
  if (stopped) {
    Serial.print("STOPPED. Not written:");
    for (int i = done; i < n; i++) Serial.printf(" 0x%06lX", (unsigned long)addrs[i]);
    Serial.println();
    Serial.println("A half-flashed set is not a brick, the bootROM is separate: just run it again.");
    for (int i = 0; i < 6; i++) { ledSet(i & 1); delay(150); }
  } else {
    Serial.printf("ALL %d SECTORS WRITTEN + VERIFIED\n", done);
    endRun();
  }
  ledSet(false);
  Serial.println("DONE flash");
}

static void pumpCam();

// Watch what the chip does: link check at flash baud and at 115200 every 500 ms, print anything else as text.
static void runWatch(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    cam.updateBaudRate(cfg.baud);
    bool fast = bkLinkCheck(60);
    cam.updateBaudRate(LINK_BAUD);
    bool slow = bkLinkCheck(60);
    Serial.printf("[t=%5lu ms] link @%lu: %s, @115200: %s\n", (unsigned long)(millis() - t0),
                  (unsigned long)cfg.baud, fast ? "YES" : "no", slow ? "YES" : "no");
    uint32_t t1 = millis();
    while (millis() - t1 < 380) pumpCam();
  }
  Serial.println();
}

// Test: several sectors in ONE link, no CRC in between (the CRC lock is a suspect), verify at the end.
static void runBurst(uint32_t *addrs, int n) {
  if (bkConnect() <= 0) { Serial.println("DONE burst (no link)"); return; }
  uint32_t t0 = millis();
  int written = 0;
  for (int i = 0; i < n; i++) {
    uint32_t fa = addrs[i] + cfg.offset;
    if (!loadSector(addrs[i], secbuf)) { Serial.printf("  no stored 0x%06lX\n", (unsigned long)addrs[i]); break; }
    bool e = bkErase4k(fa);
    uint32_t te = millis() - t0;
    bool w = e && bkWrite4k(fa, secbuf);
    Serial.printf("  0x%06lX erase %s @%lu ms, write %s @%lu ms\n", (unsigned long)addrs[i], e ? "ok" : "FAIL",
                  (unsigned long)te, w ? "ok" : "FAIL", (unsigned long)(millis() - t0));
    if (!w) break;
    written++;
  }
  Serial.printf("  link check after %d writes: %s\n", written, bkRelink() ? "answers" : "NO answer");
  for (int i = 0; i < written; i++) {
    uint32_t fa = addrs[i] + cfg.offset, got;
    loadSector(addrs[i], secbuf);
    bool ok = bkCrc(fa, fa + 4096, &got);
    Serial.printf("  0x%06lX verify: %s\n", (unsigned long)addrs[i], !ok ? "no answer" : got == crc32buf(secbuf, 4096) ? "MATCH" : "differs");
    bkRelink();
  }
  chasePending = written > 0;
  Serial.println("DONE burst");
}

static void runVerify(uint32_t *addrs, int n) {
  int c = bkConnect();
  if (c <= 0) { Serial.println("DONE verify (no link)"); return; }
  int same = 0;
  for (int i = 0; i < n; i++) {
    uint32_t a = addrs[i], got;
    if (!loadSector(a, secbuf)) continue;
    uint32_t want = crc32buf(secbuf, 4096);
    bool ok = bkCrc(a + cfg.offset, a + cfg.offset + 4096, &got);
    bkRelink();
    Serial.printf("  0x%06lX %s\n", (unsigned long)a, !ok ? "read failed" : got == want ? "same" : "DIFFERENT");
    same += ok && got == want;
  }
  Serial.printf("%d/%d sectors match\n", same, n);
  endRun();
  Serial.println("DONE verify");
}

// Stream flash to the PC: per sector "DATA <addr>\n" + 4096 raw bytes. One link for many reads.
static void runRead(uint32_t start, uint32_t count) {
  bool linked = false;
  for (uint32_t i = 0; i < count; i++) {
    uint32_t a = start + i * 4096, fa = a + cfg.offset, got;
    bool ok = false;
    for (int at = 1; at <= cfg.attempts && !ok; at++) {
      if (!linked) {
        int c = bkConnect();
        if (c < 0) { Serial.println("DONE read (stopped)"); return; }
        linked = c == 1;
        if (!linked) continue;
      }
      ok = bkRead4k(fa, secbuf) && bkCrc(fa, fa + 4096, &got) && got == crc32buf(secbuf, 4096);
      if (!bkRelink() || !ok) linked = false;
    }
    if (!ok) { Serial.printf("ERR read 0x%06lX failed\n", (unsigned long)a); Serial.println("DONE read"); return; }
    Serial.printf("DATA %06lX\n", (unsigned long)a);
    Serial.write(secbuf, 4096);
    Serial.flush();
    if (abortRequested()) { Serial.println("aborted"); break; }
  }
  endRun();
  Serial.println("DONE read");
}

// put <addr> <crc32>: then exactly 4096 raw bytes follow
static void cmdPut(uint32_t a, uint32_t crc) {
  const char *why;
  if (!addrAllowed(a, &why)) { Serial.printf("ERR 0x%06lX refused: %s\n", (unsigned long)a, why); return; }
  Serial.println("READY");
  size_t got = 0;
  uint32_t until = millis() + 5000;
  while (got < 4096 && (int32_t)(millis() - until) < 0) {
    int n = Serial.read(secbuf + got, 4096 - got);
    if (n > 0) got += n;
  }
  if (got != 4096) { Serial.printf("ERR got %u of 4096 bytes\n", (unsigned)got); return; }
  if (crc32buf(secbuf, 4096) != crc) { Serial.println("ERR crc mismatch"); return; }
  File f = LittleFS.open(secPath(a), "w");
  if (!f || f.write(secbuf, 4096) != 4096) { Serial.println("ERR file write"); if (f) f.close(); return; }
  f.close();
  Serial.printf("OK put 0x%06lX\n", (unsigned long)a);
}

// ---------------------------------------------------------------- msh console
static void pumpCam() {
  static uint8_t buf[256];
  int n;
  while ((n = cam.available()) > 0) {
    n = cam.read(buf, n > (int)sizeof buf ? sizeof buf : n);
    Serial.write(buf, n);
  }
}

// Transparent bridge to the RT-Thread console. Ctrl+] leaves, Ctrl+R taps CEN (reboot, watch the boot log).
static void runTerm() {
  cam.updateBaudRate(cfg.msh_baud);
  Serial.printf("term @ %lu, Ctrl+] = exit, Ctrl+R = reset cam\n", (unsigned long)cfg.msh_baud);
  for (;;) {
    pumpCam();
    if (!Serial.available()) continue;
    int c = Serial.read();
    if (c == 0x1D) break;
    if (c == 0x12) { resetCam(); Serial.println("\r\n[cam reset]"); continue; }
    cam.write((uint8_t)c);
    if (cfg.term_pace_ms) { cam.flush(); delay(cfg.term_pace_ms); }
  }
  cam.updateBaudRate(LINK_BAUD);
  Serial.println("\r\n[term closed]");
}

// One msh command the sh.py way: wake with CR, leading space (first char gets lost), 50 ms per char.
static void runSh(uint32_t ms, const char *cmd) {
  cam.updateBaudRate(cfg.msh_baud);
  cam.write('\r');
  delay(300);
  drainCam();
  cam.write(' ');
  for (const char *p = cmd; *p; p++) { cam.flush(); delay(50); cam.write((uint8_t)*p); }
  cam.flush(); delay(50);
  cam.write('\r');
  uint32_t t0 = millis();
  while (millis() - t0 < ms) pumpCam();
  cam.updateBaudRate(LINK_BAUD);
  Serial.println();
}

// ---------------------------------------------------------------- command line
static void help() {
  Serial.println(
    "commands (addresses hex, 'x' aborts a running job):\n"
    "  ls                      stored sectors\n"
    "  put <addr> <crc32>      store a sector (4096 raw bytes follow READY), use jig.py\n"
    "  rm <addr>|all           delete stored sectors\n"
    "  flash [addr ...]        flash stored sectors (all if none given)\n"
    "  verify [addr ...]       compare chip vs stored, writes nothing\n"
    "  read <addr> <count>     stream <count> sectors from the chip (jig.py backup)\n"
    "  link                    tap + link + bootloader check, writes nothing\n"
    "  watch <ms>              poll link checks + print console text (what is the chip doing?)\n"
    "  tap                     one CEN tap (resets the cam)\n"
    "  term                    bridge to the cam's msh console (Ctrl+] exit, Ctrl+R reset)\n"
    "  sh <ms> <command>       one msh command, print the reply for <ms>\n"
    "  cfg | set <key> <val> | save | defaults\n"
    "  BOOT button             = flash");
}

static void showCfg() {
  for (auto &k : KEYS) {
    long v = cfgGet(k);
    if (!strcmp(k.name, "offset")) Serial.printf("  %-13s 0x%lX   %s\n", k.name, v, k.help);
    else Serial.printf("  %-13s %ld   %s\n", k.name, v, k.help);
  }
}

static int parseAddrs(char *rest, uint32_t *out, int max) {
  int n = 0;
  for (char *t = strtok(rest, " "); t && n < max; t = strtok(nullptr, " ")) out[n++] = strtoul(t, nullptr, 16);
  return n;
}

static void handle(char *line) {
  char *cmd = strtok(line, " ");
  if (!cmd) return;
  char *rest = strtok(nullptr, "");
  static uint32_t addrs[512];
  if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) help();
  else if (!strcmp(cmd, "ls")) {
    int n = listSectors(addrs, 512);
    for (int i = 0; i < n; i++) {
      loadSector(addrs[i], secbuf);
      Serial.printf("  %06lX %08lX\n", (unsigned long)addrs[i], (unsigned long)crc32buf(secbuf, 4096));
    }
    Serial.printf("%d sectors\n", n);
  } else if (!strcmp(cmd, "put")) {
    uint32_t a = 0, crc = 0;
    if (!rest || sscanf(rest, "%lx %lx", (unsigned long *)&a, (unsigned long *)&crc) != 2) Serial.println("ERR usage: put <addr> <crc32>");
    else cmdPut(a, crc);
  } else if (!strcmp(cmd, "rm")) {
    if (rest && !strcmp(rest, "all")) {
      int n = listSectors(addrs, 512);
      for (int i = 0; i < n; i++) LittleFS.remove(secPath(addrs[i]));
      Serial.printf("OK removed %d\n", n);
    } else if (rest) Serial.println(LittleFS.remove(secPath(strtoul(rest, nullptr, 16))) ? "OK" : "ERR not found");
  } else if (!strcmp(cmd, "burst")) {
    int n = rest ? parseAddrs(rest, addrs, 512) : 0;
    if (n) runBurst(addrs, n); else Serial.println("ERR usage: burst <addr> <addr> ...");
  } else if (!strcmp(cmd, "flash") || !strcmp(cmd, "verify")) {
    int n = rest ? parseAddrs(rest, addrs, 512) : listSectors(addrs, 512);
    if (cmd[0] == 'f') runFlash(addrs, n); else runVerify(addrs, n);
  } else if (!strcmp(cmd, "read")) {
    uint32_t a = 0, cnt = 0;
    if (!rest || sscanf(rest, "%lx %lu", (unsigned long *)&a, (unsigned long *)&cnt) != 2 || (a & 0xFFF) || a + cnt * 4096 > 0x200000)
      Serial.println("ERR usage: read <addr hex, 4K aligned> <count>");
    else runRead(a, cnt);
  } else if (!strcmp(cmd, "link")) {
    int c = bkConnect();
    Serial.println(c == 1 ? "OK linked, BK7252 bootROM answering" : "ERR no link");
    endRun();
  } else if (!strcmp(cmd, "tap")) {
    resetCam();
    Serial.println("OK tap");
  } else if (!strcmp(cmd, "term")) runTerm();
  else if (!strcmp(cmd, "watch")) runWatch(rest ? strtoul(rest, nullptr, 10) : 10000);
  else if (!strcmp(cmd, "sh")) {
    char *ms = rest ? strtok(rest, " ") : nullptr, *c = ms ? strtok(nullptr, "") : nullptr;
    if (!c) Serial.println("ERR usage: sh <ms> <command>");
    else runSh(strtoul(ms, nullptr, 10), c);
  } else if (!strcmp(cmd, "cfg")) showCfg();
  else if (!strcmp(cmd, "set")) {
    char *key = rest ? strtok(rest, " ") : nullptr, *val = key ? strtok(nullptr, " ") : nullptr;
    const CfgKey *k = nullptr;
    for (auto &kk : KEYS) if (key && !strcmp(key, kk.name)) k = &kk;
    if (!k || !val) { Serial.println("ERR usage: set <key> <value>, see cfg"); return; }
    cfgSet(*k, strtol(val, nullptr, 0));
    applyPins();
    Serial.printf("OK %s = %ld (not saved yet)\n", k->name, cfgGet(*k));
  } else if (!strcmp(cmd, "save")) {
    prefs.putBytes("cfg", &cfg, sizeof cfg);
    Serial.println("OK saved");
  } else if (!strcmp(cmd, "defaults")) {
    cfgDefaults(); applyPins();
    Serial.println("OK defaults (not saved yet)");
  } else Serial.printf("ERR unknown '%s', try help\n", cmd);
}

// ---------------------------------------------------------------- main
void setup() {
  Serial.setRxBufferSize(8192);
  Serial.begin(921600);
  prefs.begin("jig", false);
  cfgDefaults();
  Cfg saved;
  if (prefs.getBytes("cfg", &saved, sizeof saved) == sizeof saved && saved.magic == CFG_MAGIC) cfg = saved;
  applyPins();
  if (!LittleFS.begin(true)) Serial.println("ERR LittleFS mount failed");
  LittleFS.mkdir("/s");
  Serial.println("\nlinklemo jig ready, type help");
}

void loop() {
  static char line[160];
  static size_t len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (len) { line[len] = 0; len = 0; handle(line); Serial.println("> "); }
    } else if (len < sizeof line - 1) line[len++] = c;
  }
  if (cfg.btn_pin >= 0 && digitalRead(cfg.btn_pin) == LOW) {
    delay(50);
    if (digitalRead(cfg.btn_pin) == LOW) {
      while (digitalRead(cfg.btn_pin) == LOW) delay(10);
      static uint32_t addrs[512];
      Serial.println("button: flash all stored");
      runFlash(addrs, listSectors(addrs, 512));
    }
  }
}
