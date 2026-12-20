# MAX Tracker 1.3 and the Control Hub: integration spec

What the Control Hub (the "VSTs" project's ReaPack) needs to call and expose so MAX Tracker is part of its layout.
Everything on the MAX Tracker side is done and tested: the plug-in's bridge (`tracker/bridge.*`), the script pack
`reaper/MAXTracker`, and the snippets in `reaper/ControlHub-snippets`. The Control Hub side is four small edits.

## 1. What to change in the Control Hub

| File | Change | Snippet |
|---|---|---|
| `ControlHub_catalog.lua` | Add the **MAX Tracker** pack to `C.PACKS` (bank `keys`, also `bass`, `leads`), after MAX49 Bridge. | `reaper/ControlHub-snippets/catalog_entry.lua` |
| `ControlHub_pages.lua` | In `P.new`, add the MAX Tracker page when `Scripts/MAXTracker/MAXTracker_page.lua` exists. Set `pg.lib_dir` the way the hub does for its own pages so `K.lib(pg)` loads `MAXTracker_lib.lua`. | `reaper/ControlHub-snippets/pages_and_starters.lua` (part 1) |
| `ControlHub_tracks.lua` | Two starters in `TP.STARTERS`: **MAX Tracker (1 track)** and **MAX Tracker + 4 tracks**. | same file, part 2 |
| `INSTALL-Mac.txt` / ReaPack index | Ship the `MAXTracker` folder next to the others (it is the same shape as `StepRecord`: actions + `_lib.lua`). | `reaper/MAXTracker/INSTALL.txt` |

Nothing else in the hub has to change: page keys run the pack's actions by file name (`MAX Tracker - <f>.lua`) through
`K.act`, exactly like Step Record's page.

## 2. What the Control Hub can call (`MAXTracker_lib.lua`)

`local MT = dofile(<Scripts>/MAXTracker/MAXTracker_lib.lua)`. All functions are plain Lua with no UI; `done(ok, message)`
callbacks run from `reaper.defer` once the plug-in has applied the change (or after a timeout).

| Call | What it does |
|---|---|
| `MT.setup_single(track, opts, done)` | **1-track tracker.** Inserts MAX Tracker first on `track`, links the first plug-in after it (opts: `filter` = comma words, `max` = how many params, `link = false` to skip), arms the track for keys, and sends `layout single`. With `opts.plugin` / `opts.patch` it loads the instrument too. |
| `MT.setup_multi(hub, routes, opts, done)` | **Multi-track.** The tracker on `hub` sends tracker track *i* to its own Reaper track. A route: `{ name, channel, plugin, preset, patch, audio, max = { engine, preset }, filter, link, dest }`. `patch` is a Control Hub patch (`"<plugin folder>/<patch name>"` or a full `.RfxChain` path) loaded with `PL.apply_patch`; `audio = true` takes a MAX synth from the tracker's own output pair instead of MIDI; `dest` = an existing track. opts: `steps`, `mode`, `bpm`, `keep`, `folder`. |
| `MT.routes_from_selected(hub)` | Routes for the selected tracks (other than the hub), in order. |
| `MT.layouts()` / `MT.apply_layout(L, done)` / `MT.save_layout(hub, name)` | Layout files (section 4): factory ones in the pack, yours in `<resource>/Data/MAXTracker/Layouts`. |
| `MT.print_setup(hub, per_track)` | Arms the hub track (or one PRINT track per tracker track) with record mode MIDI output. |
| `MT.set_mode(hub, "SYNTHS" \| "MIDI OUT" \| "SYNTHS + MIDI")` | The plug-in's MODE. |
| `MT.curve_command(points, track, lane_or_param, opts)` + `MT.send(id, cmds)` | An Automation Lab render (`{ {q, v} }`) as a tracker curve. |
| `MT.current()`, `MT.find_tracker(track)`, `MT.bridge_id(track, fx)`, `MT.read_state(id)` | Find the tracker and read what it is doing (for status lines and LEDs). |
| `MT.external_for(track, fx, opts)` | Links one plug-in's parameters to free CCs (Reaper parameter links) and returns the `external` block to send. |

## 3. The bridge (for anything that wants to talk to the plug-in directly)

- **BRIDGE ID**: a non-automatable host parameter, shown as `MT-123456`, unique per plug-in instance and saved with
  the project. Read it with `TrackFX_GetFormattedParamValue` on the parameter named `BRIDGE ID`.
- **Folder**: macOS `~/Library/Application Support/MAX Tracker/Bridge`, Windows `%APPDATA%\MAX Tracker\Bridge`,
  Linux `~/.config/MAX Tracker/Bridge`.
- **State** `<id>.json` (written by the plug-in whenever the song or mode changes; deleted when the instance closes):

```json
{ "format": "maxtracker-bridge", "version": 1, "id": "MT-123456", "plugin": "1.2.0",
  "mode": "MIDI OUT", "followHost": true, "bpm": 174, "patterns": 4, "currentPattern": 1, "songMode": false,
  "tracks": [ { "track": 1, "name": "BASS", "midiChannel": 1, "ownOutput": false, "outputPins": [1, 2],
                "engine": "external", "preset": "", "external": { "enabled": true, "fxName": "Serum", "params": [...] },
                "lanes": [ { "lane": 1, "id": "ext:0", "label": "Cutoff", "hostParam": "T01 A1", "kind": "CC", "number": 3, "hasCurve": true } ] } ],
  "lastCommand": { "seq": 77, "ok": true, "message": "Layout: 4 tracks driving external instruments." } }
```

- **Commands** `<id>.cmd.json`: one object, or `{ "seq": N, "commands": [ ... ] }`. Write it to a temp name and rename
  it. The plug-in checks 5 times a second (while Reaper's audio runs), applies it, deletes it, and echoes `seq` in
  `lastCommand`. Tracks are 1-based.

| cmd | Fields |
|---|---|
| `layout` | `layout` single \| multi, `tracks` (1-16), `external` (default true), `steps`, `keep` (keep the song, only resize), `mode` |
| `track` | `track`, `name`, `midiChannel`, `ownOutput`, `mute`, `volume`, `engine` + `preset` (a MAX synth by name or number), `external` `{ enabled, fxName, preset, program, bankMsb, params: [ "Name" or { name, kind CC\|CC14\|PitchBend\|Aftertouch\|Program\|NRPN, number, fxParam } ] }` (CCs without a number get the next free one), `lanes` (param ids or external param names), `lanesForParams` (a lane per external param) |
| `tracks` | `tracks: [ {track fields}, ... ]` in order (adds tracks as needed) |
| `curve` | `track`, `lane` or `param` (name; adds a lane), `pattern` (default: current), `units` steps \| qn \| norm, `points: [[x, y, tension?, hold?]]` (y 0-1), `loop` |
| `clearCurve` | `track`, `lane`, `pattern` |
| `mode` | `mode` |
| `tempo` | `bpm` (the tracker's own tempo when not following the host) |
| `ping` | nothing |
| `fxCatalog` | 1.3. `tracks: [ { track, fx: [ { name, guid, where, params: [[index, name], ...] } ] } ]`: the plug-ins each tracker track's MIDI reaches, with their real parameters (the lane menus list them). Replaces the track's list. |

### 1.3: the bridge service
- The state file also has `"layout": "single" | "multi"` and `"wantCatalog": true` while the editor asks for the
  plug-ins' parameter lists (cleared when an `fxCatalog` arrives). External parameters picked from those lists carry
  `"fxGuid"` and `"fxParam"`.
- `MT.service_tick(force)` (`MAXTracker_lib.lua`): for every tracker in the project, sends `fxCatalog` when the plug-ins
  changed or the plug-in asked, and links every external parameter that has an `fxGuid` to its CC (parameter link from
  MIDI; channel 0, or the tracker track's channel for plug-ins on the tracker's own track in a multi-track layout).
  Throttled to twice a second; cheap. The MAX Tracker page calls it from `pg.status`, so the hub is the service while
  it is open. `MAX Tracker - Bridge service.lua` runs it in a deferred loop otherwise (a toggle).
- `MT.catalog_command(hub, fx, state)`, `MT.reachable_fx(hub, fx, track, channel)`, `MT.reconcile_links(hub, fx, state)`
  are there for the hub's own use. `setup_single` sends the catalogue with the setup.

Free CCs (both sides use the same list): 3, 5, 9, 12-31, 70-95, 102-119, skipping bank, mod, breath, foot, data,
volume, balance, pan, expression, all LSBs, pedals, NRPN/RPN and channel-mode messages.

## 4. Layout files (Control Hub presets for the tracker)

```json
{ "format": "maxtracker-layout", "version": 1, "name": "6 tracks: 2 MAX drums + 4 external instruments",
  "about": "shown under the key", "layout": "multi", "steps": 16, "mode": "SYNTHS", "bpm": 174,
  "tracks": [ { "name": "KICK", "audio": true, "max": { "engine": "kick", "preset": "001" } },
              { "name": "BASS", "patch": "Serum/Reese 1" },
              { "name": "PAD", "plugin": "VST3i: Pigments (Arturia)", "preset": "Warm pad", "filter": "cutoff,res" } ] }
```

So the Control Hub's "selected presets" become layout tracks: `patch` points at a patch from the hub's library, and
the hub's patch picker can write layouts directly (one route per selected patch). The page lists every layout as a
key; **Save routing as layout** captures the current setup.

## 5. Routing details (what the scripts set in Reaper)

- MIDI per tracker track: a send from the hub track with `I_SRCCHAN = -1` (no audio) and
  `I_MIDIFLAGS = channel | (1 << 5)`, so tracker channel N arrives on channel 1 at the instrument.
- MAX synth audio: the tracker's track *t* with OWN OUTPUT plays on pins `3+2(t-1)`, `4+2(t-1)`; the hub track gets
  enough channels (`I_NCHAN`) and a send with `I_SRCCHAN = 2t`, `I_MIDIFLAGS = 31`.
- Parameter links (Reaper 7): `param.N.mod.active = 1`, `param.N.plink.active = 1`, `plink.effect = -100` (MIDI),
  `plink.midi_msg = 176`, `plink.midi_msg2 = CC`, `plink.midi_chan = 0`, scale 1, offset 0, baseline 0.
- Printing: `I_RECMODE = 4` (record MIDI output) and arm; per-track prints get a MIDI send that keeps the channel.

## 6. How it was checked, and what wasn't

- `tests/reaper_mock.lua`: the pack against a fake Reaper (tracks, plug-ins, parameters, sends, config values) and a
  fake plug-in that answers the bridge: 1-track setup, multi-track to new and selected tracks, relinking, status,
  print tracks, saving and applying every factory layout, an Automation Lab curve: 141 checks pass.
- `max_upstream_tests --bridge-dir`: every command file those scripts wrote is applied by the plug-in's real bridge
  code, checking the CC numbers and parameter indexes arrive as sent: 358 checks pass.
- `max_host_check`: the real VST3 picks up a command file and writes its state.
- **Not tested inside Reaper itself** (no Reaper in the build machine). The first things to check there: the parameter
  link keys on Reaper 7, the MIDI channel remap on the sends, and multi-out pins with OWN OUTPUT.
