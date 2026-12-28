# Keisho on the Arcade1Up Ridge Racer cabinet

This is the cabinet build of Keisho: the Sega Model 2 racers on the Arcade1Up
Ridge Racer cabinet, at full speed, driven by the cabinet's own wheel, pedals
and buttons. Everything here is in the `-Parcade1up` build only; desktop and
the normal Android build behave as before.

- [The cabinet](#the-cabinet)
- [Controls](#controls)
- [Games and their settings](#games-and-their-settings)
- [Launching a game from a launcher](#launching-a-game-from-a-launcher)
- [Settings in keisho.ini](#settings-in-keishoini)
- [Files on the cabinet](#files-on-the-cabinet)
- [Building and installing](#building-and-installing)
- [How it reaches full speed](#how-it-reaches-full-speed)
- [Tools for working on it](#tools-for-working-on-it)

## The cabinet

| | |
|---|---|
| Board | "P71", MediaTek MT8168B |
| CPU | 4× Cortex-A53, capped at 1.834 GHz |
| OS | Android 10, 32-bit only |
| RAM | about 1 GB |
| GPU | Mali-G52 MC2 (GLES 3.2; Keisho uses GL) |
| Display | 1280×960 at 63.65 Hz |

Model 2 runs at 57.52 Hz. Model 3 is out of reach: it needs a JIT, and Keisho
has none for 32-bit ARM.

## Controls

The wheel and pedals are not an Android input device. Keisho reads them
straight from `/dev/umidokey3` (any app may), and the buttons from
`/dev/umidokey`, on a thread of its own. They always drive player one.

| Control | In the game |
|---|---|
| Wheel | Steering |
| Gas, brake | Gas, brake |
| START | Start |
| LIVE | Coin (games are on free play, so it is rarely needed) |
| VIEW | Next view: steps through the game's view buttons, one a press (Daytona VR1 → VR2 → VR3 → VR4 → VR1; Indy 500's two). In a game with one view button, it is that button. |
| Shifter | Gear change. Pushed forward changes **down**, pulled back changes **up**. |
| START + LIVE, held ½ s | Quit Keisho, back to the cabinet's launcher. Neither reaches the game while both are held. |

What the controls do:

- **Steering curve.** The wheel turns a third of a turn each way (about 240°
  lock to lock), mapped onto the game's full lock. A cubic curve softens the
  centre, so small turns steer less; full lock is still full lock. Its strength
  is `wheel_cabinet_curve`.
- **The wheel's D-pad.** Turned far enough, the cabinet's wheel also sends
  Android D-pad left/right, for menus, from an input device named `umidokey2`.
  The cabinet build ignores that device completely: its events are dropped and
  it takes no player slot. It also ignores arrow keys from any device for
  steering, and its wheel and pedals always override any other steering, gas
  or brake. (Before this, those D-pad presses snapped the car to full lock.)
- **Pedals.** Each pedal's lowest reading seen counts as floored, since they do
  not all reach zero.
- **Readout.** For checking the controls, `cabinet_input_overlay = true` shows
  them top right: `W` the wheel, −120 (full left) to +120 (full right), read
  before the curve; `T` and `B` the gas and brake, 0 to 100. Off by default.
- **Keyboard.** A USB keyboard still works for Keisho's own keys: Esc quits a
  game launched directly, F8 shows the frame rate, F12 takes a screenshot.

## Wheel feedback

The wheel has a motor, but it only buzzes: four strengths and off, with no
direction. Games' rumble doesn't reach it through Android. `WheelMotor.java`
talks to it through the cabinet's own control service, as described in the
RidgeRacer repository's `tools/ForceFeedback/README.md`, where the file is from.

The `rumble` launch extra (`--wheel-feedback`) sets the strength: `off`,
`weak`, `normal` (when it isn't given) or `strong`. `off` never opens the motor.
Android turns it off when Keisho leaves the front, and it stops by itself half
a second after the last frame that asked for it, so a paused game is quiet.

The arcade's motor pulls the wheel round, and a pull held through a bend would
be one long buzz. `src/osd/wheel_shake.cpp` turns each game's force into jolts:
how far the force jumps from its own running average, times the strength, with a
short fade so that a jolt of one frame is felt.

| Game | Where the force comes from |
|---|---|
| Daytona USA, INDY 500, STCC, Super GT 24h | The pushes and vibration they send their drive board |
| Sega Rally | The same, and a buzz while the game chops its torque on and off |
| Over Rev | The same, and jumps in where its spring pulls the wheel to |
| Virtua Racing, Virtua Formula | Crashes only, from a sudden drop in the car's speed: Virtua Racing rocks the wheel even in its menus, and Virtua Formula sends nothing |

Every game is quiet in its demo and menus. Over Rev only sends forces with
HARDWARE TYPE at SEGA STCC, in its test menu's FOUNDATIONAL SETTING, so its
settings files have that.

## Games and their settings

The cabinet holds six Model 2 racers, and Virtua Racing and Virtua
Formula (Model 1):

| Game | Set | Difficulties | Free play |
|---|---|---|---|
| Daytona USA | `daytona` | easy, normal, hard, hardest | coin setting #27 |
| Sega Rally Championship | `srallyc` | easy, normal, hard, hardest | coin setting #26 |
| INDY 500 | `indy500` | veryeasy, easy, normal, hard, hardest | coin setting #27 |
| Sega Touring Car Championship | `stcc` | easy, normal, hard, hardest | coin setting #27 |
| Super GT 24h | `sgt24h` | easy, normal, hard, hardest | FREE PLAY on, in COIN ASSIGNMENTS |
| Over Rev | `overrev` | easy, normal, hard, veryhard | coin setting FREEPLAY, after #14 |
| Virtua Racing (Model 1) | `vr` | easy, normal, hard, hardest | coin setting #27 |
| Virtua Formula (Model 1) | `vformula` | easy, normal, hard, hardest | coin setting #27 |

Every game is set in its own test menu to free play, USA (Indy 500 was
already USA) and attract sound on. Virtua Racing has no attract sound
setting; its MONITOR is set to 4:3 NORMAL, for the cabinet's 4:3 screen, from
the 16:9 WIDE it comes with. Its test menu only keeps a change when you leave
GAME SYSTEM through EXIT and answer YES to SAVE THE CHANGE.

Super GT 24h and Over Rev come set to JAPAN; both are set to USA, with DEMO
SOUND on. Only GAME DIFFICULTY differs between their folders: Super GT 24h's
CPU CAR LEVEL and Over Rev's TIME DIFFICULTY stay at the middle setting they
come with. Both choose from their menus with the wheel and the gas pedal.

Virtua Formula has attract sound on, LINK ID at NO LINK and no MONITOR
setting, and its test menu asks to save the same way.

Virtua Racing and Virtua Formula need `model1io.zip` beside their archives, and `model1_rom_dir` set
in `keisho.ini`. A game keeps these in its NVRAM, so each
difficulty is a pair of files, `<game>.nv` and `<game>.eeprom`, in
`settings/<game>/<difficulty>/`. The copies in this folder
(`android/arcade1up/settings/`) are the originals; the cabinet has the same
tree in `files/settings/`, and NORMAL in `files/saves/`, which a game started
with no difficulty uses.

Model 1/2 brightness defaults to 0% in the cabinet build (the darkest black
level), rather than the 50% that matches an arcade capture.

## Launching a game from a launcher

Keisho's activity takes the game and difficulty as intent extras:

```sh
adb shell am start -n io.github.keisho_emu.keisho/.KeishoActivity \
    --es game daytona --es difficulty hard
```

| Extra | Meaning |
|---|---|
| `game` | The set name: `daytona`, `srallyc`, `indy500`, `stcc`, `sgt24h`, `overrev`, `vr`, `vformula`. Keisho finds the archive in its ROM folder. |
| `difficulty` | Optional. A folder in `settings/<game>/`: `easy`, `normal`, `hard`, `hardest`, `veryeasy` for Indy 500, or `veryhard` for Over Rev (which has no `hardest`). Case, spaces and `_` are ignored, so `Very Easy` works. |
| `rumble` | Optional. The wheel feedback: `off`, `weak`, `normal` (the default) or `strong`. |
| `rom` | Instead of `game`: a path to the archive. |
| `arguments` | Optional. More command-line options, in one string. |

With `difficulty`, the game runs on `settings/<game>/<difficulty>/` as its
NVRAM folder: it starts on that difficulty's settings, and its best times and
rankings are kept there, separately for each difficulty. A clone (such as
`daytonas`) with no folder of its own uses its parent's. If there is no such
folder, Keisho logs a warning and uses `saves/` as usual. Without
`difficulty`, the game uses `saves/`.

A game launched this way has no game list to go back to: START + LIVE, or Esc
on a keyboard, quits Keisho, and the launcher comes back.

To make a launcher entry per difficulty, give each its own `difficulty`
extra. Any launcher that starts an Android activity with string extras will
do. For example ES-DE's custom systems set extras as `%EXTRA_game%=...`; see
its documentation for the exact syntax. The Arcade1Up launcher itself cannot
add entries.

From a shell, the `-S` flag to `am start` stops a running Keisho first.

## Settings in keisho.ini

`files/keisho.ini` on the cabinet. Keisho rewrites the file when a setting is
changed in its menu; to edit it by hand, stop Keisho first.

| Key | Default | |
|---|---|---|
| `brightness` | 0 | Model 1/2 black level, 0 (darkest) to 100. 50 matches an arcade capture. |
| `wheel_cabinet_curve` | 50 | Steering softening about centre, 0 (linear) to 90. At 50 the centre turns half as quickly. |
| `cabinet_input_overlay` | false | The W/T/B readout of the wheel and pedals. |
| `wheel_steer_deadzone` | 0 | Percent of wheel travel about centre read as centre. |
| `model1_rom_dir`, `model2_rom_dir` | `files/roms` | Where the archives are. Model 1 games (Virtua Racing) need the first set too. |

`wheel_cabinet_curve` and `cabinet_input_overlay` are written to the file the
first time Keisho saves it; until then the defaults apply.

## Files on the cabinet

Everything is under `/sdcard/Android/data/io.github.keisho_emu.keisho/files/`:

| Path | |
|---|---|
| `roms/` | `daytona.zip`, `srallyc.zip`, `indy500.zip`, `stcc.zip`, `sgt24h.zip`, `overrev.zip`, `vr.zip`, `vformula.zip` and `model1io.zip` |
| `saves/` | The NVRAM a game uses when started with no difficulty (NORMAL settings to begin with) |
| `settings/<game>/<difficulty>/` | Each difficulty's settings, and its own times when started with `difficulty` |
| `keisho.ini` | Settings |

The cabinet is usually switched off at the wall, so this build saves settings
and NVRAM safely (`src/core/safe_file.cpp`): it writes `<file>.tmp`, waits for
it to reach storage, then renames it over the old file. A power cut leaves the
old file or the new one, never an empty one. A leftover `.tmp` is harmless; the
next save replaces it.

To put a game back to a difficulty's original settings (forgetting its
times), stop Keisho and copy that folder from `android/arcade1up/settings/`
in the repository:

```sh
adb shell am force-stop io.github.keisho_emu.keisho
adb push android/arcade1up/settings/daytona/hard/. \
    /sdcard/Android/data/io.github.keisho_emu.keisho/files/settings/daytona/hard/
```

## Building and installing

```sh
cd android
ANDROID_HOME=~/Library/Android/sdk ./gradlew assembleRelease -Parcade1up
adb install -r app/build/outputs/apk/release/app-release.apk
```

`-Parcade1up` builds `armeabi-v7a` only, with `SM2_ARCADE1UP` on (CMake) and
`BuildConfig.ARCADE1UP` true (Java), profile-guided from
`android/arcade1up/keisho.profdata`. Installing closes a running Keisho. On
the desktop, `cmake -DSM2_ARCADE1UP=ON` builds the same code paths, less the
cabinet's devices, for testing on a Mac or PC.

The profile goes stale as the code changes; [README.md](README.md) has how to
record a new one.

## How it reaches full speed

Unthrottled, Daytona runs at about 80 fps, Sega Rally and Virtua Racing well
above 60, and INDY 500 a race at about 62 (its slowest second 58), against
57.52 needed. Throttled, two-and-a-half-minute runs of Daytona, Sega Rally and
Virtua Racing write off no frame; INDY 500 writes off about 4 in three
minutes, all while parked on the grid facing the main grandstand, its
heaviest view, and Sega Touring Car Championship about 8, all at its
rolling start with the whole field in view. Super GT 24h and
Over Rev hold full speed in a scripted race on their first course; unthrottled,
it runs at about 75 to 80 fps, with the slowest second at 59 in both.
Everything below is behind `SM2_ARCADE1UP`:

- **Frames overlap.** The next frame is emulated on a worker thread (nice −10)
  while the GPU draws the current one, so what is shown is one frame behind
  the emulation.
- **Each busy thread has its cores.** The emulation thread runs on core 3 and
  the GL thread on core 2, each alone; the sound board and the geometry and
  2D workers share cores 0 and 1. Left to the scheduler, five busy threads on
  four cores kept the GL thread waiting 1–3 ms for a core after each frame.
- **Geometry and triangulation** run on a worker at vblank, from a snapshot of
  the display list (every Model 2 board: Daytona, Sega Rally, INDY 500 and
  STCC).
- **The 2D tilemap layers** are composed on the CPU at vblank and uploaded,
  rather than on the GPU, into three sets of buffers in turn, so a set is
  never recomposed while the GL thread may still be uploading it.
- **Sound** runs its board on its own thread (Model 1 and Model 2 alike). The
  board may trail the emulation by up to 384 scanlines, so its replies reach
  the game 384 lines (about 6.5 ms) late, and it hands its samples over
  itself at the end of each of its frames: the emulation waits for it only
  when it falls further behind (STCC's board, with its MPEG music board,
  keeps most of a core busy).
- **Model 1** (Virtua Racing) runs its geometry pass and composes its 2D
  layers on two workers at vblank, beside the next frame's emulation, both
  shown a frame late; the overlay objects its geometry makes are drawn over
  the finished layers. Its geometry skips clipping for quads wholly on screen
  and sorts (depth, index) pairs.
- **Drawing** uses a depth-ordered fill (early-Z for the opaque runs, then the
  alpha-tested ones, each drawn once), orphaned GL buffers, blending only
  where needed, and texture reloads off the frame's critical path.
- **Solid textures are drawn as opaque.** Over Rev and Super GT 24h flag nearly
  every polygon as see-through, which cost the GPU 15 of its 18 ms a frame.
  Once the texture sheets have settled, the geometry worker checks whether any
  texel a polygon can reach (its texture's mipmap levels at its depth) is
  transparent; if none is, its alpha test could never discard. If the sheets
  change, those polygons go back to the alpha test until they are checked again.
- **One texture fetch per filtered mipmap level, not four.** The decoded sheets
  hold each pair of texels with its neighbours (`texel_decode.comp`), and two
  cut-down pixel programs leave out what a run cannot need (`SM2_SOLID`,
  `SM2_PLAIN` in `polygon.frag`). A race frame's 3D takes the GPU about
  7 ms in those two games.
- **The TGP copro** skips its stall loop.
- **INDY 500's and STCC's waits are skipped** (Model 2B and 2C). The SHARC's
  waits on a flag input (its input FIFO empty) are skipped to the end of its
  time slice at once, since only the i960 changes those flags, between
  slices. The i960's existing spin-loop skip re-timed its wait for the next
  frame in every 128-cycle slice; the board now tells it when the values
  that loop reads may have changed (only as a frame ends), so it skips at
  once. While it is parked there, with no interrupt latched and the UART
  quiet, its slice runs to the end of the scanline (or the next timer)
  rather than 128 cycles: nothing can reach it before then, so it stops at
  the same instruction, without thousands of slice round trips. Polled
  registers (frame parity, copro status and FIFO) skip the memory map's
  window search, and STCC's scratch RAM is on the fast path. Output is
  unchanged.
- **Compiled for the Cortex-A53** (`-march=armv8-a -mtune=cortex-a53`, 32-bit
  Thumb-2: hardware divide and in-order scheduling; ARM mode measured
  slower), without the stack protector, and `-Wl,-Bsymbolic-functions`.
- **Profile-guided optimisation**, recorded on seven of the games (see
  [README.md](README.md)): about 20% on each.
- **Mali workarounds** in the shaders: no `readonly` across calls, 8×8
  compute groups.

## Tools for working on it

`KEISHO_UI_PIPE=<file>` (cabinet build): Keisho reads lines appended to the
file while it runs, `<key> [hold_ms]` with an SDL key name (`0` Test, `9`
Service, `1` Start, `Left Ctrl` gas, `F12` screenshot, `B` `N` `M` `,` the view
buttons), or `quit`. It is how the test menus were driven on a Mac to make the
settings files.
