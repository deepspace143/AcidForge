# AcidForge — TB-303-style bass synth + sequencer (VST3 / AU / Standalone)

Own implementation inspired by the *functionality* of acid-bassline hardware (a TB-303 clone with extras).
No code, artwork, name, presets or samples from any commercial product are used.

## Build
Requires CMake >= 3.22 and a C++17 compiler (Visual Studio 2022 / Xcode / gcc). JUCE 8.0.4 is fetched automatically.

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

Plugins land in `build/AcidForge_artefacts/<Config>/` (VST3, Standalone, AU on macOS).

## Offline tests (DSP + sequencer, no JUCE)
    g++ -O2 -std=c++17 -ISource tests/render_test.cpp -o render_test && ./render_test   # also writes demo_acid.wav

## Anti-click design (v0.2)
Clicks on accent+slide notes came from control-signal steps: the accent volume boost switched instantly, the filter envelope
jumped to 1 on retrigger, and per-step/CC filter offsets were applied as steps. Now the filter envelope has a ~0.7 ms attack,
accent and offsets are smoothed (3-4 ms) and the VCA gain is de-zippered (~1 ms). `tests/click_test.cpp` measures
second-difference spikes after every sequencer event: worst case went from 0.18 to 0.027 (threshold 0.12), 0 click samples.
    g++ -O2 -std=c++17 -ISource tests/click_test.cpp -o click_test && ./click_test

## Layout
- `Source/DSP/AcidVoice.h`   oscillators (PolyBLEP), ZDF diode-ladder-style filter, envelopes, accent sweep, mod envelope, VCA, output stage
- `Source/Sequencer.h`       patterns / tracks / slide-tie-gate logic, host-PPQ driven
- `Source/PluginProcessor.*` parameters, MIDI, transport, state save/load
- `Source/PluginEditor.*`    knobs + piano-roll step editor
- `Source/ForgeLookAndFeel.h` colours (theme::) and custom knob / LED-toggle / button drawing

## Sound model (from the public manual's described behaviour)
- Filter CV rests at 3.28 V; ENV MOD is referenced to it, so deeper envelopes also decay *below* the resting cutoff.
- Accent = slewed copy of the filter envelope into the filter (+ volume boost); more resonance => more slew.
- Mod envelope (AD, 0.9 ms–6 s / 1.7 ms–10 s) with progressive offsets: +VCF depth parks the filter lower, -VCA depth = open drone that closes on trigger.
- VCA decay 0..4 s (knob 0.75 = 3 s like a 303; knob at minimum = envelope off, use VCA depth for drones).
- FR switch: first-order high-pass, -6 dB at 70 Hz (default) or 30 Hz.
- Tracking pivots at D#2 (77.78 Hz), stronger below it.

## Sequencer
- 16-step sections x 4 = 64 steps; per step: note / tie / rest, accent, slide, mod-env trigger, active, gate (10/30/50/90 %),
  slide time (30/100/250/1000 ms), filter-CV offset (-64..+48 = 4 octaves).
- Slide: a slide-flagged step glides into the *next* note without retriggering (gate held), like the 303.
- Pattern: length, 8 step sizes (incl. triplets), shuffle 0-7, direction (fwd/rev/pendulum/random), transpose, rotate, randomize, copy/paste/clear.
- 7 banks x 16 patterns; 7 tracks x 64 track-steps (pattern, transpose, repeats). Everything is saved with the DAW project.
- Sync: follows the host transport/PPQ; the standalone app uses its own clock (Tempo + Run).
- MIDI: Sequencer = Off -> play as a mono synth (velocity >= 64 = accent, overlapping notes = slide).
  While the sequencer runs, a MIDI note transposes it (C2 = no transpose). CC#74 = cutoff offset, CC#80 >= 64 or note 0 = mod env.

## Not implemented yet
Arpeggiator, realtime-record mode, pattern chaining UI (engine supports it), SysEx dumps, filter cartridges (Filter B), DIN-sync/CV,
2x oversampling of the filter/clipper, and exact component-level 303 filter modelling.
Known constraint: the UI edits pattern data while the audio thread reads it (plain bytes, no lock) — fine in practice, not formally race-free.

## Getting the .vst3 without a local toolchain
Push this folder to a GitHub repository. The workflow in `.github/workflows/build.yml` builds Windows and macOS
automatically; download the result from the repository's **Actions** tab -> latest run -> **Artifacts**.
Install: Windows -> copy `AcidForge.vst3` to `C:\Program Files\Common Files\VST3\`;
macOS -> `~/Library/Audio/Plug-Ins/VST3/` (unsigned builds may need `xattr -cr AcidForge.vst3`).
