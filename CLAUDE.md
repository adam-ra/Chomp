# Chomp

A simple, single-sample sampler plugin (VST3/AU, macOS first) for carving one-shots out of longer
recordings: hi-hats from loops, vocal chops from takes. Think Ableton's Simpler in classic one-shot
mode, plus up to seven hand-placed regions ("bites") of the same sample, nothing more. The main host is FL Studio on macOS (Apple Silicon).

Licence: AGPLv3 (required by open-source JUCE). Author: Adam Ra (manufacturer code `AdRa`).

## Build and test

```bash
cmake --preset dev                    # Ninja, Debug, uses ~/workspace/JUCE (JUCE 9.0.7)
cmake --build --preset dev            # builds and copies the plugin into ~/Library/Audio/Plug-Ins
ctest --preset dev                    # offline engine tests (tests/EngineTests.cpp)
cmake --build build/dev --target Chomp_validate        # installed pluginval, strictness 10
```

- Release build for real use in FL Studio (optimised, much lighter on CPU than Debug):
  ```bash
  cmake --preset release
  cmake --build --preset release
  cmake --build build/release --target Chomp_validate   # validate the build you will actually use
  ```
  Debug and Release copy to the same `~/Library/Audio/Plug-Ins` locations, so **whichever was built
  last is what hosts load**. After a debugging session, rebuild Release before going back to music.
  Rescan or restart FL Studio to pick up a new build.
- Standalone app only (does not touch the installed plugins, so hosts keep loading the last full build):
  ```bash
  cmake --preset release
  cmake --build --preset standalone     # Debug: configure `dev`, build `standalone-dev`
  open build/release/Chomp_artefacts/Release/Standalone/Chomp.app
  ```
- `cmake --preset ci` fetches JUCE from GitHub instead of using the local checkout.
- pluginval is used as an installed app (GitHub releases, in /Applications or ~/Applications).
  Building it from source (`-DCHOMP_WITH_PLUGINVAL=ON`) currently fails against JUCE 9.0.7.
- Manual testing: `~/Applications/AudioPluginHost.app`, scanning only `~/Library/Audio/Plug-Ins/VST3`.
- Always run `ctest` after touching `SamplerEngine` or `Resampler`. Add a test for every engine bug fixed.
- Run `Chomp_validate` (pluginval, strictness 10) after changing parameters, state save/restore,
  buses, the processor or the editor, and before every commit that touches them. It takes about a
  minute, opens the editor window and randomises the knobs; that is expected. Pass = the output
  ends with `SUCCESS`; on failure, the test name just before the error says where to look.
  pluginval never loads a sample, so sample playback is covered only by `ctest` and manual testing.
- Built plugins: `build/<preset>/Chomp_artefacts/<Debug|Release>/{VST3,AU,Standalone}`, copied after each build to
  `~/Library/Audio/Plug-Ins/VST3/Chomp.vst3` and `~/Library/Audio/Plug-Ins/Components/Chomp.component`.

## Layout

| File | Role |
|---|---|
| `src/Parameters.h` | All parameter IDs, ranges and the APVTS layout |
| `src/SampleData.*` | Immutable loaded sample, peak overview, FLAC (de)serialisation |
| `src/Resampler.h` | Polyphase windowed-sinc interpolator (16 taps, 512 phases) |
| `src/SamplerEngine.*` | Voices, MIDI, fades, choke, rendering. Audio thread only |
| `src/PluginProcessor.*` | APVTS, sample hand-over between threads, state save/restore |
| `src/PluginEditor.*` | Layout (header, waveform, readouts, decay, panels), load button, drag and drop |
| `src/BiteTabs.*` | Tabs C to B above the waveform: select, place and clear bites |
| `src/WaveformView.*` | Waveform, bite bars (select, move, zoom to), draggable start/range/end/fade/curve handles, zoom |
| `src/ValueField.*` | Draggable number with a caption (double-click resets, right-click to type) |
| `src/ValueText.h` | How the editor formats values and parses typed ones |
| `src/ChompLookAndFeel.*` | Flat knobs and buttons, the editor font |
| `src/DecayStrip.*` | Decay on/off, range (shortest to longest) and amount, under the waveform |
| `src/Palette.h` | All editor colours |
| `tests/EngineTests.cpp` | Host-free engine tests |

## Hard rules

1. **Never rename a parameter ID, change its range or reuse an ID.** Hosts store automation by ID and
   normalised value; FL projects break silently otherwise. New parameters get `version` + 1 in
   `Parameters.h`. (The IDs were remade once, in December 2026, when bites were added and no real projects
   existed yet. That was the last time.) Same for `PLUGIN_CODE Chmp` and `PLUGIN_MANUFACTURER_CODE AdRa`: never change.
2. **Real-time safety in `processBlock` and everything it calls:** no allocation, no locks that can
   block (only `SpinLock::ScopedTryLockType`), no file or console I/O, no `std::function` creation,
   no exceptions. Logging goes through a lock-free FIFO if ever needed.
3. **Samples are freed on the message thread only.** The processor's `samplePool` holds a reference to
   every `SampleData`; a timer drops entries whose refcount is 1. The audio thread may release
   references but must never hold the last one. Keep that invariant if you touch sample loading.
4. **No clicks.** Any discontinuity must be faded: stolen voices fade over `chokeMs` (5 ms), region
   edges always get at least `minEdgeFadeMs` (0.5 ms), gate release ramps. New features that stop or
   jump playback must do the same, with a test using `maxStep()` from the test file.
5. State must survive a save and reload in FL Studio, including the sample itself (stored as 24-bit
   FLAC inside the plugin state, with the original path as fallback).

## Engine semantics (decided, keep consistent)

- **Bites** are seven regions of the sample, named after the white keys C to B. Each has its own start, end,
  start range, fades, curves, gain and tune; everything else is global. They may overlap.
- **Keys** has three modes. Pitch: bite C, key-tracked from the root note. Fixed: bite C at one pitch on
  every key. Bites: each white key plays its own bite in any octave, at a pitch that does not depend on
  the octave; black keys and bites that are not placed are silent and do not choke anything.
- Bite gain and tune only apply in Bites mode, because the other modes do not show them.
- A bite with its end at 0 is not placed (`chomp::param::isBitePlaced`). Clearing a bite resets its
  parameters to their defaults; for bite C that is the whole sample, so it always exists.
- The bite and the keys mode are latched at note-on. The gain and tune of that bite are live like its
  end and fades; gain is smoothed per voice.
- Start is **latched at note-on**: moving it never rewinds or jumps a sounding note, it only affects
  the next note. End, fades, curves, pitch and gain are read **every block**, so automating them
  affects sounding notes.
- **Start range** (per bite, version 2 parameters, listed after all the others): each note starts at a
  random point in `[start, start + range]`, limited to `end - minRegionMs`. Normalised to the whole sample
  like start, so it moves with the bite; latched at note-on like start. The fade-in is measured from the
  random start. The range is cut into `numStartSlots` (4) and a note never uses the same slot as the
  previous note of its bite. While the transport plays, the random value is a hash of the note's song
  position (ppq rounded to 1/3840, else samples), note and bite, and the slot memory resets when playback
  starts: a song renders like its playback. Stopped, a counter is used instead. In FL's pattern mode the
  position repeats with the loop, so a looped pattern repeats its starts. Range 0 = the old behaviour.
- If the end marker moves behind the playhead of a sounding note, that voice holds its current level
  and fades out over `chokeMs`, like a stolen voice. A voice that reaches the end naturally (walking
  through its fade-out) just stops. Both cases are covered in `tests/EngineTests.cpp`.
- Start/end are normalised to the whole sample. Fade lengths are in milliseconds of **source** time,
  so they stay attached to the waveform whatever the pitch. If fades overlap they shrink
  proportionally, but never below the anti-click ramp (`SamplerEngine::fitFades`, used by engine and GUI).
- Decay multiplies with the fades, starts at note-on and runs in **real** milliseconds, so its length
  does not depend on pitch (the GUI draws it for the root note). `chomp::param::decayTimeMs` combines
  the three parameters: amount moves between shortest and longest on a logarithmic scale; if they
  cross, shortest wins. It is meant for a phrase-level automation clip on amount and slow, track-level
  automation of the limits.
- Decay is live: changing it alters the speed of the fall from the current level, never the level
  itself. Switching it off mid-note holds the level. The voice stops when the decay reaches silence.
- Curves: `-1..+1`, 0 linear, positive = gentle start and steep finish, negative = the opposite.
  `SamplerEngine::fadeInGain/fadeOutGain` are the single source of truth; the GUI draws with them.
- Pan is **latched at note-on** like Start, so an automation clip places each note separately (FL does
  not send its per-note pan to VST plugins). Constant power: 3 dB down at the centre, full level at the sides
  (`SamplerEngine::panGains`). Ignored on a mono output. No latch switch; revisit only if looping is added.
- Voices: 1 = mono choke; up to 8. 16 internal slots so choked voices can fade out under new ones.
- Trigger: One-shot plays to the end marker and ignores note-off; Gate fades out over Release on
  note-off.
- Pitch: `(note - root in Pitch mode, bite tune in Bites mode, 0 in Fixed) + coarse + fine/100` semitones, with sample-rate conversion.
- Parameters are read once per block (JUCE does not deliver sample-accurate parameter changes).
  MIDI is sample accurate.

## Editor look (decided, keep consistent)

- Flat: no bevels, gradients, shadows or rounded panels. Everything is drawn in code, no image files.
- Forest green = the sample and its controls, sand = decay only, grey = switched off or not heard.
  The greys lean slightly green.
- Only one bite has handles and numbers at a time. In Bites mode the others are dim lines plus a row of
  labelled bars under the waveform, stacked where bites overlap; the selected bar is drawn on top and wins
  clicks. Their areas are not shaded, because grey means "not heard". In the other modes the only trace is
  the unlabelled bar of bite C.
- The selected bite is not a parameter, but is saved in the state. Playing a note never changes it.
- Positions, fades and curves are edited on the waveform, with draggable numbers below it; knobs are
  for coarse, fine, release, velocity, pan and gain. Discrete values use boxes and buttons.
- The clip indicator (red, in the level panel) shows how far the output went over 0 dBFS and stays on for
  3 s after the last overshoot. It only warns: the output is never limited.
- A bite's bar under the waveform is its range grip: dragging it moves start and end together, as does
  Shift-dragging either marker. The length stays constant and the range stops at the sample edges. Clicking
  an unselected bar selects it; dragging it selects and moves it, after a few pixels so a click never moves
  anything. Double-clicking a bar zooms to the bite with a 15 % margin each side. There is no grip between
  the marker flags.
- The fade envelope line is dimmer than the start and end markers, and a fade lights up while its handles
  are in use. The green wave shrinks along the fades; what they take away is grey.
- The start range is a thin green bracket along the top of the waveform from the start flag, with a
  handle at its end; with no range, the handle shows next to the start flag only while the mouse is near
  the start marker. A dim line marks the latest start while the handle is in use. No shading of the wave
  and only one fade-in, drawn from the start. The Range field next to Start shows it as time.
- Latched controls (start, start range, pan) say so in a tooltip only.
- Controls without effect in the current mode (release in one-shot, root note outside Pitch mode, decay when off) are dimmed but
  stay editable.

## Known limitations / next steps

- Resampler cut-off is fixed: pitching up more than a few semitones can alias. Fix by scaling the
  cut-off with the playback ratio (several tables by ratio band, or Kaiser kernel per band).
- No loop, no reverse, no filter. No automatic slicing or transient detection, and no decay, pan or
  trigger per bite. Keep scope tight; propose before adding.
- No CLAP build yet (add via `clap-juce-extensions` when needed).
- No snapping of markers to zero crossings (a nice next step).
- `setStateInformation` decodes FLAC on the calling thread; fine for FL, revisit if a host calls it
  from the audio thread.

## Style

- C++20, JUCE style (see `.clang-format`): Allman braces, 4 spaces, space before call parens.
- British English in user-facing text and comments. Sentence case for UI labels.
- Small, focused changes. Explain DSP decisions in comments where the maths is not obvious.
