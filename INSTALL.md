# Simple Stutter: installing and routing

A tempo-synced beat repeat and stutter for audio.

---

## Install

### Windows

Unzip and put `Simple Stutter.vst3` in:

```
C:\Program Files\Common Files\VST3\
```

For **Bitwig** (and Reaper, Studio One and other CLAP hosts), you can use
`Simple Stutter.clap` instead. Put it in:

```
C:\Program Files\Common Files\CLAP\
```

Then rescan plugins in your DAW.

### macOS

The build is universal (Apple Silicon and Intel) and needs macOS 11 or later. It has not
been tested in a DAW on macOS yet. Unzip and put `Simple Stutter.vst3` in:

```
/Library/Audio/Plug-Ins/VST3/
```

For CLAP hosts, put `Simple Stutter.clap` in:

```
/Library/Audio/Plug-Ins/CLAP/
```

To install for your user only, use the same folders under `~/Library/Audio/Plug-Ins/`.

The build is not signed with a Developer ID or notarised, so macOS blocks a downloaded
copy and your DAW may report it as broken. Clear the quarantine flag once, in Terminal:

```
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Simple Stutter.vst3"
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/CLAP/Simple Stutter.clap"
```

Then rescan plugins in your DAW.

---

## It's an ordinary audio effect

Put **Simple Stutter** on an insert of any audio, instrument or group track. Then
trigger it in one of these ways:

- Hold **HOLD** in the plugin window, or draw automation for the **Repeat** parameter.
- Turn on **Auto** to have it repeat by itself (by default, the last beat of every bar).
- Hold one of the pads in the plugin window.
- Play MIDI notes into it (below).

## Triggering with MIDI notes (optional)

C3 is 1 bar, C#3 1/2, D3 1/4, D#3 1/4T, E3 1/8, F3 1/8T, F#3 1/16, G3 1/16T, G#3 1/32,
A3 1/32T, A#3 1/64. The pads in the plugin window show the same notes. Hold a note to
stutter at that rate. **B3**, just above them, holds **BRAKE**, and **C4** fires a
**WOBBLE**.

### Cubase (tested) / Nuendo (untested)

1. Put **Simple Stutter** on an insert of the track you want to stutter.
2. Create a MIDI track. Set its **output** to **Simple Stutter**. It is listed by the
   track and slot it sits in, such as `Serum 2 01: Ins. 1 - Simple Stutter`.
3. Draw or play notes on the MIDI track.

A held note picks the rate and overrides the **Grid** setting while it is held. A long
note means a long stutter, so use short notes where you want short bursts.

### Ableton Live (untested)

1. Put **Simple Stutter** on the track you want to stutter.
2. Create a MIDI track. Set its **MIDI To** to that track, and in the dropdown underneath
   pick **Simple Stutter**.
3. Draw or play notes on the MIDI track (arm it, or set Monitor to `In`, to play live).

### Bitwig Studio (untested)

Put **Simple Stutter** on the track. Route a note track's output to it, or use Bitwig's
Note Receiver device on the track in front of it.

---

## Controls

| Control | What it does |
| --- | --- |
| **HOLD / Repeat** | Repeats while held or while the Repeat automation is on. |
| **Pads** | Hold to repeat at that rate. Slide across them to change rate. |
| **BRAKE** | Hold to slow everything to a stop, like a tape or turntable losing power. Let go to come back. Also the Brake automation, and note **B3**. |
| **Brake** (time) | How long BRAKE takes to reach a standstill, from 1/16 to 2 bars. |
| **WOBBLE** | One press plays a stretch of worn VCR tape: the sound keeps going but drags, warbles and goes a bit lo-fi, then recovers. Also the Wobble automation (fires when it turns on), and note **C4**. |
| **Wobble** (time) | How long a wobble lasts, from 250 ms to 2 s. |
| **Depth** | How far the tape drags off pitch. |
| **Dirt** | VHS character during the wobble: thinner sound, crunch, hiss that follows the level, and short dropouts. |
| **Bend** | Which way it goes, live and automatable: −100 sags down, 0 wavers around the pitch, +100 jitters up. Double-click to reset to −100. |
| **Grid** | How long each repeat is when HOLD, Repeat or Auto triggers it. Changes take effect from the next repeat, so automating it smaller makes a roll. |
| **Direction** | Forward, Reverse, or Alternate (every other repeat backwards). |
| **Mode** | Insert replaces the track while repeating. Mix plays the repeats on top of it. |
| **Quantize start** | Starts each repeat on the grid line just passed, so a late trigger is still in time. |
| **Gate** | How much of each repeat sounds. Lower values chop. |
| **Tail** | How long the repeats ring on. 100% never fades; lower values fade them out sooner. |
| **Pitch** | Semitones per repeat. −12 is the classic slowing-down dive. |
| **Fade** | Smooths the edges of each repeat against clicks. Also the release. |
| **Auto** | Repeats by itself: a window opens at **Offset** (in 16ths) in every **Interval**, stays open for **Length** (16ths), and only happens if **Chance** allows. Needs the transport running. |

---

Free and open source under the GNU AGPLv3.
