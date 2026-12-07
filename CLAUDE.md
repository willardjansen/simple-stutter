# Working in this repo

A JUCE 9 VST3 audio effect: tempo-synced beat repeat and stutter. Read `README.md` for the
model and `SPEC.md` for the plan and what is done.

## Build and test

```powershell
.\build.ps1          # configure if needed, build Release, run tests, install
```

CMake is **not on PATH**. Use `C:\Program Files\CMake\bin\cmake.exe` if invoking it
directly. Generator `Visual Studio 17 2022 -A x64`.

**Run `StutterTest.exe` after every change to the engine or processor.** A clean compile
is not evidence the slices are right.

Installing fails while a host has the plugin open. Ask for the host to be closed rather
than retrying.

Releases follow the other Simple plugins: bump `project(... VERSION ...)`, write
`RELEASE_NOTES.md` (the workflow reads it), tag `v*` and push the tag.

## Conventions

- JUCE house style: `juce::` qualified, no `using namespace`, Allman braces, space before
  the argument paren, 4 spaces.
- Keep `juce_recommended_warning_flags` clean.
- Audio-thread code allocates nothing (watch for `StringArray`s: use `numGrids`, not
  `getGridNames().size()`). Only the engines' `prepare` allocates.
- Tests set every setting they depend on explicitly. Processor tests must call
  `setRateAndBufferSizeDetails` before `prepareToPlay`, as hosts do.

## Invariants: do not "simplify" these away

- **Repeat 0 is the live input.** That is what makes engaging seamless, needs no latency,
  and lets a slice start in the past for free. At full gate, engage and release within
  repeat 0 are bit-exact; `testRelease` pins it.
- **Quantize snaps back, never forward.** The slice starts on the grid line just passed,
  so the first repeat lands on the next one. Auto edges are already exact and skip it.
- **The slice is a separate buffer from the history ring.** A long stutter must not be
  overwritten by new input; `testLongStutter` pins it.
- **Grid changes apply at repeat boundaries**, read from the settings there, never
  mid-repeat.
- **Auto edges split the block** and are counted per window with `lastRolledWindow`, so a
  window on a block boundary fires once. Closings sort before openings at one sample.
- The Grid list is stored by index in users' projects *and* mapped to trigger notes in
  order. Add items only at the end, and update `numGrids`.
- **Brake reads only behind the input.** Its speed only falls, so it never needs
  look-ahead; the history ring is sized for half the longest brake. Note B3 (71) is the
  brake, and the Brake Time list is stored by index: add items only at the end.
- **Wobble reads only behind the input too.** With Bend up it runs faster than 1, so it
  splices back (crossfaded) before its lag runs out, and forward when the lag passes the
  cap, so endless retriggers can't outrun the history. Never let a head pass the input. Note C4 (72) wobbles, and the
  Wobble Time and Wobble Source lists are stored by index: add items only at the end. It is one-shot: the
  parameter fires on its rising edge, not while held. Dirt's noise (hiss, ticks, buzz, rumble) all follows the
  level of the sound, so silence stays silent; the source flutter only ever slows the tape.
- Ships as an `Fx` with an event input (NEEDS_MIDI_INPUT). It is a real audio effect,
  unlike the MIDI-generating Simple plugins, which ship as Instruments.
- Ships as VST3 and CLAP. The CLAP (clap-juce-extensions, pinned in `CMakeLists.txt`) is for Bitwig, which drops the CCs and pitch bend a JUCE VST3 sends out. Never change its `CLAP_ID`: it is stored in users' projects. Cubase and Live do not load CLAP, so keep the VST3.
