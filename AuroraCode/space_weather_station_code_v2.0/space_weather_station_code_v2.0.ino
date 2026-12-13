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

Libraries: Adafruit NeoPixel. Everything else comes with the ESP32 board package.
The web page is in the page.h tab.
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

#define HOSTNAME "aurora-lamp"  // hotspot name, and the lamp answers at http://aurora-lamp.local

const unsigned long FETCH_EVERY = 5 * 60 * 1000UL;  // NOAA refreshes the forecast about every 5 minutes
const unsigned long AP_LINGER = 30 * 1000UL;        // hotspot stays up after joining Wi-Fi so the setup page can show the new address
const unsigned long AP_FALLBACK = 20 * 1000UL;      // open the hotspot after this long without Wi-Fi
const unsigned long WIFI_RETRY = 60 * 1000UL;

// All settings, saved in flash (Preferences) and editable on the web page.
struct Settings {
  String ssid, pass;
  int lat = 65, lon = 25;            // Oulu. lon is stored 0..359 because that is what NOAA uses
  int thresh = 50;                   // aurora animation starts when probability >= thresh %
  int idleAnim = 0, auroraAnim = 2;  // indexes into ANIMS below
  int ledNum = 4, brightness = 255, ledPin = 26;
  bool located = false;              // false until coordinates were set by hand or looked up once
} cfg;

Preferences prefs;
WebServer server(80);
DNSServer dns;
Adafruit_NeoPixel strip(cfg.ledNum, cfg.ledPin, NEO_GRB + NEO_KHZ800);

volatile int auroraNow = -1;       // last aurora probability in %, -1 = no data yet
volatile bool ledsChanged = true;  // stops the running animation so new settings apply at once
volatile bool refetch = false;     // location changed: fetch the forecast again now
bool apOn = false;
unsigned long upSince = 0, downSince = 0, lastTry = 0;


//******* LED ANIMATIONS *******
// Every animation draws frames with frame(); it returns false when settings changed,
// and the animation should then return so the new settings take effect.

bool frame(int wait) {
  strip.show();
  delay(wait);
  return !ledsChanged;
}

// Input a value 0 to 255 to get a color value.
// The colours are a transition r - g - b - back to r.
uint32_t Wheel(byte WheelPos) {
  WheelPos = 255 - WheelPos;
  if (WheelPos < 85) return strip.Color(255 - WheelPos * 3, 0, WheelPos * 3);
  if (WheelPos < 170) {
    WheelPos -= 85;
    return strip.Color(0, WheelPos * 3, 255 - WheelPos * 3);
  }
  WheelPos -= 170;
  return strip.Color(WheelPos * 3, 255 - WheelPos * 3, 0);
}

void rainbow(uint8_t wait) {
  for (int j = 0; j < 256; j++) {
    for (int i = 0; i < strip.numPixels(); i++) strip.setPixelColor(i, Wheel((i + j) & 255));
    if (!frame(wait)) return;
  }
}

// Same, but the rainbow is spread evenly over the whole strip
void rainbowCycle(uint8_t wait) {
  for (int j = 0; j < 256 * 5; j++) {  // 5 cycles of all colors on wheel
    for (int i = 0; i < strip.numPixels(); i++) strip.setPixelColor(i, Wheel(((i * 256 / strip.numPixels()) + j) & 255));
    if (!frame(wait)) return;
  }
}

// Theatre-style crawling lights with rainbow effect
void theaterChaseRainbow(uint8_t wait) {
  for (int j = 0; j < 256; j++) {  // cycle all 256 colors in the wheel
    for (int q = 0; q < 3; q++) {
      strip.clear();
      for (int i = q; i < strip.numPixels(); i += 3) strip.setPixelColor(i, Wheel((i + j) % 255));  // every third pixel on
      if (!frame(wait)) return;
    }
  }
}

// Green pulse along a sine wave
void breathe(int wait) {
  for (int j = -45; j < 225; j++) {
    int col = 127 + 127 * sin(radians(j));
    strip.fill(strip.Color(0, col, 0));
    if (!frame(wait)) return;
  }
}

// To add your own animation, write a function above and add a line here; it shows up on the web page.
struct Anim { const char* name; void (*run)(); };
const Anim ANIMS[] = {
  { "Rainbow cycle", [] { rainbowCycle(20); } },
  { "Rainbow", [] { rainbow(20); } },
  { "Green breathe", [] { breathe(10); } },
  { "Theater chase", [] { theaterChaseRainbow(50); } },
  { "Off", [] { strip.clear(); frame(200); } },
};
const int ANIM_COUNT = sizeof(ANIMS) / sizeof(ANIMS[0]);


//******* SETTINGS *******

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

// Guess coordinates from the network's public IP address (city level, plenty for whole degrees).
// shortcut: ip-api.com free tier is for non-commercial use only, swap the URL if the lamp is sold.
bool locate() {
  HTTPClient http;
  bool ok = false;
  http.begin("http://ip-api.com/json/?fields=lat,lon");
  if (http.GET() == HTTP_CODE_OK) {
    String b = http.getString();
    int i = b.indexOf("\"lat\":"), k = b.indexOf("\"lon\":");
    if (i >= 0 && k >= 0) {
      cfg.lat = lround(b.substring(i + 6).toFloat());
      cfg.lon = normLon(lround(b.substring(k + 6).toFloat()));
      cfg.located = true;
      saveCfg();
      refetch = true;
      ok = true;
      Serial.printf("Located: lat %d, lon %d\n", cfg.lat, cfg.lon);
    }
  }
  http.end();
  return ok;
}


//******* TASKS *******

// Core 0: download the aurora forecast every few minutes.
void auroraTask(void*) {
  unsigned long last = 0;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED && (!last || refetch || millis() - last > FETCH_EVERY)) {
      if (!cfg.located) locate();
      refetch = false;
      int a = getAurora(cfg.lon, cfg.lat);
      if (a >= 0) auroraNow = a;
      last = (millis() - (a < 0 ? FETCH_EVERY - 60000 : 0)) | 1;  // on error retry in a minute
      Serial.printf("Latitude: %d, Longitude: %d, Aurora: %d%%\n", cfg.lat, cfg.lon, a);
    }
    delay(1000);
  }
}

// Core 1: play the standby animation, or the aurora animation when probability >= threshold.
// Without data (no Wi-Fi yet) the standby animation plays.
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
    ANIMS[auroraNow >= cfg.thresh ? cfg.auroraAnim : cfg.idleAnim].run();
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

void handleState() {
  String j = "{\"aurora\":" + String(auroraNow) + ",\"lat\":" + cfg.lat + ",\"lon\":" + (cfg.lon > 180 ? cfg.lon - 360 : cfg.lon) + ",\"thresh\":" + cfg.thresh + ",\"idle\":" + cfg.idleAnim + ",\"auroraAnim\":" + cfg.auroraAnim + ",\"leds\":" + cfg.ledNum + ",\"bright\":" + cfg.brightness + ",\"pin\":" + cfg.ledPin + ",\"ssid\":\"" + jsonEsc(cfg.ssid) + "\",\"connected\":" + (WiFi.status() == WL_CONNECTED ? "true" : "false") + ",\"ip\":\"" + WiFi.localIP().toString() + "\",\"ap\":" + (apOn ? "true" : "false") + ",\"host\":\"" HOSTNAME "\",\"anims\":[";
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
  if (!locate()) return server.send(502, "text/plain", "Location lookup failed");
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
