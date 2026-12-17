# MAX Tracker VST

The MAX Tracker pattern sequencer and its 36 synth engines as one plugin: **VST3** (Windows and macOS), **Audio Unit**
(macOS) and a **standalone app**. Built for Reaper; it works in any VST3 host that passes MIDI and the transport.

![MAX Tracker in its plugin window](docs/editor.png)

## Two jobs in one plugin: the MODE switch
| MODE | What it does | Where it goes in Reaper |
|---|---|---|
| **SYNTHS** | The tracker plays its own sounds: the 36 MAX engines, the app's plain voices and samples. Audio out; MIDI in plays the selected track live. | A track of its own, as the instrument. |
| **MIDI OUT** | The patterns leave as MIDI, one MIDI channel per tracker track. No audio. MIDI coming in passes through (MIDI THRU). | A MIDI track's **input FX**, so recording prints the patterns; or a track FX with the record mode "Record: output (MIDI)". |
| **SYNTHS + MIDI** | Both at once. | Anywhere. |

MODE, PATTERN, SONG MODE, FOLLOW HOST, MASTER and MIDI THRU are host parameters, so Reaper can automate them
(automating PATTERN switches the looping pattern live).

## In time with Reaper
With **FOLLOW HOST** on (the default) the tracker plays when Reaper plays, at Reaper's tempo, with step 1 of the song
on Reaper's bar 1 (a step is a 16th note, as in the app). Start Reaper mid-song and the tracker joins at that point;
loop a region and it loops with it, releasing held notes at the jump. With FOLLOW HOST off, or while Reaper is stopped,
the **PLAY** button (or SPACE) runs the tracker on its own clock at Reaper's tempo.

**SONG** plays the song order; off, it loops the pattern on screen.

## Printing the patterns as MIDI in Reaper
1. Insert a MIDI track, record-arm it, set its input to your MIDI keyboard (or "All MIDI inputs").
2. Click the track's **IN FX** button, add **MAX Tracker**, set **MODE** to **MIDI OUT**.
3. Press record. The patterns are recorded into the item, each tracker track on its own channel (side panel: MIDI CH).

If you'd rather keep it as a normal track FX: add it to the track's FX chain, right-click the record-arm button, choose
**Record: output > Record: output (MIDI)**, arm and record.

Then point the recorded MIDI at any instrument, or put **MAX Tracker** (SYNTHS mode) or the **MAX Engines** plugins on
those tracks.

## Using it as an instrument track
Insert a track, add **MAX Tracker** as its instrument (MODE: SYNTHS) and press play. Each track's sound is picked in
the side panel: one of the 36 MAX engines with all its presets (the Tracker Mini MAX v10 patches) and every parameter,
a basic voice, or a sample (LOAD SAMPLE). A track can also play the 48-slot **Instrument Bank** through the INS lane,
like the app. **OWN OUTPUT** sends a track to its own output pair (Track 1-16) for separate Reaper mixer channels.

## User patches
**SAVE** (next to the preset arrows) stores the sound you're editing as a user patch for that synth. Open the preset
menu: your user patches come first, then the factory presets, which are built into the plugin and never change.
The same menu deletes a user patch (to the trash) or shows the folder. One `.json` file per patch:
- macOS: `~/Library/Application Support/MAX Tracker/Patches/<engine>/`
- Windows: `%APPDATA%\MAX Tracker\Patches\<engine>\`

## Automation lanes
Each track can have up to 8 **automation lanes** (A1-A8, purple, after FX2). Each one drives one knob of the track's
sound (the sound it PLAYS): add one with the **+** at the end of the track's lane-name row, the **+A** button next to
a knob in the side panel, or the track header's right-click menu. Type values 000-127 into the lane (they sweep the
knob's whole range), or arm **REC** and move the knob: the values are written into the lane on the playing row (or the
cursor row when stopped), and a lane is added for the knob if it has none.

Every lane is also a **Reaper parameter**, named after what it drives (`T01 A1 CUTOFF`, `T03 A2 RESONANCE`...), so
you can draw or record Reaper automation for it, and use Reaper's own MIDI learn / parameter modulation on it. With
the track's automation mode on Write / Touch / Latch, moving a knob that has a lane records Reaper automation.
In MIDI OUT mode a lane's values also go out as the parameter's MIDI CC (when the engine has one).

## Selecting, copying and pasting
- Click a **track's name** to select the whole track (Shift+click: a range of tracks); click a **lane name** (NOTE, VOL,
  FX1, A1...) to select that lane for the whole pattern. Then Cmd/Ctrl + C, X, V, Delete as usual.
- A single copied lane pastes into the cursor's lane when it holds the same kind of value: FX1 into FX2, A1 into A3,
  VOL into an automation lane.
- Right-click a track header: copy / cut / paste / clear the track, **copy / paste the track's sound + settings**
  onto another track, add or remove automation lanes. Right-click a lane name: copy / cut / paste / clear /
  interpolate that lane, or point an automation lane at another parameter.
- **Cmd/Ctrl + I** interpolates the selected lanes from their first value to their last (ramps).

## FX lanes say what they do
The FX1 / FX2 lane names show the command on the cursor's row by name (RETRIG, SHIFT, FILTER...), hovering a command
cell explains it, and the status bar describes it when the cursor lands on it. Right-click an FX cell to pick a
command from the list. Commands the plugin plays: **PR, SD, RT, GL, FL** (filter cutoff) and **RS** (resonance);
the app's others are dimmed and kept for the web app.

## Themes
The **THEME** button (bottom right) has the same 103 themes as the MAX Tracker app, MaxSample, the MAX Engines plugins
and the Control Hub / Sample Browser ReaPacks, one submenu per page: MAX Tracker 1-2, Tracker Mini 1-3,
MaxSample + VSTs, Control Hub 1-4. The default is the plugin's own dark look (MaxSample + VSTs > MAX Tracker VST Dark).
The choice is shared: pick a theme here or in any MAX Engines plugin and every open MAX window on the computer switches
to it. The lane colours stay the app's, darkened where a light theme needs it. See [`themes/`](themes/README.md).

## Opening MAX Tracker projects
**OPEN** reads a project saved by the MAX Tracker web app (File > Save, `.json`, samples embedded); **SAVE** writes the
same format back, so it opens in the app. The song is also saved inside your Reaper project automatically.

What carries over: patterns and their lengths, the song order, tempo, play mode, track names / colours / level / pan /
mute / solo / MIDI channel, every synth slot and synth track (engine + patch), sample slots and sample tracks
(embedded audio, region, Slice → Key Map), and these lanes: NOTE (chords too), INS, VOL, PR, CC1/CC2, FX1/FX2, RD-9 drum
lanes, and the macro lanes 1-32 (they become automation lanes on the same parameters, up to 8 per track).
These FX commands act: **PR** (probability), **SD** (micro shift), **RT** (retrigger), **GL** (slide), **FL** / **RS**
(cutoff / resonance).
The app's other settings ride along untouched and are written back on SAVE.

Not in the plugin (yet): the app's other performance FX commands (bit crush, stutter...), master / send FX, break
lanes, the RHYTHM generator, VST-bridge slots, DJ decks and stems. Those steps still play their notes.

## Keys in the pattern editor
| | |
|---|---|
| `Z S X D C V G B H N J M` / `Q 2 W 3 E R 5 T 6 Y 7 U` (+ `I 9 O 0 P`) | notes (the app's layout); `1` or `` ` `` = OFF |
| `[` `]` | octave down / up |
| digits | INS / VOL / FX values; letters in FX columns = the 2-letter command |
| arrows, PgUp / PgDn, Home / End, TAB / Shift+TAB | move; Shift+arrows select (by lane) |
| Delete / Backspace | clear the field (Shift: the whole step) |
| Insert / Shift+Insert | push the track's steps down / pull them up |
| Ctrl/Cmd + C X V Z Y | copy, cut, paste, undo, redo |
| Ctrl/Cmd + A | select the track (again: every track); Ctrl/Cmd + L selects the cursor's lane |
| Ctrl/Cmd + I | interpolate the selection |
| Ctrl/Cmd + Up / Down | transpose ±1 (Shift: ±12) |
| SPACE | play / stop (own clock) |

In Reaper, tick **Send all keyboard input to plug-in** in the FX window's **+** menu, or Reaper keeps keys like SPACE.
**REC** writes notes played on the MIDI input at the cursor track (on the playing row while running).

## Install
- **macOS 11 Big Sur or newer, Intel or Apple Silicon** (a 2014 MacBook Pro is fine): `MAX-Tracker-<version>-macOS.dmg`
  from the [Releases](../../releases) page. Open it, right-click **Install MAX Tracker.pkg** > **Open** (it isn't notarised
  by Apple). Installs the VST3 and AU into `/Library/Audio/Plug-Ins` and the app into Applications.
- **Windows 10/11 64-bit**: `MAX-Tracker-<version>-Windows-Setup.exe`. Installs the VST3 into
  `C:\Program Files\Common Files\VST3` and the app in the Start menu.
- Then in Reaper: **Options > Preferences > Plug-ins > VST > Re-scan**. It is listed as *VST3i: MAX Tracker (MAX Audio)*.

## Build it yourself
The installers are built by GitHub Actions (`.github/workflows/build.yml`) on every push, and attached to a release
for every `v*` tag. By hand:

| | |
|---|---|
| macOS | Xcode 13+ and CMake 3.22+: `cmake -B build -G Xcode -DMAX_UNIVERSAL=ON && cmake --build build --config Release`, then `packaging/macos/make_dmg.sh` |
| Windows | Visual Studio 2022 + CMake: `cmake -B build -A x64 && cmake --build build --config Release`, then Inno Setup 6: `ISCC packaging\windows\installer.iss` |
| Linux | `cmake -B build -G Ninja && cmake --build build` (packages: see the workflow) |

JUCE 8.0.4 is fetched on the first configure (or pass `-DJUCE_DIR=`).

## Layout
- `tracker/`: the tracker without JUCE: song model and MAX Tracker project files (`song`), the step sequencer
  (`sequencer`), instruments (`instruments`: MAX engines, the app's plain voices, samples), the per-track `rack`, presets.
- `core/`: the 36 synth engines (MaxSample 0.8.1's C++ port of the tracker's engines, as in MAX Engines).
- `presets/`: every engine's preset bank (firmware v10).
- `plugin/`: the JUCE plugin: processor (modes, transport, MIDI, mixing, state) and the editor.
- `tests/`: `tracker_tests` (timing, step semantics, project files, every engine), `host_check` (loads the VST3 like a
  DAW: MIDI out on the beat grid and channels, tempo changes, loops, stop, thru, sound, live play, save / restore),
  `editor_shot`, and `make_app_project.mjs` (builds `tests/data/app_project.json` with the web app's own code).

## How it was checked
`patch_stress` switches through all 5,257 factory presets of every engine while notes sound (plus every knob at both
ends), built with AddressSanitizer / UBSan: no memory errors. (Version 1.0 could crash here: RESON-X and SPEC-DRIVE
overran their voice buffers when a patch with a different number of modes arrived mid-note.)
On Linux: `tracker_tests` 262 / 262 and `host_check` 29 / 29 pass (including automating `T01 A1 CUTOFF` from the
host and from a pattern lane, and the lane's CC in MIDI OUT mode); every 10th preset of all 36 engines renders with no
silence or NaN. The macOS and Windows builds run the same tests in CI (the Intel slice through Rosetta). Not tested:
inside Reaper itself, and by ear.
