/*
ESP32 Space Weather Station code v2.0
Developed by Aleksi Myllymäki, Gleb Bulygin, and Megumi Iwata
for Mobile Fab Lab Oulu

How it works:
 * First start: the lamp opens a Wi-Fi hotspot called "aurora-lamp".
   Join it with your phone and a setup page opens (or browse to http://192.168.4.1).
   Pick your Wi-Fi; the lamp joins it, shows its new address and closes the hotspot.
 * After that, every setting lives at http://aurora-lamp.local (or the lamp's IP address).
 * If the saved Wi-Fi can't be reached for 20 s, the hotspot opens again so you can fix it.

Libraries: Adafruit NeoPixel and FastLED. Everything else comes with the ESP32 board package.
The web page is in the page.h tab, the LED animations in the animations.h tab.
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <Adafruit_NeoPixel.h>
#include "page.h"
#include "animations.h"

#define HOSTNAME "aurora-lamp"  // hotspot name, and the lamp answers at http://aurora-lamp.local

const unsigned long FETCH_EVERY = 5 * 60 * 1000UL;  // NOAA refreshes the forecast about every 5 minutes
const unsigned long AP_LINGER = 30 * 1000UL;        // hotspot stays up after joining Wi-Fi so the setup page can show the new address
const unsigned long AP_FALLBACK = 20 * 1000UL;      // open the hotspot after this long without Wi-Fi
const unsigned long WIFI_RETRY = 60 * 1000UL;
const unsigned long TZ_EVERY = 6 * 3600 * 1000UL;   // re-read the UTC offset so daylight saving changes are picked up

const uint32_t MAX_MA = 1500;  // LED current limit in mA, so the USB supply and cable stay safe

// All settings, saved in flash (Preferences) and editable on the web page.
// Only the loop task (which also runs the web page) writes cfg; the other tasks only read its numbers.
struct Settings {
  String ssid, pass;
  int lat = 65, lon = 25;            // Oulu. lon is stored 0..359 because that is what NOAA uses
  int thresh = 50;                   // aurora animation starts when probability >= thresh %
  int idleAnim = 0, auroraAnim = 4;  // positions in ANIMS (animations.h): Rainbow cycle, Aurora
  int ledNum = 4, brightness = 255, ledPin = 26;
  bool located = false;              // false until coordinates were set by hand or looked up once
  String sched;                      // when the standby animation is on, "07:00-09:00,18:00-23:00"; empty = all day
  int win[4][2], winCount = 0;       // sched parsed to minutes after midnight
} cfg;

Preferences prefs;
WebServer server(80);
DNSServer dns;
Adafruit_NeoPixel strip(cfg.ledNum, cfg.ledPin, NEO_GRB + NEO_KHZ800);

volatile int auroraNow = -1;       // last aurora probability in %, -1 = no data yet
volatile bool ledsChanged = true;  // stops the running animation so new settings apply at once
volatile bool refetch = false;     // location changed: fetch the forecast again now
volatile bool locateDone = false;  // first location lookup tried, the forecast can be fetched
bool apOn = false;
unsigned long upSince = 0, downSince = 0, lastTry = 0, lastTz = 0;


// Draws one frame of an animation (see animations.h); false means settings changed and the animation should stop.
bool frame(int wait) {
  // Estimate the current: a WS2812B draws about 20 mA per color channel at full, plus ~1 mA idle.
  // Over the limit, dim this frame just enough (the animations redraw every frame, so nothing is lost).
  uint8_t* px = strip.getPixels();
  uint32_t n = strip.numPixels(), sum = 0;
  for (uint32_t i = 0; i < n * 3; i++) sum += px[i];
  uint32_t colorMa = sum * 20 / 255, budget = MAX_MA > n ? MAX_MA - n : 0;
  if (colorMa > budget)
    for (uint32_t i = 0; i < n * 3; i++) px[i] = px[i] * budget / colorMa;
  strip.show();
  delay(wait);
  return !ledsChanged;
}


//******* SETTINGS *******

// Parses "HH:MM-HH:MM,..." (up to 4 intervals) into c.win; false if malformed.
bool parseSched(const String& s, Settings& c) {
  c.sched = s;
  c.winCount = 0;
  for (int i = 0; i < (int)s.length();) {
    int h1, m1, h2, m2, n = 0;
    if (c.winCount == 4 || sscanf(s.c_str() + i, "%2d:%2d-%2d:%2d%n", &h1, &m1, &h2, &m2, &n) != 4 || n != 11
        || h1 > 23 || m1 > 59 || h2 > 23 || m2 > 59 || h1 < 0 || m1 < 0 || h2 < 0 || m2 < 0 || h1 * 60 + m1 == h2 * 60 + m2)
      return false;
    c.win[c.winCount][0] = h1 * 60 + m1;
    c.win[c.winCount++][1] = h2 * 60 + m2;
    i += n;
    if (i < (int)s.length() && s[i++] != ',') return false;
  }
  return true;
}

// Standby animation allowed now? Yes when no schedule is set or the clock is not known yet.
bool standbyOn() {
  struct tm t;
  if (!cfg.winCount || !getLocalTime(&t, 0)) return true;
  int m = t.tm_hour * 60 + t.tm_min;
  for (int i = 0; i < cfg.winCount; i++) {
    int a = cfg.win[i][0], b = cfg.win[i][1];
    if (a < b ? m >= a && m < b : m >= a || m < b) return true;  // a > b runs past midnight
  }
  return false;
}

void loadCfg() {
  prefs.begin("aurora");
  cfg.ssid = prefs.getString("ssid", "");
  cfg.pass = prefs.getString("pass", "");
  cfg.lat = prefs.getInt("lat", cfg.lat);
  cfg.lon = prefs.getInt("lon", cfg.lon);
  cfg.thresh = prefs.getInt("thresh", cfg.thresh);
  cfg.idleAnim = constrain(prefs.getInt("idle", cfg.idleAnim), 0, ANIM_COUNT - 1);
  cfg.auroraAnim = constrain(prefs.getInt("aurora", cfg.auroraAnim), 0, ANIM_COUNT - 1);
  cfg.ledNum = prefs.getInt("leds", cfg.ledNum);
  cfg.brightness = prefs.getInt("bright", cfg.brightness);
  cfg.ledPin = prefs.getInt("pin", cfg.ledPin);
  cfg.located = prefs.getBool("located", false);
  if (!parseSched(prefs.getString("sched", ""), cfg)) parseSched("", cfg);
}

void saveCfg() {
  prefs.putString("ssid", cfg.ssid);
  prefs.putString("pass", cfg.pass);
  prefs.putInt("lat", cfg.lat);
  prefs.putInt("lon", cfg.lon);
  prefs.putInt("thresh", cfg.thresh);
  prefs.putInt("idle", cfg.idleAnim);
  prefs.putInt("aurora", cfg.auroraAnim);
  prefs.putInt("leds", cfg.ledNum);
  prefs.putInt("bright", cfg.brightness);
  prefs.putInt("pin", cfg.ledPin);
  prefs.putBool("located", cfg.located);
  prefs.putString("sched", cfg.sched);
}

int normLon(int lon) { return ((lon % 360) + 360) % 360; }  // -180..180 -> 0..359


//******* INTERNET *******

// getAurora returns the aurora probability in % for the given point, or -1 on error.
// The file lists every point as "[longitude, latitude, probability]".
int getAurora(int lon, int lat) {
  WiFiClientSecure client;
  client.setInsecure();  // public data and nothing secret is sent, so skip shipping a CA certificate that would expire
  HTTPClient http;
  int aurora = -1;
  if (http.begin(client, "https://services.swpc.noaa.gov/json/ovation_aurora_latest.json") && http.GET() == HTTP_CODE_OK) {
    WiFiClient* s = http.getStreamPtr();
    s->setTimeout(5000);
    char key[20];
    snprintf(key, sizeof(key), "[%d, %d, ", lon, lat);
    if (s->find(key)) {
      int v = s->parseInt();
      if (v >= 0 && v <= 100) aurora = v;  // filter false readings
    }
  } else {
    Serial.println("Error while getting the data");
  }
  http.end();
  return aurora;
}

// Looks up the network's public IP address: sets the clock's time zone, and the coordinates when setCoords
// (city level, plenty for whole degrees).
// shortcut: ip-api.com free tier is for non-commercial use only, swap the URL if the lamp is sold.
bool locate(bool setCoords) {
  HTTPClient http;
  bool ok = false;
  http.setTimeout(5000);
  http.begin("http://ip-api.com/json/?fields=lat,lon,offset");
  if (http.GET() == HTTP_CODE_OK) {
    String b = http.getString();
    int i = b.indexOf("\"lat\":"), k = b.indexOf("\"lon\":"), o = b.indexOf("\"offset\":");
    if (o >= 0) {
      configTime(b.substring(o + 9).toInt(), 0, "pool.ntp.org", "time.google.com");  // offset already includes daylight saving
      ok = true;
    }
    if (setCoords && i >= 0 && k >= 0) {
      cfg.lat = lround(b.substring(i + 6).toFloat());
      cfg.lon = normLon(lround(b.substring(k + 6).toFloat()));
      cfg.located = true;
      saveCfg();
      refetch = true;
      Serial.printf("Located: lat %d, lon %d\n", cfg.lat, cfg.lon);
    } else if (setCoords) ok = false;
  }
  http.end();
  return ok;
}


//******* TASKS *******

// Core 0: download the aurora forecast every few minutes.
void auroraTask(void*) {
  unsigned long last = 0;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED && locateDone && (!last || refetch || millis() - last > FETCH_EVERY)) {
      refetch = false;
      int a = getAurora(cfg.lon, cfg.lat);
      if (a >= 0) auroraNow = a;
      last = (millis() - (a < 0 ? FETCH_EVERY - 60000 : 0)) | 1;  // on error retry in a minute
      Serial.printf("Latitude: %d, Longitude: %d, Aurora: %d%%\n", cfg.lat, cfg.lon, a);
    }
    delay(1000);
  }
}

// Core 1: play the aurora animation when probability >= threshold, else the standby animation
// during its scheduled times and nothing outside them. Without data (no Wi-Fi yet) standby plays.
void ledTask(void*) {
  strip.begin();
  for (;;) {
    if (ledsChanged) {
      ledsChanged = false;
      strip.clear();
      strip.show();  // blank the old pin before switching
      strip.updateLength(cfg.ledNum);
      strip.setPin(cfg.ledPin);
      strip.setBrightness(cfg.brightness);
    }
    ANIMS[auroraNow >= cfg.thresh ? cfg.auroraAnim : standbyOn() ? cfg.idleAnim : ANIM_COUNT - 1].run();  // last = Off
  }
}


//******* WEB PAGE *******

String jsonEsc(const String& s) {
  String o;
  for (char c : s) {
    if ((uint8_t)c < 0x20) continue;
    if (c == '"' || c == '\\') o += '\\';
    o += c;
  }
  return o;
}

String clockNow() {
  struct tm t;
  char b[6] = "";
  if (getLocalTime(&t, 0)) strftime(b, sizeof(b), "%H:%M", &t);
  return b;
}

void handleState() {
  String j = "{\"aurora\":" + String(auroraNow) + ",\"lat\":" + cfg.lat + ",\"lon\":" + (cfg.lon > 180 ? cfg.lon - 360 : cfg.lon) + ",\"thresh\":" + cfg.thresh + ",\"idle\":" + cfg.idleAnim + ",\"auroraAnim\":" + cfg.auroraAnim + ",\"leds\":" + cfg.ledNum + ",\"bright\":" + cfg.brightness + ",\"pin\":" + cfg.ledPin + ",\"ssid\":\"" + jsonEsc(cfg.ssid) + "\",\"connected\":" + (WiFi.status() == WL_CONNECTED ? "true" : "false") + ",\"ip\":\"" + WiFi.localIP().toString() + "\",\"ap\":" + (apOn ? "true" : "false") + ",\"host\":\"" HOSTNAME "\",\"sched\":\"" + jsonEsc(cfg.sched) + "\",\"time\":\"" + clockNow() + "\",\"anims\":[";
  for (int i = 0; i < ANIM_COUNT; i++) j += String(i ? "," : "") + "\"" + ANIMS[i].name + "\"";
  server.send(200, "application/json", j + "]}");
}

void handleScan() {
  if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();  // a scan fails while the lamp keeps retrying a missing network
  int n = WiFi.scanNetworks();
  String j = "[";
  for (int i = 0; i < n; i++) {
    j += String(i ? "," : "") + "{\"ssid\":\"" + jsonEsc(WiFi.SSID(i)) + "\",\"rssi\":" + WiFi.RSSI(i) + ",\"open\":" + (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false") + "}";
  }
  WiFi.scanDelete();
  if (WiFi.status() != WL_CONNECTED && cfg.ssid.length()) WiFi.begin(cfg.ssid, cfg.pass);
  server.send(200, "application/json", j + "]");
}

void handleWifi() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.isEmpty() || ssid.length() > 32 || (pass.length() && (pass.length() < 8 || pass.length() > 63)))
    return server.send(400, "text/plain", "Wi-Fi name must be 1-32 characters and the password empty or 8-63 characters");
  cfg.ssid = ssid;
  cfg.pass = pass;
  saveCfg();
  server.send(200, "text/plain", "ok");
  WiFi.disconnect();
  WiFi.begin(cfg.ssid, cfg.pass);
  lastTry = millis();
}

// Reads a number field; true if it is missing or valid. Decimals are rounded.
bool num(const char* key, long lo, long hi, int& out) {
  if (!server.hasArg(key)) return true;
  String v = server.arg(key);
  v.trim();
  char* end;
  double d = strtod(v.c_str(), &end);
  if (v.isEmpty() || *end || d < lo || d > hi) return false;
  out = lround(d);
  return true;
}

#define FIELD(key, lo, hi, dst) \
  if (!num(key, lo, hi, dst)) return server.send(400, "text/plain", "Invalid " key);

void handleSettings() {
  Settings n = cfg;
  FIELD("lat", -90, 90, n.lat);
  FIELD("lon", -180, 360, n.lon);
  FIELD("thresh", 0, 100, n.thresh);
  FIELD("idle", 0, ANIM_COUNT - 1, n.idleAnim);
  FIELD("auroraAnim", 0, ANIM_COUNT - 1, n.auroraAnim);
  FIELD("leds", 1, 1000, n.ledNum);
  FIELD("bright", 0, 255, n.brightness);
  FIELD("pin", 0, 48, n.ledPin);
  bool pinOk = GPIO_IS_VALID_OUTPUT_GPIO(n.ledPin);
#if CONFIG_IDF_TARGET_ESP32
  pinOk = pinOk && (n.ledPin < 6 || n.ledPin > 11);  // wired to the flash chip; driving them crashes the board
#endif
  if (!pinOk) return server.send(400, "text/plain", "Invalid pin: not an output pin on this board");
  if (server.hasArg("sched") && !parseSched(server.arg("sched"), n))
    return server.send(400, "text/plain", "Invalid schedule: use up to 4 intervals, and start and end must differ");
  n.lon = normLon(n.lon);
  if (n.lat != cfg.lat || n.lon != cfg.lon) {
    n.located = true;
    refetch = true;
  }
  cfg = n;
  saveCfg();
  ledsChanged = true;
  server.send(200, "text/plain", "ok");
}

void handleLocate() {
  if (WiFi.status() != WL_CONNECTED) return server.send(503, "text/plain", "The lamp is not on the internet yet");
  if (!locate(true)) return server.send(502, "text/plain", "Location lookup failed");
  handleState();
}


//******* WI-FI *******

void startAP() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(HOSTNAME);
  dns.start(53, "*", WiFi.softAPIP());  // every name points to the lamp, so phones pop up the setup page
  apOn = true;
  Serial.println("Hotspot \"" HOSTNAME "\" open, setup page at http://192.168.4.1");
}

void stopAP() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOn = false;
  Serial.println("Hotspot closed");
}


void setup() {
  Serial.begin(115200);
  loadCfg();

  xTaskCreatePinnedToCore(ledTask, "runNeopixel", 4096, NULL, 1, NULL, 1);
  xTaskCreatePinnedToCore(auroraTask, "readAurora", 12000, NULL, 1, NULL, 0);

  WiFi.setHostname(HOSTNAME);  // routers list the lamp under this name
  WiFi.mode(WIFI_STA);
  if (cfg.ssid.isEmpty()) startAP();
  else WiFi.begin(cfg.ssid, cfg.pass);
  lastTry = millis();

  server.on("/", [] { server.send(200, "text/html", PAGE); });
  server.on("/api/state", handleState);
  server.on("/api/scan", handleScan);
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.on("/api/settings", HTTP_POST, handleSettings);
  server.on("/api/locate", HTTP_POST, handleLocate);
  server.onNotFound([] {
    if (!apOn) return server.send(404, "text/plain", "Not found");
    // phones probe a known URL to detect hotspots; redirecting it opens the setup page
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
    server.send(302, "text/plain", "");
  });
  server.begin();
}


void loop() {
  if (apOn) dns.processNextRequest();
  server.handleClient();

  if (WiFi.status() == WL_CONNECTED) {
    if (!upSince) {
      upSince = millis() | 1;
      Serial.println("Connected to " + cfg.ssid + ", open http://" + WiFi.localIP().toString() + " or http://" HOSTNAME ".local");
      static bool mdns = false;
      if (!mdns && MDNS.begin(HOSTNAME)) {
        MDNS.addService("http", "tcp", 80);
        mdns = true;
      }
    }
    // Time zone (and the first location) from the network; here, not in the forecast task, so only this task writes cfg
    if (!lastTz || millis() - lastTz > TZ_EVERY) {
      bool ok = locate(!cfg.located);
      lastTz = (millis() - (ok ? 0 : TZ_EVERY - 60000)) | 1;  // on error retry in a minute
      locateDone = true;
    }
    downSince = 0;
    if (apOn && millis() - upSince > AP_LINGER) stopAP();
  } else {
    upSince = 0;
    if (!downSince) downSince = millis() | 1;
    if (!apOn && millis() - downSince > AP_FALLBACK) startAP();
    if (cfg.ssid.length() && millis() - lastTry > WIFI_RETRY) {
      WiFi.begin(cfg.ssid, cfg.pass);
      lastTry = millis();
    }
  }
  delay(2);
}
