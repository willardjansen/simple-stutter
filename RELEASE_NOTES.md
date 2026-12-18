## Simple Stutter 0.3.1

The first macOS build. On Windows nothing audible has changed from 0.3.0, so there is no need
to update.

- **macOS download**, VST3 and CLAP, universal (Apple Silicon and Intel), for macOS 11 or later.
  It is not notarised, so you need to clear the quarantine flag once: see `INSTALL.md`.
- **Pitch at 0 is now exactly 0 on Apple Silicon.** A rounding error there kept repeats from
  being exact copies of the original.

## Simple Stutter 0.3.0

Makes **Wobble** sound more like real worn tape, with a choice of what it is played back on.

- **Source.** A new switch under Dirt picks what the dirt sounds like:
  - **VHS** (default): a home VCR, roughly 110 Hz to 9 kHz, with a faint head-switching
    buzz, low motor rumble and the odd pop.
  - **Camcorder**: a tiny mic and speaker, narrow and honky (300 Hz to 5.5 kHz), with more
    crunch, hiss, dropouts and motor rumble.
  - **Wire**: a 1920s wire recording, very narrow (400 Hz to 3.2 kHz) and crackly, with
    extra flutter, but you can still make out the material.
- **A wandering waver.** The wow and flutter no longer run at fixed rates: their speeds
  keep changing and drift, so a wobble sounds like a tired transport, not a chorus.
- **A proper band.** Dirt now narrows the sound with steep filters and a small speaker's
  resonance, instead of a gentle low-pass.
- All of Dirt's noise (hiss, ticks, buzz, rumble) follows the level of the sound, so
  silence stays silent.

Projects saved with 0.2.0 load with Source on VHS, but wobbles sound different from before
because the waver and the band have changed.

**Windows and macOS** (universal). The macOS build has not been
tested in a DAW yet. **Tested in Cubase on Windows.** Ableton Live and Bitwig should work but
are untested. See `INSTALL.md` in the download for setup and MIDI routing.
