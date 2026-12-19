#include "bridge.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "maxdesk/synth.hpp"
#include "presets.hpp"

namespace mt {

using J = nlohmann::ordered_json;

namespace {
const char* kModes[] = {"SYNTHS", "MIDI OUT", "SYNTHS + MIDI"};

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
int geti(const J& j, const char* k, int def) {
    auto it = j.find(k);
    if (it == j.end()) return def;
    if (it->is_number()) return int(std::lround(it->get<double>()));
    if (it->is_boolean()) return it->get<bool>() ? 1 : 0;
    return def;
}
std::string gets(const J& j, const char* k, const std::string& def = {}) {
    auto it = j.find(k);
    return it != j.end() && it->is_string() ? it->get<std::string>() : def;
}
bool getb(const J& j, const char* k, bool def) {
    auto it = j.find(k);
    if (it == j.end()) return def;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number()) return it->get<double>() != 0;
    return def;
}
std::string hostParamName(int t, int k) {
    char b[16];
    std::snprintf(b, sizeof b, "T%02d A%d", t + 1, k + 1);
    return b;
}

// one external target from a command (merged onto what the track has)
void applyExternal(Track& tr, const J& x) {
    if (x.is_boolean()) { tr.ext.enabled = x.get<bool>(); return; }
    if (!x.is_object()) return;
    auto& e = tr.ext;
    e.enabled = getb(x, "enabled", true);
    if (x.contains("fxName")) e.fxName = gets(x, "fxName");
    if (x.contains("preset")) e.preset = gets(x, "preset");
    if (x.contains("program")) e.program = std::max(-1, std::min(127, geti(x, "program", -1)));
    if (x.contains("bankMsb")) e.bankMsb = std::max(-1, std::min(127, geti(x, "bankMsb", -1)));
    if (auto ps = x.find("params"); ps != x.end() && ps->is_array()) {
        e.params.clear();
        const auto& free = extFreeCcs();
        size_t nextFree = 0;
        std::vector<bool> used(128, false);
        for (const auto& pj : *ps)
            if (pj.is_object() && pj.contains("number") && extKindFromName(gets(pj, "kind", "CC")) == ExtParam::CC)
                used[size_t(std::max(0, std::min(127, geti(pj, "number", 0))))] = true;
        for (const auto& pj : *ps) {
            if (int(e.params.size()) >= kMaxExtParams) break;
            ExtParam p;
            if (pj.is_string()) p.name = pj.get<std::string>();
            else if (pj.is_object()) {
                p.name = gets(pj, "name");
                p.kind = extKindFromName(gets(pj, "kind", "CC"));
                p.fxParam = geti(pj, "fxParam", -1);
                p.fxGuid = gets(pj, "fxGuid");
            } else continue;
            const bool given = pj.is_object() && pj.contains("number");
            if (given) {
                const int maxNum = p.kind == ExtParam::NRPN ? 16383 : p.kind == ExtParam::CC14 ? 31 : 119;
                p.number = std::max(0, std::min(maxNum, geti(pj, "number", 0)));
            } else if (p.kind == ExtParam::CC) {
                while (nextFree < free.size() && used[size_t(free[nextFree])]) ++nextFree;
                if (nextFree >= free.size()) continue;  // out of free CCs: the rest need numbers
                p.number = free[nextFree];
                used[size_t(p.number)] = true;
                ++nextFree;
            } else {
                p.number = 0;
            }
            e.params.push_back(p);
        }
        // lanes that pointed past the new list are unbound
        for (auto& id : tr.autoParams)
            if (const int i = extParamIndex(id); i >= int(e.params.size())) id.clear();
    }
}

bool applyLanes(Song& s, int t, const J& lanes, std::string& msg) {
    if (!lanes.is_array()) return true;
    auto& tr = s.tracks[size_t(t)];
    tr.autoParams.clear();
    for (const auto& l : lanes) {
        if (int(tr.autoParams.size()) >= kAutoLanes) { msg += " (only 32 lanes per track)"; break; }
        std::string id;
        if (l.is_number()) id = extParamId(l.get<int>());        // an external parameter by index
        else if (l.is_string()) {
            id = l.get<std::string>();
            if (extParamIndex(id) < 0 && tr.ext.enabled) {          // an external parameter by name
                for (size_t i = 0; i < tr.ext.params.size(); ++i)
                    if (lower(tr.ext.params[i].name) == lower(id)) { id = extParamId(int(i)); break; }
            }
        }
        tr.autoParams.push_back(id);
    }
    return true;
}

int trackIndex(const Song& s, const J& j) {
    const int t = geti(j, "track", 0) - 1;  // 1-based in commands
    return t >= 0 && t < s.trackCount() ? t : -1;
}

void applyTrack(Song& s, int t, const J& j, BridgeResult& r) {
    auto& tr = s.tracks[size_t(t)];
    if (j.contains("name")) tr.name = gets(j, "name", tr.name).substr(0, 32);
    if (j.contains("midiChannel")) tr.midiChannel = std::max(1, std::min(16, geti(j, "midiChannel", tr.midiChannel)));
    if (j.contains("ownOutput")) tr.ownOutput = getb(j, "ownOutput", tr.ownOutput);
    if (j.contains("mute")) tr.mute = getb(j, "mute", tr.mute);
    if (j.contains("volume")) tr.volume = float(std::max(0.0, std::min(1.5, j["volume"].is_number() ? j["volume"].get<double>() : tr.volume)));
    if (j.contains("engine") || j.contains("preset")) {
        const std::string kind = gets(j, "engine", tr.own.engine);
        if (setSoundByName(tr.own, kind, gets(j, "preset")))
            r.soundsChanged = true;
        else {
            r.ok = false;
            r.message += "Track " + std::to_string(t + 1) + ": no engine \"" + kind + "\" / preset \"" + gets(j, "preset") + "\". ";
        }
        tr.defaultInst = -1;
    }
    if (j.contains("external")) {
        applyExternal(tr, j["external"]);
        r.soundsChanged = true;
    }
    if (j.contains("lanes")) applyLanes(s, t, j["lanes"], r.message);
    else if (getb(j, "lanesForParams", false) && tr.ext.enabled) {
        tr.autoParams.clear();
        for (int i = 0; i < int(tr.ext.params.size()) && i < kAutoLanes; ++i) tr.autoParams.push_back(extParamId(i));
    }
}

void one(Song& s, const J& c, BridgeResult& r) {
    const std::string cmd = gets(c, "cmd");
    if (c.contains("seq")) r.seq = geti(c, "seq", 0);
    if (cmd == "layout") {
        const std::string lay = lower(gets(c, "layout", "multi"));
        int n = geti(c, "tracks", lay == "single" ? 1 : 8);
        n = std::max(1, std::min(kMaxTracks, n));
        const bool ext = getb(c, "external", true);
        if (getb(c, "keep", false)) {
            while (s.trackCount() < n) s.addTrack();
            while (s.trackCount() > n) s.removeTrack(s.trackCount() - 1);
            for (int i = 0; i < n; ++i) {
                s.tracks[size_t(i)].ext.enabled = ext;
                s.tracks[size_t(i)].midiChannel = lay == "single" ? 1 : i + 1;
            }
            r.soundsChanged = true;
        } else {
            const int steps = std::max(1, std::min(kMaxSteps, geti(c, "steps", 16)));
            const double bpm = s.bpm;
            auto ctl = std::move(s.controller);  // the controller matrix belongs to the rig, not the song
            s = ext ? Song::externalLayout(n, steps) : Song::blank(n, steps);
            s.bpm = bpm;
            s.controller = std::move(ctl);
            if (lay == "single") s.tracks[0].midiChannel = 1;
            r.replaced = true;
        }
        s.layout = lay == "single" && n == 1 ? "single" : "";
        if (c.contains("mode")) {
            const std::string m = gets(c, "mode");
            for (int i = 0; i < 3; ++i)
                if (lower(m) == lower(kModes[i])) r.mode = i;
        }
        r.message += "Layout: " + std::to_string(n) + (n == 1 ? " track" : " tracks") + (ext ? " driving external instruments. " : ". ");
    } else if (cmd == "fxCatalog") {
        // the bridge service read the plug-ins each track's MIDI reaches: {tracks: [{track, fx: [{name, guid, where, params}]}]}
        int n = 0, np = 0;
        if (auto l = c.find("tracks"); l != c.end() && l->is_array())
            for (const auto& tj : *l) {
                const int t = trackIndex(s, tj);
                if (t < 0) continue;
                auto& tr = s.tracks[size_t(t)];
                tr.ext.reach = reachFromJson(tj.value("fx", J::array()));
                for (const auto& f : tr.ext.reach) np += int(f.params.size());
                // a parameter picked earlier from a plug-in that moved keeps its link by GUID; names follow renames
                for (auto& p : tr.ext.params)
                    for (const auto& f : tr.ext.reach)
                        if (!p.fxGuid.empty() && p.fxGuid == f.guid)
                            for (const auto& [i, nm] : f.params)
                                if (i == p.fxParam && !nm.empty()) p.name = nm.substr(0, 32);
                ++n;
            }
        r.catalog = true;
        r.message += "Read " + std::to_string(np) + " plug-in parameters for " + std::to_string(n) + (n == 1 ? " track. " : " tracks. ");
    } else if (cmd == "track") {
        const int t = trackIndex(s, c);
        if (t < 0) { r.ok = false; r.message += "No track " + std::to_string(geti(c, "track", 0)) + ". "; return; }
        applyTrack(s, t, c, r);
    } else if (cmd == "tracks") {
        if (auto l = c.find("tracks"); l != c.end() && l->is_array()) {
            const int n = std::max(1, std::min(kMaxTracks, int(l->size())));
            while (s.trackCount() < n) s.addTrack();
            for (int i = 0; i < n; ++i) {
                J tj = (*l)[size_t(i)];
                if (!tj.is_object()) continue;
                applyTrack(s, i, tj, r);
            }
            r.message += "Set up " + std::to_string(n) + " tracks. ";
        }
    } else if (cmd == "curve") {
        const int t = trackIndex(s, c);
        if (t < 0) { r.ok = false; r.message += "No such track. "; return; }
        auto& tr = s.tracks[size_t(t)];
        int lane = geti(c, "lane", 0) - 1;
        if (c.contains("param")) {
            std::string id = gets(c, "param");
            for (size_t i = 0; i < tr.ext.params.size(); ++i)
                if (lower(tr.ext.params[i].name) == lower(id)) id = extParamId(int(i));
            lane = s.addAutoLane(t, id);
        }
        if (lane < 0 || lane >= kAutoLanes || lane >= int(tr.autoParams.size())) { r.ok = false; r.message += "No such automation lane. "; return; }
        int p = geti(c, "pattern", 0) - 1;
        if (p < 0) p = s.currentPattern;
        if (p < 0 || p >= int(s.patterns.size())) { r.ok = false; r.message += "No such pattern. "; return; }
        auto& pat = s.patterns[size_t(p)];
        pat.resize(s.trackCount(), pat.length);
        // units: steps (default), quarter notes, or 0..1 of the pattern
        const std::string units = lower(gets(c, "units", "steps"));
        const double scale = units == "qn" ? double(s.stepsPerBeat) : units == "norm" ? double(pat.length) : 1.0;
        J pts = J::array();
        if (auto a = c.find("points"); a != c.end() && a->is_array())
            for (const auto& q : *a) {
                if (!q.is_array() || q.size() < 2 || !q[0].is_number()) continue;
                J q2 = q;
                q2[0] = q[0].get<double>() * scale;
                pts.push_back(q2);
            }
        Envelope e = envelopeFromJson(pts, float(pat.length));
        if (getb(c, "loop", false) && !e.empty()) {  // repeat a shorter curve to fill the pattern
            const double len = e.pts.back().x;
            if (len > 0.25) repeatRange(e, 0, len, pat.length);
        }
        pat.curves[size_t(t)][size_t(lane)] = std::move(e);
        r.message += "Curve on track " + std::to_string(t + 1) + " lane A" + std::to_string(lane + 1) + ". ";
    } else if (cmd == "clearCurve") {
        const int t = trackIndex(s, c);
        const int lane = geti(c, "lane", 0) - 1;
        if (t < 0 || lane < 0 || lane >= kAutoLanes) { r.ok = false; r.message += "No such lane. "; return; }
        int p = geti(c, "pattern", 0) - 1;
        if (p < 0) p = s.currentPattern;
        if (p >= 0 && p < int(s.patterns.size()) && t < int(s.patterns[size_t(p)].curves.size()))
            s.patterns[size_t(p)].curves[size_t(t)][size_t(lane)] = Envelope{};
    } else if (cmd == "mode") {
        const std::string m = gets(c, "mode");
        for (int i = 0; i < 3; ++i)
            if (lower(m) == lower(kModes[i])) r.mode = i;
        if (r.mode < 0) { r.ok = false; r.message += "Unknown mode \"" + m + "\". "; }
    } else if (cmd == "tempo") {
        if (c.contains("bpm") && c["bpm"].is_number()) s.bpm = std::max(20.0, std::min(999.0, c["bpm"].get<double>()));
    } else if (cmd == "ping" || cmd.empty()) {
        r.message += "pong. ";
    } else {
        r.ok = false;
        r.message += "Unknown command \"" + cmd + "\". ";
    }
}
}  // namespace

bool setSoundByName(Sound& snd, const std::string& kind, const std::string& preset) {
    const auto* b = presetBank(kind);
    const auto* spec = maxdesk::synth::engine(kind);
    if (!b || !spec) return false;
    int idx = preset.empty() ? 0 : -1;
    const std::string want = lower(preset);
    for (int i = 0; i < b->count && idx < 0; ++i)
        if (lower(b->names[i]) == want) idx = i;
    for (int i = 0; i < b->count && idx < 0; ++i)  // "023 Name" or a number
        if (std::to_string(i + 1) == want) idx = i;
    if (idx < 0) return false;
    auto patch = maxdesk::synth::defaults(*spec);
    for (int k = 0; k < b->params && k < int(patch.size()); ++k) patch[size_t(k)] = b->values[size_t(idx) * size_t(b->params) + size_t(k)];
    snd = Sound{};
    snd.engine = kind;
    snd.patch = maxdesk::synth::patchToJson(*spec, patch);
    snd.preset = idx;
    snd.name = b->names[idx];
    return true;
}

BridgeResult applyBridgeCommand(Song& s, const J& cmd) {
    BridgeResult r;
    try {
        if (cmd.is_object() && cmd.contains("commands") && cmd["commands"].is_array()) {
            if (cmd.contains("seq")) r.seq = geti(cmd, "seq", 0);
            for (const auto& c : cmd["commands"])
                if (c.is_object()) one(s, c, r);
        } else if (cmd.is_object()) {
            one(s, cmd, r);
        } else {
            r.ok = false;
            r.message = "A command must be a JSON object.";
        }
    } catch (const std::exception& e) {
        r.ok = false;
        r.message += std::string("Command failed: ") + e.what();
    }
    s.clampOrder();
    return r;
}

J bridgeState(const Song& s, const BridgeInfo& info) {
    J j;
    j["format"] = "maxtracker-bridge";
    j["version"] = 1;
    j["id"] = info.id;
    j["plugin"] = info.version;
    j["mode"] = kModes[std::max(0, std::min(2, info.mode))];
    j["followHost"] = info.followHost;
    j["bpm"] = s.bpm;
    j["patterns"] = int(s.patterns.size());
    j["currentPattern"] = s.currentPattern + 1;
    j["songMode"] = s.songMode;
    j["layout"] = s.layout.empty() ? std::string("multi") : s.layout;
    j["wantCatalog"] = info.wantCatalog;
    J tracks = J::array();
    for (int t = 0; t < s.trackCount(); ++t) {
        const auto& tr = s.tracks[size_t(t)];
        J tj;
        tj["track"] = t + 1;
        tj["name"] = tr.name;
        tj["midiChannel"] = tr.midiChannel;
        tj["ownOutput"] = tr.ownOutput;
        // the plugin's output pins: main = channels 1-2; track t's own pair = 3 + 2t / 4 + 2t
        tj["outputPins"] = tr.ownOutput ? J::array({3 + 2 * t, 4 + 2 * t}) : J::array({1, 2});
        const auto& snd = s.trackSound(t);
        tj["engine"] = tr.ext.enabled ? std::string("external") : snd.engine;
        if (!tr.ext.enabled && snd.preset >= 0) tj["preset"] = snd.name;
        tj["external"] = extToJson(tr.ext);
        J lanes = J::array();
        for (int k = 0; k < int(tr.autoParams.size()) && k < kAutoLanes; ++k) {
            J lj{{"lane", k + 1}, {"id", tr.autoParams[size_t(k)]}, {"label", s.laneLabel(t, k)}, {"hostParam", hostParamName(t, k)}};
            const int ei = extParamIndex(tr.autoParams[size_t(k)]);
            if (ei >= 0 && ei < int(tr.ext.params.size())) {
                lj["kind"] = extKindName(tr.ext.params[size_t(ei)].kind);
                lj["number"] = tr.ext.params[size_t(ei)].number;
            }
            bool curve = false;
            for (const auto& p : s.patterns) curve = curve || p.curve(t, k) != nullptr;
            lj["hasCurve"] = curve;
            lanes.push_back(lj);
        }
        tj["lanes"] = lanes;
        tracks.push_back(tj);
    }
    j["tracks"] = tracks;
    j["lastCommand"] = {{"seq", info.lastSeq}, {"ok", info.lastOk}, {"message", info.lastMessage}};
    return j;
}

}  // namespace mt
