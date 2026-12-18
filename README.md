# Simple Stutter

A free VST3 beat repeat and stutter effect for audio, in the spirit of Ableton's Beat
Repeat. It grabs a tempo-synced slice of whatever is playing through it and repeats it:
snare rolls into a drop, chopped vocal stutters, half-speed tape dives, reversed
repeats. Cubase has no built-in equivalent.

The full design is in [SPEC.md](SPEC.md), which also marks what is done and what is still
to come.

## How it works

When a stutter starts, the slice's first pass is the live audio, recorded as it plays.
From the second pass on, the recording is repeated. Starting is seamless and adds no
latency.

**Grid** sets the slice length, from 1 bar to 1/64, with triplets. Changing it while
repeating takes effect from the next repeat, so automating Grid from 1/4 down to 1/32
gives the classic build-up roll.

**Quantize start** (on by default) starts the slice on the grid line just passed. A
trigger that lands late, such as a hand-played note or a parameter change that arrives
with the next audio block, still repeats exactly in time. Snapping back is free because
the audio since that line has already played, and it's exactly what the first pass would
have been.

### Four ways to trigger

| Trigger | How |
| --- | --- |
| **Repeat** | An automatable switch. Draw it on the timeline, or hold the **HOLD** button. Uses the Grid setting. |
| **Auto** | Repeats by itself: a window opens at **Offset** (in 16ths) in every **Interval** and stays open for **Length**, if **Chance** allows. The defaults stutter the last beat of every bar. |
| **MIDI notes** | Route a MIDI track to the plugin. C3 is 1 bar, C#3 1/2, D3 1/4 and so on up to A#3 for 1/64. Hold a note to stutter at that rate. |
| **Pads** | The same 11 rates in the plugin window. Hold one, or slide across them. |

### Shaping

| Control | What it does |
| --- | --- |
| **Gate** | How much of each repeat sounds. Lower values chop. |
| **Tail** | How long the repeats ring on: 100% keeps them all at full level, lower fades each one more. |
| **Pitch** | Semitones per repeat: −12 halves the speed on every repeat (the tape dive), +12 doubles it. |
| **Direction** | Forward, Reverse, or Alternate (every other repeat reversed). |
| **Mode** | Insert replaces the track while repeating; Mix plays the repeats on top. |
| **Fade** | Edges of each repeat, against clicks. Also the release time. |

### Brake

A tape stop. Hold **BRAKE** (or draw the Brake automation, or hold note **B3**) and
everything coming out of the plugin, repeats included, slows to a standstill over the
**Brake** time, from 1/16 to 2 bars, like a tape machine or turntable losing power. It
stays stopped until you let go, then comes straight back in. The start is seamless and
it adds no latency.

### Wobble

A worn VCR tape dragging for a moment. Press **WOBBLE** (or draw the Wobble automation,
or play note **C4**) and the sound keeps playing but sags slightly in pitch and warbles,
a little duller and saturated, for the **Wobble** time (250 ms to 2 s, default 750 ms),
then comes back up to speed. **Depth** sets how far it sags: 100% is about two semitones
at the bottom of the waver, the default 40% is subtle. The waver never settles into a
steady LFO: its rates and a slow drift wander, as a worn transport does. **Dirt** adds the
character of the **Source** for the same stretch: a narrower "futz" band with a small
speaker's resonance, crunchy saturation, hiss, ticks and the odd brief dropout; 0% keeps the
wobble clean, the default is 50%. All of that noise follows the level of the sound, so
soft notes get soft noise and silence gets none.

| Source | Sounds like |
| --- | --- |
| VHS (default) | A home VCR: roughly 110 Hz to 9 kHz, a light 1.8 kHz bump, PAL head-switching buzz, low motor rumble, the odd pop. |
| Camcorder | A tiny mic and speaker: 300 Hz to 5.5 kHz with a honky 2.2 kHz bump, more crunch and hiss, motor rumble, more dropouts. |
| Wire | A 1920s wire recording: 400 Hz to 3.2 kHz, dense crackle and extra flutter, but still clear. |

Each press plays out the whole
wobble, so a short tap is enough; pressing again mid-wobble carries on from where the
tape is.

**Bend** sets which way it goes, live, so you can drag it or automate it while it plays:
all the way left (the default) it sags down, in the middle it wavers around the true pitch,
and to the right it jitters up, faster and more irregular. To run faster than real time
the tape needs audio behind it, so going up it jumps back 50 ms with a short crossfade
whenever it runs out, like a tape splice.

## Building

Windows, Visual Studio 2022, CMake:

```powershell
.\build.ps1          # configure if needed, build, run StutterTest, install the VST3
```

JUCE 9.0.1 is used from a local `JUCE/` checkout if present (gitignored), otherwise
fetched. No JUCE patch is needed.

## Status

The engine, all four triggers, Brake, Wobble and the editor are done, with headless checks for each.
Tested in Cubase on macOS, and in Cubase, Bitwig and Ableton Live on Windows.

## Licence

GNU AGPLv3, as JUCE's free licence requires. See [LICENSE](LICENSE).
