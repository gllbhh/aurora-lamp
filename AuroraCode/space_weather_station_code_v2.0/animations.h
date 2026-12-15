// LED animations of the lamp. Each one shows up by name on the web page.
//
// To add your own: write a function that draws a few seconds of frames with frame(ms) and
// returns early when frame() returns false (settings changed), then add a line to ANIMS at the bottom.
//
// Aurora, Pacifica, Colorwaves and Candle are ported from WLED (https://kno.wled.ge,
// github.com/wled/WLED, wled00/FX.cpp and palettes.cpp) with WLED's default speed,
// intensity and palette. WLED is (c) Christian Schwinne and WLED contributors, EUPL 1.2.
// FastLED is used only for its color and math helpers; Adafruit NeoPixel still drives the LEDs.
#pragma once
#include <FastLED.h>
#include <Adafruit_NeoPixel.h>
#include <vector>

extern Adafruit_NeoPixel strip;
bool frame(int wait);  // in the main sketch: show, wait, false when settings changed


//******* CLASSIC ANIMATIONS *******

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
// One slow breath per call: inhale for half of `ms`, exhale for the other half.
void breathe(int ms) {
  for (int t = 0; t < ms; t += 20) {
    float x = (1 - cosf(2 * PI * t / ms)) / 2;   // 0 -> 1 -> 0, easing in and out like a breath
    int col = 3 + 252 * powf(x, 2.2f);           // gamma so the fade looks even to the eye; never fully dark
    strip.fill(strip.Color(0, col, 0));
    if (!frame(20)) return;
  }
}


//******* WLED ANIMATIONS *******
// A WLED effect draws one frame into leds[] per call; play() calls it at WLED's 42 fps.

std::vector<CRGB> leds;
uint32_t fxNow;  // effect clock in ms (WLED's strip.now)
const int FRAMETIME = 1000 / 42;

// WLED's beat helpers, run on fxNow so an effect can speed up its own clock
uint16_t beat88_t(uint16_t bpm88) { return (fxNow * bpm88 * 280) >> 16; }
uint16_t beat16_t(uint16_t bpm) { return beat88_t(bpm << 8); }
uint8_t beat8_t(uint16_t bpm) { return beat16_t(bpm) >> 8; }
uint16_t beatsin88_t(uint16_t bpm88, uint16_t lo, uint16_t hi) { return lo + scale16(sin16(beat88_t(bpm88)) + 32768, hi - lo); }
uint16_t beatsin16_t(uint16_t bpm, uint16_t lo, uint16_t hi) { return lo + scale16(sin16(beat16_t(bpm)) + 32768, hi - lo); }
uint8_t beatsin8_t(uint16_t bpm, uint8_t lo, uint8_t hi) { return lo + scale8(sin8(beat8_t(bpm)), hi - lo); }

// WLED squeezes palette indexes to 0..240 so the last color doesn't blend back into the first
CRGB paletteColor(const CRGBPalette16& p, uint8_t i, uint8_t bri = 255) {
  return ColorFromPalette(p, scale8(i, 240), bri, LINEARBLEND_NOWRAP);
}

// Runs an effect for about 10 s (so the lamp can switch on an aurora alert), or until settings change.
// WLED applies gamma 2.2 on output and its palettes are tuned for that, so we do the same
// unless gamma is false (brighter mid-tones, used by Aurora).
void play(void (*fx)(int n), bool gamma = true) {
  static uint8_t g22[256];
  if (!g22[255])
    for (int i = 0; i < 256; i++) g22[i] = lround(powf(i / 255.0f, 2.2f) * 255);
  for (int f = 0; f < 10000 / FRAMETIME; f++) {
    int n = strip.numPixels();
    leds.resize(n);
    fxNow = millis();
    fx(n);
    for (int i = 0; i < n; i++) strip.setPixelColor(i, gamma ? strip.Color(g22[leds[i].r], g22[leds[i].g], g22[leds[i].b]) : strip.Color(leds[i].r, leds[i].g, leds[i].b));
    if (!frame(FRAMETIME)) return;
  }
}

// --- Aurora, by @Mazen, integer math by @dedehai. Intensity 128, palette "Aurora".
// Tuned brighter and slower than WLED: half speed, waves live twice as long, stronger and wider waves, no gamma.

DEFINE_GRADIENT_PALETTE(Aurora_gp){
  0, 1, 5, 45,  // deep blue
  64, 0, 200, 23,
  128, 0, 255, 0,  // green
  170, 0, 243, 45,
  200, 0, 135, 7,
  255, 1, 5, 45  // deep blue
};

#define W_MAX_SPEED 6     // higher number, higher speed
#define W_WIDTH_FACTOR 6  // higher number, smaller waves
#define AW_SHIFT 16
#define AW_SCALE (1 << AW_SHIFT)  // 65536 representing 1.0

class AuroraWave {
  int32_t center;  // scaled by AW_SCALE
  uint32_t ageFactor_cached;
  uint16_t ttl, age, width, basealpha, speed_factor;
  int16_t wave_start, wave_end;
  bool goingleft, alive = false;
  CRGB basecolor;

public:
  void init(uint32_t segment_length, CRGB color) {
    ttl = random(1000, 3001);  // frames; WLED 500..1500
    basecolor = color;
    basealpha = random(85, 100) * AW_SCALE / 100;  // WLED 60..99%; below 100% to avoid integer overflow
    age = 0;
    width = max<uint32_t>(random(segment_length / 20, segment_length / W_WIDTH_FACTOR) + 1, 2);  // at least 2 so short strips glow wider
    center = (((uint32_t)random(101) << AW_SHIFT) / 100) * segment_length;
    goingleft = random(2);
    speed_factor = (((uint32_t)random(10, 31) * W_MAX_SPEED) << AW_SHIFT) / (100 * 255);
    alive = true;
  }

  void updateCachedValues() {
    uint32_t half_ttl = ttl >> 1;
    ageFactor_cached = age < half_ttl ? ((uint32_t)age << AW_SHIFT) / half_ttl : ((uint32_t)(ttl - age) << AW_SHIFT) / half_ttl;
    if (ageFactor_cached >= AW_SCALE) ageFactor_cached = AW_SCALE - 1;
    int16_t center_led = center >> AW_SHIFT;
    wave_start = center_led - (int16_t)width;
    wave_end = center_led + (int16_t)width;
  }

  // linear brightness falloff from the center to the edge of the wave
  CRGB getColorForLED(int ledIndex) {
    if (ledIndex < wave_start || ledIndex > wave_end) return CRGB::Black;
    int32_t offset = ((int32_t)ledIndex << AW_SHIFT) - center;
    if (offset < 0) offset = -offset;
    uint32_t offsetFactor = offset / width;
    if (offsetFactor > AW_SCALE) return CRGB::Black;
    uint32_t f = AW_SCALE - offsetFactor;
    f = (f * ageFactor_cached) >> AW_SHIFT;
    f = (f * basealpha) >> AW_SHIFT;
    return CRGB((basecolor.r * f) >> AW_SHIFT, (basecolor.g * f) >> AW_SHIFT, (basecolor.b * f) >> AW_SHIFT);
  }

  // move and age the wave; it dies when old or off the strip
  void update(uint32_t segment_length, uint32_t speed) {
    int32_t step = speed_factor * speed;
    center += goingleft ? -step : step;
    age++;
    int32_t w = (int32_t)width << AW_SHIFT;
    if (age > ttl || (goingleft && center < -w) || (!goingleft && center > (int32_t)(segment_length << AW_SHIFT) + w)) alive = false;
  }

  bool stillAlive() { return alive; }
};

void wledAurora(int n) {
  static const CRGBPalette16 pal = Aurora_gp;
  static AuroraWave waves[11];  // WLED: map(intensity 128, 0, 255, 2, 20) waves
  for (auto& w : waves) {
    w.update(n, 12);  // WLED default speed 24
    if (!w.stillAlive()) w.init(n, paletteColor(pal, random(256)));
    w.updateCachedValues();
  }
  for (int i = 0; i < n; i++) {
    leds[i] = CRGB::Black;
    for (auto& w : waves) leds[i] += w.getColorForLED(i);  // saturating add of all waves on this pixel
  }
}

// --- Pacifica, by Mark Kriegsman (FastLED example), WLED version. Defaults: speed 128, intensity 128, palette "Atlantica"

DEFINE_GRADIENT_PALETTE(Atlantica_gp){
  0, 0, 28, 112,
  50, 32, 96, 255,
  100, 0, 243, 45,
  150, 12, 95, 82,
  200, 25, 190, 95,
  255, 40, 170, 80
};

CRGB pacificaLayer(uint16_t i, const CRGBPalette16& p, uint16_t cistart, uint16_t wavescale, uint8_t bri, uint16_t ioff) {
  unsigned wavescale_half = (wavescale >> 1) + 20;
  uint16_t waveangle = ioff + (120 + 128) * i;
  unsigned cs = scale16(sin16(waveangle) + 32768, wavescale_half) + wavescale_half;
  uint16_t ci = cistart + cs * i;
  return ColorFromPalette(p, scale16(sin16(ci) + 32768, 240), bri, LINEARBLEND);
}

void wledPacifica(int n) {
  static const CRGBPalette16 pal = Atlantica_gp;
  static uint16_t s1, s2, s3, s4;  // "color index start" of each wave layer
  uint32_t deltams = (FRAMETIME >> 2) + ((FRAMETIME * 128) >> 7);
  fxNow = (fxNow >> 2) + fxNow;  // WLED: now/4 + now*speed/128

  uint32_t deltams1 = deltams * beatsin16_t(3, 179, 269) / 256;
  uint32_t deltams2 = deltams * beatsin16_t(4, 179, 269) / 256;
  s1 += deltams1 * beatsin88_t(1011, 10, 13);
  s2 -= (deltams1 + deltams2) / 2 * beatsin88_t(777, 8, 11);
  s3 -= deltams1 * beatsin88_t(501, 5, 7);
  s4 -= deltams2 * beatsin88_t(257, 4, 6);

  unsigned basethreshold = beatsin8_t(9, 55, 65);
  uint8_t wave = beat8_t(7);
  for (int i = 0; i < n; i++) {
    CRGB c(2, 6, 10);
    c += pacificaLayer(i, pal, s1, beatsin16_t(3, 11 * 256, 14 * 256), beatsin8_t(10, 70, 130), 0 - beat16_t(301));
    c += pacificaLayer(i, pal, s2, beatsin16_t(4, 6 * 256, 9 * 256), beatsin8_t(17, 40, 80), beat16_t(401));
    c += pacificaLayer(i, pal, s3, 6 * 256, beatsin8_t(9, 10, 38), 0 - beat16_t(503));
    c += pacificaLayer(i, pal, s4, 5 * 256, beatsin8_t(8, 10, 28), beat16_t(601));
    // add extra white where the layers line up brightly
    unsigned threshold = scale8(sin8(wave), 20) + basethreshold;
    wave += 7;
    unsigned l = c.getAverageLight();
    if (l > threshold) {
      uint8_t over = l - threshold, over2 = qadd8(over, over);
      c += CRGB(over, over2, qadd8(over2, over2));
    }
    leds[i] = c;
  }
}

// --- Colorwaves, by Mark Kriegsman, WLED version. Defaults: speed 128, intensity 128, palette "Beach"

DEFINE_GRADIENT_PALETTE(Beach_gp){
  0, 12, 45, 0,
  19, 101, 86, 2,
  38, 207, 128, 4,
  63, 243, 197, 18,
  66, 109, 196, 146,
  255, 5, 39, 7
};

void wledColorwaves(int n) {
  static const CRGBPalette16 pal = Beach_gp;
  static uint16_t sPseudotime, sHue16;
  unsigned duration = 10 + 128;
  unsigned brightdepth = beatsin88_t(341, 96, 224);
  unsigned brightnessthetainc16 = beatsin88_t(203, 25 * 256, 40 * 256);
  unsigned msmultiplier = beatsin88_t(147, 23, 60);
  uint16_t hue16 = sHue16;
  unsigned hueinc16 = beatsin88_t(113, 60, 300) * 128 * 10 / 255;

  sPseudotime += duration * msmultiplier;
  sHue16 += duration * beatsin88_t(400, 5, 9);
  uint16_t brightnesstheta16 = sPseudotime;

  for (int i = 0; i < n; i++) {
    hue16 += hueinc16;
    unsigned h16_128 = hue16 >> 7;
    uint8_t hue8 = (h16_128 & 0x100) ? (255 - (h16_128 >> 1)) : (h16_128 >> 1);
    brightnesstheta16 += brightnessthetainc16;
    unsigned b16 = sin16(brightnesstheta16) + 32768;
    unsigned bri16 = (uint32_t)b16 * b16 / 65536;
    uint8_t bri8 = (uint32_t)bri16 * brightdepth / 65536 + (255 - brightdepth);
    leds[i] = blend(leds[i], paletteColor(pal, hue8, bri8), 128);
  }
}

// --- Candle (single flame), WLED version. Defaults: speed 96, intensity 224, WLED's default orange

void wledCandle(int n) {
  static uint8_t s = 128, s_target = 130, fadeStep = 1;
  const unsigned valrange = 224, rndval = valrange >> 1, speedFactor = 3;  // speed 50..99 = slower fade
  bool newTarget;
  if (s_target > s) {
    s = qadd8(s, fadeStep);
    newTarget = s >= s_target;
  } else {
    s = qsub8(s, fadeStep);
    newTarget = s <= s_target;
  }
  if (newTarget) {
    unsigned t = random(rndval) + random(rndval);
    if (t < (rndval >> 1)) t = (rndval >> 1) + random(rndval);
    s_target = t + (255 - valrange);
    fadeStep = max(1, abs((int)s_target - (int)s) >> speedFactor);
  }
  for (int i = 0; i < n; i++) leds[i] = CRGB(0xFFA000).nscale8(s);
}


//******* LIST SHOWN ON THE WEB PAGE *******
// The saved setting is the position in this list: add new ones at the end, before "Off".

struct Anim { const char* name; void (*run)(); };
const Anim ANIMS[] = {
  { "Rainbow cycle", [] { rainbowCycle(20); } },
  { "Rainbow", [] { rainbow(20); } },
  { "Green breathe", [] { breathe(10000); } },
  { "Theater chase", [] { theaterChaseRainbow(50); } },
  { "Aurora (WLED)", [] { play(wledAurora, false); } },
  { "Pacifica (WLED)", [] { play(wledPacifica); } },
  { "Colorwaves (WLED)", [] { play(wledColorwaves); } },
  { "Candle (WLED)", [] { play(wledCandle); } },
  { "Off", [] { strip.clear(); frame(200); } },
};
const int ANIM_COUNT = sizeof(ANIMS) / sizeof(ANIMS[0]);
