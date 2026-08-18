# OHM'S CLUB — OHMIE ON A UNO

Two games for an Arduino Uno R3, a 2.42" OLED, a slide potentiometer and a buzzer.
Both run on identical wiring, so you build the hardware once.

**New here? Read [`Ohmie-Build-Guide.pdf`](Ohmie-Build-Guide.pdf)** — a 15-page
walkthrough covering parts, wiring, installing the toolchain, cloning this repo,
and flashing the board.

| | What it is |
|---|---|
| [`Resist/`](Resist/Resist.ino) | **Ohmie does a resistor's job.** Current comes down the wire; your fader is his resistance. Under-resist and you're swept away, over-resist and `P = I²R` cooks you. |
| [`FlappyOhm/`](FlappyOhm/FlappyOhm.ino) | Fly him through a field of resistors. Your fader is his height. |
| [`PinCheck/`](PinCheck/PinCheck.ino) | Confirms the pot and buzzer before you load either game. |
| [`wiring-bench.html`](wiring-bench.html) | Interactive wiring builder — drag boards, run cables, export a transparent PNG. Open in any browser. |

OHMIE is the Ω from *Ohm's* turned into a creature, drawn the same way as in the ESP32
buddy firmware: a filled disc, hollowed out, the bottom cut away, the omega's own feet
kept as his feet, and the apostrophe of *Ohm's* kept as an antenna. No bitmaps — change
`OHM_R` and he resizes.

---


## 1. Parts

| Part | Notes |
|---|---|
| Arduino Uno R3 | |
| 2.42" OLED 128×64 | SSD1309 controller (the usual 7-pin module). SSD1306 also supported. |
| Slide pot module, 6 pins | Dual gang — two 3-pin headers, GND / VCC / WIPER each. 10 kΩ is typical; 1 k–100 k works. |
| Buzzer module | 3-pin: GND / VCC / SIGNAL. A bare 2-pin buzzer works too. Passive sweeps pitch; active plays one note. |

---

## 2. Wiring

### OLED — 4-wire SPI (use this one)

| OLED pin | Uno |
|---|---|
| GND | GND |
| VCC | 5V — **read the voltage note below first** |
| SCK / D0 / CLK | D13 — **fixed, see below** |
| SDA / D1 / MOSI | D11 — **fixed** |
| RES / RST | D8 |
| DC | D9 |
| CS | D10 |

> **Check VCC before you power it.** Most 2.42" modules are marked `3.3–5V` on the
> silkscreen or in the listing — those are fine on 5V. If yours says **3.3V only**,
> run VCC from the Uno's 3.3V pin and put a 1 kΩ series resistor in each of the five
> signal lines (SCK, SDA, RES, DC, CS). Uno logic is 5V and will otherwise stress a
> 3.3V-only panel.

**D13 and D11 cannot be moved.** They're wired to the ATmega328P's SPI peripheral in
silicon. Put the clock on any other pin under hardware SPI and the screen stays black.

If D13 is genuinely unavailable, pick a different bus with `OLED_BUS`:

| `OLED_BUS` | Pins | Speed | Verdict |
|---|---|---|---|
| `1` | SCK D13, MOSI D11 (fixed) | ~50 fps | hardware SPI — what the game is tuned for |
| `0` | SCL A5, SDA A4 (fixed) | ~30 fps | hardware I2C — fine, motion is a bit softer |
| `2` | `PIN_SCK` / `PIN_MOSI`, anything | ~10 fps | software SPI — too slow to film |

Software SPI is bit-banged through `digitalWrite`, which costs about 12 µs per bit on
AVR, so the 1 KB framebuffer takes most of 100 ms to push. It works, it just won't
look good on camera. If you need to free D13, go to I2C — not software SPI.

Set `#define SHOW_FPS 1` to print the measured render time on the title screen. You
want that number comfortably under 20 ms.

### Slide potentiometer

Six pins means it's a **dual-gang** fader: two independent pots in one body, three
pins each. You only need one gang.

Find them with a multimeter in resistance mode:

1. Probe pairs of pins until you find two that read a **constant** value (e.g. 10 kΩ)
   no matter where the slider sits. Those are the two **ends** of one gang.
2. The remaining pin of that group is the **wiper** — probe it against either end and
   the reading will sweep as you slide.

Then:

| Fader | Uno |
|---|---|
| one end | GND |
| wiper | A0 |
| other end | 5V |

Leave the second gang unconnected. If your "6-pin" fader turns out to be 4 signal
pins plus 2 fat mounting lugs, the lugs are just the metal frame — ignore them.

Ohmie going the wrong way is expected on the first try. Either swap the GND and 5V
ends, or set `#define SLIDER_FLIP 1`.

### Buzzer

| Buzzer module | Uno |
|---|---|
| GND | GND |
| VCC | 5V |
| SIGNAL | D7 |

A 3-pin buzzer breakout needs power of its own; only the signal pin goes to D7. If
you have a bare 2-pin buzzer instead, it's just `+ → D7` and `− → GND`.

**Passive vs active:** `tone()` sweeps pitch only on a *passive* buzzer. Many 3-pin
modules carry an *active* one, which has its own oscillator and will sound at a single
fixed pitch no matter what the sketch asks for. Both are safe to wire this way.

Free pins for the buzzer are **D2–D7**. D7 sits directly below the OLED's D8–D13
block, so all the wiring stays at one end of the header. Change `PIN_BUZZ` to move it.

**Not D12.** It looks free — the OLED never sends data back, so MISO is unused — but
once SPI is enabled in master mode the ATmega328P overrides D12's direction to input,
and anything you drive there is silently swallowed. The sketch has a `#error` guard so
this fails at compile time instead of leaving you chasing a dead buzzer. D11 and D13
are likewise off-limits, as are D0/D1 (USB serial).

---

## 3. Upload

Install the **U8g2** library (Library Manager → search "U8g2" by oliver), then:

```bash
arduino-cli compile --fqbn arduino:avr:uno --upload -p /dev/cu.usbmodem101 Resist
```

Swap `Resist` for `FlappyOhm` or `PinCheck` to load a different one. **Close the serial
monitor first** — it holds the port, and avrdude will fail with `not in sync` if it
can't reset the board.

Find your port with:

```bash
arduino-cli board list
```

`Resist` builds at 65% flash with 493 bytes of RAM free; `FlappyOhm` at 61% with 523.
Both trip the IDE's **"low memory available"** warning, which is expected here and not
a sign of a problem: 1 KB is the display framebuffer, and U8g2 links in another 96
bytes of Wire I2C buffers even on SPI (`Wire` is a global object, so `--gc-sections`
can't drop it). Peak stack for these sketches is on the order of 200 bytes, so there
is roughly 2× headroom. If you ever do see instability, drop `N_ELEC` in `Resist`.

---

## 4. The three settings that matter

At the top of the sketch:

```c
#define OLED_BUS       1   // 1 = hardware SPI, 0 = I2C, 2 = software SPI
#define OLED_SSD1309   1   // 0 = SSD1306 panel
#define SLIDER_FLIP    0   // 1 if Ohmie moves down when you slide up
#define SHOW_FPS       0   // 1 = show render time on the title screen
```

Under software SPI only, `PIN_SCK` and `PIN_MOSI` (default D12 / D11) are yours to
choose. Every other mode ignores them.

---

## 5. RESIST — how it plays

Current `I` streams at Ohmie from the right. Your slider sets his resistance `R`.

- **`I > R`** — the current wins and shoves him downstream. Off the left edge and
  you're **SWEPT AWAY**.
- **`P = I²R`** — resisting is work, and work is heat. He glows from the inside;
  fill the heat bar and you **BURN OUT**.

The notch on the `R` bar marks where `R = I` — park there and he holds his ground. But
during a surge that notch is exactly where he cooks fastest, so you have to give ground,
cool off, and win it back in the lull. That push-and-recover rhythm is the game.

Surges get stronger and arrive sooner, and **the ramp never plateaus** — so every run
ends, and skill decides when. Simulated against the real physics:

| How you play | Outcome |
|---|---|
| Never really move the fader (`R≈0.3`) | swept at **11 s** |
| Slam it to maximum and leave it | burned out at **35 s** |
| Match `R` to `I`, ignore the heat | burned out at **40 s** |
| Match `I`, back off when hot | **43–55 s**, score 105–144 |

`DRIFT`, `HEAT_GAIN` and `HEAT_COOL` at the top of the sketch are the difficulty dials.
Sustainable power is `HEAT_COOL / HEAT_GAIN` — raise it and the game gets forgiving.

---

## 6. FLAPPY OHM — how it plays


- **Title** → slide the fader to start. It shows what the fader "reads" as resistance.
- **Play** → your slider position is Ohmie's height, with a little spring so he glides.
  Thread the resistors. Every one cleared = 1 point, a rising blip, and a ring pop.
- Difficulty ramps: the world speeds up and the gap tightens from 30 px to 21 px.
- **Crash** → white flash, descending tone, X eyes. Best score is kept in EEPROM.
- Slide again to retry.

Collision uses a 9×9 box at his centre, so his feet and antenna pass through the
resistors harmlessly. That's deliberate — it films better when near-misses don't kill.

**Gap geometry is verified, not eyeballed.** Every `(gapH, gapY)` pair the generator can
emit was enumerated and checked for a reachable centre, given where he's allowed to sit
and how fast the spring can move him. Tightest window in the whole difficulty curve is
10 px (at score 36, `gapH 21`, `gapY 3`), and the spring closes the worst 22 px gap-to-gap
jump to within 0.04 px in the 21.7 frames available at top speed. If you retune `OHM_R`,
`OHM_HIT`, `GAP_MIN` or the speed curve, re-run that check rather than trusting the eye.

---

## 7. If something's wrong

| Symptom | Fix |
|---|---|
| Screen totally black | Clock not on D13 under hardware SPI — that pin is fixed. Then try flipping `OLED_SSD1309`, then check RES/DC/CS aren't swapped. |
| Motion is choppy | Check `SHOW_FPS`. Over 20 ms means the bus is the bottleneck — move to `OLED_BUS 1`. |
| Garbage / tearing | You're on I2C with a long cable. Shorten it or move to SPI. |
| Ohmie moves the wrong way | `SLIDER_FLIP 1`. |
| Can't reach the very top or bottom | Widen `POT_LO` / `POT_HI` (try 0 and 1023). |
| Ohmie jitters when you hold still | Fader is noisy — add a 100 nF cap from A0 to GND. |
| No sound | Active buzzer on a `tone()` pin plays one pitch only; that's normal. Check polarity. |
| Too hard / too easy | `GAP_START` (30) and the `speed` line in `S_PLAY`. |

---

## 8. Filming notes

- Frame the fader and the screen in one shot — the hand movement *is* the mechanic,
  and it's what makes the clip legible without narration.
- The panel is blue-on-black and very high contrast. Kill overhead light, shoot
  slightly off-axis so you don't catch a reflection in the glass.
- OLEDs are PWM-free, but roll your shutter to 1/50 or 1/60 anyway if you see banding.
- Best beats to catch: the ring pop on a score, and the white flash on a crash.
- The title screen's live `R=x.xk` readout is a nice opener — slide slowly and let the
  number sweep before you start.

---

Ohmie is drawn the same way as in the ESP32 buddy firmware: a filled disc, hollowed
out, bottom cut away, two feet, and the apostrophe from *Ohm's* kept as an antenna.
No bitmaps — change `OHM_R` and he resizes.
