/* ==========================================================================
   RESIST   --   Ohm's Club
   --------------------------------------------------------------------------
   Arduino Uno R3 + 2.42" OLED 128x64 + slide potentiometer + buzzer

   OHMIE is a resistor, so let him do a resistor's job.

   Current comes down the wire at him. Your fader is his resistance R.

     resist too little  ->  the current wins and sweeps him off the wire
     resist too much    ->  P = I^2 R cooks him; he glows, then burns out

   The notch on the R bar is where R = I -- park there and he holds his
   ground. But during a surge that notch is exactly where he cooks fastest,
   so you have to give ground, cool off, and take it back in the lull.
   That push-and-recover rhythm is the whole game.

   --------------------------------------------------------------------------
   WIRING -- identical to FlappyOhm, nothing to rewire.

     OLED            Uno              SLIDE POT        Uno
     ----            ---              ---------        ---
     GND    ------>  GND              outer pin  --->  GND
     VCC    ------>  5V               wiper      --->  A0
     SCK/D0 ------>  D13  (fixed)     other outer -->  5V
     SDA/D1 ------>  D11  (fixed)
     RES    ------>  D8               BUZZER MODULE    Uno
     DC     ------>  D9               -------------    ---
     CS     ------>  D10              GND        --->  GND
                                      VCC        --->  5V
                                      SIGNAL     --->  D7

   Library needed: "U8g2" by oliver
   ========================================================================== */

#include <U8g2lib.h>
#include <SPI.h>
#include <EEPROM.h>

/* ---------------------------------------------------------------- config -- */

/* Which bus is the panel on?
     1 = hardware SPI  -- ~50 fps. SCK/MOSI fixed at D13/D11 by the Uno.
     0 = hardware I2C  -- ~30 fps. SCL=A5, SDA=A4, also fixed.
     2 = software SPI  -- any pins, but bit-banged: ~10 fps.                  */
#define OLED_BUS       1

#define OLED_SSD1309   1   // 1 = 2.42" SSD1309 panel. 0 = SSD1306 panel.
#define SLIDER_FLIP    0   // 1 if sliding UP lowers the resistance.
#define SHOW_FPS       0   // 1 = print render time on the title screen

#define PIN_SCK   12       // software SPI only (hardware SPI forces D13)
#define PIN_MOSI  11       // software SPI only (hardware SPI forces D11)
#define PIN_CS    10
#define PIN_DC     9
#define PIN_RST    8
#define PIN_POT   A0
#define PIN_BUZZ   7       // free: D2-D7. NOT D11/D12/D13.

#define POT_LO    12
#define POT_HI  1011

#if OLED_BUS == 1
  #if PIN_BUZZ == 11 || PIN_BUZZ == 12 || PIN_BUZZ == 13
    #error "PIN_BUZZ clashes with hardware SPI (D11/D12/D13). D12 is MISO and is forced to an input in master mode, so the buzzer would stay silent. Use D2-D7."
  #endif
#endif
#if PIN_BUZZ == PIN_CS || PIN_BUZZ == PIN_DC || PIN_BUZZ == PIN_RST
  #error "PIN_BUZZ is already used by the display. Use a free pin: D2-D7."
#endif

/* ------------------------------------------------------------- the panel -- */

#if OLED_BUS == 2
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_4W_SW_SPI u8g2(U8G2_R0, PIN_SCK, PIN_MOSI,
                                                 PIN_CS, PIN_DC, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_4W_SW_SPI  u8g2(U8G2_R0, PIN_SCK, PIN_MOSI,
                                                 PIN_CS, PIN_DC, PIN_RST);
  #endif
#elif OLED_BUS == 1
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_4W_HW_SPI u8g2(U8G2_R0, PIN_CS, PIN_DC, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_4W_HW_SPI  u8g2(U8G2_R0, PIN_CS, PIN_DC, PIN_RST);
  #endif
#else
  #if OLED_SSD1309
    U8G2_SSD1309_128X64_NONAME0_F_HW_I2C    u8g2(U8G2_R0, PIN_RST);
  #else
    U8G2_SSD1306_128X64_NONAME_F_HW_I2C     u8g2(U8G2_R0, U8X8_PIN_NONE);
  #endif
#endif

/* ----------------------------------------------------------------- world -- */

#define W          128
#define H           64
#define FRAME_MS    20                // 50 fps

#define RAIL_TOP     9                // the wire he stands in
#define RAIL_BOT    45
#define CY          26                // his centre never moves vertically

#define OHM_R        6                // his overall size -- everything scales
#define OHM_THICK    2
#define OHM_EYE_DX   2
#define OHM_FOOT_W   5

#define X_LOSE    10.0f               // swept off the wire past this
#define X_MAX    104.0f               // braced against the source
#define X_START   62.0f

#define N_ELEC      12                // electrons in flight

// how hard the current shoves, per unit of (I - R), in px/frame
#define DRIFT      0.95f
// heat balance: gain from P = I^2 R, minus constant cooling
#define HEAT_GAIN  0.020f
#define HEAT_COOL  0.006f

#define I_BASE     0.15f

struct Elec { int16_t x8; uint8_t y; };   // x in 1/8 px, to save RAM
Elec elec[N_ELEC];

enum { S_TITLE, S_PLAY, S_SWEPT, S_BURNT };
uint8_t state = S_TITLE;

float    ohmX  = X_START;
float    R     = 0.0f;                // your fader
float    I     = 0.0f;                // current coming at him
float    heat  = 0.0f;                // 0..1, burns out at 1

uint16_t surgeT      = 0;
uint16_t surgePeriod = 130;
float    surgeAmp    = 0.45f;

uint32_t scoreAcc = 0;
uint16_t score    = 0;
uint16_t best     = 0;
bool     newBest  = false;

uint16_t potRaw    = 512;
uint16_t potAnchor = 512;
uint8_t  whiteFx   = 0;
uint32_t deadAt    = 0;
uint32_t lastFrame = 0;
uint16_t renderUs  = 0;

/* ----------------------------------------------------------------- sound -- */

const uint16_t SND_START[] PROGMEM = { 523,70, 659,70, 988,130, 0,0 };
const uint16_t SND_SWEPT[] PROGMEM = { 523,70, 392,80, 294,90, 196,240, 0,0 };
const uint16_t SND_BURNT[] PROGMEM = { 147,120, 110,120, 98,90, 82,300, 0,0 };
const uint16_t SND_BEST[]  PROGMEM = { 988,60, 1319,60, 1568,60, 2093,170, 0,0 };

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
// Same construction as the ESP32 buddy: a disc, hollowed, bottom cut away,
// feet kept from the omega, and the apostrophe of "Ohm's" as an antenna.
// New here: the antenna streams downwind, and heat glows up from inside.

void drawOhmie(int16_t cx, int16_t cy, float lean, uint32_t t, uint8_t dead) {
  u8g2.setDrawColor(1);
  u8g2.drawDisc(cx, cy, OHM_R);
  u8g2.setDrawColor(0);
  u8g2.drawDisc(cx, cy, OHM_R - OHM_THICK);
  uint8_t gw = OHM_R;
  u8g2.drawBox(cx - gw / 2, cy + OHM_R / 2, gw, OHM_R + 2);
  u8g2.setDrawColor(1);

  // --- heat glows up from inside the arch ---------------------------------
  // Filling stops above the leg gap so his silhouette stays an omega.
  // Dithered, not solid: a checkerboard still reads as "glowing" on an OLED
  // but keeps his omega silhouette legible instead of turning him into a blob.
  if (heat > 0.03f && !dead) {
    int8_t inner = OHM_R - OHM_THICK;               // 5
    int8_t top   = 3 - (int8_t)(heat * (3 + inner));
    for (int8_t dy = 3; dy >= top; dy--) {
      int16_t q = (int16_t)inner * inner - (int16_t)dy * dy;
      if (q <= 0) continue;
      int8_t hw = (int8_t)sqrt((float)q);
      for (int8_t dx = -hw; dx <= hw; dx++)
        if (((dx + dy) & 1) == 0) u8g2.drawPixel(cx + dx, cy + dy);
    }
  }

  // --- feet: they splay wider when he is really digging in ----------------
  uint8_t fw = OHM_FOOT_W + (lean < -0.25f ? 2 : 0);
  u8g2.drawBox(cx - OHM_R - 2,       cy + OHM_R - 1, fw, 2);
  u8g2.drawBox(cx + OHM_R + 2 - fw,  cy + OHM_R - 1, fw, 2);

  // --- antenna streams downwind, bent by whatever is winning --------------
  int8_t bend = (int8_t)(lean * 5.0f);
  u8g2.drawLine(cx, cy - OHM_R - 1, cx - bend, cy - OHM_R - 4);
  u8g2.drawPixel(cx - bend, cy - OHM_R - 5);

  // --- face ---------------------------------------------------------------
  // Once the glow has risen past his eyes they have to be cut out in black,
  // or he goes faceless at exactly the moment you need to read him.
  int16_t ey = cy - 1;
  bool hotFace = !dead &&
                 (3.0f - heat * (3 + (OHM_R - OHM_THICK))) <= -1.0f;
  u8g2.setDrawColor(hotFace ? 0 : 1);
  if (dead == S_BURNT) {                       // spirals
    u8g2.drawPixel(cx - OHM_EYE_DX, ey);
    u8g2.drawPixel(cx + OHM_EYE_DX, ey);
    u8g2.drawHLine(cx - OHM_EYE_DX - 1, ey - 1, 3);
    u8g2.drawHLine(cx + OHM_EYE_DX - 1, ey - 1, 3);
  } else if (dead) {                           // X X
    for (int8_t i = -1; i <= 1; i++) {
      u8g2.drawPixel(cx - OHM_EYE_DX + i, ey + i);
      u8g2.drawPixel(cx - OHM_EYE_DX + i, ey - i);
      u8g2.drawPixel(cx + OHM_EYE_DX + i, ey + i);
      u8g2.drawPixel(cx + OHM_EYE_DX + i, ey - i);
    }
  } else if (heat > 0.62f || lean > 0.35f) {   // straining: squint
    u8g2.drawHLine(cx - OHM_EYE_DX - 1, ey, 3);
    u8g2.drawHLine(cx + OHM_EYE_DX - 1, ey, 3);
  } else if ((t % 3200) < 130) {               // blink
    u8g2.drawHLine(cx - OHM_EYE_DX - 1, ey, 3);
    u8g2.drawHLine(cx + OHM_EYE_DX - 1, ey, 3);
  } else {
    u8g2.drawDisc(cx - OHM_EYE_DX, ey, 1);
    u8g2.drawDisc(cx + OHM_EYE_DX, ey, 1);
  }
  u8g2.setDrawColor(1);

  // --- sparks where the current actually hits him -------------------------
  if (!dead && (I > 0.45f || heat > 0.6f)) {
    uint8_t ph = (t / 40) & 3;
    for (uint8_t k = 0; k < 3; k++) {
      if (((ph + k) & 1) == 0) continue;
      u8g2.drawPixel(cx + OHM_R + 1 + (k & 1), cy - 5 + k * 5);
    }
  }
}

/* ------------------------------------------------------------- the wire --- */

void drawCurrent() {
  u8g2.setDrawColor(1);
  u8g2.drawHLine(0, RAIL_TOP, W);
  u8g2.drawHLine(0, RAIL_BOT, W);

  uint8_t len = 1 + (uint8_t)(I * 4.0f);
  for (uint8_t i = 0; i < N_ELEC; i++)
    u8g2.drawHLine(elec[i].x8 >> 3, elec[i].y, len);
}

void stepCurrent() {
  int16_t sp8 = 6 + (int16_t)(I * 29.0f);        // 1/8 px per frame
  for (uint8_t i = 0; i < N_ELEC; i++) {
    Elec &e = elec[i];
    e.x8 -= (sp8 * (int16_t)(6 + (i & 3))) >> 3;  // 0.75x .. 1.125x per particle

    // they part around him -- that is what "resisting" looks like
    int16_t dx = (e.x8 >> 3) - (int16_t)ohmX;
    if (dx > -(OHM_R + 5) && dx < (OHM_R + 5)) {
      if (e.y > CY - (OHM_R + 4) && e.y < CY + (OHM_R + 4))
        e.y += (e.y < CY) ? -1 : 1;
    }
    if (e.y <= RAIL_TOP)  e.y = RAIL_TOP + 1;
    if (e.y >= RAIL_BOT)  e.y = RAIL_BOT - 1;

    if ((e.x8 >> 3) < -5) {
      e.x8 = (int16_t)(W + random(0, 24)) << 3;
      e.y  = RAIL_TOP + 2 + random(RAIL_BOT - RAIL_TOP - 4);
    }
  }
}

/* -------------------------------------------------------------- the HUD --- */

void drawBar(int16_t x, int16_t y, uint8_t w, uint8_t h, float v) {
  u8g2.setDrawColor(1);
  u8g2.drawFrame(x, y, w, h);
  uint8_t inner = w - 2;
  uint8_t fill  = (uint8_t)(v * inner);
  if (fill > inner) fill = inner;
  if (fill) u8g2.drawBox(x + 1, y + 1, fill, h - 2);
}

void drawHud(uint32_t now) {
  u8g2.setFont(u8g2_font_4x6_tr);
  u8g2.setDrawColor(1);

  // score, then the current racing at you
  u8g2.setCursor(0, 6);
  u8g2.print(score);
  u8g2.setCursor(30, 6);
  u8g2.print('I');
  drawBar(38, 0, 90, 7, I);

  // your resistance, with a notch marking R = I (where he stops drifting)
  u8g2.setCursor(0, 52);
  u8g2.print('R');
  drawBar(12, 46, 116, 7, R);
  float In = I; if (In > 1.0f) In = 1.0f;
  int16_t notch = 13 + (int16_t)(In * 114.0f);
  u8g2.setDrawColor(2);                     // XOR: reads against fill AND empty
  u8g2.drawVLine(notch, 47, 5);
  u8g2.setDrawColor(1);
  u8g2.drawVLine(notch, 53, 2);             // tally below, clear of the rail

  // heat. it blinks once it is about to end your run.
  u8g2.setCursor(0, 61);
  u8g2.print('H');
  if (heat < 0.8f || ((now / 120) & 1)) drawBar(12, 55, 116, 7, heat);
}

/* ----------------------------------------------------------------- rules -- */

float sliderR() {
  int16_t v = constrain((int16_t)potRaw, (int16_t)POT_LO, (int16_t)POT_HI);
  float   f = (float)(v - POT_LO) / (float)(POT_HI - POT_LO);
#if SLIDER_FLIP
  f = 1.0f - f;
#endif
  return f;
}

void resetGame() {
  ohmX        = X_START;
  heat        = 0.0f;
  scoreAcc    = 0;
  score       = 0;
  surgeT      = 0;
  surgePeriod = 130;
  surgeAmp    = 0.45f;
  newBest     = false;
  for (uint8_t i = 0; i < N_ELEC; i++) {
    elec[i].x8 = (int16_t)random(0, W) << 3;
    elec[i].y  = RAIL_TOP + 2 + random(RAIL_BOT - RAIL_TOP - 4);
  }
}

void die(uint8_t how, uint32_t now) {
  state     = how;
  whiteFx   = 2;
  deadAt    = now;
  potAnchor = potRaw;
  if (score > best) {
    best = score; newBest = true;
    EEPROM.write(0, 0x0E); EEPROM.put(2, best);
  }
  playSnd(newBest ? SND_BEST : (how == S_BURNT ? SND_BURNT : SND_SWEPT));
}

/* ---------------------------------------------------------------- setup --- */

void setup() {
  pinMode(PIN_BUZZ, OUTPUT);

  u8g2.begin();
#if OLED_BUS == 0
  u8g2.setBusClock(400000);
#endif
  u8g2.setContrast(255);
  u8g2.setFontMode(1);

  if (EEPROM.read(0) == 0x0E) EEPROM.get(2, best); else best = 0;
  if (best > 9999) best = 0;

  potRaw    = analogRead(PIN_POT);
  potAnchor = potRaw;
  randomSeed(analogRead(A3) ^ micros());

  resetGame();
  I = I_BASE;
  lastFrame = millis();
}

/* ----------------------------------------------------------------- loop --- */

void loop() {
  sndTick();

  uint32_t now = millis();
  if (now - lastFrame < FRAME_MS) return;
  lastFrame = now;
  uint32_t t0 = micros();

  uint16_t acc = 0;
  for (uint8_t i = 0; i < 4; i++) acc += analogRead(PIN_POT);
  potRaw = acc >> 2;
  R = sliderR();

  /* ================================ TITLE ================================ */
  if (state == S_TITLE) {
    I = I_BASE + 0.25f * (float)((now / 900) & 1);   // lazy pulse to show off
    stepCurrent();

    if (abs((int16_t)potRaw - (int16_t)potAnchor) > 70) {
      resetGame();
      state = S_PLAY;
      playSnd(SND_START);
    }

    u8g2.clearBuffer();
    drawCurrent();
    drawOhmie((int16_t)X_START, CY, 0.0f, now, 0);

    u8g2.setDrawColor(0); u8g2.drawBox(0, 12, 60, 26);
    u8g2.setDrawColor(1);
    u8g2.setFont(u8g2_font_7x13B_tr);
    u8g2.setCursor(2, 24);  u8g2.print(F("RESIST"));
    u8g2.setFont(u8g2_font_4x6_tr);
    u8g2.setCursor(2, 33);  u8g2.print(F("BEST ")); u8g2.print(best);

    u8g2.setDrawColor(0); u8g2.drawBox(0, 52, 128, 12);
    u8g2.setDrawColor(1);
    if ((now / 450) & 1) {
      u8g2.setCursor(2, 61);
      u8g2.print(F("SLIDE TO START"));
    }
#if SHOW_FPS
    u8g2.setCursor(96, 61);
    u8g2.print(renderUs / 1000); u8g2.print(F("ms/f"));
#endif
    flush(t0);
    return;
  }

  /* ================================= PLAY ================================ */
  if (state == S_PLAY) {
    // --- the surge: rise, hold, fall, lull -------------------------------
    float ph = (float)surgeT / (float)surgePeriod;
    float s;
    if      (ph < 0.35f) s = ph / 0.35f;
    else if (ph < 0.55f) s = 1.0f;
    else if (ph < 0.80f) s = 1.0f - (ph - 0.55f) / 0.25f;
    else                 s = 0.0f;
    I = I_BASE + s * surgeAmp;

    if (++surgeT >= surgePeriod) {
      surgeT = 0;
      // The ramp never caps. That is deliberate: if it plateaus, the game
      // becomes either survivable forever or lethal to everyone at the same
      // instant, and skill stops deciding anything.
      surgeAmp += 0.025f;                            // each one hits harder
      if (surgePeriod > 60) surgePeriod -= 3;        // and arrives sooner
      tone(PIN_BUZZ, 1568, 40);                      // here it comes
    }

    // --- he drifts wherever the argument is being won --------------------
    ohmX -= (I - R) * DRIFT;
    if (ohmX > X_MAX) ohmX = X_MAX;

    // --- P = I^2 R. resisting is work, and work is heat. ------------------
    float P = I * I * R;
    heat += P * HEAT_GAIN - HEAT_COOL;
    if (heat < 0.0f) heat = 0.0f;

    if (heat > 0.78f && ((now / 220) & 1) && !sndPtr) tone(PIN_BUZZ, 240, 45);

    scoreAcc += 1 + (uint16_t)(I * 4.0f);
    score = scoreAcc / 50;

    stepCurrent();

    if (heat >= 1.0f)   die(S_BURNT, now);
    else if (ohmX < X_LOSE) die(S_SWEPT, now);
  }

  /* ================================= DEAD ================================ */
  if (state == S_SWEPT || state == S_BURNT) {
    I = 0.0f;
    if (now - deadAt > 900 && abs((int16_t)potRaw - (int16_t)potAnchor) > 70) {
      resetGame();
      state = S_PLAY;
      playSnd(SND_START);
    }
  }

  /* ================================= DRAW ================================ */
  u8g2.clearBuffer();

  if (whiteFx) {
    u8g2.setDrawColor(1);
    u8g2.drawBox(0, 0, W, H);
    whiteFx--;
    flush(t0);
    return;
  }

  drawCurrent();

  // he shakes when he is close to cooking
  int16_t shake = (heat > 0.8f && ((now / 60) & 1)) ? 1 : 0;
  float   lean  = I - R;
  if (lean >  1.0f) lean =  1.0f;
  if (lean < -1.0f) lean = -1.0f;
  drawOhmie((int16_t)ohmX + shake, CY, lean, now,
            (state == S_PLAY) ? 0 : state);

  drawHud(now);

  if (state != S_PLAY) {
    u8g2.setDrawColor(0); u8g2.drawRBox(10, 14, 108, 34, 3);
    u8g2.setDrawColor(1); u8g2.drawRFrame(10, 14, 108, 34, 3);

    u8g2.setFont(u8g2_font_7x13B_tr);
    u8g2.setCursor(29, 27);
    if (newBest)              u8g2.print(F("NEW BEST!"));
    else if (state == S_BURNT) u8g2.print(F("BURNED OUT"));
    else                       u8g2.print(F("SWEPT AWAY"));

    u8g2.setFont(u8g2_font_5x8_tr);
    u8g2.setCursor(20, 38);
    u8g2.print(F("SCORE ")); u8g2.print(score);
    u8g2.print(F("  BEST ")); u8g2.print(best);

    if ((now / 450) & 1) {
      u8g2.setFont(u8g2_font_4x6_tr);
      u8g2.setCursor(36, 46);
      u8g2.print(F("SLIDE TO RETRY"));
    }
  }

  flush(t0);
}
