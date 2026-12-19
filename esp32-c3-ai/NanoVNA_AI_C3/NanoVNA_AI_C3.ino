/*
 * NanoVNA-H4 DipStick-TR — Internal ESP32-C3 Mini (ESP32-C3FH4) AI Assistant Bridge
 *
 * Hardware target: ESP32-C3 Mini / SuperMini (ESP32-C3FH4, 4MB Flash, RISC-V)
 * Wiring to NanoVNA-H4 internal P3 UART header (3.3V logic):
 *   NanoVNA-H4 P3 TX (PA9)  --> ESP32-C3 GPIO20 (RX)
 *   NanoVNA-H4 P3 RX (PA10) --> ESP32-C3 GPIO21 (TX)
 *   NanoVNA-H4 P3 GND       --> ESP32-C3 GND
 *   Power: Do NOT draw Wi-Fi peak current from H4's P3 3.3V LDO!
 *          Use dedicated 5V/3.3V regulator from post-switch VBAT (or USB-C while testing).
 *
 * Arduino IDE Board Settings:
 *   Board:                ESP32C3 Dev Module
 *   USB CDC On Boot:      Enabled
 *   Flash Mode:           DIO (or QIO)
 *   Flash Size:           4MB (32Mb)
 *   Partition Scheme:     Default 4MB with spiffs (1.2MB APP / 1.5MB SPIFFS)
 *   Library required:     ArduinoJson (v7.x by Benoit Blanchon)
 *
 * RF-Silent Architecture:
 *   Wi-Fi remains OFF during NanoVNA RF measurements. It turns ON only when NanoVNA
 *   requests AI analysis (@AI) or the Web Config Portal (@WIFI / 2s BOOT button hold),
 *   and automatically shuts back OFF when done.
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Update.h>
#include "web_ui.h"

//------------------------------------------------------------------------------
// Pin & Hardware Configuration (Robocombo / Waveshare ESP32-C3 Mini / Zero, ESP32-C3FH4)
//------------------------------------------------------------------------------
static constexpr int VNA_RX_PIN   = 20;     // Connected to NanoVNA-H4 P3 TX (PA9)
static constexpr int VNA_TX_PIN   = 21;     // Connected to NanoVNA-H4 P3 RX (PA10)
static constexpr uint32_t VNA_BAUD = 115200;

static constexpr int RGB_LED_PIN  = 10;     // Onboard WS2812 RGB LED (Waveshare / Robocombo ESP32-C3 Mini)
static constexpr int LED_PIN      = 8;      // Optional plain active-LOW blue LED (SuperMini variant)
static constexpr int BOOT_BTN_PIN = 9;      // Onboard BOOT button (active LOW)

static constexpr const char *AP_SSID = "NanoVNA-AI";
static const IPAddress AP_IP(192, 168, 4, 1);
static const IPAddress AP_MASK(255, 255, 255, 0);

static const char *DEFAULT_PROMPT =
  "Sen amatör telsiz ve RF anten mühendisliği uzmanısın. NanoVNA-H4 ölçüm verilerini Türkçe olarak kısa, net ve pratik biçimde yorumla. "
  "Markdown (** veya *) ve emoji kullanma. Bölümleri şu başlıklarla ayır: #ÖZET, #EMPEDANS, #ÖNERİ. "
  "SWR, R + jX, MHz, kHz, ohm, VF gibi RF terimlerini koru. Yanıt toplamda 700-950 karakteri geçmesin.";

//------------------------------------------------------------------------------
// Persistent Settings (NVS)
//------------------------------------------------------------------------------
struct Config {
  String ssid;
  String pass;
  int    txp = 8;             // 8 = 8.5 dBm (recommended for SuperMini ceramic antenna)
  int    apMin = 10;          // auto-close AP after N minutes (0 = never)
  String apPass;
  String prov = "gemini";     // gemini | openai | ollama | webhook
  String model = "gemini-2.5-flash";
  String endpoint = "https://generativelanguage.googleapis.com/v1beta/models";
  String apikey;
  int    maxTok = 4096;
  float  temp = 0.3f;
  String prompt = DEFAULT_PROMPT;
};

//------------------------------------------------------------------------------
// Last Parsed Measurement (shared between UART handler and Web Dashboard)
//------------------------------------------------------------------------------
struct Measurement {
  bool   hasData = false;
  String src;                 // ant | tune | cab | s21 | tdr | lmatch | lc | rx
  String itu;                 // R1 | R2 | R3
  int    z0 = 50;
  String cal;                 // OK | TEMEL | YOK
  // Antenna sweep
  String band, mode;
  uint32_t blo = 0, bhi = 0, f0 = 0, f1 = 0, ft = 0, fd = 0, bw = 0, fl = 0;
  float  tswr = 0, tr = 0, tx = 0, bswr = 0, dr = 0, dx = 0, elo = 0, ehi = 0;
  int    curveN = 0;
  uint16_t curve[25];
  // Cable check
  bool   hasCab = false;
  String cab, cst;
  float  vf = 0, clen = 0, lhf = -1, lvhf = -1;
  // DT-2.0 PRO: S21 Filter / Balun
  bool   hasS21 = false;
  uint32_t s21F0 = 0, s21F1 = 0, s21MkF = 0, s21Bw = 0, s21Thru = 0;
  float  s21MkDb = 0, s21MaxDb = 0, s21MinDb = 0;
  int    s21N = 0;
  float  s21Curve[17];
  // DT-2.0 PRO: TDR Cable Fault
  bool   hasTdr = false;
  String tdrKind;
  float  tdrVf = 0, tdrMax = 0, tdrDist = 0, tdrRefl = 0;
  // DT-2.0 PRO: L-Match Network
  bool   hasMatch = false;
  String mType;
  uint32_t mFreq = 0, mTopo = 0;
  float  mR = 0, mX = 0, mS = 0, mP = 0, mQ = 0;
  // DT-2.0 PRO: LC / Quartz Crystal
  bool   hasLc = false;
  String lcKind;
  uint32_t lcU0 = 0, lcU1 = 0;
  float  lcF[4] = {0, 0, 0, 0};
  // DT-2.1 PRO: Experimental PORT 2 RX Signal / Band Scan
  bool   hasRx = false;
  String rxService;
  uint32_t rxF0 = 0, rxF1 = 0, rxTarget = 0, rxPeakF = 0;
  float  rxPeakDbm = -120.0f;
  // Last AI reply (full for web, sanitized for NanoVNA)
  String lastReply;
};

static Config cfg;
static Measurement lastMeas;
static Preferences prefs;
static WebServer server(80);
static DNSServer dnsServer;

static bool fsReady = false;
static bool apActive = false;
static uint32_t apLastActivityMs = 0;
static bool pendingSleep = false;
static uint32_t pendingSleepAt = 0;
static bool pendingRestart = false;
static uint32_t pendingRestartAt = 0;
static String otaErr;
static bool otaOk = false;

static String uartBuf;
static uint32_t btnDownAt = 0;
static bool btnHandled = false;

//------------------------------------------------------------------------------
// LED (WS2812 RGB on GPIO10 + GPIO8 dual-revision support) & TX Power Helpers
//------------------------------------------------------------------------------
static void ledRgb(uint8_t r, uint8_t g, uint8_t b) {
  rgbLedWrite(RGB_LED_PIN, r, g, b);
  rgbLedWrite(LED_PIN, r, g, b);
}

static void ledSet(bool on) {
  if (!on) {
    ledRgb(0, 0, 0);                        // Completely OFF in RF-silent mode (zero PWM switching noise)
  } else if (WiFi.status() == WL_CONNECTED) {
    ledRgb(0, 22, 26);                      // Cyan: AP + home Wi-Fi connected
  } else {
    ledRgb(0, 0, 32);                       // Blue: AP Web Panel active (NanoVNA-AI)
  }
}

static void applyTxPower(int dbm) {
  wifi_power_t p = WIFI_POWER_8_5dBm;
  if (dbm >= 19)      p = WIFI_POWER_19_5dBm;
  else if (dbm >= 15) p = WIFI_POWER_15dBm;
  else if (dbm >= 11) p = WIFI_POWER_11dBm;
  WiFi.setTxPower(p);
}

static void vnaSendLine(const String &s) {
  Serial1.print(s);
  Serial1.print('\n');
  Serial1.flush();
}

//------------------------------------------------------------------------------
// NVS Load / Save
//------------------------------------------------------------------------------
static void loadConfig() {
  prefs.begin("nanovna-ai", true);
  cfg.ssid     = prefs.getString("ssid", "");
  cfg.pass     = prefs.getString("pass", "");
  cfg.txp      = prefs.getInt("txp", 8);
  cfg.apMin    = prefs.getInt("apMin", 10);
  cfg.apPass   = prefs.getString("apPass", "");
  cfg.prov     = prefs.getString("prov", "gemini");
  cfg.model    = prefs.getString("model", "gemini-2.5-flash");
  cfg.endpoint = prefs.getString("endpoint", "https://generativelanguage.googleapis.com/v1beta/models");
  cfg.apikey   = prefs.getString("apikey", "");
  cfg.maxTok   = prefs.getInt("maxTok", 4096);
  cfg.temp     = prefs.getFloat("temp", 0.3f);
  cfg.prompt   = prefs.getString("prompt", DEFAULT_PROMPT);
  if (cfg.prompt.length() == 0) cfg.prompt = DEFAULT_PROMPT;
  prefs.end();
}

static void saveConfig() {
  prefs.begin("nanovna-ai", false);
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.pass);
  prefs.putInt("txp", cfg.txp);
  prefs.putInt("apMin", cfg.apMin);
  prefs.putString("apPass", cfg.apPass);
  prefs.putString("prov", cfg.prov);
  prefs.putString("model", cfg.model);
  prefs.putString("endpoint", cfg.endpoint);
  prefs.putString("apikey", cfg.apikey);
  prefs.putInt("maxTok", cfg.maxTok);
  prefs.putFloat("temp", cfg.temp);
  prefs.putString("prompt", cfg.prompt);
  prefs.end();
}

//------------------------------------------------------------------------------
// Wi-Fi Lifecycle (RF-Silent by Default)
//------------------------------------------------------------------------------
static void wifiOff() {
  if (apActive) {
    dnsServer.stop();
    server.stop();
    apActive = false;
  }
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true, false);
  WiFi.mode(WIFI_OFF);
  ledSet(false);
  Serial.println("[WiFi] OFF (RF silent)");
}

static bool connectSta(uint32_t timeoutMs = 12000) {
  if (cfg.ssid.length() == 0) return false;
  if (WiFi.status() == WL_CONNECTED) return true;

  WiFi.mode(apActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);
  WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
  applyTxPower(cfg.txp);                    // MUST be called AFTER WiFi.begin() on ESP32-C3 Core 3.x

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    bool blink = ((millis() / 160) & 1) == 0;
    ledRgb(blink ? 24 : 0, blink ? 16 : 0, 0);
    if (apActive) {
      dnsServer.processNextRequest();
      server.handleClient();
    }
    delay(40);
  }
  ledSet(apActive);
  return WiFi.status() == WL_CONNECTED;
}

static void startWebRoutes();

static void startApPortal(bool trySta = true) {
  if (!apActive) {
    // Always WIFI_AP_STA so /api/scan works even on first-ever boot before an SSID is saved
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);
    WiFi.softAPConfig(AP_IP, AP_IP, AP_MASK);
    bool apOk = false;
    if (cfg.apPass.length() >= 8) {
      apOk = WiFi.softAP(AP_SSID, cfg.apPass.c_str(), 1, 0, 4);
    } else {
      apOk = WiFi.softAP(AP_SSID, nullptr, 1, 0, 4);
    }
    delay(100);
    applyTxPower(cfg.txp);                  // MUST be called AFTER WiFi.softAP() (esp_wifi_start resets to 19.5 dBm)
    dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
    dnsServer.start(53, "*", AP_IP);
    startWebRoutes();
    server.begin();
    apActive = true;
    Serial.printf("[AP] ok=%d SSID=%s IP=%s CH=1 TX=%.2fdBm\n",
                  apOk ? 1 : 0, AP_SSID, WiFi.softAPIP().toString().c_str(),
                  WiFi.getTxPower() * 0.25f);
  }
  apLastActivityMs = millis();
  ledSet(true);

  if (trySta && cfg.ssid.length() > 0 && WiFi.status() != WL_CONNECTED) {
    connectSta(6000);   // quick attempt so user also gets LAN IP & live test
  }
}

//------------------------------------------------------------------------------
// Turkish Font Sanitizer for NanoVNA-H4 DipStick-TR
// Ensures 100% crisp glyphs in dt_font_body (ASCII + Turkish) and
// dt_font_bodyb (UPPERCASE ASCII + %+-./0-9:<> + Turkish UPPERCASE for #HEADINGS)
//------------------------------------------------------------------------------
static bool isHeadingAllowedAscii(char c) {
  if (c >= 'A' && c <= 'Z') return true;
  if (c >= '0' && c <= '9') return true;
  return (c == ' ' || c == '%' || c == '+' || c == '-' || c == '.' ||
          c == '/' || c == ':' || c == '<' || c == '>');
}

static String sanitizeHeading(const String &in) {
  String out = "#";
  size_t i = 0, n = in.length();
  while (i < n && (in[i] == '#' || in[i] == ' ' || in[i] == '*')) i++;

  while (i < n) {
    uint8_t b0 = (uint8_t)in[i];
    if (b0 < 0x80) {
      char c = (char)b0;
      if (c == 'i') {
        out += "\xC4\xB0";   // Turkish i -> İ
      } else if (c >= 'a' && c <= 'z') {
        out += (char)(c - 32);
      } else if (c == ' ') {
        if (out.length() > 1 && out[out.length() - 1] != ' ') out += ' ';
      } else if (isHeadingAllowedAscii(c)) {
        out += c;
      } else if (c == '(' || c == ')' || c == ',' || c == ';') {
        if (out.length() > 1 && out[out.length() - 1] != ' ') out += ' ';
      }
      i++;
    } else if (i + 1 < n) {
      uint8_t b1 = (uint8_t)in[i + 1];
      if (b0 == 0xC3) {
        if (b1 == 0x87 || b1 == 0xA7) out += "\xC3\x87";       // Ç
        else if (b1 == 0x96 || b1 == 0xB6) out += "\xC3\x96";  // Ö
        else if (b1 == 0x9C || b1 == 0xBC) out += "\xC3\x9C";  // Ü
        i += 2;
      } else if (b0 == 0xC4) {
        if (b1 == 0x9E || b1 == 0x9F) out += "\xC4\x9E";       // Ğ
        else if (b1 == 0xB0) out += "\xC4\xB0";                // İ
        else if (b1 == 0xB1) out += 'I';                       // ı -> I
        i += 2;
      } else if (b0 == 0xC5) {
        if (b1 == 0x9E || b1 == 0x9F) out += "\xC5\x9E";       // Ş
        i += 2;
      } else if ((b0 & 0xE0) == 0xC0) {
        i += 2;
      } else if ((b0 & 0xF0) == 0xE0) {
        i += (i + 2 < n) ? 3 : (n - i);
      } else if ((b0 & 0xF8) == 0xF0) {
        i += (i + 3 < n) ? 4 : (n - i);
      } else {
        i++;
      }
    } else {
      i++;
    }
  }
  out.trim();
  return out.length() > 1 ? out : "#ANALİZ";
}

static String sanitizeBodyLine(const String &in) {
  String out;
  out.reserve(in.length() + 8);
  size_t i = 0, n = in.length();
  while (i < n && in[i] == ' ') i++;
  // Convert markdown bullet "* " to "- "
  if (i + 1 < n && in[i] == '*' && in[i + 1] == ' ') {
    out += "- ";
    i += 2;
  }
  while (i < n) {
    uint8_t b0 = (uint8_t)in[i];
    if (b0 < 0x80) {
      char c = (char)b0;
      if (c == '*' || c == '`' || c == '_') { i++; continue; }
      if (c >= 0x20 && c <= 0x7E) out += c;
      i++;
    } else if (b0 == 0xC3 && i + 1 < n) {
      uint8_t b1 = (uint8_t)in[i + 1];
      if (b1 == 0x87 || b1 == 0x96 || b1 == 0x9C || b1 == 0xA7 || b1 == 0xB6 || b1 == 0xBC) {
        out += (char)b0; out += (char)b1;
      }
      i += 2;
    } else if (b0 == 0xC4 && i + 1 < n) {
      uint8_t b1 = (uint8_t)in[i + 1];
      if (b1 == 0x9E || b1 == 0x9F || b1 == 0xB0 || b1 == 0xB1) {
        out += (char)b0; out += (char)b1;
      }
      i += 2;
    } else if (b0 == 0xC5 && i + 1 < n) {
      uint8_t b1 = (uint8_t)in[i + 1];
      if (b1 == 0x9E || b1 == 0x9F) {
        out += (char)b0; out += (char)b1;
      }
      i += 2;
    } else if (b0 == 0xC2 && i + 1 < n) {
      uint8_t b1 = (uint8_t)in[i + 1];
      if (b1 == 0xB0) out += " derece";         // °
      else if (b1 == 0xB7) out += " - ";        // ·
      else if (b1 == 0xA0) out += ' ';          // NBSP
      i += 2;
    } else if (b0 == 0xCE && i + 1 < n && (uint8_t)in[i + 1] == 0xA9) {
      out += (out.length() > 0 && out[out.length() - 1] == ' ') ? "ohm" : " ohm";
      i += 2;
    } else if (b0 == 0xE2 && i + 2 < n) {
      uint8_t b1 = (uint8_t)in[i + 1], b2 = (uint8_t)in[i + 2];
      if (b1 == 0x80 && (b2 == 0x93 || b2 == 0x94)) out += '-';        // – —
      else if (b1 == 0x80 && (b2 == 0x98 || b2 == 0x99)) out += '\'';  // ‘ ’
      else if (b1 == 0x80 && (b2 == 0x9C || b2 == 0x9D)) out += '"';   // “ ”
      else if (b1 == 0x80 && b2 == 0xA2) out += "- ";                  // •
      else if (b1 == 0x88 && b2 == 0x92) out += '-';                   // −
      else if (b1 == 0x84 && b2 == 0xA6) out += " ohm";                // Ω
      i += 3;
    } else if ((b0 & 0xE0) == 0xC0) {
      i += (i + 1 < n) ? 2 : 1;
    } else if ((b0 & 0xF0) == 0xE0) {
      i += (i + 2 < n) ? 3 : (n - i);
    } else if ((b0 & 0xF8) == 0xF0) {
      i += (i + 3 < n) ? 4 : (n - i);           // skip 4-byte emoji
    } else {
      i++;
    }
  }
  out.trim();
  return out;
}

static void appendChunkedLines(String &dst, const String &line, size_t maxTotalBytes) {
  if (dst.length() >= maxTotalBytes) return;
  if (line.length() <= 210) {
    if (dst.length() + line.length() + 1 <= maxTotalBytes) {
      if (dst.length() > 0) dst += '\n';
      dst += line;
    }
    return;
  }
  // Split long paragraphs cleanly at word boundaries <= 210 bytes (H4 line buffer is 256)
  size_t pos = 0;
  while (pos < line.length() && dst.length() < maxTotalBytes) {
    size_t rem = line.length() - pos;
    size_t take = rem > 210 ? 210 : rem;
    if (take < rem) {
      size_t sp = take;
      while (sp > 60 && line[pos + sp] != ' ') sp--;
      if (line[pos + sp] == ' ') take = sp;
      else while (take > 1 && (((uint8_t)line[pos + take] & 0xC0) == 0x80)) take--;
    }
    String part = line.substring(pos, pos + take);
    part.trim();
    if (part.length() > 0 && dst.length() + part.length() + 1 <= maxTotalBytes) {
      if (dst.length() > 0) dst += '\n';
      dst += part;
    }
    pos += take;
    while (pos < line.length() && line[pos] == ' ') pos++;
  }
}

static String formatForNanoVNA(const String &raw) {
  String out;
  out.reserve(1160);
  constexpr size_t MAX_BYTES = 1140;

  int start = 0;
  int len = raw.length();
  while (start < len && out.length() < MAX_BYTES) {
    int nl = raw.indexOf('\n', start);
    if (nl < 0) nl = len;
    String line = raw.substring(start, nl);
    line.replace("\r", "");
    line.trim();
    start = nl + 1;
    if (line.length() == 0) continue;

    if (line[0] == '#') {
      String h = sanitizeHeading(line);
      if (out.length() + h.length() + 2 <= MAX_BYTES) {
        if (out.length() > 0) out += '\n';
        out += h;
      }
    } else {
      String b = sanitizeBodyLine(line);
      if (b.length() > 0) appendChunkedLines(out, b, MAX_BYTES);
    }
  }
  if (out.length() == 0) out = "#AI ASİSTAN\nBoş yanıt alındı.";
  return out;
}

//------------------------------------------------------------------------------
// Parse Compact @AI Payload from NanoVNA-H4
//------------------------------------------------------------------------------
static int nextSectionPos(const String &line, int from) {
  int end = line.length();
  const char *tags[8] = { " A:", " T:", " C:", " S:", " D:", " M:", " L:", " R:" };
  for (int i = 0; i < 8; i++) {
    int p = line.indexOf(tags[i], from);
    if (p >= 0 && p < end) end = p;
  }
  return end;
}

static bool parseAiLine(const String &line, Measurement &m) {
  m = Measurement();
  // Header: "@AI <src> <itu> <z0> <cal> ..."
  int p = 4;
  String hdr[4];
  for (int i = 0; i < 4; i++) {
    int next = line.indexOf(' ', p);
    if (next < 0) {
      hdr[i] = line.substring(p);
      p = line.length();
    } else {
      hdr[i] = line.substring(p, next);
      p = next + 1;
    }
  }
  m.src = hdr[0];
  m.itu = hdr[1];
  m.z0  = hdr[2].toInt();
  if (m.z0 != 75) m.z0 = 50;
  m.cal = hdr[3];

  int aIdx = line.indexOf(" A:");
  if (aIdx >= 0) {
    int aEnd = nextSectionPos(line, aIdx + 3);
    String sec = line.substring(aIdx + 3, aEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    int s3 = s2 >= 0 ? sec.indexOf(';', s2 + 1) : -1;
    int s4 = s3 >= 0 ? sec.indexOf(';', s3 + 1) : -1;
    if (s1 >= 0 && s2 >= 0 && s3 >= 0) {
      m.band = sec.substring(0, s1);
      m.mode = sec.substring(s1 + 1, s2);
      String uPart = sec.substring(s2 + 1, s3);
      String fPart = s4 >= 0 ? sec.substring(s3 + 1, s4) : sec.substring(s3 + 1);
      unsigned long uv[8] = {0};
      sscanf(uPart.c_str(), "%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu",
             &uv[0], &uv[1], &uv[2], &uv[3], &uv[4], &uv[5], &uv[6], &uv[7]);
      m.blo = uv[0]; m.bhi = uv[1]; m.f0 = uv[2]; m.f1 = uv[3];
      m.ft = uv[4];  m.fd  = uv[5]; m.bw = uv[6]; m.fl = uv[7];
      sscanf(fPart.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f",
             &m.tswr, &m.tr, &m.tx, &m.bswr, &m.dr, &m.dx, &m.elo, &m.ehi);
      if (s4 >= 0) {
        String cPart = sec.substring(s4 + 1);
        int cp = 0;
        while (cp < (int)cPart.length() && m.curveN < 25) {
          int cm = cPart.indexOf(',', cp);
          String tok = (cm < 0) ? cPart.substring(cp) : cPart.substring(cp, cm);
          m.curve[m.curveN++] = (uint16_t)tok.toInt();
          if (cm < 0) break;
          cp = cm + 1;
        }
      }
      m.hasData = true;
    }
  }

  int tIdx = line.indexOf(" T:");
  if (tIdx >= 0) {
    int tEnd = nextSectionPos(line, tIdx + 3);
    String sec = line.substring(tIdx + 3, tEnd);
    int s1 = sec.indexOf(';');
    if (s1 >= 0) {
      m.ft = (uint32_t)sec.substring(0, s1).toInt();
      sscanf(sec.substring(s1 + 1).c_str(), "%f,%f,%f,%f", &m.tswr, &m.tr, &m.tx, &m.bswr);
      m.hasData = true;
    }
  }

  int cIdx = line.indexOf(" C:");
  if (cIdx >= 0) {
    int cEnd = nextSectionPos(line, cIdx + 3);
    String sec = line.substring(cIdx + 3, cEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    if (s1 >= 0 && s2 >= 0) {
      m.cab = sec.substring(0, s1);
      m.cst = sec.substring(s1 + 1, s2);
      sscanf(sec.substring(s2 + 1).c_str(), "%f,%f,%f,%f", &m.vf, &m.clen, &m.lhf, &m.lvhf);
      m.hasCab = true;
      m.hasData = true;
    }
  }

  int sIdx = line.indexOf(" S:");
  if (sIdx >= 0) {
    int sEnd = nextSectionPos(line, sIdx + 3);
    String sec = line.substring(sIdx + 3, sEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    if (s1 >= 0) {
      unsigned long su[5] = {0};
      sscanf(sec.substring(0, s1).c_str(), "%lu,%lu,%lu,%lu,%lu", &su[0], &su[1], &su[2], &su[3], &su[4]);
      m.s21F0 = su[0]; m.s21F1 = su[1]; m.s21MkF = su[2]; m.s21Bw = su[3]; m.s21Thru = su[4];
      String fPart = s2 >= 0 ? sec.substring(s1 + 1, s2) : sec.substring(s1 + 1);
      sscanf(fPart.c_str(), "%f,%f,%f", &m.s21MkDb, &m.s21MaxDb, &m.s21MinDb);
      if (s2 >= 0) {
        String cPart = sec.substring(s2 + 1);
        int cp = 0;
        while (cp < (int)cPart.length() && m.s21N < 17) {
          int cm = cPart.indexOf(',', cp);
          String tok = (cm < 0) ? cPart.substring(cp) : cPart.substring(cp, cm);
          m.s21Curve[m.s21N++] = tok.toFloat();
          if (cm < 0) break;
          cp = cm + 1;
        }
      }
      m.hasS21 = true; m.hasData = true;
    }
  }

  int dIdx = line.indexOf(" D:");
  if (dIdx >= 0) {
    int dEnd = nextSectionPos(line, dIdx + 3);
    String sec = line.substring(dIdx + 3, dEnd);
    int s1 = sec.indexOf(';');
    if (s1 >= 0) {
      m.tdrKind = sec.substring(0, s1);
      sscanf(sec.substring(s1 + 1).c_str(), "%f,%f,%f,%f", &m.tdrVf, &m.tdrMax, &m.tdrDist, &m.tdrRefl);
      m.hasTdr = true; m.hasData = true;
    }
  }

  int mIdx = line.indexOf(" M:");
  if (mIdx >= 0) {
    int mEnd = nextSectionPos(line, mIdx + 3);
    String sec = line.substring(mIdx + 3, mEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    if (s1 >= 0 && s2 >= 0) {
      m.mType = sec.substring(0, s1);
      unsigned long mu[2] = {0};
      sscanf(sec.substring(s1 + 1, s2).c_str(), "%lu,%lu", &mu[0], &mu[1]);
      m.mFreq = mu[0]; m.mTopo = mu[1];
      sscanf(sec.substring(s2 + 1).c_str(), "%f,%f,%f,%f,%f", &m.mR, &m.mX, &m.mS, &m.mP, &m.mQ);
      m.hasMatch = true; m.hasData = true;
    }
  }

  int lIdx = line.indexOf(" L:");
  if (lIdx >= 0) {
    int lEnd = nextSectionPos(line, lIdx + 3);
    String sec = line.substring(lIdx + 3, lEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    if (s1 >= 0 && s2 >= 0) {
      m.lcKind = sec.substring(0, s1);
      unsigned long lu[2] = {0};
      sscanf(sec.substring(s1 + 1, s2).c_str(), "%lu,%lu", &lu[0], &lu[1]);
      m.lcU0 = lu[0]; m.lcU1 = lu[1];
      sscanf(sec.substring(s2 + 1).c_str(), "%f,%f,%f,%f", &m.lcF[0], &m.lcF[1], &m.lcF[2], &m.lcF[3]);
      m.hasLc = true; m.hasData = true;
    }
  }

  int rIdx = line.indexOf(" R:");
  if (rIdx >= 0) {
    int rEnd = nextSectionPos(line, rIdx + 3);
    String sec = line.substring(rIdx + 3, rEnd);
    int s1 = sec.indexOf(';');
    int s2 = s1 >= 0 ? sec.indexOf(';', s1 + 1) : -1;
    if (s1 >= 0 && s2 >= 0) {
      m.rxService = sec.substring(0, s1);
      unsigned long ru[4] = {0};
      sscanf(sec.substring(s1 + 1, s2).c_str(), "%lu,%lu,%lu,%lu", &ru[0], &ru[1], &ru[2], &ru[3]);
      m.rxF0 = ru[0]; m.rxF1 = ru[1]; m.rxTarget = ru[2]; m.rxPeakF = ru[3];
      m.rxPeakDbm = sec.substring(s2 + 1).toFloat();
      m.hasRx = true; m.hasData = true;
    }
  }
  return m.hasData;
}

static String buildUserPrompt(const Measurement &m) {
  String s = "NanoVNA-H4 (DipStick-TR) ölçüm sonuçları:\n";
  s += "- Bölge: ITU " + m.itu + ", Referans Z0: " + String(m.z0) + " ohm, Kalibrasyon: " + m.cal + "\n";

  if (m.src == "ant") {
    s += "- Bant: " + m.band + " (" + String(m.blo / 1000.0f, 3) + " - " + String(m.bhi / 1000.0f, 3) + " MHz), Mod: " + m.mode + "\n";
    s += "- Tarama aralığı: " + String(m.f0 / 1000.0f, 3) + " - " + String(m.f1 / 1000.0f, 3) + " MHz\n";
    s += "- Hedef frekans (" + String(m.ft / 1000.0f, 3) + " MHz): SWR=" + String(m.tswr, 2)
       + ", R=" + String(m.tr, 1) + " ohm, X=" + String(m.tx, 1) + " ohm\n";
    s += "- En iyi SWR (rezonans/dip): " + String(m.bswr, 2) + " @ " + String(m.fd / 1000.0f, 3)
       + " MHz (R=" + String(m.dr, 1) + " ohm, X=" + String(m.dx, 1) + " ohm)\n";
    s += "- 2:1 SWR bant genişliği: " + (m.bw > 0 ? String(m.bw) + " kHz" : String("ölçülemedi"))
       + ", Bant kenar SWR: alt=" + String(m.elo, 2) + ", üst=" + String(m.ehi, 2) + "\n";
    if (m.fl & 0x40) s += "- UYARI: Açık devre / yük yok algılandı.\n";
    if (m.fl & 0x20) s += "- UYARI: Eğri düz (belirgin rezonans çukuru yok).\n";
    if (m.fl & 0x01) s += "- Not: Çukur tarama alt sınırının altında (anten uzun).\n";
    if (m.fl & 0x02) s += "- Not: Çukur tarama üst sınırının üzerinde (anten kısa).\n";
    if (m.curveN > 0) {
      s += "- Tarama boyunca SWR eğrisi (25 nokta): ";
      for (int i = 0; i < m.curveN; i++) {
        if (i) s += ", ";
        s += String(m.curve[i] / 100.0f, 2);
      }
      s += "\n";
    }
  } else if (m.src == "tune") {
    s += "- Canlı tek frekans ölçümü: " + String(m.ft / 1000.0f, 3) + " MHz\n";
    s += "- SWR=" + String(m.tswr, 2) + ", R=" + String(m.tr, 1) + " ohm, X=" + String(m.tx, 1)
       + " ohm, görülen en iyi SWR=" + String(m.bswr, 2) + "\n";
  }

  if (m.hasCab) {
    s += "- Koaks Kablo: " + m.cab + " (VF=" + String(m.vf, 2) + "), uzunluk=" + String(m.clen, 1)
       + " m, uzak uç=" + m.cst;
    if (m.lhf >= 0)  s += ", 28 MHz kayıp=" + String(m.lhf, 2) + " dB";
    if (m.lvhf >= 0) s += ", 146 MHz kayıp=" + String(m.lvhf, 2) + " dB";
    s += "\n";
  }
  if (m.hasS21) {
    s += "- S21 (PORT1->PORT2) Filtre/Balun: " + String(m.s21F0 / 1000.0f, 3) + "-" + String(m.s21F1 / 1000.0f, 3) + " MHz, "
       + "işaretçi=" + String(m.s21MkDb, 1) + " dB @ " + String(m.s21MkF / 1000.0f, 3) + " MHz, "
       + "Max=" + String(m.s21MaxDb, 1) + " dB, Min=" + String(m.s21MinDb, 1) + " dB, "
       + "-3dB BW=" + (m.s21Bw > 0 ? String(m.s21Bw) + " kHz" : String("-"))
       + ", THRU 0dB=" + String(m.s21Thru ? "OK" : "HAM") + "\n";
    if (m.s21N > 0) {
      s += "- S21 eğrisi (17 nokta dB): ";
      for (int i = 0; i < m.s21N; i++) { if (i) s += ", "; s += String(m.s21Curve[i], 1); }
      s += "\n";
    }
  }
  if (m.hasTdr) {
    s += "- TDR Kablo Arıza Analizi: VF=" + String(m.tdrVf, 2) + ", menzil=" + String(m.tdrMax, 1)
       + " m, tepe mesafesi=" + String(m.tdrDist, 2) + " m, yansıma=" + String(m.tdrRefl, 0)
       + "%, tür=" + m.tdrKind + "\n";
  }
  if (m.hasMatch) {
    String su = (m.mType == "HP") ? " pF" : " nH";
    String pu = (m.mType == "HP") ? " nH" : " pF";
    s += "- L-Ağı Eşleştirme (" + m.mType + ") @ " + String(m.mFreq / 1000.0f, 3) + " MHz: Z="
       + String(m.mR, 1) + (m.mX >= 0 ? " + j" : " - j") + String(fabsf(m.mX), 1) + " ohm, "
       + "Seri=" + String(m.mS, 1) + su + ", Paralel=" + String(m.mP, 1) + pu
       + ", Q=" + String(m.mQ, 2) + ", Topoloji=" + String(m.mTopo == 1 ? "Anten tarafı paralel" : m.mTopo == 2 ? "Cihaz tarafı paralel" : "Uyumlu") + "\n";
  }
  if (m.hasLc) {
    if (m.lcKind == "XTAL") {
      s += "- Kuvars Kristal Ölçümü: Fs=" + String(m.lcU0 / 1000.0f, 4) + " MHz, Fp=" + String(m.lcU1 / 1000.0f, 4)
         + " MHz, Seri ESR=" + String(m.lcF[0], 1) + " ohm, |Z|max=" + String(m.lcF[1], 0) + " ohm, Q=" + String(m.lcF[2], 0) + "\n";
    } else {
      s += "- LC Bileşen (" + m.lcKind + ") @ " + String(m.lcU0 / 1000.0f, 3) + " MHz: Değer="
         + String(m.lcF[0], 1) + (m.lcKind == "IND" ? " nH" : " pF")
         + ", ESR=" + String(m.lcF[1], 1) + " ohm, X=" + String(m.lcF[2], 1) + " ohm, Q=" + String(m.lcF[3], 1)
         + ", SRF=" + (m.lcU1 > 0 ? String(m.lcU1 / 1000.0f, 3) + " MHz" : String("tarama dışı")) + "\n";
    }
  }
  if (m.hasRx) {
    long offKhz = (long)m.rxPeakF - (long)m.rxTarget;
    String sUnit;
    if (m.rxPeakDbm >= -73.0f) sUnit = "S9+" + String((int)roundf(m.rxPeakDbm + 73.0f)) + " dB";
    else {
      int sv = 9 - (int)roundf((-73.0f - m.rxPeakDbm) / 6.0f);
      if (sv < 1) sv = 1;
      sUnit = "S" + String(sv);
    }
    s += "- Deneysel PORT 2 RX Sinyal Tarama: Aralık " + String(m.rxF0 / 1000.0f, 3) + "-" + String(m.rxF1 / 1000.0f, 3) + " MHz, "
       + "Hedef=" + String(m.rxTarget / 1000.0f, 3) + " MHz, "
       + "Tepe=" + String(m.rxPeakF / 1000.0f, 3) + " MHz (Sapma=" + String(offKhz >= 0 ? "+" : "") + String(offKhz) + " kHz), "
       + "Seviye=~" + String(m.rxPeakDbm, 1) + " dBm (" + sUnit + "), Olası servis=" + m.rxService + "\n";
    s += "- Not: NanoVNA-H4 PORT 2 deneysel alıcı modudur (kalibresiz, ön-seçicisiz); görüntü frekansı/tek harmonik ihtimalini ve MAX 0 dBm giriş sınırını göz önünde bulundur.\n";
  }
  s += "Bu ölçüme göre RF durumunu, teknik değerleri ve pratik önerileri açıkla.";
  return s;
}

//------------------------------------------------------------------------------
// HTTP / HTTPS POST Helper (Supports Both HTTPS Cloud APIs and Local HTTP Ollama/Webhook)
//------------------------------------------------------------------------------
static bool httpPostJson(const String &url, const String &body,
                         const String &bearerKey, const String &googKey,
                         String &respBody, int &httpCode, String &errOut) {
  HTTPClient http;
  http.setTimeout(45000);
  http.setReuse(false);

  bool isHttps = url.startsWith("https://") || url.startsWith("HTTPS://");
  WiFiClient plainClient;
  WiFiClientSecure tlsClient;

  bool begun = false;
  if (isHttps) {
    // Broad endpoint compatibility (Gemini/OpenAI/Groq/OpenRouter/custom webhooks) on 4MB ESP32-C3
    tlsClient.setInsecure();
    begun = http.begin(tlsClient, url);
  } else {
    begun = http.begin(plainClient, url);
  }
  if (!begun) {
    errOut = "URL açılamadı: " + url;
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json");
  if (bearerKey.length() > 0) http.addHeader("Authorization", "Bearer " + bearerKey);
  if (googKey.length() > 0)   http.addHeader("x-goog-api-key", googKey);

  httpCode = http.POST(body);
  if (httpCode > 0) {
    respBody = http.getString();
  } else {
    errOut = "Bağlantı hatası (" + String(httpCode) + "): " + http.errorToString(httpCode);
  }
  http.end();
  return httpCode > 0;
}

static bool httpGetJson(const String &url, const String &bearerKey, const String &googKey,
                        String &respBody, int &httpCode, String &errOut) {
  HTTPClient http;
  http.setTimeout(15000);
  http.setReuse(false);

  bool isHttps = url.startsWith("https://") || url.startsWith("HTTPS://");
  WiFiClient plainClient;
  WiFiClientSecure tlsClient;

  bool begun = false;
  if (isHttps) {
    tlsClient.setInsecure();
    begun = http.begin(tlsClient, url);
  } else {
    begun = http.begin(plainClient, url);
  }
  if (!begun) { errOut = "URL açılamadı."; return false; }

  http.addHeader("Accept", "application/json");
  if (bearerKey.length() > 0) http.addHeader("Authorization", "Bearer " + bearerKey);
  if (googKey.length() > 0)   http.addHeader("x-goog-api-key", googKey);

  httpCode = http.GET();
  if (httpCode > 0) respBody = http.getString();
  else errOut = "Bağlantı hatası (" + String(httpCode) + ")";
  http.end();
  return httpCode > 0;
}

//------------------------------------------------------------------------------
// Unified AI Query Dispatcher (Gemini / OpenAI-compat / Ollama / Webhook)
//------------------------------------------------------------------------------
static bool queryAI(const Measurement &m, String &replyOut, String &errOut) {
  String userPrompt = buildUserPrompt(m);
  String reqBody, respBody;
  int code = 0;

  if (cfg.prov == "gemini") {
    if (cfg.apikey.length() == 0) { errOut = "Gemini API anahtarı girilmemiş."; return false; }
    String model = cfg.model.length() ? cfg.model : String("gemini-3.8-flash");
    String url = cfg.endpoint;
    url.trim();
    if (url.length() == 0) url = "https://generativelanguage.googleapis.com/v1beta/models";
    if (url.indexOf(":generateContent") < 0) {
      if (url.endsWith("/")) url.remove(url.length() - 1);
      url += "/" + model + ":generateContent";
    }

    JsonDocument doc;
    doc["system_instruction"]["parts"][0]["text"] = cfg.prompt;
    doc["contents"][0]["role"] = "user";
    doc["contents"][0]["parts"][0]["text"] = userPrompt;
    doc["generationConfig"]["maxOutputTokens"] = cfg.maxTok;
    doc["generationConfig"]["temperature"] = cfg.temp;
    serializeJson(doc, reqBody);

    if (!httpPostJson(url, reqBody, "", cfg.apikey, respBody, code, errOut)) return false;
    JsonDocument rdoc;
    DeserializationError jerr = deserializeJson(rdoc, respBody);
    if (code < 200 || code >= 300) {
      const char *em = (!jerr && rdoc["error"]["message"].is<const char *>()) ? rdoc["error"]["message"].as<const char *>() : "";
      errOut = "Gemini HTTP " + String(code) + (strlen(em) ? (": " + String(em).substring(0, 120)) : "");
      return false;
    }
    if (jerr) { errOut = "Gemini JSON hatası."; return false; }
    JsonArray parts = rdoc["candidates"][0]["content"]["parts"].as<JsonArray>();
    replyOut = "";
    for (JsonObject part : parts) {
      if (part["thought"] | false) continue;   // Skip internal thinking tokens on Gemini 3.8 / 4 models
      if (part["text"].is<const char *>()) replyOut += part["text"].as<const char *>();
    }
    if (replyOut.length() == 0) { errOut = "Gemini boş yanıt döndürdü (Maks. Token değerini artırın)."; return false; }
    return true;
  }

  if (cfg.prov == "openai") {
    String url = cfg.endpoint.length() ? cfg.endpoint : String("https://api.openai.com/v1/chat/completions");
    String model = cfg.model.length() ? cfg.model : String("gpt-4o-mini");

    JsonDocument doc;
    doc["model"] = model;
    doc["max_tokens"] = cfg.maxTok;
    doc["temperature"] = cfg.temp;
    doc["messages"][0]["role"] = "system";
    doc["messages"][0]["content"] = cfg.prompt;
    doc["messages"][1]["role"] = "user";
    doc["messages"][1]["content"] = userPrompt;
    serializeJson(doc, reqBody);

    if (!httpPostJson(url, reqBody, cfg.apikey, "", respBody, code, errOut)) return false;
    JsonDocument rdoc;
    DeserializationError jerr = deserializeJson(rdoc, respBody);
    if (code < 200 || code >= 300) {
      const char *em = (!jerr && rdoc["error"]["message"].is<const char *>()) ? rdoc["error"]["message"].as<const char *>() : "";
      errOut = "API HTTP " + String(code) + (strlen(em) ? (": " + String(em).substring(0, 120)) : "");
      return false;
    }
    if (jerr) { errOut = "API JSON hatası."; return false; }
    const char *txt = rdoc["choices"][0]["message"]["content"] | "";
    if (!strlen(txt)) { errOut = "API boş yanıt döndürdü."; return false; }
    replyOut = txt;
    return true;
  }

  if (cfg.prov == "ollama") {
    String url = cfg.endpoint.length() ? cfg.endpoint : String("http://192.168.1.100:11434/api/chat");
    String model = cfg.model.length() ? cfg.model : String("qwen2.5:7b");

    JsonDocument doc;
    doc["model"] = model;
    doc["stream"] = false;
    doc["options"]["num_predict"] = cfg.maxTok;
    doc["options"]["temperature"] = cfg.temp;
    doc["messages"][0]["role"] = "system";
    doc["messages"][0]["content"] = cfg.prompt;
    doc["messages"][1]["role"] = "user";
    doc["messages"][1]["content"] = userPrompt;
    serializeJson(doc, reqBody);

    if (!httpPostJson(url, reqBody, cfg.apikey, "", respBody, code, errOut)) return false;
    if (code < 200 || code >= 300) {
      errOut = "Ollama HTTP " + String(code) + ": " + respBody.substring(0, 100);
      return false;
    }
    JsonDocument rdoc;
    if (deserializeJson(rdoc, respBody)) { errOut = "Ollama JSON hatası."; return false; }
    const char *txt = rdoc["message"]["content"] | (rdoc["response"] | "");
    if (!strlen(txt)) { errOut = "Ollama boş yanıt döndürdü."; return false; }
    replyOut = txt;
    return true;
  }

  // Webhook mode (n8n / Make / Home Assistant / custom server)
  if (cfg.endpoint.length() == 0) { errOut = "Webhook URL girilmemiş."; return false; }
  JsonDocument doc;
  doc["device"] = "NanoVNA-H4-DipStick-TR";
  doc["profile"] = cfg.model;
  doc["system_prompt"] = cfg.prompt;
  doc["summary"] = userPrompt;
  JsonObject mo = doc["measurement"].to<JsonObject>();
  mo["src"] = m.src; mo["itu"] = m.itu; mo["z0"] = m.z0; mo["cal"] = m.cal;
  if (m.src == "ant") {
    mo["band"] = m.band; mo["mode"] = m.mode;
    mo["blo_khz"] = m.blo; mo["bhi_khz"] = m.bhi;
    mo["f0_khz"] = m.f0; mo["f1_khz"] = m.f1;
    mo["ft_khz"] = m.ft; mo["fd_khz"] = m.fd; mo["bw_khz"] = m.bw;
    mo["tswr"] = m.tswr; mo["tr"] = m.tr; mo["tx"] = m.tx;
    mo["bswr"] = m.bswr; mo["dr"] = m.dr; mo["dx"] = m.dx;
    mo["elo"] = m.elo; mo["ehi"] = m.ehi;
    JsonArray ca = mo["curve_swr100"].to<JsonArray>();
    for (int i = 0; i < m.curveN; i++) ca.add(m.curve[i]);
  } else if (m.src == "tune") {
    mo["ft_khz"] = m.ft; mo["tswr"] = m.tswr; mo["tr"] = m.tr; mo["tx"] = m.tx; mo["bswr"] = m.bswr;
  }
  if (m.hasCab) {
    JsonObject co = doc["cable"].to<JsonObject>();
    co["type"] = m.cab; co["state"] = m.cst; co["vf"] = m.vf;
    co["length_m"] = m.clen; co["loss_28mhz_db"] = m.lhf; co["loss_146mhz_db"] = m.lvhf;
  }
  if (m.hasRx) {
    JsonObject ro = doc["rx_scan"].to<JsonObject>();
    ro["service"] = m.rxService; ro["f0_khz"] = m.rxF0; ro["f1_khz"] = m.rxF1;
    ro["target_khz"] = m.rxTarget; ro["peak_khz"] = m.rxPeakF; ro["peak_dbm"] = m.rxPeakDbm;
  }
  serializeJson(doc, reqBody);

  if (!httpPostJson(cfg.endpoint, reqBody, cfg.apikey, "", respBody, code, errOut)) return false;
  if (code < 200 || code >= 300) {
    errOut = "Webhook HTTP " + String(code) + ": " + respBody.substring(0, 100);
    return false;
  }
  JsonDocument rdoc;
  if (!deserializeJson(rdoc, respBody)) {
    const char *txt = rdoc["reply"] | (rdoc["text"] | (rdoc["analysis"] | (rdoc["output"] | (rdoc["message"] | ""))));
    if (strlen(txt)) { replyOut = txt; return true; }
  }
  respBody.trim();
  if (respBody.length() == 0) { errOut = "Webhook boş yanıt döndürdü."; return false; }
  replyOut = respBody;
  return true;
}

//------------------------------------------------------------------------------
// Measurement History (LittleFS /history.json, up to 15 records)
//------------------------------------------------------------------------------
static void appendHistory(const Measurement &m) {
  if (!fsReady || !m.hasData) return;
  JsonDocument doc;
  if (LittleFS.exists("/history.json")) {
    File f = LittleFS.open("/history.json", "r");
    if (f) {
      if (deserializeJson(doc, f)) doc.to<JsonArray>();
      f.close();
    }
  }
  JsonArray arr = doc.is<JsonArray>() ? doc.as<JsonArray>() : doc.to<JsonArray>();
  uint32_t nextId = 1;
  for (JsonObject it : arr) {
    uint32_t id = it["id"] | 0;
    if (id >= nextId) nextId = id + 1;
  }
  while (arr.size() >= 15) arr.remove(0);

  JsonObject e = arr.add<JsonObject>();
  e["id"] = nextId;
  e["src"] = m.src;
  e["band"] = m.band.length() ? m.band : m.src;
  e["mode"] = m.mode;
  e["f0"] = m.f0; e["f1"] = m.f1; e["ft"] = m.ft; e["fd"] = m.fd; e["bw"] = m.bw;
  e["tswr"] = roundf(m.tswr * 100.0f) / 100.0f;
  e["bswr"] = roundf(m.bswr * 100.0f) / 100.0f;
  e["tr"]   = roundf(m.tr * 10.0f) / 10.0f;
  e["tx"]   = roundf(m.tx * 10.0f) / 10.0f;
  e["cal"]  = m.cal;
  if (m.curveN > 0) {
    JsonArray ca = e["curve"].to<JsonArray>();
    for (int i = 0; i < m.curveN; i++) ca.add(m.curve[i]);
  }
  if (m.hasS21)        e["extra"] = "S21 Max " + String(m.s21MaxDb, 1) + " dB, BW " + String(m.s21Bw) + " kHz";
  else if (m.hasTdr)   e["extra"] = "TDR " + String(m.tdrDist, 2) + " m (" + m.tdrKind + " " + String(m.tdrRefl, 0) + "%)";
  else if (m.hasMatch) e["extra"] = "L-Agi " + m.mType + " Q=" + String(m.mQ, 2);
  else if (m.hasLc)    e["extra"] = "LC " + m.lcKind + " " + String(m.lcF[0], 1);
  else if (m.hasRx)    e["extra"] = "RX P2 " + String(m.rxPeakF / 1000.0f, 3) + " MHz (~" + String(m.rxPeakDbm, 1) + " dBm, " + m.rxService + ")";
  e["note"] = m.lastReply.substring(0, 260);

  File wf = LittleFS.open("/history.json", "w");
  if (wf) {
    serializeJson(doc, wf);
    wf.close();
  }
}

//------------------------------------------------------------------------------
// UART Command Handler (NanoVNA-H4 <-> ESP32-C3)
//------------------------------------------------------------------------------
static void handleVnaCommand(const String &line) {
  Serial.println("[VNA->] " + line);

  if (line == "@PING") {
    vnaSendLine("@PONG " + cfg.prov + " " + (cfg.ssid.length() ? cfg.ssid : "YOK"));
    return;
  }

  if (line == "@OFF") {
    wifiOff();
    vnaSendLine("@BYE");
    return;
  }

  if (line == "@WIFI") {
    vnaSendLine("@STAT Wi-Fi ayar paneli başlatılıyor...");
    startApPortal(true);
    vnaSendLine("@AP");
    vnaSendLine("#WI-FI AYAR PANELİ AÇIK");
    vnaSendLine("Ağ adı (SSID): " + String(AP_SSID));
    if (cfg.apPass.length() >= 8) vnaSendLine("AP Şifresi: kayıtlı özel şifre");
    vnaSendLine("Panel adresi: http://192.168.4.1");
    if (WiFi.status() == WL_CONNECTED) {
      vnaSendLine("Yerel ağ: http://" + WiFi.localIP().toString());
    }
    vnaSendLine("#KULLANIM");
    vnaSendLine("Telefon veya PC ile ağa bağlanıp tarayıcıdan Wi-Fi, Gemini, OpenAI, Groq, Ollama veya Webhook ayarlayın.");
    vnaSendLine("#RF SESSİZ MOD");
    vnaSendLine("Ayar bitince AP KAPAT tuşuna basın: Wi-Fi kapanır ve ölçümlerde parazit oluşmaz.");
    vnaSendLine("@END");
    return;
  }

  if (line.startsWith("@AI ")) {
    Measurement m;
    if (!parseAiLine(line, m)) {
      vnaSendLine("@ERR Ölçüm verisi çözümlenemedi.");
      return;
    }
    lastMeas = m;

    if (cfg.ssid.length() == 0) {
      vnaSendLine("@ERR Wi-Fi ağı ayarlanmamış. Önce WI-FI tuşu ile 192.168.4.1 panelinden ağ ve API seçin.");
      return;
    }

    bool keepWifi = apActive;
    vnaSendLine("@STAT Wi-Fi bağlanıyor (" + cfg.ssid + ")...");
    if (!connectSta(13000)) {
      if (!keepWifi) wifiOff();
      vnaSendLine("@ERR Wi-Fi bağlantısı başarısız (" + cfg.ssid + "). Şifre ve 2.4 GHz sinyalini kontrol edin.");
      return;
    }

    String provLabel = cfg.prov;
    provLabel.toUpperCase();
    vnaSendLine("@STAT " + provLabel + " analiz ediyor...");
    ledRgb(0, 28, 0);   // Soft green while waiting for AI response

    String reply, err;
    bool ok = queryAI(lastMeas, reply, err);

    if (!keepWifi) wifiOff();   // Instant RF silence after AI reply!
    else ledSet(true);

    if (!ok) {
      vnaSendLine("@ERR " + sanitizeBodyLine(err));
      return;
    }

    lastMeas.lastReply = reply;
    appendHistory(lastMeas);
    String vnaText = formatForNanoVNA(reply);
    vnaSendLine("@OK");
    int s = 0, len = vnaText.length();
    while (s < len) {
      int nl = vnaText.indexOf('\n', s);
      if (nl < 0) nl = len;
      vnaSendLine(vnaText.substring(s, nl));
      s = nl + 1;
    }
    vnaSendLine("@END");
  }
}

//------------------------------------------------------------------------------
// Web Server API Endpoints
//------------------------------------------------------------------------------
static void touchAp() { apLastActivityMs = millis(); }

static void handleRoot() {
  touchAp();
  server.send_P(200, "text/html; charset=utf-8", WEB_INDEX_HTML);
}

static void handleGetConfig() {
  touchAp();
  JsonDocument doc;
  doc["ssid"] = cfg.ssid;
  doc["txp"] = cfg.txp;
  doc["apMin"] = cfg.apMin;
  doc["prov"] = cfg.prov;
  doc["model"] = cfg.model;
  doc["endpoint"] = cfg.endpoint;
  doc["hasKey"] = cfg.apikey.length() > 0;
  doc["maxTok"] = cfg.maxTok;
  doc["temp"] = cfg.temp;
  doc["prompt"] = cfg.prompt;
  doc["apIp"] = AP_IP.toString();
  doc["staIp"] = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "";
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handlePostConfig() {
  touchAp();
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"err\":\"Geçersiz JSON\"}");
    return;
  }
  String newSsid = doc["ssid"] | "";
  String newPass = doc["pass"] | "";
  bool ssidChanged = (newSsid != cfg.ssid);
  cfg.ssid = newSsid;
  if (newPass.length() > 0 || ssidChanged) cfg.pass = newPass;

  cfg.txp   = constrain(doc["txp"] | 8, 8, 20);
  cfg.apMin = constrain(doc["apMin"] | 10, 0, 60);
  String newApPass = doc["apPass"] | "";
  if (newApPass == "-") cfg.apPass = "";
  else if (newApPass.length() >= 8) cfg.apPass = newApPass;

  cfg.prov     = doc["prov"] | "gemini";
  cfg.model    = doc["model"] | "";
  cfg.endpoint = doc["endpoint"] | "";
  String newKey = doc["apikey"] | "";
  if (newKey.length() > 0) cfg.apikey = newKey;

  cfg.maxTok = constrain(doc["maxTok"] | 4096, 256, 8192);
  cfg.temp   = doc["temp"] | 0.3f;
  if (cfg.temp < 0.0f) cfg.temp = 0.0f;
  if (cfg.temp > 1.0f) cfg.temp = 1.0f;
  String newPrompt = doc["prompt"] | "";
  cfg.prompt = newPrompt.length() ? newPrompt : String(DEFAULT_PROMPT);

  saveConfig();
  applyTxPower(cfg.txp);

  String staIp = "";
  bool needReconnect = ssidChanged || newPass.length() > 0 || (WiFi.status() != WL_CONNECTED);
  if (cfg.ssid.length() > 0) {
    if (needReconnect) {
      WiFi.disconnect(false, false);
      if (connectSta(8000)) staIp = WiFi.localIP().toString();
    } else {
      staIp = WiFi.localIP().toString();
    }
  }
  ledSet(apActive);

  JsonDocument resp;
  resp["ok"] = true;
  resp["staIp"] = staIp;
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleScan() {
  touchAp();
  int n = WiFi.scanNetworks(false, false);
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (int i = 0; i < n && i < 20; i++) {
    String ss = WiFi.SSID(i);
    if (ss.length() == 0) continue;
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = ss;
    o["rssi"] = WiFi.RSSI(i);
    o["enc"]  = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
  }
  WiFi.scanDelete();
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleModels() {
  touchAp();
  if (cfg.prov == "webhook") {
    server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"Webhook modunda model adı isteğe bağlı etikettir.\"}");
    return;
  }
  if (cfg.ssid.length() == 0 || !connectSta(10000)) {
    server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"Önce Wi-Fi ayarını kaydedip bağlanın.\"}");
    return;
  }

  String url, resp, err;
  int code = 0;
  JsonDocument out;
  JsonArray list = out["models"].to<JsonArray>();

  if (cfg.prov == "gemini") {
    if (cfg.apikey.length() == 0) {
      server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"Önce Gemini API anahtarını kaydedin.\"}");
      return;
    }
    url = "https://generativelanguage.googleapis.com/v1beta/models?pageSize=100";
    if (!httpGetJson(url, "", cfg.apikey, resp, code, err) || code < 200 || code >= 300) {
      server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"Gemini model listesi alınamadı (HTTP " + String(code) + ")\"}");
      return;
    }
    JsonDocument filter;
    filter["models"][0]["name"] = true;
    filter["models"][0]["supportedGenerationMethods"] = true;
    JsonDocument rdoc;
    if (!deserializeJson(rdoc, resp, DeserializationOption::Filter(filter))) {
      for (JsonObject m : rdoc["models"].as<JsonArray>()) {
        bool genOk = false;
        for (const char *meth : m["supportedGenerationMethods"].as<JsonArray>()) {
          if (meth && strcmp(meth, "generateContent") == 0) { genOk = true; break; }
        }
        if (!genOk) continue;
        String name = m["name"] | "";
        if (name.startsWith("models/")) name.remove(0, 7);
        if (name.startsWith("gemini-") && name.indexOf("tts") < 0 && name.indexOf("live") < 0 && name.indexOf("embedding") < 0) {
          list.add(name);
          if (list.size() >= 40) break;
        }
      }
    }
  } else if (cfg.prov == "ollama") {
    url = cfg.endpoint.length() ? cfg.endpoint : String("http://192.168.1.100:11434/api/chat");
    int idx = url.indexOf("/api/");
    if (idx > 0) url = url.substring(0, idx) + "/api/tags";
    else url += "/api/tags";
    if (!httpGetJson(url, cfg.apikey, "", resp, code, err) || code < 200 || code >= 300) {
      server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"Ollama /api/tags erişilemedi (HTTP " + String(code) + ")\"}");
      return;
    }
    JsonDocument filter;
    filter["models"][0]["name"] = true;
    JsonDocument rdoc;
    if (!deserializeJson(rdoc, resp, DeserializationOption::Filter(filter))) {
      for (JsonObject m : rdoc["models"].as<JsonArray>()) {
        const char *nm = m["name"] | "";
        if (strlen(nm)) list.add(nm);
        if (list.size() >= 40) break;
      }
    }
  } else {
    // OpenAI-compatible (/v1/models)
    url = cfg.endpoint.length() ? cfg.endpoint : String("https://api.openai.com/v1/chat/completions");
    int idx = url.indexOf("/chat/completions");
    if (idx > 0) url = url.substring(0, idx) + "/models";
    if (!httpGetJson(url, cfg.apikey, "", resp, code, err) || code < 200 || code >= 300) {
      server.send(200, "application/json; charset=utf-8", "{\"ok\":false,\"err\":\"/models listesi alınamadı (HTTP " + String(code) + ")\"}");
      return;
    }
    JsonDocument filter;
    filter["data"][0]["id"] = true;
    JsonDocument rdoc;
    if (!deserializeJson(rdoc, resp, DeserializationOption::Filter(filter))) {
      for (JsonObject m : rdoc["data"].as<JsonArray>()) {
        const char *id = m["id"] | "";
        if (strlen(id)) list.add(id);
        if (list.size() >= 40) break;
      }
    }
  }

  out["ok"] = list.size() > 0;
  if (list.size() == 0) out["err"] = "Uygun metin modeli bulunamadı.";
  String js;
  serializeJson(out, js);
  server.send(200, "application/json; charset=utf-8", js);
}

static void handleTestAI() {
  touchAp();
  uint32_t t0 = millis();
  if (cfg.ssid.length() == 0) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"Önce Wi-Fi ağ adını kaydedin.\"}");
    return;
  }
  if (!connectSta(10000)) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"Wi-Fi bağlantısı kurulamadı.\"}");
    return;
  }
  Measurement sample;
  if (lastMeas.hasData) {
    sample = lastMeas;
  } else {
    sample.hasData = true; sample.src = "ant"; sample.itu = "R1"; sample.z0 = 50; sample.cal = "OK";
    sample.band = "20m"; sample.mode = "SSB";
    sample.blo = 14000; sample.bhi = 14350; sample.f0 = 13825; sample.f1 = 14525;
    sample.ft = 14200; sample.fd = 14080; sample.bw = 260;
    sample.tswr = 1.65f; sample.tr = 44.0f; sample.tx = 19.5f;
    sample.bswr = 1.18f; sample.dr = 54.2f; sample.dx = -1.8f;
    sample.elo = 1.28f; sample.ehi = 2.35f;
  }
  String reply, err;
  bool ok = queryAI(sample, reply, err);
  JsonDocument resp;
  resp["ok"] = ok;
  resp["ms"] = millis() - t0;
  if (ok) resp["reply"] = formatForNanoVNA(reply);
  else    resp["err"] = err;
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleGetLast() {
  touchAp();
  JsonDocument doc;
  doc["hasData"] = lastMeas.hasData;
  doc["src"] = lastMeas.src;
  doc["itu"] = lastMeas.itu;
  doc["z0"] = lastMeas.z0;
  doc["cal"] = lastMeas.cal;
  doc["band"] = lastMeas.band;
  doc["mode"] = lastMeas.mode;
  doc["blo"] = lastMeas.blo; doc["bhi"] = lastMeas.bhi;
  doc["f0"] = lastMeas.f0;   doc["f1"] = lastMeas.f1;
  doc["ft"] = lastMeas.ft;   doc["fd"] = lastMeas.fd; doc["bw"] = lastMeas.bw;
  doc["tswr"] = lastMeas.tswr; doc["tr"] = lastMeas.tr; doc["tx"] = lastMeas.tx;
  doc["bswr"] = lastMeas.bswr; doc["dr"] = lastMeas.dr; doc["dx"] = lastMeas.dx;
  doc["hasCab"] = lastMeas.hasCab;
  doc["cab"] = lastMeas.cab; doc["cst"] = lastMeas.cst;
  doc["clen"] = lastMeas.clen;
  doc["hasS21"] = lastMeas.hasS21;
  if (lastMeas.hasS21) {
    doc["s21MkDb"] = lastMeas.s21MkDb; doc["s21MaxDb"] = lastMeas.s21MaxDb;
    doc["s21MinDb"] = lastMeas.s21MinDb; doc["s21Bw"] = lastMeas.s21Bw;
  }
  doc["hasTdr"] = lastMeas.hasTdr;
  if (lastMeas.hasTdr) {
    doc["tdrKind"] = lastMeas.tdrKind; doc["tdrDist"] = lastMeas.tdrDist; doc["tdrRefl"] = lastMeas.tdrRefl;
  }
  doc["hasMatch"] = lastMeas.hasMatch;
  if (lastMeas.hasMatch) {
    doc["mType"] = lastMeas.mType; doc["mS"] = lastMeas.mS; doc["mP"] = lastMeas.mP; doc["mQ"] = lastMeas.mQ;
  }
  doc["hasLc"] = lastMeas.hasLc;
  if (lastMeas.hasLc) {
    doc["lcKind"] = lastMeas.lcKind; doc["lcU0"] = lastMeas.lcU0; doc["lcU1"] = lastMeas.lcU1;
    doc["lcF0"] = lastMeas.lcF[0]; doc["lcF1"] = lastMeas.lcF[1]; doc["lcF2"] = lastMeas.lcF[2]; doc["lcF3"] = lastMeas.lcF[3];
  }
  JsonArray ca = doc["curve"].to<JsonArray>();
  for (int i = 0; i < lastMeas.curveN; i++) ca.add(lastMeas.curve[i]);
  doc["reply"] = lastMeas.lastReply;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleReanalyze() {
  touchAp();
  if (!lastMeas.hasData) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"Henüz NanoVNA ölçümü alınmadı.\"}");
    return;
  }
  if (!connectSta(10000)) {
    server.send(200, "application/json", "{\"ok\":false,\"err\":\"Wi-Fi bağlantısı yok.\"}");
    return;
  }
  uint32_t t0 = millis();
  String reply, err;
  bool ok = queryAI(lastMeas, reply, err);
  JsonDocument resp;
  resp["ok"] = ok;
  resp["ms"] = millis() - t0;
  if (ok) { lastMeas.lastReply = reply; appendHistory(lastMeas); resp["reply"] = reply; }
  else    resp["err"] = err;
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json; charset=utf-8", out);
}

static void handleSleep() {
  server.send(200, "application/json", "{\"ok\":true}");
  pendingSleep = true;
  pendingSleepAt = millis() + 400;
}

static void handleReset() {
  prefs.begin("nanovna-ai", false);
  prefs.clear();
  prefs.end();
  server.send(200, "application/json", "{\"ok\":true}");
  delay(400);
  ESP.restart();
}

static void handleGetHistory() {
  touchAp();
  if (!fsReady || !LittleFS.exists("/history.json")) {
    server.send(200, "application/json; charset=utf-8", "[]");
    return;
  }
  File f = LittleFS.open("/history.json", "r");
  if (!f) { server.send(200, "application/json; charset=utf-8", "[]"); return; }
  server.streamFile(f, "application/json; charset=utf-8");
  f.close();
}

static void handleClearHistory() {
  touchAp();
  if (fsReady && LittleFS.exists("/history.json")) LittleFS.remove("/history.json");
  server.send(200, "application/json; charset=utf-8", "{\"ok\":true}");
}

static void handleOtaUpload() {
  touchAp();
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaErr = ""; otaOk = false;
    ledRgb(28, 0, 28);   // Purple while flashing OTA
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
      otaErr = Update.errorString();
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (otaErr.length() == 0 && Update.write(up.buf, up.currentSize) != up.currentSize) {
      otaErr = Update.errorString();
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (otaErr.length() == 0) {
      if (Update.end(true)) otaOk = true;
      else otaErr = Update.errorString();
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaErr = "Yükleme yarıda kesildi.";
  }
}

static void handleOtaDone() {
  touchAp();
  JsonDocument resp;
  resp["ok"] = otaOk;
  if (!otaOk) resp["err"] = otaErr.length() ? otaErr : String("OTA güncelleme başarısız");
  String out;
  serializeJson(resp, out);
  server.send(200, "application/json; charset=utf-8", out);
  if (otaOk) {
    pendingRestart = true;
    pendingRestartAt = millis() + 700;
  } else {
    ledSet(apActive);
  }
}

static void handleCaptiveRedirect() {
  touchAp();
  server.sendHeader("Location", String("http://") + AP_IP.toString() + "/", true);
  server.send(302, "text/plain", "");
}

static void startWebRoutes() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handlePostConfig);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/models", HTTP_GET, handleModels);
  server.on("/api/test", HTTP_POST, handleTestAI);
  server.on("/api/last", HTTP_GET, handleGetLast);
  server.on("/api/reanalyze", HTTP_POST, handleReanalyze);
  server.on("/api/history", HTTP_GET, handleGetHistory);
  server.on("/api/history/clear", HTTP_POST, handleClearHistory);
  server.on("/api/ota", HTTP_POST, handleOtaDone, handleOtaUpload);
  server.on("/api/sleep", HTTP_POST, handleSleep);
  server.on("/api/reset", HTTP_POST, handleReset);
  // Captive portal probes (Android, iOS, Windows)
  server.on("/generate_204", HTTP_GET, handleCaptiveRedirect);
  server.on("/hotspot-detect.html", HTTP_GET, handleCaptiveRedirect);
  server.on("/connecttest.txt", HTTP_GET, handleCaptiveRedirect);
  server.on("/fwlink", HTTP_GET, handleCaptiveRedirect);
  server.onNotFound(handleCaptiveRedirect);
}

//------------------------------------------------------------------------------
// Setup & Main Loop
//------------------------------------------------------------------------------
static String usbBuf;

static void printStatusUsb() {
  Serial.printf("[STATUS] ap=%d clients=%u apIP=%s sta=%d staIP=%s tx=%.2fdBm cfgSSID='%s' prov=%s\n",
                apActive ? 1 : 0, WiFi.softAPgetStationNum(),
                WiFi.softAPIP().toString().c_str(),
                WiFi.status() == WL_CONNECTED ? 1 : 0,
                WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-",
                WiFi.getTxPower() * 0.25f, cfg.ssid.c_str(), cfg.prov.c_str());
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  pinMode(BOOT_BTN_PIN, INPUT_PULLUP);
  // Brief startup glow on WS2812 RGB LED (GPIO10) so user immediately sees board is alive
  ledRgb(0, 26, 26);
  delay(220);
  ledRgb(0, 0, 0);

  Serial.begin(115200);
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);   // Never block when running untethered on battery inside NanoVNA-H4
#endif
  Serial1.begin(VNA_BAUD, SERIAL_8N1, VNA_RX_PIN, VNA_TX_PIN);
  uartBuf.reserve(960);

  fsReady = LittleFS.begin(true);
  loadConfig();
  WiFi.persistent(false);

  if (cfg.ssid.length() == 0) {
    // First-time setup: open NanoVNA-AI web panel automatically (RGB LED glows BLUE)
    startApPortal(false);
  } else {
    // Normal operation: start RF-silent (Wi-Fi OFF, RGB LED OFF)
    wifiOff();
  }
}

void loop() {
  // 0. Optional USB Serial debug commands (status / ap / off)
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      usbBuf.trim();
      if (usbBuf == "status") printStatusUsb();
      else if (usbBuf == "ap") startApPortal(true);
      else if (usbBuf == "off") wifiOff();
      usbBuf = "";
    } else if (usbBuf.length() < 64) {
      usbBuf += c;
    }
  }

  // 1. Read commands from NanoVNA-H4 UART (GPIO20/21)
  while (Serial1.available()) {
    char c = (char)Serial1.read();
    if (c == '\r') continue;
    if (c == '\n') {
      uartBuf.trim();
      if (uartBuf.length() > 0 && uartBuf[0] == '@') {
        handleVnaCommand(uartBuf);
      }
      uartBuf = "";
    } else if (uartBuf.length() < 920) {
      uartBuf += c;
    }
  }

  // 2. Service Captive Portal & Web Config Server if AP mode is open
  if (apActive) {
    dnsServer.processNextRequest();
    server.handleClient();

    if (pendingRestart && millis() >= pendingRestartAt) {
      pendingRestart = false;
      ESP.restart();
    } else if (pendingSleep && millis() >= pendingSleepAt) {
      pendingSleep = false;
      wifiOff();
    } else if (cfg.ssid.length() > 0 && cfg.apMin > 0 &&
               (millis() - apLastActivityMs) >= (uint32_t)cfg.apMin * 60000UL) {
      Serial.println("[AP] Inactivity timeout -> RF silent mode");
      wifiOff();
    }
  }

  // 3. Onboard BOOT button (GPIO9): hold 2 seconds to toggle AP Web Panel
  if (digitalRead(BOOT_BTN_PIN) == LOW) {
    if (btnDownAt == 0) { btnDownAt = millis(); btnHandled = false; }
    else if (!btnHandled && millis() - btnDownAt >= 2000) {
      btnHandled = true;
      if (apActive) wifiOff();
      else startApPortal(true);
    }
  } else {
    btnDownAt = 0;
    btnHandled = false;
  }

  delay(5);
}
