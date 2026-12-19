// MAX Tracker plugin: the bridge to Reaper scripts (the Control Hub's MAX Tracker pack, or any ReaScript).
//
// Each plugin instance has a BRIDGE ID (a host parameter whose text is "MT-123456"). The plugin keeps
//   <user app data>/MAX Tracker/Bridge/<id>.json       its state for scripts: tracks, channels, outputs, lanes...
// up to date, and picks up
//   <user app data>/MAX Tracker/Bridge/<id>.cmd.json   a command (or a list of them) a script wrote,
// applies it and deletes the file (results go into the state file's "lastCommand").
// The format is written down in docs/CONTROL_HUB_INTEGRATION.md. No JUCE in here.
#pragma once
#include <string>

#include "nlohmann/json.hpp"
#include "song.hpp"

namespace mt {

struct BridgeInfo {
    std::string id;            // "MT-123456"
    int mode = 0;              // 0 SYNTHS, 1 MIDI OUT, 2 SYNTHS + MIDI
    bool followHost = true;
    int lastSeq = 0;           // the last command's "seq"
    bool lastOk = true;
    std::string lastMessage;
    std::string version;       // the plugin's version
    bool wantCatalog = false;  // the editor asked for the plug-ins' parameter lists (REFRESH): the service sends them now
};

/// The state file's contents.
nlohmann::ordered_json bridgeState(const Song& s, const BridgeInfo& info);

struct BridgeResult {
    bool ok = true;
    std::string message;        // what happened, or what went wrong
    bool soundsChanged = false; // a sound changed (the plugin rebuilds its instruments)
    bool replaced = false;      // the song was replaced (new layout)
    int mode = -1;              // a MODE to switch to (0..2), -1 = no change
    bool catalog = false;       // plug-in parameter lists arrived (fxCatalog)
    int seq = 0;
};

/// Applies one command object, or {"commands": [...]} (in order). Never throws.
BridgeResult applyBridgeCommand(Song& s, const nlohmann::ordered_json& cmd);

/// Sets a sound to engine `kind` and its preset named `preset` (case-insensitive; "" = the first). False if unknown.
bool setSoundByName(Sound& snd, const std::string& kind, const std::string& preset);

}  // namespace mt
