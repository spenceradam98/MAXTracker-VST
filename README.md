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

## Programming another plug-in (external instruments)
Turn on **EXTERNAL INSTRUMENT** in a track's side panel and that track stops playing a MAX sound: its notes, its
automation lanes and its curves leave as MIDI on the track's MIDI channel, in every MODE, to whatever plug-in comes
after MAX Tracker on the Reaper track (or on the track its MIDI is routed to). In the panel:
- **TARGET**: the plug-in's name (shown in the pattern as `EXT > SERUM (CH 2)`), **PRESET** (a note for you and the
  Control Hub), **PROGRAM** and **BANK** (sent when the song starts).
- **PARAMETERS**: the knobs you want to program. Each one is a CC, 14-bit CC, pitch bend, aftertouch, program change
  or NRPN, with a slider to try it live. **+A** gives it an automation lane; **+ 8 CCs** adds the usual synth set
  (cutoff 74, resonance 71, attack, release, decay, vibrato, expression).
- In Reaper, link the plug-in's knob to that CC (the knob's **Param > Parameter modulation/MIDI link**), or let the
  Control Hub scripts do it for every parameter at once (below).

**NEW** builds the usual setups: 8 MAX synth tracks, a **1-track tracker** that drives the next plug-in, or 2 to 16
external tracks for multi-track routing (MODE set to MIDI OUT).

## Drawing automation: the AUTOMATION box
**AUTOMATION** (top bar) opens a curve editor under the pattern for the lane under the cursor (pick another in its
lane menu, or **+ LANE** for any knob or external parameter). A drawn curve replaces that lane's step values and plays
smoothly (32 points per step).
- Tools: **DRAW** (freehand), **LINE** (click-drag straight segments), **EDIT** (drag points, double-click to add,
  right-click a point to delete it or make it hold, Alt-drag bends a segment), **ERASE**. Snap: off, 1/4 step, 1/2, step,
  2 steps, beat. Shift-drag selects a range. **UNDO** (Cmd/Ctrl+Z, 64 levels).
- **SHAPE**: 28 generators (sine, triangle, saws, square, pulse, ramps, exponential and log rises and falls, S-curve,
  swell, ADSR, sidechain pump, bounce, stairs, sample-and-hold, smooth random, drunk walk, chaos, euclidean gates,
  accelerate / decelerate, arch, flat) with CYCLES, AMOUNT, PHASE and RANGE, applied to the selection or the pattern.
- **TOOLS**: invert, reverse, smooth, quantize, randomize, simplify, squash into a range, raise / lower, shift by a
  step, double / half speed, repeat the selection, copy / paste, bake into the lane's steps, and a curve from the steps.
- A `~` in the lane header marks lanes with a curve. Curves are saved in the project and in Reaper's project state.

## Printing MIDI by drag and drop
The **MIDI** button in the top bar is a drag handle: drag it into Reaper's arrange view and the pattern on screen drops
in as a `.mid` file (Shift-drag: the whole song), one MIDI track per tracker track, external tracks named after their
target, curves as dense CC. Click it to save the pattern or song as a `.mid` file instead.

## Reaper and the Control Hub
`reaper/MAXTracker` is a script pack in the Control Hub's format (install: drop it into Reaper's Scripts folder, see
its `INSTALL.txt`; the release also has it as `MAX-Tracker-Reaper-pack.zip`):
- **Set up 1-track tracker**: MAX Tracker goes first on the selected track, and the first 16 parameters of the plug-in
  after it are linked to tracker CCs, each with an automation lane.
- **Route to new tracks / Route to selected tracks**: the tracker on its own track sends each of its tracks to its own
  Reaper track (MIDI channel N arrives as channel 1), loads a plug-in or a Control Hub patch there and links it.
  MAX synth tracks can come out of the tracker's own outputs onto their own mixer tracks instead.
- **Apply layout / Save routing as layout**: layouts are small JSON files (4 factory ones) that build all of that in
  one go; the Control Hub lists them on the MAX Tracker page.
- **Print MIDI**: arms the tracker's track (or one PRINT track per tracker track) to record MIDI output.
- **Send Automation Lab preset to a lane**: renders an Automation Lab preset as a tracker curve.

The scripts talk to the plug-in through its **BRIDGE ID** parameter (`MT-123456`) and two small files; Reaper's audio
must be running. `docs/CONTROL_HUB_INTEGRATION.md` is the full spec for the Control Hub side.

## User patches
**SAVE** (next to the preset arrows) stores the sound you're editing as a user patch for that synth. Open the preset
menu: your user patches come first, then the factory presets, which are built into the plugin and never change.
The same menu deletes a user patch (to the trash) or shows the folder. One `.json` file per patch:
- macOS: `~/Library/Application Support/MAX Tracker/Patches/<engine>/`
- Windows: `%APPDATA%\MAX Tracker\Patches\<engine>\`

## Automation lanes
Each track can have up to 32 **automation lanes** (A1-A32, purple, after the FX lanes). Each one drives one knob of the track's
sound (the sound it PLAYS): add one with the **+** at the end of the track's lane-name row, the **+A** button next to
a knob in the side panel, or the track header's right-click menu. Type values 000-127 into the lane (they sweep the
knob's whole range), or arm **REC** and move the knob: the values are written into the lane on the playing row (or the
cursor row when stopped), and a lane is added for the knob if it has none.

Lanes 1-8 of every track, and lanes 9-32 of track 1 (the 1-track tracker), are also **Reaper parameters**, named
after what they drive (`T01 A1 CUTOFF`, `T03 A2 RESONANCE`, `T01 A12 DECAY`...), so
you can draw or record Reaper automation for it, and use Reaper's own MIDI learn / parameter modulation on it. With
the track's automation mode on Write / Touch / Latch, moving a knob that has a lane records Reaper automation.
In MIDI OUT mode a lane's values also go out as the parameter's MIDI CC (when the engine has one).

## Lane tools: right-click a lane name
Every lane name opens its own tools, like the lane headers of the MAX Tracker app:
- **Value lanes** (VOL, the FX values, A1-A32): QUICK TOOLS (ramp, scale 50%, flip), **Ramp whole lane** (linear,
  exponential, logarithmic, S-curve, up or down, or over the selected rows), **Depth / offset** (x0.5, x1.5, +10, -10),
  **Fill** (one value everywhere, every 2 / 4 / 8 / 16 steps, off-beats, random), **Move** (rotate, reverse).
- **NOTE**: transpose (±1, ±12, ±24), shift, reverse, invert, double, add / remove note-offs, fold into one octave,
  **Snap to scale** (12 roots x 13 scales), velocity (set, random, humanize).
- **Automation lanes** also get **Curve** (draw it in the AUTOMATION box, any of the 28 shapes over the pattern, LFOs at
  1-16 cycles, reshape, bake into steps, a curve from the steps, clear), **Drive another parameter**, **Drive a plug-in
  parameter** (the real parameters of the plug-ins after the tracker, below) and **MAX49 / controller** (learn a
  control for this lane, or tick any of the matrix's controls).
- **FX lanes**: a command on every step, what the commands do, and **the plug-in's parameters**: pick one and it gets
  a new automation lane (the FX lanes hold commands, so a knob gets a lane).
- The track name's menu has the NOTE tools too, **Add a lane for a plug-in parameter**, **Lanes for every linked
  parameter**, **Read the plug-ins' parameters from Reaper** and the CONTROLLER matrix.

## FX3 and FX4
Steps have four FX command lanes. FX1 and FX2 are the app's; FX3 and FX4 are the plugin's own (saved as `fx3` /
`fxVal3`... in the project, which the web app leaves alone). The 1-track tracker shows all four; otherwise the FX2
button shows FX2.

## The 1-track tracker
When the Control Hub (or **NEW > 1-track tracker**, or the `layout single` bridge command) sets the tracker up for one
track, the editor turns into a one-track view: all four FX lanes, wider lane columns with each parameter's full name
over three lines, up to 32 lanes (they scroll sideways with Shift + wheel, or follow the cursor), and the side panel
for the plug-in it drives.

![The 1-track tracker driving Vital and ValhallaRoom](docs/single-track.png)

## The plug-ins' real parameters (Reaper)
A plug-in can't see the plug-ins next to it, so Reaper tells the tracker. The **bridge service** reads, for every
tracker track, the plug-ins its MIDI reaches (after MAX Tracker on its own track, and on the tracks its MIDI channel is
sent to) with each one's real parameter list, and sends them to the plug-in. They appear in the lane menus. Pick one
and the tracker gives it a free CC and a lane; the service links that parameter to that CC (Reaper parameter
modulation, Link from MIDI), so the lane, its curve, the lane's Reaper parameter and the MAX49 all move the real knob.
The service runs while the **Control Hub** is open (its MAX Tracker page), or on its own with the
**MAX Tracker - Bridge service** action (a toggle; add it to `Scripts/__startup.lua` to start it with Reaper).
The list is saved with the song, so it is still there when Reaper isn't.

## The CONTROLLER matrix (Akai MAX49)
**MAX49** (next to AUTOMATION) opens a matrix: one row per control of the controller (the MAX49's 8 faders, 8 knobs,
8 buttons and 8 pads, as many more as you learn), one column per tracker track. A cell picks which of that track's lanes
the control moves, with a range (full, half, inverted...); a control can move lanes on every track at once. Click a
control's name to **learn** it (or **LEARN ALL**: move each control in turn), set its mode (**ABSOLUTE** for faders and
knobs, **TOGGLE** or **MOMENTARY** for buttons, **VELOCITY** for pads), channel, or CC by hand.
When a learned control moves:
- the lanes it drives move their parameter: a MAX engine's knob, or the plug-in's linked CC on the track's channel,
  so the tracker is the bridge between the controller and every plug-in it drives,
- the lanes' Reaper parameters follow (Write / Touch / Latch records them),
- with **REC** armed the value is written into the lane (on the playing row, or the cursor row when stopped),
- with **ABSORB** on, the message stops there (it doesn't also play the track or pass through MIDI THRU).
The matrix is saved with the song and kept when the bridge builds a new layout. Right-click a lane name > MAX49 /
controller > **Learn** maps whatever you move next straight to that lane.

![The CONTROLLER matrix](docs/controller-matrix.png)

## Selecting, copying and pasting
- Click a **track's name** to select the whole track (Shift+click: a range of tracks); click a **lane name** (NOTE, VOL,
  FX1, A1...) to select that lane for the whole pattern. Then Cmd/Ctrl + C, X, V, Delete as usual.
- A single copied lane pastes into the cursor's lane when it holds the same kind of value: FX1 into FX2, A1 into A3,
  VOL into an automation lane.
- Right-click a track header: copy / cut / paste / clear the track, **copy / paste the track's sound + settings**
  onto another track, add or remove automation lanes, the note tools. Right-click a lane name: the lane tools (above)
  and copy / cut / paste / clear / interpolate that lane.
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
  from the [latest release](../../releases/latest) (every merge to main updates the release for its version). Open it, right-click **Install MAX Tracker.pkg** > **Open** (it isn't notarised
  by Apple). Installs the VST3 and AU into `/Library/Audio/Plug-Ins` and the app into Applications.
- **Windows 10/11 64-bit**: `MAX-Tracker-<version>-Windows-Setup.exe`. Installs the VST3 into
  `C:\Program Files\Common Files\VST3` and the app in the Start menu.
- **Linux x86-64**: `MAX-Tracker-<version>-Linux.tar.gz`: copy `MAX Tracker.vst3` into `~/.vst3`; the standalone app
  is next to it.
- **Reaper / Control Hub scripts**: `MAX-Tracker-Reaper-pack.zip` (see "Reaper and the Control Hub" above).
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
- `reaper/`: the Reaper / Control Hub script pack (`MAXTracker`) and the snippets the Control Hub adds.
- `tests/`: `upstream_tests` (curves, shapes, tools, external MIDI, MIDI files, bridge commands), `reaper_mock.lua`
  (the script pack against a fake Reaper), `tracker_tests` (timing, step semantics, project files, every engine), `host_check` (loads the VST3 like a
  DAW: MIDI out on the beat grid and channels, tempo changes, loops, stop, thru, sound, live play, save / restore),
  `editor_shot`, and `make_app_project.mjs` (builds `tests/data/app_project.json` with the web app's own code).

## How it was checked
`patch_stress` switches through all 5,257 factory presets of every engine while notes sound (plus every knob at both
ends), built with AddressSanitizer / UBSan: no memory errors. (Version 1.0 could crash here: RESON-X and SPEC-DRIVE
overran their voice buffers when a patch with a different number of modes arrived mid-note.)
Version 1.2 on Linux: `upstream_tests` 162 / 162, `tracker_tests` 262 / 262 and `host_check` 46 / 46 pass (the new
checks: an external track sends its notes, program change and curve CCs with no audio, live input is forwarded to its
channel, and a bridge command file rebuilds the song). The Reaper scripts pass 141 checks against a fake Reaper, and
every command file they wrote is applied by the plug-in's own bridge code (358 checks).
Version 1.1: `tracker_tests` 262 / 262 and `host_check` 29 / 29 pass (including automating `T01 A1 CUTOFF` from the
host and from a pattern lane, and the lane's CC in MIDI OUT mode); every 10th preset of all 36 engines renders with no
silence or NaN. The macOS and Windows builds run the same tests in CI (the Intel slice through Rosetta). Not tested:
inside Reaper itself, and by ear.
