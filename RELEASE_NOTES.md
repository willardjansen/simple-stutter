## Simple Stutter 0.1.0

The first release: a free VST3 beat repeat and stutter effect for audio, in the spirit of
Ableton's Beat Repeat, with a tape-stop brake.

- **Stutter.** Grabs a tempo-synced slice of whatever is playing and repeats it, from
  1 bar down to 1/64 with triplets. Automate Grid smaller for build-up rolls.
- **Shape the repeats.** Gate chops them, Tail sets how long they ring on, Pitch dives or
  rises with every repeat, and Direction plays them forward, reversed or alternating.
- **Brake.** Hold BRAKE and everything slows to a standstill like a tape machine losing
  power, over 1/16 to 2 bars. Let go and it comes straight back.
- **Many ways to trigger.** HOLD and BRAKE buttons, automation, the rate pads, Auto
  (repeats by itself, with a chance), or MIDI notes from another track: C3 to A#3 for the
  rates, B3 for the brake.

**Windows only** for now. **Tested in Cubase.** Ableton Live and Bitwig should work but
are untested. See `INSTALL.md` in the download for setup and MIDI routing.
