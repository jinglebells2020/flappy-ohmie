/* ==========================================================================
   FLAPPY OHM   --   Ohm's Club
   --------------------------------------------------------------------------
   Arduino Uno R3
   + 2.42" OLED 128x64 (SSD1309, also works with SSD1306)
   + 6-pin (dual-gang) slide potentiometer
   + buzzer

   OHMIE is the Ω from "Ohm's" turned into a creature -- same construction as
   the ESP32 buddy firmware: a disc, hollowed out, bottom cut away, two feet,
   and the apostrophe of "Ohm's" kept as an antenna. Nothing is a bitmap, so
   you can resize him by changing OHM_R.

   You do not tap to flap. You SLIDE. The fader is a rheostat: where you park
   the slider is where Ohmie floats. Low resistance = down, high = up.

   --------------------------------------------------------------------------
   WIRING  (4-wire SPI -- fast, this is the one to use)

     OLED            Uno
     ----            ---
     GND    ------>  GND
     VCC    ------>  5V      (see note in README if your module says 3.3V only)
     SCK/D0 ------>  D13     <- fixed by the Uno's SPI hardware, do not move
     SDA/D1 ------>  D11     <- likewise
     RES    ------>  D8
     DC     ------>  D9
     CS     ------>  D10

     SLIDE POT       Uno       (use ONE gang -- see README for pin-finding)
     ---------       ---
     outer pin  --->  GND
     wiper      --->  A0
     other outer -->  5V

     BUZZER MODULE   Uno     (3-pin module: GND / VCC / SIGNAL)
     -------------   ---
     GND        --->  GND
     VCC        --->  5V
     SIGNAL     --->  D7      (D2-D7 all fine; D7 keeps the wiring tidy)

   Library needed: "U8g2" by oliver  (Library Manager)
   ========================================================================== */

#include <U8g2lib.h>
#include <SPI.h>
#include <EEPROM.h>

/* ---------------------------------------------------------------- config -- */

/* Which bus is the panel on?
     1 = hardware SPI  -- ~50 fps. FASTEST, and what the game is tuned for.
                          SCK and MOSI are fixed at D13 and D11 by the Uno's
                          SPI hardware. They cannot be reassigned.
     0 = hardware I2C  -- ~30 fps. SCL=A5, SDA=A4, also fixed. Fine to play.
     2 = software SPI  -- any pins you like, but bit-banged: ~10 fps. Only
                          worth it if D13 is genuinely unavailable.               */
#define OLED_BUS       1

#define OLED_SSD1309   1   // 1 = 2.42" SSD1309 panel. 0 = SSD1306 panel.
#define SLIDER_FLIP    0   // 1 if Ohmie goes DOWN when you slide UP.
#define SHOW_FPS       0   // 1 = print render time on the title screen

#define PIN_SCK   12       // software SPI only (hardware SPI forces D13)
#define PIN_MOSI  11       // software SPI only (hardware SPI forces D11)
#define PIN_CS    10
#define PIN_DC     9
#define PIN_RST    8
#define PIN_POT   A0
#define PIN_BUZZ   7       // free: D2-D7. NOT D11/D12/D13 -- see the check below.

// Ends of the fader's electrical travel. Widen if you can't reach top/bottom.
#define POT_LO    12
#define POT_HI  1011

/* --- pin sanity checks ----------------------------------------------------
   D11/D12/D13 belong to the SPI hardware once it is enabled. D12 is the one
   that catches people out: it is MISO, and in master mode the ATmega328P
   overrides its data direction to input, so anything you drive there is
   silently swallowed. The OLED never talks back, so the pin looks free.     */
#if OLED_BUS == 1
  #if PIN_BUZZ == 11 || PIN_BUZZ == 12 || PIN_BUZZ == 13
    #error "PIN_BUZZ clashes with hardware SPI (D11/D12/D13). D12 is MISO and is forced to an input in master mode, so the buzzer would stay silent. Use D2-D7."
  #endif
#endif
#if PIN_BUZZ == PIN_CS || PIN_BUZZ == PIN_DC || PIN_BUZZ == PIN_RST
  #error "PIN_BUZZ is already used by the display. Use a free pin: D2-D7."
#endif
#if PIN_BUZZ == 0 || PIN_BUZZ == 1
  #error "D0/D1 are the USB serial pins. Putting the buzzer there breaks uploads. Use D2-D7."
#endif

/* ------------------------------------------------------------- the panel -- */

#if OLED_BUS == 2                                    // software SPI, any pins
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_4W_SW_SPI u8g2(U8G2_R0, PIN_SCK, PIN_MOSI,
                                                 PIN_CS, PIN_DC, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_4W_SW_SPI  u8g2(U8G2_R0, PIN_SCK, PIN_MOSI,
                                                 PIN_CS, PIN_DC, PIN_RST);
  #endif
#elif OLED_BUS == 1                                  // hardware SPI, D13 + D11
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_4W_HW_SPI u8g2(U8G2_R0, PIN_CS, PIN_DC, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_4W_HW_SPI  u8g2(U8G2_R0, PIN_CS, PIN_DC, PIN_RST);
  #endif
#else                                                // hardware I2C, A5 + A4
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_HW_I2C    u8g2(U8G2_R0, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_HW_I2C     u8g2(U8G2_R0, U8X8_PIN_NONE);
  #endif
#endif

/* ----------------------------------------------------------------- world -- */

#define W          128
#define H           64
#define FRAME_MS    20        // 50 fps

#define OHM_R        6        // radius of the omega arch -- everything scales
#define OHM_THICK    2        // stroke thickness
#define OHM_EYE_DX   2        // eye offset from centre
#define OHM_FOOT_W   5
#define OHM_X       30        // he stays at this column, the world moves
#define OHM_TOP     11        // highest his centre may go (antenna clears 0)
#define OHM_BOT     57        // lowest  his centre may go (feet clear 63)
#define OHM_HIT      4        // half-size of his hitbox -- generous on purpose

#define TOWERS       3
#define TOWER_W     12
#define TOWER_GAPX  52        // horizontal distance between towers
#define CAP_H        5        // the wide "lead" at the mouth of each tower

#define GAP_START   30
#define GAP_MIN     21

struct Tower {
  float   x;
  uint8_t gapY;
  bool    scored;
};
Tower tower[TOWERS];

enum { S_TITLE, S_PLAY, S_DEAD };
uint8_t  state = S_TITLE;

float    ohmY   = 32.0f;      // smoothed centre
float    ohmVel = 0.0f;
float    speed  = 1.1f;
uint8_t  gapH   = GAP_START;
uint16_t score  = 0;
uint16_t best   = 0;
bool     newBest = false;

uint16_t potRaw    = 512;
uint16_t potAnchor = 512;     // reading we compare against to detect "slide"
uint8_t  scoreFx   = 0;       // frames left on the score ring
uint8_t  whiteFx   = 0;       // frames left on the death flash
uint8_t  bgScroll  = 0;
uint8_t  lastGapY  = 28;      // keeps consecutive gaps within reach
uint32_t lastFrame = 0;
uint32_t deadAt    = 0;
uint16_t renderUs  = 0;      // how long the last frame took to push

/* ----------------------------------------------------------------- sound -- */
// Sequences are {freq, ms} pairs in flash, terminated by {0,0}.

const uint16_t SND_START[] PROGMEM = { 659,70, 880,70, 1319,130, 0,0 };
const uint16_t SND_HIT[]   PROGMEM = { 392,60, 262,80, 175,90, 117,220, 0,0 };
const uint16_t SND_BEST[]  PROGMEM = { 1319,60, 1568,60, 1976,60, 2637,160, 0,0 };

const uint16_t *sndPtr  = NULL;
uint32_t        sndNext = 0;

void playSnd(const uint16_t *s) { sndPtr = s; sndNext = 0; }

void sndTick() {
  if (!sndPtr) return;
  uint32_t now = millis();
  if (sndNext && now < sndNext) return;
  uint16_t f = pgm_read_word(sndPtr);
  uint16_t d = pgm_read_word(sndPtr + 1);
  if (d == 0) { noTone(PIN_BUZZ); sndPtr = NULL; return; }
  if (f) tone(PIN_BUZZ, f, d); else noTone(PIN_BUZZ);
  sndNext = now + d + 12;
  sndPtr += 2;
}

void flush(uint32_t t0) {
  u8g2.sendBuffer();
  renderUs = (uint16_t)(micros() - t0);
}

/* ---------------------------------------------------------------- ohmie --- */

void drawOhmie(int16_t cx, int16_t cy, uint32_t t, bool dead) {
  // arch: filled disc, hollowed, then the bottom middle cut away
  u8g2.setDrawColor(1);
  u8g2.drawDisc(cx, cy, OHM_R);
  u8g2.setDrawColor(0);
  u8g2.drawDisc(cx, cy, OHM_R - OHM_THICK);
  uint8_t gw = OHM_R;                  // opening between the feet
  u8g2.drawBox(cx - gw / 2, cy + OHM_R / 2, gw, OHM_R + 2);
  u8g2.setDrawColor(1);

  // his own feet, kept from the omega
  u8g2.drawBox(cx - OHM_R - 2,              cy + OHM_R - 1, OHM_FOOT_W, 2);
  u8g2.drawBox(cx + OHM_R + 2 - OHM_FOOT_W, cy + OHM_R - 1, OHM_FOOT_W, 2);

  // antenna -- the apostrophe from "Ohm's"
  u8g2.drawVLine(cx, cy - OHM_R - 3, 3);
  u8g2.drawPixel(cx, cy - OHM_R - 5);

  // eyes
  int16_t ey = cy - 1;
  if (dead) {                                   // X X
    for (int8_t i = -1; i <= 1; i++) {
      u8g2.drawPixel(cx - OHM_EYE_DX + i, ey + i);
      u8g2.drawPixel(cx - OHM_EYE_DX + i, ey - i);
      u8g2.drawPixel(cx + OHM_EYE_DX + i, ey + i);
      u8g2.drawPixel(cx + OHM_EYE_DX + i, ey - i);
    }
  } else if ((t % 3200) < 130) {                // blink
    u8g2.drawHLine(cx - OHM_EYE_DX - 1, ey, 3);
    u8g2.drawHLine(cx + OHM_EYE_DX - 1, ey, 3);
  } else {
    // pupils lean the way he is travelling -- reads as intent, cheap to do
    int8_t look = (ohmVel > 0.7f) ? 1 : (ohmVel < -0.7f ? -1 : 0);
    u8g2.drawDisc(cx - OHM_EYE_DX, ey + look, 1);
    u8g2.drawDisc(cx + OHM_EYE_DX, ey + look, 1);
  }
}

/* --------------------------------------------------------------- towers --- */
// Each half-tower is drawn as a resistor: a body, three colour bands, and a
// fat lead at the end facing the gap.

void drawResistor(int16_t x, int16_t y0, int16_t y1, bool capAtBottom) {
  int16_t h = y1 - y0 + 1;
  if (h <= 2) return;

  u8g2.setDrawColor(1);
  u8g2.drawBox(x, y0, TOWER_W, h);                 // solid body

  int16_t capY = capAtBottom ? (y1 - CAP_H + 1) : y0;

  u8g2.setDrawColor(0);                            // colour bands, cut out
  for (uint8_t i = 0; i < 3; i++) {
    int16_t by = capAtBottom ? (capY - 4 - i * 6) : (capY + CAP_H + 3 + i * 6);
    if (by > y0 && by + 2 < y1) u8g2.drawBox(x + 1, by, TOWER_W - 2, 2);
  }

  u8g2.setDrawColor(1);                            // fat lead at the mouth
  u8g2.drawBox(x - 2, capY, TOWER_W + 4, CAP_H);
}

void drawTower(const Tower &t) {
  int16_t x = (int16_t)t.x;
  if (x > W || x + TOWER_W < 0) return;
  drawResistor(x, -2,               t.gapY - 1, true);
  drawResistor(x, t.gapY + gapH,    H + 1,      false);
}

/* ----------------------------------------------------------------- rules -- */

uint8_t pickGap() {
  int16_t lo = 3;
  int16_t hi = H - gapH - 3;
  int16_t y  = random(lo, hi + 1);
  // never demand a jump bigger than the fader can comfortably serve
  if (y > (int16_t)lastGapY + 22) y = (int16_t)lastGapY + 22;
  if (y < (int16_t)lastGapY - 22) y = (int16_t)lastGapY - 22;
  lastGapY = (uint8_t)constrain(y, lo, hi);
  return lastGapY;
}

void resetGame() {
  score   = 0;
  gapH    = GAP_START;
  speed   = 1.1f;
  newBest = false;
  scoreFx = 0;
  lastGapY = 28;
  for (uint8_t i = 0; i < TOWERS; i++) {
    tower[i].x      = W + 20 + (float)i * TOWER_GAPX;
    tower[i].gapY   = pickGap();
    tower[i].scored = false;
  }
}

float sliderTargetY() {
  int16_t v = constrain((int16_t)potRaw, (int16_t)POT_LO, (int16_t)POT_HI);
  float   f = (float)(v - POT_LO) / (float)(POT_HI - POT_LO);
#if SLIDER_FLIP
  f = 1.0f - f;
#endif
  return (float)OHM_BOT - f * (float)(OHM_BOT - OHM_TOP);
}

bool hits(const Tower &t) {
  int16_t l = (int16_t)t.x, r = l + TOWER_W - 1;
  if (OHM_X + OHM_HIT < l || OHM_X - OHM_HIT > r) return false;
  int16_t top = (int16_t)ohmY - OHM_HIT;
  int16_t bot = (int16_t)ohmY + OHM_HIT;
  return (top < t.gapY) || (bot > t.gapY + gapH);
}

/* ------------------------------------------------------------ background -- */

void drawBackdrop() {
  u8g2.setDrawColor(1);
  for (uint8_t gx = 0; gx < 9; gx++)
    for (uint8_t gy = 0; gy < 5; gy++) {
      int16_t px = (int16_t)gx * 16 - bgScroll;
      if (px < 0) px += 144;
      u8g2.drawPixel(px, 6 + gy * 14);
    }
}

/* ------------------------------------------------------------------ HUD --- */

void drawScorePlate() {
  u8g2.setFont(u8g2_font_7x13B_tr);
  uint8_t digits = (score > 99) ? 3 : (score > 9 ? 2 : 1);
  uint8_t w = digits * 7 + 9;
  uint8_t x = (W - w) / 2;
  u8g2.setDrawColor(0); u8g2.drawRBox(x, 0, w, 14, 2);
  u8g2.setDrawColor(1); u8g2.drawRFrame(x, 0, w, 14, 2);
  u8g2.setCursor(x + 5, 11);
  u8g2.print(score);
}

/* ---------------------------------------------------------------- setup --- */

void setup() {
  pinMode(PIN_BUZZ, OUTPUT);
  analogReference(DEFAULT);

  u8g2.begin();
#if OLED_BUS == 0
  u8g2.setBusClock(400000);            // 400 kHz I2C -- the default 100 kHz crawls
#endif
  u8g2.setContrast(255);
  u8g2.setFontMode(1);

  if (EEPROM.read(0) == 0x0E) EEPROM.get(2, best); else best = 0;
  if (best > 9999) best = 0;

  potRaw    = analogRead(PIN_POT);
  potAnchor = potRaw;
  randomSeed(analogRead(A3) ^ micros());

  ohmY = sliderTargetY();
  resetGame();
  lastFrame = millis();
}

/* ----------------------------------------------------------------- loop --- */

void loop() {
  sndTick();

  uint32_t now = millis();
  if (now - lastFrame < FRAME_MS) return;
  lastFrame = now;
  uint32_t t0 = micros();

  /* ---- read the fader (averaged -- cheap faders are noisy) ---- */
  uint16_t acc = 0;
  for (uint8_t i = 0; i < 4; i++) acc += analogRead(PIN_POT);
  potRaw = acc >> 2;

  /* ---- Ohmie follows, with a little spring so he never snaps ---- */
  if (state != S_DEAD) {                 // once he's hit, he stays put
    float target = sliderTargetY();
    float prev   = ohmY;
    ohmY  += (target - ohmY) * 0.25f;
    ohmVel = ohmY - prev;
  } else {
    ohmVel = 0.0f;
  }

  bgScroll = (bgScroll + 1) % 16;

  /* ================================ TITLE ================================ */
  if (state == S_TITLE) {
    if (abs((int16_t)potRaw - (int16_t)potAnchor) > 70) {
      resetGame();
      ohmY  = sliderTargetY();
      state = S_PLAY;
      playSnd(SND_START);
    }

    u8g2.clearBuffer();
    drawBackdrop();
    drawOhmie(OHM_X + 62, (int16_t)ohmY, now, false);

    u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_7x13B_tr);
    u8g2.setCursor(2, 16);  u8g2.print(F("FLAPPY"));
    u8g2.setCursor(2, 30);  u8g2.print(F("OHM"));

    u8g2.setFont(u8g2_font_4x6_tr);
    u8g2.setCursor(2, 40);
    u8g2.print(F("BEST "));
    u8g2.print(best);

    // the fader really is a rheostat -- show what it "reads"
    int16_t v = constrain((int16_t)potRaw, (int16_t)POT_LO, (int16_t)POT_HI);
    uint16_t t10 = (uint32_t)(v - POT_LO) * 100UL / (POT_HI - POT_LO);
    u8g2.setCursor(2, 48);
    u8g2.print(F("R="));
    u8g2.print(t10 / 10); u8g2.print('.'); u8g2.print(t10 % 10);
    u8g2.print(F("k"));

    if ((now / 450) & 1) {
      u8g2.setCursor(2, 61);
      u8g2.print(F("SLIDE TO START"));
    }
#if SHOW_FPS
    u8g2.setCursor(92, 61);
    u8g2.print(renderUs / 1000); u8g2.print(F("ms/f"));
#endif
    flush(t0);
    return;
  }

  /* ================================= PLAY ================================ */
  if (state == S_PLAY) {
    // difficulty creeps up: faster world, tighter gap
    speed = 1.1f + (float)score * 0.035f;
    if (speed > 2.4f) speed = 2.4f;
    gapH = GAP_START - (score / 4);
    if (gapH < GAP_MIN) gapH = GAP_MIN;

    // move the world, count points, then recycle whatever left the screen
    for (uint8_t i = 0; i < TOWERS; i++) {
      tower[i].x -= speed;
      if (!tower[i].scored && tower[i].x + TOWER_W < OHM_X - OHM_HIT) {
        tower[i].scored = true;
        score++;
        scoreFx = 6;
        tone(PIN_BUZZ, 880 + (score % 8) * 90, 35);
      }
    }

    float rightmost = -1000.0f;
    for (uint8_t i = 0; i < TOWERS; i++)
      if (tower[i].x > rightmost) rightmost = tower[i].x;

    for (uint8_t i = 0; i < TOWERS; i++) {
      if (tower[i].x < -(TOWER_W + 4)) {
        tower[i].x      = rightmost + TOWER_GAPX;
        rightmost       = tower[i].x;
        tower[i].gapY   = pickGap();
        tower[i].scored = false;
      }
    }

    for (uint8_t i = 0; i < TOWERS; i++) {
      if (hits(tower[i])) {
        state     = S_DEAD;
        whiteFx   = 2;
        potAnchor = potRaw;
        deadAt    = now;
        if (score > best) { best = score; newBest = true;
                            EEPROM.write(0, 0x0E); EEPROM.put(2, best); }
        playSnd(newBest ? SND_BEST : SND_HIT);
        break;
      }
    }
  }

  /* ================================= DEAD ================================ */
  if (state == S_DEAD) {
    // give the player a beat to read the score, then a deliberate slide restarts
    if (now - deadAt > 900 && abs((int16_t)potRaw - (int16_t)potAnchor) > 70) {
      resetGame();
      ohmY  = sliderTargetY();
      state = S_PLAY;
      playSnd(SND_START);
    }
  }

  /* ================================= DRAW ================================ */
  u8g2.clearBuffer();

  if (whiteFx) {                       // impact flash
    u8g2.setDrawColor(1);
    u8g2.drawBox(0, 0, W, H);
    whiteFx--;
    flush(t0);
    return;
  }

  drawBackdrop();
  for (uint8_t i = 0; i < TOWERS; i++) drawTower(tower[i]);

  if (scoreFx) {                       // ring pops off him when he scores
    u8g2.setDrawColor(1);
    u8g2.drawCircle(OHM_X, (int16_t)ohmY, OHM_R + 2 + (6 - scoreFx) * 2);
    scoreFx--;
  }

  drawOhmie(OHM_X, (int16_t)ohmY, now, state == S_DEAD);
  drawScorePlate();

  if (state == S_DEAD) {
    u8g2.setDrawColor(0); u8g2.drawRBox(10, 15, 108, 36, 3);
    u8g2.setDrawColor(1); u8g2.drawRFrame(10, 15, 108, 36, 3);

    u8g2.setFont(u8g2_font_7x13B_tr);
    u8g2.setCursor(32, 29);
    u8g2.print(newBest ? F("NEW BEST") : F("GAME OVER"));

    u8g2.setFont(u8g2_font_5x8_tr);
    u8g2.setCursor(20, 40);
    u8g2.print(F("SCORE ")); u8g2.print(score);
    u8g2.print(F("  BEST ")); u8g2.print(best);

    if ((now / 450) & 1) {
      u8g2.setFont(u8g2_font_4x6_tr);
      u8g2.setCursor(36, 48);
      u8g2.print(F("SLIDE TO RETRY"));
    }
  }

  flush(t0);
}
