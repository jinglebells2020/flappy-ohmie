/* PinCheck -- confirm the slide pot and buzzer before loading the game.
 *
 *   pot: one outer pin -> GND,  wiper -> A0,  other outer -> 5V
 *   buzzer module (3-pin): GND -> GND,  VCC -> 5V,  SIGNAL -> D7
 *
 * Upload, then open Serial Monitor at 9600 baud and slide the fader.
 *
 * WHAT YOU WANT TO SEE
 *   the number sweeping smoothly all the way from ~0 to ~1023,
 *   and the buzzer pitch rising as you slide.
 *
 * WHAT IT MEANS IF NOT
 *   number never moves        -> A0 is on an END pin, not the wiper.
 *                                Swap A0 with one of the other two.
 *   number jumps 0 <-> 1023   -> A0 is fine but 5V/GND are on the wrong
 *      with nothing between      pins, or you picked pins from two
 *                                different gangs. Try another group of 3.
 *   stops short (e.g. 40..980)-> normal. Widen POT_LO/POT_HI in the game.
 *   silent                    -> check buzzer polarity, or it's an active
 *                                buzzer (fixed pitch -- still fine).
 */

#define PIN_POT  A0
#define PIN_BUZZ  7

uint16_t lo = 1023, hi = 0;

void setup() {
  Serial.begin(9600);
  pinMode(PIN_BUZZ, OUTPUT);
  Serial.println(F("PinCheck -- slide the fader end to end"));
  tone(PIN_BUZZ, 880, 120);           // one chirp = buzzer wired right
}

void loop() {
  uint16_t v = analogRead(PIN_POT);
  if (v < lo) lo = v;
  if (v > hi) hi = v;

  Serial.print(F("A0 = "));
  Serial.print(v);
  Serial.print(F("   seen so far: "));
  Serial.print(lo);
  Serial.print(F(" .. "));
  Serial.print(hi);

  // a crude bar so the sweep is obvious at a glance
  Serial.print(F("  |"));
  for (uint8_t i = 0; i < 32; i++) Serial.write(i < (v >> 5) ? '#' : '.');
  Serial.println('|');

  tone(PIN_BUZZ, 220 + v, 60);        // pitch follows the slider
  delay(120);
}
