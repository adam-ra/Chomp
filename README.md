# Chomp

A small sampler for carving one-shots out of longer recordings: a hi-hat from a loop, a vocal chop
from a take. Load a sample, drag the start and end markers, shape the fades, play.

- Sample start and end, fade in and fade out with adjustable curves, all automatable from the DAW
- Up to seven "bites": separate regions of one recording, played by the white keys C to B, each with its
  own start, end, fades, gain and tuning
- Optional decay for short chops: set a shortest and a longest time, then automate the amount between them
- Waveform view with draggable markers and fade handles, zoom with the scroll wheel or pinch
- Coarse and fine tuning with windowed-sinc resampling, with or without key tracking
- 1 to 8 voices (1 = mono choke, click-free), one-shot or gate trigger
- Pan, fixed for each note as it starts, so automation can place every hit separately
- Clip indicator showing how far the output went over 0 dBFS
- The sample is saved inside your project, so it reopens even if the file has moved

VST3 and AU on macOS. Built with [JUCE](https://juce.com).

## Building

Requirements: macOS 12+, Xcode (or the Command Line Tools), CMake 3.25+, Ninja.

```bash
git clone <this repo> && cd Chomp
cmake --preset ci              # fetches JUCE 9.0.7 from GitHub
cmake --build build/ci
```

If you already have a JUCE checkout at `~/workspace/JUCE`, use `cmake --preset dev` instead.
The plugin is copied into `~/Library/Audio/Plug-Ins/` after each build.

## Licence

AGPLv3. See [LICENSE](LICENSE).
