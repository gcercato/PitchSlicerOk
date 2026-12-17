# PitchSlicer

A slicing sampler for vocal chops (AU and VST3 for Mac), with per-slice pitch and a pattern generator.

## Getting the Mac plugin (no coding needed)

GitHub builds the plugin for you for free.

1. Make a free account at github.com and create a **new repository** (it can be private).
2. On the new repository's page, click **uploading an existing file** and drag in **everything inside this folder**, including the hidden `.github` folder (in Finder, press Cmd+Shift+. to show hidden files). Click **Commit changes**.
3. Open the **Actions** tab. A build called "Build Mac plugin" starts by itself and takes roughly 10–15 minutes.
4. When it shows a green tick, click it and download **PitchSlicer-mac** at the bottom of the page.
5. Unzip it and follow `INSTALL-MAC.txt`.

If the Actions tab shows no build, the `.github` folder didn't upload. Click **Add file > Create new file**, name it `.github/workflows/build-mac.yml`, paste in the contents of that file from this folder, and commit.

## Using it

**Loading and slicing**
- Drag audio onto the plugin from Finder, Splice or Ableton's browser, or press **Load**.
- **Transients** slices at each hit; **Sensitivity** gives more or fewer slices. **Equal 4–32** slices evenly.
- On the waveform: click a slice to select and hear it. Drag a marker to move it. Double-click to add a marker, double-click a marker to delete it. Cmd+scroll or pinch to zoom, scroll sideways to move; click the strip underneath to jump.
- Changing Sensitivity or the slice mode re-slices the sample and replaces hand-moved markers, so fine-tune last.

**Playing**
- C1 plays slice 1, C#1 slice 2, and so on (up to 64 slices).
- **Choke** (on by default): one chop at a time; a new one cuts the previous with a short fade.
- **Note length**: **Follow MIDI** (default) stops each chop when its note ends, so dragged-out clips sound exactly like the generator. **Full slice** always plays the chop to the end of its slice.

**Each slice** (select it first)
- **Pitch** −24 to +24 semitones. With **Warp** off, pitch also changes speed (classic chop sound). With Warp on, pitch and speed are separate, and **1/2x / 2x** change the speed. Warp is rendered in the background, so it adds no latency.
- **Gain**, **Fade in**, **Fade out**, **Reverse**.
- **Copy to all** copies gain and fades to every slice.
- **Generator: Normal / Never use / Always use** controls whether the generator may use this slice.
- Double-click a slider to reset it.

**Generator**
- **Style** shapes the randomness: House (offbeats), Techno (groups of 3), EDM (3-3-2), UK garage (swung 2-step), Free.
- **Density**, **Feel** (straight → syncopated), **Length** (stabs → held chops), **Repeat** (stutters), **Swing**. Picking a style sets a fitting swing.
- **Generate** makes a new pattern; **< >** go back and forward through earlier ones.
- **Play** runs the pattern in time with Ableton while the transport is playing.
- Editing the pattern: click a chop to select it (you hear it). Drag to move it, drag its faded tail to change length. Use **< >** or the Up/Down keys to change its slice, and **Delete** to remove it. **Lock** keeps it in place when you regenerate (Alt-click also locks). Double-click an empty step to add the selected slice. Right-click for more, including **Replace all**.
- Drag **Drag pattern to an Ableton track** onto a clip slot or the timeline to get a normal MIDI clip. Then turn the generator's **Play** off so it doesn't double up.

**Saving**: Ableton saves everything with your project. The sample is remembered by its file location.

## Building yourself

```
cmake -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release
```

Add `-DPS_BUILD_TESTS=ON` to build the offline test program `PitchSlicerTests`.

Uses JUCE 8 (AGPLv3, free for personal use; a commercial licence is needed to sell it) and Signalsmith Stretch (MIT).
