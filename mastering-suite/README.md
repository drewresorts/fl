# Kwad Master

A mastering suite for FL Studio's master track: one plug-in with the whole
chain, from EQ to true-peak limiter, plus the loudness meters to judge it by.
It is a VST3 (Windows and macOS) and an Audio Unit (macOS), so it also works in
Ableton, Logic, Reaper and other hosts.

![The EQ page](docs/eq.png)

## Install

1. Open the repo's **Actions** tab, pick the latest green **Mastering suite**
   run, and download **Kwad-Master-Windows** or **Kwad-Master-macOS** from the
   bottom of the page. You need to be signed in to GitHub.
2. Unzip it and follow the `Install on ...` text file inside.
3. In FL Studio, go to **Options > Manage plugins**, tick **Verify plugins** and
   run the search for installed plugins.
4. Open the mixer, select the **Master** track, and load **Kwad Master** into
   the last effect slot, so nothing changes the level after it.

FL Studio Mobile cannot load third-party plug-ins. Very old FL Studio versions
do not recognise VST3 folders on Windows; if the plug-in is not found, copy
the `Kwad Master.vst3` *file* from `Contents\x86_64-win` inside the folder
instead.

## Master a song in five steps

1. Take any limiter off the master and let the mix peak around -6 dB.
2. Pick the preset closest to your style.
3. Open **Glue** and lower the threshold until the loud parts show 1 to 3 dB of
   reduction. Shape the tone in **EQ** by dragging the points on the graph.
4. Set the **target**. Play the loudest part, press **Match target**, wait a few
   seconds, then press **Set gain**. Do it a second time to land closer.
5. Turn on **Gain match** and flick **Bypass** on and off. If the master is not
   better at equal loudness, undo something.

| Target | For |
| --- | --- |
| -14 LUFS | What the big streaming services play back at |
| -11 to -9 LUFS | Loud and modern, and gets turned down when streamed |
| -8 LUFS and up | Club and trap loudness; listen for distortion |

## The chain

| Module | What it does |
| --- | --- |
| **EQ** | Low cut (24 dB/oct), two shelves and two mid bands. Curves stay accurate up to 20 kHz. |
| **Glue** | Bus compressor. Bass is filtered out of its detector, so the kick does not pump the mix. |
| **Multiband** | Three-band compressor with adjustable split points and solo. |
| **Image** | Width per band. Low at 0 % makes the bass mono. Shares its split points with Multiband. |
| **Saturate** | Tape, tube or clip, 4x oversampled. Clip shaves peaks to buy loudness before the limiter. |
| **Limit** | Look-ahead limiter with true-peak detection, and dither for 16 or 24-bit export. |

The column on the right shows integrated, short-term and momentary loudness
(ITU-R BS.1770 / EBU R128), loudness range, true peak, levels and stereo
correlation. The readings restart when playback starts.

Good to know:

- **Solo** and **Gain match** are listening aids and are ignored when the host
  reports an offline export.
- Leave **dither** off if you export 32-bit float or use FL Studio's own.
- Latency is constant (about 6 ms, compensated by the host), so switching
  modules never shifts the timing.
- Preset thresholds assume the mix peaks around -6 dB. Use **Input > Trim**.

## Build it yourself

You need CMake 3.22 and a C++17 compiler. JUCE 9 downloads by itself.

```bash
cd mastering-suite
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The plug-in ends up in `build/KwadMaster_artefacts/Release`. On Linux, first
install the packages in JUCE's `docs/Linux Dependencies.md`.

```
Source/dsp/          audio engine in plain C++, no JUCE
Source/Parameters.*  every parameter, and how it maps to the engine
Source/Presets.h     factory presets
Source/ui/           graph, meters and module panels
Tests/DspTests.cpp   measures the engine against published references
Tests/PluginTests.cpp  drives the plug-in like a host and draws the editor
```

To publish a release with public download links, push a tag such as
`kwad-master-v1.0.0`.

## Licence

This folder is licensed under the [AGPLv3](LICENSE.txt), because it is built on
[JUCE](https://juce.com), which is free under that licence. To sell it as a
closed-source plug-in, get a JUCE licence first (there is a free tier for small
businesses, check their terms) and then change the licence here. The Inter
typeface is under the [SIL Open Font License](Resources/Inter-LICENSE.txt).
The Shopify theme in the rest of this repo has its own licence.
