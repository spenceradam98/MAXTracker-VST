MAX Tracker - the MAX Tracker sequencer and its 36 synth engines as a plugin
============================================================================

Needs macOS 11 Big Sur or newer. Runs on Intel Macs (a 2014 MacBook Pro is fine) and Apple Silicon.

INSTALL
1. Right-click (or Control-click) "Install MAX Tracker.pkg" and choose Open, then Open again.
   (The installer isn't notarised by Apple, so a plain double-click says it "can't be opened".
    If it still refuses: System Preferences > Security & Privacy > General > "Open Anyway".)
2. Click through. It installs:
     MAX Tracker.vst3       /Library/Audio/Plug-Ins/VST3
     MAX Tracker.component  /Library/Audio/Plug-Ins/Components   (Audio Unit)
     MAX Tracker.app        /Applications                        (the tracker without a DAW)
3. Open Reaper. If MAX Tracker isn't in the FX browser: Options > Preferences > Plug-ins > VST > "Re-scan".
   It is listed as "VST3i: MAX Tracker (MAX Audio)".

IN REAPER
* Its own synths: insert a new track, add MAX Tracker as the instrument, set MODE to SYNTHS.
  Press play in Reaper: the tracker plays in time, at Reaper's tempo, starting from Reaper's bar 1.
* Print the patterns as MIDI: set MODE to MIDI OUT, then either
    a) add it to a MIDI track's INPUT FX (the "IN FX" button), arm the track and record, or
    b) add it as a normal track FX and set the track's record mode to "Record: output > Record: output (MIDI)",
       arm and record.
  Each tracker track sends on its own MIDI channel (set per track in the side panel: MIDI CH).
* SYNTHS + MIDI does both.
* Typing notes into the pattern: in the FX window, open the "+" menu and tick "Send all keyboard input to plug-in".

UNINSTALL: double-click "Uninstall MAX Tracker.command" (asks for your password).
