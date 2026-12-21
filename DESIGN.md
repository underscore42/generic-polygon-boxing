# KNS : GPB — Generic Polygon Boxing

Working title. A side-on boxing game for the Neo Geo Pocket Color, from Studio So Not Kansai. It's the sister project to KNS : GPR (Generic Polygon Racer).

Two blocky, flat-shaded polygon boxers trade punches in a ring, side on: red shorts against blue. The polygons are rendered on the PC at build time and stored as sprite frames, so the game itself only moves sprites. It runs at a smooth 60 fps with fighting-game response, and still looks like a mid-90s 3D game.

The cast, names, moves and look are all original. It takes its spirit from blocky early polygon fighters, not their content.

**Boxers you build:** pick a weight class (lightweight, middleweight or heavyweight), then a skin tone. Weight class changes the body and how you fight; skin tone is a palette swap, so any boxer can have any tone at no cost in ROM.

---

## 1. The idea in one screen

```
 RED ████████░░  R2  1:12  ░░░████████ BLUE      <- HUD (scroll plane)
 STA ██████░░░░           ░░░░░██████ STA
 ┌────────────────────────────────────────┐
 │  crowd crowd crowd crowd crowd crowd   │      <- animated tiles
 │ ══════════ ropes ═══════════════════   │
 │        ▄█▄               ▄█▄           │
 │       ▐███▌▬●         ●▬▐███▌          │      <- two 32x48 boxers (sprites)
 │        █ █               █ █           │
 │  ▔▔▔▔▔▔ canvas ▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔▔    │
 └────────────────────────────────────────┘
```

No camera moves. The ring is a fixed background, and the boxers step left and right inside it.

## 2. Rules

- **Rounds:** three rounds of 60 seconds of game time (sped up from real boxing's three minutes).
- **Health:** each boxer has a health bar. Punches that land take it down. At zero, it's a **knockdown**.
- **The count:** the referee counts to ten. Mash the buttons to get up. The more health you had in reserve, the faster you're up. Getting up restores part of the bar.
- **TKO:** three knockdowns in one round ends the fight.
- **KO:** stay down for the full count and it's over.
- **Decision:** if nobody stays down, the judges score each round by punches landed and damage done.
- **Stamina:** every punch costs stamina, and a miss costs more than a hit. Low stamina makes punches slower and weaker. It refills when you aren't throwing. This stops button mashing and rewards timing.

## 3. Controls

Five moves, plus stepping back and forth:

| Input | Move |
|---|---|
| **A** | Jab: fast, light |
| **B** | Hook: slower, harder |
| **Up + B** | Uppercut: slowest, strongest, and hits a ducking boxer |
| **Down** | Duck: jabs and hooks go over you |
| **Hold away** | Block (high). Blocked punches do a little chip damage |
| **Left / Right** | Step forward and back |
| **Option** | Pause |

A punch that lands while the other boxer is recovering from their own swing is a **counter**: double damage and a hit flash.

The moves form a simple triangle: **block** beats jab and hook, **duck** beats jab and hook and sets up a counter, the **uppercut** beats a duck, and a fast **jab** beats a slow uppercut wind-up.

## 4. Moves and frame data

All timings are in frames at 60 fps: **startup**, then **active** (can hit), then **recovery**.

| Move | Startup | Active | Recovery | Damage | Stamina cost |
|---|---|---|---|---|---|
| Jab | 4 | 2 | 8 | 4 | 3 |
| Hook | 8 | 3 | 14 | 9 | 6 |
| Uppercut | 12 | 3 | 20 | 14 | 9 |
| Block | 2 to raise | held | 4 | chip 1 | 0 |
| Duck | 3 | held | 5 | — | 0 |
| Step | — | — | — | — | 0 (about 1 pixel a frame) |

These are middleweight values, to be tuned on hardware. Weight class scales them (section 6).

## 5. Animation list

Every boxer uses the same skeleton and poses. Only the body shape (weight class) and colours change.

| Animation | Frames |
|---|---|
| Guard stance (bouncing on the toes) | 4 |
| Step forward / back | 4 + 4 |
| Jab | 4 |
| Hook | 5 |
| Uppercut | 6 |
| Block (high) | 2 |
| Duck | 2 |
| Hit to the head / body | 3 + 3 |
| Stagger | 4 |
| Knockdown | 6 |
| On the canvas | 1 |
| Getting up | 5 |
| Win / lose | 4 + 2 |
| **Total** | **about 60 frames** |

The opponent uses the same frames, flipped left to right.

## 6. Your boxer

**Weight class** sets the build and the numbers. All three share one set of poses; the build scales the bones and boxes (shoulders, chest, arm length, height), and the frame data scales with it.

| Class | Build | Speed | Power | Reach | Health |
|---|---|---|---|---|---|
| **Lightweight** | Slim, quick on the feet | Punches 25% faster, steps faster | ×0.8 | Short | 80 |
| **Middleweight** | Balanced | As in section 4 | ×1.0 | Medium | 100 |
| **Heavyweight** | Broad, tall | Punches 25% slower, slow feet | ×1.35 | Long | 130 |

**Skin tone** is a palette swap: six tones, from very light to very dark, each a pair of colours (lit face and shaded face). Any tone works with any weight class, for you and for every opponent, at no extra ROM.

**Shorts and gloves:** red for you, blue for your opponent. Gloves and shorts are on separate sprite tiles from the skin wherever the shapes allow; where a tile has both, the shorts share the skin palette's dark slot. If sprite palettes 4–15 turn out to be safe, the shorts get their own palette and any colour.

**The tournament:** a four-bout knockout (round of 16, quarter-final, semi-final, final) against opponents in your weight class, each a different style for the AI and a different look (tone and build variation within the class). Names, styles and looks are original.

| Opponent | Style |
|---|---|
| **Kid Comet** | Quick jabber, steps in and out, hard to pin down |
| **Big Ruck** | Walks forward, big hooks, soaks up punches |
| **Ironsides** | Blocks a lot, counters when you miss |
| **The Champion** | Patient, long jabs, uppercuts when you duck |

**AI:** each opponent is a small state machine with weights per style: how often it jabs, how close it likes to be, how often it blocks or ducks, and how it reacts to a missed punch. Difficulty raises its reaction speed and lowers its mistakes.

## 7. Screens

| Screen | Contents |
|---|---|
| Title | Name, a boxer shadow-boxing, PRESS A |
| Make your boxer | Weight class (left/right), skin tone (up/down), a boxer previewing the choice in guard stance |
| Tournament | The stage (round of 16 to the final), the next opponent's name and style |
| Fight | The ring, two boxers, the HUD |
| Between rounds | Both corners: the cutman, punches thrown/landed, the round's score |
| Result | KO / TKO / decision, then on to the next opponent or game over |

## 8. How the boxers are made (the art pipeline)

Nothing is drawn by hand. `tools/mkboxer.py` builds everything at build time:

1. **Model:** each boxer is about 30 boxy, flat-shaded polygons on a 14-bone skeleton: hips, chest, head, upper arm, forearm and glove ×2, thigh, shin and foot ×2.
2. **Builds:** each weight class scales the bones and boxes (a broader chest, longer arms, taller). A few head and hair shapes give the opponents their own look.
3. **Poses:** each animation frame is a list of joint angles. In-between frames come from interpolating the key poses.
4. **Render:** a small Python polygon renderer draws each pose side on, with one fixed light. Faces facing the light use the lit skin colour, faces away use the shaded one, and gloves and shorts use the third slot (red or blue). The renderer writes palette *indices*, not colours, so the skin tone is chosen at run time by loading a palette.
5. **Cut:** each frame is cut into 8×8 tiles in a 4×6 grid. Empty tiles are skipped, and identical tiles are shared between frames.
6. **Hit boxes:** the renderer also writes where the gloves are on each active frame (the hit box) and the head and body boxes (the hurt boxes). The collision data comes from the same model as the picture, so the two can't drift apart.
7. **Output:** `src/boxer_data.c` holds the tiles, a frame table (which tile goes in which of the 24 sprite slots), the hit boxes and the frame timings.

Changing a punch means editing a few angles and rebuilding.

## 9. Hardware budget

**Sprites (64).**

| Use | Sprites |
|---|---|
| Two boxers, 32 × 48 each | 48 |
| Two shadows on the canvas | 4 |
| Hit spark | 4 |
| Referee's count (big digit) | 4 |
| **Total** | **60 of 64** |

That's tight but fits. Empty tiles in a frame free their sprite, so a typical frame uses fewer.

**Sprite palettes.** Only palettes 0–3 are known to be safe (see the Pizza Between Friends test ROM).

| Palette | Colours |
|---|---|
| 0 | You: lit skin, shaded skin, red |
| 1 | Opponent: lit skin, shaded skin, blue |
| 2 | Hit spark and the count |
| 3 | Shadows |

Skin tones are a table of six colour pairs; the chosen pair is written into palette 0 or 1 before the fight, next to the red or blue.

**Tile RAM (512 tiles).**

| Use | Tiles |
|---|---|
| System font | 0–143 |
| Ring, ropes, crowd, HUD | about 150 |
| Boxer frames, double-buffered: 24 × 2 boxers × 2 | 96 |
| Spark, shadows, count | about 12 |
| **Total** | **about 400** |

That uses tiles above 255, so it depends on the same test as Pizza Between Friends.

Only the frame on screen is in tile RAM. When a boxer's frame changes, its 24 tiles (384 bytes) are copied in during V-blank into the half not being shown, then the sprites switch over. Two boxers changing at once is 768 bytes: a quick copy.

**ROM.** About 60 frames × up to 24 tiles × 16 bytes is about 27 KB per build, less after empty and shared tiles are removed. Three weight classes, with a couple of head shapes each, is about 100 KB. The ring, font and code add maybe 60 KB. That fits in a 256 KB cart, with room to spare in 512 KB.

**Work RAM (12 KB).** Each boxer's state is a few dozen bytes (position, health, stamina, current move, frame, timer, AI). No big buffers are needed.

**CPU.** At 60 fps the game logic, collision boxes and sprite updates are well within one frame. The only bulk work is the tile copy, which is small.

## 10. The flip

The opponent faces left, so its frames are drawn mirrored. The K2GE flips each 8×8 sprite on its own, so mirroring a 4-wide boxer also means placing the sprite columns in reverse order. The game does this when it lays out the 24 sprites.

## 10b. Added after the first playable build

- **Signature punches and tells.** Each opponent has one: Kid Comet's flurry (three
  jabs), Big Ruck's haymaker, Ironsides' shell (guard up, then a hook), the
  Champion's feint into an uppercut. The tell is a long hold on the wind-up
  frame while his palette flashes white. Dodged or blocked, he is dazed for
  90 frames and every punch on him counts as a counter. Ducking slips
  everything but an uppercut.
- **Power bar and power punch.** Filled by landing punches (more for
  counters), blocking, and most of all by dodging a signature. Full: A + B
  throws a haymaker of your own that breaks a guard.
- **Shorts and gloves colour**, seven choices; the opponents have their own and
  swap if they'd match yours. The HUD bars follow the shorts.
- **Referee and ring card girl.** One 13-sprite slot, drawn in front of the
  boxers. The card girl walks the round number across the front of the ring
  before each round; the referee walks in for a knockdown, counts with his
  arm, moves the other boxer away, says "BOX!", and waves a knockout off.
- **TRAIN.** A gym (brick wall, beam, no crowd) with a heavy bag on a damped
  pendulum, 9 rendered angles. Hits, combo, best combo. Option exits.
- **Konami code** on the title: your shorts and gloves go pink and you box in a
  tutu (two sprites at your hips, placed from each frame's hip point). It
  toggles. That uses the last two sprites: all 64 are now spoken for.
- **Sprite order** (lower number = in front): spark, referee/card girl, tutu,
  you, him, shadows. Matches the PC sim; check on hardware.

## 11. Open questions (test before building on them)

1. **Tiles 256–511** work? (Shared with the Pizza Between Friends test ROM.)
2. **Sprite palettes 4–15** safe? If yes, gloves and shorts get their own palette (any colour), and skin keeps all three of its slots.
3. **Sprite H-flip** behaves as expected with up to 22 unchained sprites per boxer. A one-screen test: one boxer drawn both ways.
4. **Sound:** punches, the bell, the crowd and the count need a short effect set. Check what the shared sound driver can layer.
5. **Sprite priority:** lower sprite numbers in front, as the sim assumes? If not, reverse the order in `main.c`.

## 12. Build order

Each step ends with something running at 60 fps in Mednafen and in the PC simulator.

1. **`mkboxer.py`:** a middleweight in guard stance in all six skin tones, rendered and cut into tiles, plus a contact sheet PNG of every frame to check by eye.
2. **One boxer on screen:** the ring background, the stance animation, walking left and right.
3. **Punches:** jab, hook and uppercut with real frame data.
4. **The opponent:** flipped, with a simple AI that walks in, jabs and blocks.
5. **Hits:** hit and hurt boxes, damage bars, hit reactions and sparks.
6. **Stamina, block and duck.**
7. **Knockdowns, the count, rounds, the timer, decisions.**
8. **Weight classes, skin tones, the make-your-boxer screen, the four opponents and the ladder.**
9. **Title, results, sound.**
10. **Balancing:** the PC simulator plays AI against AI to check that no single punch wins every fight.

## 13. House rules

- All art and code are original. No ripped sprites, no code from GPL projects.
- `const` for every table, `* const` for pointer arrays. No initialised data at run time.
- C89, unsigned arithmetic by default, no floats on the NGPC (the Python tools can use them freely).
- The PC simulator harness comes with step 2.
