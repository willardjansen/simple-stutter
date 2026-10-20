# Simple Stutter: spec

Simple Stutter is a tempo-synced beat repeat for audio, modelled on Ableton's Beat Repeat,
which Cubase lacks. It follows the Simple Arp / Groove / Ratchet conventions (JUCE 9,
AGPLv3, tag-driven releases), but unlike those it is an **audio effect** (VST3 `Fx`): it
goes on an audio insert and needs no two-track routing. MIDI is only an optional trigger.

Status markers: **[done]** is in the scaffold, **[v1]** is still to do for 1.0,
**[later]** is after 1.0.

## 1. Signal flow

Audio in → history ring (always recording) → while triggered, a slice is captured and
repeated → audio out. Zero latency, no tail. **[done]**

## 2. The slice **[done]**

- **Repeat 0 is live.** The slice's first pass is the input itself, recorded as it plays,
  so engaging is seamless (bit-exact at full gate).
- **Starting in the past.** A slice may begin up to one slice length back, copied from
  the history ring. The dry audio since then is exactly repeat 0, so snapping back is
  free. Quantize uses this to put late triggers on the grid line they missed.
- **Repeats** play the recording once each at their own rate (pitch), within the gate,
  then stay silent until the next repeat.
- **Grid changes** apply at the next repeat boundary, so the rhythm stays locked and
  automating the grid smaller gives a roll. A grid larger than the recording plays the
  recording and then silence.
- **Edges** fade (Fade, default 3 ms) except where repeat 0 starts. Release crossfades to
  dry over the fade. A restart while still sounding spreads the jump over the fade
  (declick), so back-to-back windows and retriggers don't click.
- Longest slice: 8 s (a 4/4 bar at 30 BPM).

## 3. Triggers **[done]**

A stutter runs while any of these holds. A held note or pad picks the grid; otherwise
the Grid parameter does.

| Trigger | Notes |
| --- | --- |
| Repeat parameter | Automatable switch; HOLD in the editor is momentary and records as a gesture. Block-accurate, made sample-accurate by Quantize. |
| Auto | Interval (1/4, 1/2, 1, 2, 4 bars), Offset 0–63 16ths, Length 1–64 16ths, Chance. Counted from the song start in 4/4. Each window rolls once and starts a fresh slice exactly on its edge. Needs the transport running. A stop, jump or loop wrap closes the window. |
| MIDI notes | C3 (60) to A#3 (70), one per grid, last pressed wins. Sample-accurate, then quantized. Other notes are ignored and no MIDI is passed on. |
| Pads | The 11 grids in the editor, hold or slide. Not automatable, not saved. |

## 3a. Brake **[done]**

A tape stop after the stutter, so it slows whatever comes out, repeats included.

| | |
| --- | --- |
| Triggers | The Brake parameter (BRAKE in the editor, momentary, records as a gesture) and note B3 (71). Held, not one-shot. |
| Speed | Falls in a straight line from 1 to 0 over Brake Time (1/16, 1/8, 1/4, 1/2, 1 bar, 2 bars; default 1/2), longest 8 s. Reads only behind the input, so no look-ahead and no latency. |
| Start | Seamless: the first braked sample is the input. |
| End | The last Fade fades out, then silence until let go. Letting go crossfades to dry over Fade. |
| Restart | Engaging while still releasing declicks over Fade. |

## 4. Controls (all automatable) **[done]**

| Control | Range | Notes |
|---|---|---|
| Repeat | Off / On | |
| Grid | 1 bar … 1/64 with triplets | Stored by index: add only at the end |
| Gate | 0–100% | |
| Tail | 0–100%, default 100 | Level kept per repeat. Was Decay (level lost); old projects load as 100 − Decay |
| Pitch | −12 to +12 st per repeat | Cumulative, clamped at ±48; varispeed, so it changes length too |
| Direction | Forward / Reverse / Alternate | Repeat 0 is always forward (it's live) |
| Mode | Insert / Mix | |
| Fade | 0–20 ms | |
| Quantize start | Off / On | On by default |
| Auto, Interval, Offset, Length, Chance | see §3 | |

## 5. UI **[done]**

HOLD button, a row of 11 pads with their trigger note names, the slice settings, the
shaping knobs, and an Auto panel. A status line shows the grid in use and the repeat
count.

- A slice waveform with the playhead. **[later]**

## 6. Formats and hosts

- VST3 `Fx`, stereo or mono, with an event input for the MIDI triggers. **[done]**
- Tested in Cubase (2026-10-20: HOLD, Brake, MIDI-track triggering on a Serum insert).
  **[done]**
- Tested in Ableton Live 12, including MIDI routing to an audio effect. **[v1]**
- CLAP for Bitwig. **[later]**

## 7. Ideas after 1.0 **[later]**

- Filter on the repeats (Beat Repeat has a band-pass that narrows per repeat).
- Variation: random grid per window, like Beat Repeat's Variation.
- Sequenced patterns (a step lane of grids, Effectrix-style).
- Retrigger-on-note option: each new note starts a fresh slice instead of only changing
  the grid.
- Swing for the repeats.

## 8. Tests

- Headless engine and processor tests (`StutterTest`): transparency, slice replay, past
  starts, gate, decay, direction, pitch, mix, release, declick, grid changes, block-size
  independence, long stutters, brake (tape position, standstill, release, clicks, block
  size, B3, parameter, brake time), quantize snap, Auto windows and chance, MIDI notes,
  transport stop, bypass, state. **[done]**
- Real-DAW check: a drum loop at 120 and 174 BPM; draw Repeat on beat 4 and check the
  repeats sit on the grid; play notes from a MIDI track; Auto at defaults. **[v1]**

## 9. Open questions

1. Should Auto follow the host's bars (time-signature changes) rather than counting 4/4
   from the song start?
2. Is Quantize start on by default right for live playing, where some people want the
   slice to start exactly when they hit the key?
3. Should a new MIDI note restart the slice (Effectrix) or just change the grid (now)?
