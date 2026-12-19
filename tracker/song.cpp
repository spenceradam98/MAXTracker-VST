#include "song.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "maxdesk/synth.hpp"

namespace mt {

using J = nlohmann::ordered_json;

const DrumVoice kDrumVoiceTable[kDrumVoices] = {
    {"dBd", "BD", 36}, {"dSd", "SD", 38}, {"dLt", "LT", 43}, {"dMt", "MT", 47}, {"dHt", "HT", 50}, {"dRs", "RS", 37},
    {"dCp", "CP", 39}, {"dCh", "CH", 42}, {"dOh", "OH", 46}, {"dCr", "CR", 49}, {"dRd", "RD", 51},
};

namespace {

const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kBasic[] = {"square", "sawtooth", "triangle", "sine", "fm", "noise", "kick"};
const uint32_t kTrackColours[16] = {0xff4ad9d9, 0xffe06aa6, 0xffe8d168, 0xff7bd88f, 0xffe88a4a, 0xff9a7be0,
                                    0xff5ab8e0, 0xffe85a7a, 0xffb8e05a, 0xffe0b85a, 0xff5ae8c0, 0xffa05ae8,
                                    0xffe05a5a, 0xff5a8be0, 0xff8be05a, 0xffe05ab8};

// number|null|"" → int (or def)
int num(const J& j, const char* key, int def = -1) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def;
    if (it->is_number()) return int(std::lround(it->get<double>()));
    if (it->is_string()) {
        const auto s = it->get<std::string>();
        if (s.empty()) return def;
        try { return std::stoi(s); } catch (...) { return def; }
    }
    if (it->is_boolean()) return it->get<bool>() ? 1 : 0;
    return def;
}
double numd(const J& j, const char* key, double def) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return def;
    return it->get<double>();
}
std::string str(const J& j, const char* key, const std::string& def = {}) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return def;
    return it->get<std::string>();
}
bool flag(const J& j, const char* key, bool def = false) {
    auto it = j.find(key);
    if (it == j.end()) return def;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number()) return it->get<double>() != 0;
    return def;
}
uint32_t parseColour(const std::string& s, uint32_t def) {
    if (s.size() == 7 && s[0] == '#') {
        try { return 0xff000000u | uint32_t(std::stoul(s.substr(1), nullptr, 16)); } catch (...) {}
    }
    return def;
}
std::string colourText(uint32_t c) {
    char b[8];
    std::snprintf(b, sizeof b, "#%06x", unsigned(c & 0xffffff));
    return b;
}
int clampi(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

void readFx(const J& j, const char* key, char out[3]) {
    out[0] = out[1] = out[2] = 0;
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return;
    const auto s = it->get<std::string>();
    for (size_t i = 0; i < 2 && i < s.size(); ++i) out[i] = char(std::toupper(static_cast<unsigned char>(s[i])));
}

Step stepFromJson(const J& j) {
    Step s;
    if (!j.is_object()) return s;
    s.note = int16_t(parseNote(str(j, "note", "---")));
    const int ins = num(j, "inst");
    s.inst = int16_t(ins >= 1 && ins <= kBankSlots ? ins : -1);
    auto lane = [&](const char* k, int lo, int hi) { const int v = num(j, k); return int16_t(v < 0 ? -1 : clampi(v, lo, hi)); };
    s.vol = lane("vol", 0, 127);
    s.pr = lane("pr", 0, 100);
    s.cc1 = lane("cc1", 0, 127);
    s.ccv1 = lane("ccv1", 0, 127);
    s.cc2 = lane("cc2", 0, 127);
    s.ccv2 = lane("ccv2", 0, 127);
    readFx(j, "fx1", s.fx1);
    readFx(j, "fx2", s.fx2);
    s.fv1 = lane("fxVal1", 0, 127);
    s.fv2 = lane("fxVal2", 0, 127);
    readFx(j, "fx3", s.fx3);
    readFx(j, "fx4", s.fx4);
    s.fv3 = lane("fxVal3", 0, 127);
    s.fv4 = lane("fxVal4", 0, 127);
    // chord: "SYMBOL|0.4.7"
    const auto ch = str(j, "chord");
    if (!ch.empty()) {
        const auto bar = ch.find('|');
        s.chordSym = bar == std::string::npos ? std::string() : ch.substr(0, bar);
        const std::string iv = bar == std::string::npos ? ch : ch.substr(bar + 1);
        size_t p = 0;
        while (p <= iv.size() && s.chordN < 8) {
            const auto q = iv.find('.', p);
            const auto part = iv.substr(p, q == std::string::npos ? std::string::npos : q - p);
            try { if (!part.empty()) s.chord[size_t(s.chordN++)] = int8_t(clampi(std::stoi(part), 0, 48)); } catch (...) {}
            if (q == std::string::npos) break;
            p = q + 1;
        }
        if (s.chordN < 2) s.chordN = 0;
    }
    for (int d = 0; d < kDrumVoices; ++d) {
        const int v = num(j, kDrumVoiceTable[d].lane, 0);
        s.drums[size_t(d)] = uint8_t(clampi(v, 0, 127));
    }
    // the plugin's automation lanes (the app's macro lanes are mapped onto them in songFromJson)
    if (auto a = j.find("auto"); a != j.end() && a->is_array())
        for (int k = 0; k < kAutoLanes && k < int(a->size()); ++k)
            if ((*a)[size_t(k)].is_number()) s.au[size_t(k)] = int16_t(clampi((*a)[size_t(k)].get<int>(), 0, 127));
    return s;
}

J stepToJson(const Step& s) {
    J j;
    j["note"] = s.note == kNoteOff ? std::string("off") : s.note < 0 ? std::string("---") : noteName(s.note);
    auto lane = [&](const char* k, int v) { if (v < 0) j[k] = nullptr; else j[k] = v; };
    lane("inst", s.inst);
    lane("vol", s.vol);
    lane("pr", s.pr);
    lane("cc1", s.cc1);
    lane("ccv1", s.ccv1);
    lane("cc2", s.cc2);
    lane("ccv2", s.ccv2);
    j["nrpn"] = nullptr;
    j["nrpnVal"] = nullptr;
    if (s.fx1[0]) j["fx1"] = std::string(s.fx1); else j["fx1"] = nullptr;
    lane("fxVal1", s.fv1);
    if (s.fx2[0]) j["fx2"] = std::string(s.fx2); else j["fx2"] = nullptr;
    lane("fxVal2", s.fv2);
    // FX3 / FX4 only when used (the web app has two FX lanes and leaves these keys alone)
    if (s.fx3[0]) j["fx3"] = std::string(s.fx3);
    if (s.fv3 >= 0) j["fxVal3"] = s.fv3;
    if (s.fx4[0]) j["fx4"] = std::string(s.fx4);
    if (s.fv4 >= 0) j["fxVal4"] = s.fv4;
    if (s.chordN >= 2) {
        std::string iv;
        for (int i = 0; i < s.chordN; ++i) iv += (i ? "." : "") + std::to_string(int(s.chord[size_t(i)]));
        j["chord"] = (s.chordSym.empty() ? std::string("?") : s.chordSym) + "|" + iv;
    }
    for (int d = 0; d < kDrumVoices; ++d)
        if (s.drums[size_t(d)]) j[kDrumVoiceTable[d].lane] = int(s.drums[size_t(d)]);
    if (std::any_of(s.au.begin(), s.au.end(), [](int16_t v) { return v >= 0; })) {
        J a = J::array();
        int last = kAutoLanes - 1;  // up to the last lane with a value
        while (last > 0 && s.au[size_t(last)] < 0) --last;
        for (int k = 0; k <= last; ++k) { const auto v = s.au[size_t(k)]; if (v < 0) a.push_back(nullptr); else a.push_back(v); }
        j["auto"] = a;
    }
    return j;
}

// A bank slot or a track's sample → Sound
void readSampleFields(const J& j, Sound& snd, std::vector<std::string>* warn, const std::string& where) {
    snd.b64 = str(j, "b64");
    snd.rootFreq = numd(j, "rootFreq", snd.rootFreq);
    if (!(snd.rootFreq > 1)) snd.rootFreq = 261.6255653005986;
    snd.start = std::max(0.0, numd(j, "start", 0));
    snd.end = std::max(0.0, numd(j, "end", 0));
    if (auto k = j.find("keys"); k != j.end() && k->is_array())
        for (const auto& key : *k)
            if (key.is_object()) snd.keys.emplace_back(std::max(0.0, numd(key, "start", 0)), std::max(0.0, numd(key, "end", 0)));
    if (!snd.b64.empty()) {
        const auto bytes = base64Decode(snd.b64);
        snd.sample = decodeWav(bytes.data(), bytes.size());
        if (!snd.sample && warn) warn->push_back(where + ": its embedded sample could not be read");
    } else if (warn) {
        warn->push_back(where + ": the sample is not embedded in the project (save it from MAX Tracker with samples)");
    }
}

Sound slotFromJson(const J& j, std::vector<std::string>* warn, int slotNo) {
    Sound snd;
    if (!j.is_object()) return snd;
    snd.extra = j;
    const auto type = str(j, "type");
    snd.name = str(j, "name");
    if (type == "synth") {
        snd.engine = str(j, "engine", "maxsynth");
        if (snd.engine == "mc303drums") snd.engine = "mc303";
        if (auto p = j.find("synth"); p != j.end() && p->is_object()) snd.patch = *p;
        if (!snd.isSynthEngine() && !snd.isBasic()) {
            if (warn) warn->push_back("Slot " + std::to_string(slotNo) + ": engine \"" + snd.engine + "\" is not in the plugin; it plays MAX SYNTH");
            snd.engine = "maxsynth";
            snd.patch = J::object();
        }
    } else if (type == "vst") {
        if (warn) warn->push_back("Slot " + std::to_string(slotNo) + " is a VST bridge slot: put that plugin on its own Reaper track");
        snd = Sound{};
        return snd;
    } else if (j.contains("b64") || j.contains("file_uri") || type == "sample" || j.contains("keys")) {
        snd.engine = "sample";
        readSampleFields(j, snd, warn, "Slot " + std::to_string(slotNo));
    } else {
        return Sound{};
    }
    for (const char* k : {"type", "engine", "name", "synth", "b64", "rootFreq", "start", "end", "keys"}) snd.extra.erase(k);
    return snd;
}

J slotToJson(const Sound& snd) {
    if (!snd.valid()) return nullptr;
    J j = snd.extra.is_object() ? snd.extra : J::object();
    if (snd.isSample()) {
        j["type"] = "sample";
        j["name"] = snd.name;
        if (!snd.b64.empty()) j["b64"] = snd.b64;
        else if (snd.sample) j["b64"] = encodeWav16(*snd.sample);
        j["rootFreq"] = snd.rootFreq;
        if (snd.start > 0) j["start"] = snd.start;
        if (snd.end > 0) j["end"] = snd.end;
        if (!snd.keys.empty()) {
            J ks = J::array();
            for (const auto& [a, b] : snd.keys) ks.push_back({{"start", a}, {"end", b}});
            j["keys"] = ks;
        }
    } else {
        j["type"] = "synth";
        j["engine"] = snd.engine;
        j["name"] = snd.name;
        j["synth"] = snd.patch.is_object() ? snd.patch : J::object();
    }
    return j;
}

}  // namespace

// ---- Step ----------------------------------------------------------------------------------------------------------
bool Step::empty() const {
    return note == kNoteEmpty && inst < 0 && vol < 0 && pr < 0 && cc1 < 0 && ccv1 < 0 && cc2 < 0 && ccv2 < 0 && !fx1[0] &&
           !fx2[0] && fv1 < 0 && fv2 < 0 && !fx3[0] && !fx4[0] && fv3 < 0 && fv4 < 0 && !hasDrums() && std::all_of(au.begin(), au.end(), [](int16_t v) { return v < 0; });
}
bool Step::hasDrums() const {
    for (auto d : drums)
        if (d) return true;
    return false;
}
int Step::fx(const char* code) const {
    if (fx1[0] == code[0] && fx1[1] == code[1]) return fv1 < 0 ? 0 : fv1;
    if (fx2[0] == code[0] && fx2[1] == code[1]) return fv2 < 0 ? 0 : fv2;
    if (fx3[0] == code[0] && fx3[1] == code[1]) return fv3 < 0 ? 0 : fv3;
    if (fx4[0] == code[0] && fx4[1] == code[1]) return fv4 < 0 ? 0 : fv4;
    return -1;
}

void Pattern::resize(int trackCount, int len) {
    len = clampi(len, 1, kMaxSteps);
    length = len;
    tracks.resize(size_t(std::max(0, trackCount)));
    for (auto& t : tracks) t.resize(size_t(len));
    curves.resize(size_t(std::max(0, trackCount)));
}

// ---- external instruments ------------------------------------------------------------------------------------------
const char* extKindName(ExtParam::Kind k) {
    switch (k) {
        case ExtParam::CC: return "CC";
        case ExtParam::CC14: return "CC14";
        case ExtParam::PitchBend: return "PB";
        case ExtParam::Aftertouch: return "AT";
        case ExtParam::Program: return "PC";
        case ExtParam::NRPN: return "NRPN";
        default: return "CC";
    }
}
ExtParam::Kind extKindFromName(const std::string& s) {
    for (int k = 0; k < ExtParam::KindCount; ++k)
        if (s == extKindName(ExtParam::Kind(k))) return ExtParam::Kind(k);
    return ExtParam::CC;
}
const std::vector<int>& extFreeCcs() {
    static const std::vector<int> v = [] {
        std::vector<int> o;
        auto skip = [](int c) {
            return c == 0 || c == 1 || c == 2 || c == 4 || c == 6 || c == 7 || c == 8 || c == 10 || c == 11 || (c >= 32 && c <= 63) ||
                   (c >= 64 && c <= 69) || (c >= 96 && c <= 101) || c >= 120;
        };
        for (int c = 3; c < 120; ++c)
            if (!skip(c)) o.push_back(c);
        return o;
    }();
    return v;
}
std::string extParamId(int i) { return "ext:" + std::to_string(i); }
int extParamIndex(const std::string& id) {
    if (id.size() < 5 || id.compare(0, 4, "ext:") != 0) return -1;
    try {
        const int i = std::stoi(id.substr(4));
        return i >= 0 && i < kMaxExtParams ? i : -1;
    } catch (...) { return -1; }
}

Song Song::externalLayout(int n, int steps) {
    Song s = blank(std::max(1, std::min(kMaxTracks, n)), steps);
    for (int i = 0; i < s.trackCount(); ++i) {
        auto& t = s.tracks[size_t(i)];
        t.ext.enabled = true;
        t.midiChannel = i + 1;
        if (n == 1) t.name = "MIDI";
    }
    return s;
}

std::string Song::laneLabel(int t, int k) const {
    if (t < 0 || t >= trackCount()) return {};
    const auto& tr = tracks[size_t(t)];
    if (k < 0 || k >= int(tr.autoParams.size())) return {};
    const auto& id = tr.autoParams[size_t(k)];
    if (id.empty()) return {};
    if (const int ei = extParamIndex(id); ei >= 0)
        return ei < int(tr.ext.params.size()) && !tr.ext.params[size_t(ei)].name.empty() ? tr.ext.params[size_t(ei)].name
                                                                                         : "EXT " + std::to_string(ei + 1);
    const auto& snd = trackSound(t);
    if (const auto* spec = maxdesk::synth::engine(snd.engine))
        if (const int pi = spec->index(id); pi >= 0 && !spec->params[size_t(pi)].label.empty()) return spec->params[size_t(pi)].label;
    return id;
}

// ---- Sound ---------------------------------------------------------------------------------------------------------
bool Sound::isSynthEngine() const { return !engine.empty() && maxdesk::synth::engine(engine) != nullptr; }
bool Sound::isBasic() const {
    for (const char* b : kBasic)
        if (engine == b) return true;
    return false;
}

// ---- Song ----------------------------------------------------------------------------------------------------------
Song Song::blank(int tracks, int steps) {
    Song s;
    for (int i = 0; i < tracks; ++i) s.addTrack();
    s.addPattern(steps);
    s.order = {0};
    return s;
}

void Song::addTrack() {
    if (int(tracks.size()) >= kMaxTracks) return;
    const int i = int(tracks.size());
    Track t;
    char nm[16];
    std::snprintf(nm, sizeof nm, "TRK%02d", i + 1);
    t.name = nm;
    t.colour = kTrackColours[i % 16];
    t.midiChannel = i + 1;
    t.own.engine = "maxsynth";
    t.own.name = "MAX SYNTH";
    t.own.patch = J::object();
    tracks.push_back(std::move(t));
    for (auto& p : patterns) p.resize(int(tracks.size()), p.length);
}

void Song::removeTrack(int t) {
    if (t < 0 || t >= int(tracks.size()) || tracks.size() <= 1) return;
    tracks.erase(tracks.begin() + t);
    for (auto& p : patterns) {
        if (t < int(p.tracks.size())) p.tracks.erase(p.tracks.begin() + t);
        if (t < int(p.curves.size())) p.curves.erase(p.curves.begin() + t);
    }
}

int Song::addPattern(int len, int afterIndex) {
    if (int(patterns.size()) >= kMaxPatterns) return int(patterns.size()) - 1;
    Pattern p;
    p.resize(int(tracks.size()), len);
    const int at = afterIndex < 0 || afterIndex >= int(patterns.size()) ? int(patterns.size()) : afterIndex + 1;
    patterns.insert(patterns.begin() + at, std::move(p));
    for (auto& o : order)
        if (o >= at) ++o;
    return at;
}

int Song::clonePattern(int index) {
    if (index < 0 || index >= int(patterns.size()) || int(patterns.size()) >= kMaxPatterns) return index;
    Pattern copy = patterns[size_t(index)];
    patterns.insert(patterns.begin() + index + 1, std::move(copy));
    for (auto& o : order)
        if (o > index) ++o;
    return index + 1;
}

void Song::removePattern(int index) {
    if (index < 0 || index >= int(patterns.size()) || patterns.size() <= 1) return;
    patterns.erase(patterns.begin() + index);
    std::vector<int> o2;
    for (int o : order)
        if (o != index) o2.push_back(o > index ? o - 1 : o);
    order = o2;
    clampOrder();
}

void Song::clampOrder() {
    std::vector<int> o2;
    for (int o : order)
        if (o >= 0 && o < int(patterns.size())) o2.push_back(o);
    if (o2.empty()) o2.push_back(0);
    order = o2;
    currentPattern = clampi(currentPattern, 0, std::max(0, int(patterns.size()) - 1));
}

int Song::trackSlot(int t) const {
    if (t < 0 || t >= int(tracks.size())) return -1;
    const int di = tracks[size_t(t)].defaultInst;
    return di >= 1 && di <= kBankSlots ? di - 1 : -1;
}

const Sound& Song::trackSound(int t) const {
    static const Sound none;
    if (t < 0 || t >= int(tracks.size())) return none;
    const int slot = trackSlot(t);
    return slot >= 0 ? bank[size_t(slot)] : tracks[size_t(t)].own;
}

int Song::addAutoLane(int t, const std::string& paramId) {
    if (t < 0 || t >= int(tracks.size()) || paramId.empty()) return -1;
    auto& ap = tracks[size_t(t)].autoParams;
    for (size_t k = 0; k < ap.size(); ++k)
        if (ap[k] == paramId) return int(k);
    for (size_t k = 0; k < ap.size(); ++k)  // an unbound lane is reused
        if (ap[k].empty()) { ap[k] = paramId; return int(k); }
    if (int(ap.size()) >= kAutoLanes) return -1;
    ap.push_back(paramId);
    return int(ap.size()) - 1;
}

void Song::removeAutoLane(int t, int k) {
    if (t < 0 || t >= int(tracks.size())) return;
    auto& ap = tracks[size_t(t)].autoParams;
    if (k < 0 || k >= int(ap.size())) return;
    ap.erase(ap.begin() + k);
    for (auto& p : patterns) {
        if (t >= int(p.tracks.size())) continue;
        for (auto& st : p.tracks[size_t(t)]) {
            for (int i = k; i + 1 < kAutoLanes; ++i) st.au[size_t(i)] = st.au[size_t(i + 1)];
            st.au[size_t(kAutoLanes - 1)] = -1;
        }
        if (t < int(p.curves.size())) {
            auto& c = p.curves[size_t(t)];
            for (int i = k; i + 1 < kAutoLanes; ++i) c[size_t(i)] = std::move(c[size_t(i + 1)]);
            c[size_t(kAutoLanes - 1)] = Envelope{};
        }
    }
}

namespace {
struct AppLanes { const char* engine; const char* params[kAppMacroLanes]; };
const AppLanes kAppLanes[] = {
#include "app_lanes.inc"
};
}  // namespace

const std::string& appMacroParam(const std::string& engine, int lane) {
    static const std::string empty;
    static const auto table = [] {
        std::vector<std::pair<std::string, std::array<std::string, kAppMacroLanes>>> t;
        for (const auto& e : kAppLanes) {
            std::array<std::string, kAppMacroLanes> a;
            for (int i = 0; i < kAppMacroLanes; ++i) a[size_t(i)] = e.params[i];
            t.emplace_back(e.engine, a);
        }
        return t;
    }();
    if (lane < 0 || lane >= kAppMacroLanes) return empty;
    for (const auto& e : table)
        if (e.first == engine) return e.second[size_t(lane)];
    return empty;
}

int appMacroLane(const std::string& engine, const std::string& param) {
    if (param.empty()) return -1;
    for (int i = 0; i < kAppMacroLanes; ++i)
        if (appMacroParam(engine, i) == param) return i;
    return -1;
}

const Sound* Song::soundFor(int t, const Step& s, int* slotOut) const {
    if (slotOut) *slotOut = -1;
    if (t < 0 || t >= int(tracks.size())) return nullptr;
    const auto& tr = tracks[size_t(t)];
    const int ins = s.inst >= 1 ? s.inst : tr.defaultInst;
    if (ins >= 1 && ins <= kBankSlots) {
        // A step naming an empty slot stays silent (the app does the same).
        if (!bank[size_t(ins - 1)].valid()) return nullptr;
        if (slotOut) *slotOut = ins - 1;
        return &bank[size_t(ins - 1)];
    }
    return tr.own.valid() ? &tr.own : nullptr;
}

// ---- notes ---------------------------------------------------------------------------------------------------------
std::string noteName(int m) {
    if (m < 0 || m > 127) return "---";
    const char* n = kNoteNames[m % 12];
    const int oct = m / 12 - 1;
    return std::strlen(n) == 2 ? std::string(n) + std::to_string(oct) : std::string(n) + "-" + std::to_string(oct);
}

int parseNote(const std::string& s) {
    if (s == "off" || s == "OFF" || s == "===") return kNoteOff;
    if (s.size() < 3 || s == "---") return kNoteEmpty;
    int idx = -1;
    std::string oct;
    const std::string up = [&] { std::string u = s; for (auto& c : u) c = char(std::toupper(static_cast<unsigned char>(c))); return u; }();
    if (up[1] == '#') {
        for (int i = 0; i < 12; ++i)
            if (up.compare(0, 2, kNoteNames[i]) == 0 && std::strlen(kNoteNames[i]) == 2) idx = i;
        oct = up.substr(2);
    } else {
        for (int i = 0; i < 12; ++i)
            if (up[0] == kNoteNames[i][0] && std::strlen(kNoteNames[i]) == 1) idx = i;
        oct = up[1] == '-' ? up.substr(2) : up.substr(1);  // "C-4", "C--1" (octave -1), "C4"
    }
    if (idx < 0 || oct.empty()) return kNoteEmpty;
    try {
        const int o = std::stoi(oct);
        const int m = idx + (o + 1) * 12;
        return m >= 0 && m <= 127 ? m : kNoteEmpty;
    } catch (...) { return kNoteEmpty; }
}

// ---- curves and external targets in JSON -----------------------------------------------------------------------------
J envelopeToJson(const Envelope& e) {
    J a = J::array();
    for (const auto& p : e.pts) {
        J q = J::array({std::round(p.x * 10000.0) / 10000.0, std::round(p.y * 10000.0) / 10000.0});
        if (p.tension != 0 || p.hold) q.push_back(std::round(p.tension * 1000.0) / 1000.0);
        if (p.hold) q.push_back(1);
        a.push_back(q);
    }
    return a;
}

Envelope envelopeFromJson(const J& a, float length) {
    Envelope e;
    if (!a.is_array()) return e;
    for (const auto& q : a) {
        if (!q.is_array() || q.size() < 2 || !q[0].is_number() || !q[1].is_number()) continue;
        CurvePoint p;
        p.x = q[0].get<float>();
        p.y = q[1].get<float>();
        if (q.size() > 2 && q[2].is_number()) p.tension = q[2].get<float>();
        if (q.size() > 3 && q[3].is_number()) p.hold = q[3].get<double>() != 0;
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.tension)) continue;
        e.pts.push_back(p);
        if (e.pts.size() >= 8192) break;
    }
    e.clamp(std::max(1.f, length));
    return e;
}

J extToJson(const ExtTarget& x) {
    J ps = J::array();
    for (const auto& p : x.params) {
        J pj{{"name", p.name}, {"kind", extKindName(p.kind)}, {"number", p.number}};
        if (p.fxParam >= 0) pj["fxParam"] = p.fxParam;
        if (!p.fxGuid.empty()) pj["fxGuid"] = p.fxGuid;
        ps.push_back(pj);
    }
    J j{{"enabled", x.enabled}, {"fxName", x.fxName}, {"preset", x.preset}, {"program", x.program}, {"bankMsb", x.bankMsb}, {"params", ps}};
    if (!x.reach.empty()) {
        J r = J::array();
        for (const auto& f : x.reach) {
            J pl = J::array();
            for (const auto& [i, n] : f.params) pl.push_back(J::array({i, n}));
            r.push_back({{"name", f.name}, {"guid", f.guid}, {"where", f.where}, {"params", pl}});
        }
        j["reach"] = r;
    }
    return j;
}

std::vector<FxPlugin> reachFromJson(const J& a) {
    std::vector<FxPlugin> out;
    if (!a.is_array()) return out;
    for (const auto& fj : a) {
        if (!fj.is_object() || out.size() >= 64) continue;
        FxPlugin f;
        f.name = str(fj, "name");
        f.guid = str(fj, "guid");
        f.where = str(fj, "where");
        if (auto ps = fj.find("params"); ps != fj.end() && ps->is_array())
            for (const auto& p : *ps) {
                if (f.params.size() >= 4096) break;
                if (p.is_array() && p.size() >= 2 && p[0].is_number() && p[1].is_string()) f.params.emplace_back(p[0].get<int>(), p[1].get<std::string>());
                else if (p.is_object()) f.params.emplace_back(num(p, "index", -1), str(p, "name"));
            }
        out.push_back(std::move(f));
    }
    return out;
}

int ExtTarget::paramFor(const FxPlugin& fx, int fxParam, const std::string& name) {
    for (size_t i = 0; i < params.size(); ++i)
        if (params[i].fxParam == fxParam && (params[i].fxGuid == fx.guid || (params[i].fxGuid.empty() && reach.size() <= 1))) {
            params[i].fxGuid = fx.guid;
            enabled = true;
            return int(i);
        }
    if (int(params.size()) >= kMaxExtParams) return -1;
    std::vector<bool> used(128, false);
    for (const auto& p : params)
        if (p.kind == ExtParam::CC && p.number >= 0 && p.number < 128) used[size_t(p.number)] = true;
    for (int cc : extFreeCcs())
        if (!used[size_t(cc)]) {
            ExtParam p;
            p.name = name.substr(0, 32);
            p.kind = ExtParam::CC;
            p.number = cc;
            p.fxParam = fxParam;
            p.fxGuid = fx.guid;
            params.push_back(p);
            enabled = true;
            if (fxName.empty()) fxName = fx.name.substr(0, 32);
            return int(params.size()) - 1;
        }
    return -1;
}

ExtTarget extFromJson(const J& j) {
    ExtTarget x;
    if (!j.is_object()) return x;
    x.enabled = flag(j, "enabled");
    x.fxName = str(j, "fxName");
    x.preset = str(j, "preset");
    x.program = clampi(num(j, "program", -1), -1, 127);
    x.bankMsb = clampi(num(j, "bankMsb", -1), -1, 127);
    if (auto ps = j.find("params"); ps != j.end() && ps->is_array())
        for (const auto& pj : *ps) {
            if (!pj.is_object() || int(x.params.size()) >= kMaxExtParams) continue;
            ExtParam p;
            p.name = str(pj, "name");
            p.kind = extKindFromName(str(pj, "kind", "CC"));
            const int maxNum = p.kind == ExtParam::NRPN ? 16383 : p.kind == ExtParam::CC14 ? 31 : 127;
            p.number = clampi(num(pj, "number", 0), 0, maxNum);
            p.fxParam = num(pj, "fxParam", -1);
            p.fxGuid = str(pj, "fxGuid");
            x.params.push_back(p);
        }
    if (auto r = j.find("reach"); r != j.end()) x.reach = reachFromJson(*r);
    return x;
}

// ---- the CONTROLLER matrix ------------------------------------------------------------------------------------------
const char* ctlKindName(CtlControl::Kind k) {
    switch (k) { case CtlControl::Fader: return "FADER"; case CtlControl::Knob: return "KNOB"; case CtlControl::Button: return "BUTTON";
                 case CtlControl::Pad: return "PAD"; default: return "?"; }
}
const char* ctlModeName(CtlControl::Mode m) {
    switch (m) { case CtlControl::Absolute: return "ABSOLUTE"; case CtlControl::Toggle: return "TOGGLE";
                 case CtlControl::Momentary: return "MOMENTARY"; case CtlControl::Velocity: return "VELOCITY"; default: return "?"; }
}

ControllerMap ControllerMap::max49() {
    ControllerMap m;
    m.device = "Akai MAX49";
    for (int kind = 0; kind < CtlControl::KindCount; ++kind)
        for (int i = 0; i < 8; ++i) {
            CtlControl c;
            c.kind = CtlControl::Kind(kind);
            c.name = std::string(ctlKindName(c.kind)) + " " + std::to_string(i + 1);
            c.mode = kind == CtlControl::Button ? CtlControl::Toggle : kind == CtlControl::Pad ? CtlControl::Velocity : CtlControl::Absolute;
            m.controls.push_back(std::move(c));
        }
    return m;
}

int ControllerMap::find(uint8_t status, int number) const {
    const int type = status & 0xF0, ch = (status & 0x0F) + 1;
    const CtlControl::Msg want = type == 0xB0 ? CtlControl::CC : (type == 0x90 || type == 0x80) ? CtlControl::Note : CtlControl::None;
    if (want == CtlControl::None) return -1;
    for (size_t i = 0; i < controls.size(); ++i) {
        const auto& c = controls[i];
        if (c.msg == want && c.number == number && (c.channel == 0 || c.channel == ch)) return int(i);
    }
    return -1;
}

J controllerToJson(const ControllerMap& m) {
    J cs = J::array();
    for (const auto& c : m.controls) {
        J tj = J::array();
        for (const auto& t : c.targets) tj.push_back({{"track", t.track + 1}, {"param", t.param}, {"lo", t.lo}, {"hi", t.hi}});
        cs.push_back({{"name", c.name}, {"kind", ctlKindName(c.kind)}, {"msg", c.msg == CtlControl::CC ? "CC" : c.msg == CtlControl::Note ? "NOTE" : ""},
                      {"channel", c.channel}, {"number", c.number}, {"mode", ctlModeName(c.mode)}, {"targets", tj}});
    }
    return {{"device", m.device}, {"absorb", m.absorb}, {"controls", cs}};
}

ControllerMap controllerFromJson(const J& j) {
    ControllerMap m;
    if (!j.is_object()) return ControllerMap::max49();
    m.device = str(j, "device", m.device);
    m.absorb = !j.contains("absorb") || flag(j, "absorb");
    if (auto cs = j.find("controls"); cs != j.end() && cs->is_array())
        for (const auto& cj : *cs) {
            if (!cj.is_object() || m.controls.size() >= 256) continue;
            CtlControl c;
            c.name = str(cj, "name");
            const auto kind = str(cj, "kind");
            for (int k = 0; k < CtlControl::KindCount; ++k)
                if (kind == ctlKindName(CtlControl::Kind(k))) c.kind = CtlControl::Kind(k);
            const auto msg = str(cj, "msg");
            c.msg = msg == "CC" ? CtlControl::CC : msg == "NOTE" ? CtlControl::Note : CtlControl::None;
            c.channel = clampi(num(cj, "channel", 0), 0, 16);
            c.number = num(cj, "number", -1);
            if (c.number > 127) c.number = -1;
            const auto mode = str(cj, "mode");
            for (int k = 0; k < CtlControl::ModeCount; ++k)
                if (mode == ctlModeName(CtlControl::Mode(k))) c.mode = CtlControl::Mode(k);
            if (auto ts = cj.find("targets"); ts != cj.end() && ts->is_array())
                for (const auto& tj : *ts) {
                    if (!tj.is_object()) continue;
                    CtlTarget t;
                    t.track = clampi(num(tj, "track", 1), 1, kMaxTracks) - 1;
                    t.param = str(tj, "param");
                    t.lo = float(std::max(0.0, std::min(1.0, numd(tj, "lo", 0))));
                    t.hi = float(std::max(0.0, std::min(1.0, numd(tj, "hi", 1))));
                    if (!t.param.empty()) c.targets.push_back(t);
                }
            m.controls.push_back(std::move(c));
        }
    return m;
}

// ---- project files -------------------------------------------------------------------------------------------------
Song songFromJson(const J& j, std::vector<std::string>* warn) {
    if (!j.is_object()) throw std::runtime_error("That file is not a MAX Tracker project");
    const auto fmt = str(j, "format");
    if (!fmt.empty() && fmt != "maxtracker-project") throw std::runtime_error("That file is not a MAX Tracker project (" + fmt + ")");
    auto pats = j.find("patterns");
    if (pats == j.end() || !pats->is_array() || pats->empty()) throw std::runtime_error("That project has no patterns");

    Song s;
    s.extra = j;
    s.bpm = std::max(20.0, std::min(999.0, numd(j, "bpm", 120)));
    s.songMode = str(j, "playMode") == "song";
    s.masterVolume = float(std::max(0.0, std::min(2.0, numd(j, "masterVolume", 1.0))));
    if (auto pl = j.find("plugin"); pl != j.end() && pl->is_object()) {
        s.currentPattern = num(*pl, "currentPattern", 0);
        s.layout = str(*pl, "layout");
        if (auto c = pl->find("controller"); c != pl->end() && c->is_object()) s.controller = controllerFromJson(*c);
    }

    // tracks
    int trackCount = 0;
    if (auto tj = j.find("tracks"); tj != j.end() && tj->is_array()) trackCount = int(tj->size());
    for (const auto& p : *pats)
        if (auto t = p.find("tracks"); p.is_object() && t != p.end() && t->is_array()) trackCount = std::max(trackCount, int(t->size()));
    if (trackCount > kMaxTracks && warn) warn->push_back("Only the first 16 tracks are kept");
    trackCount = clampi(trackCount, 1, kMaxTracks);
    const J tracksJ = j.contains("tracks") && j["tracks"].is_array() ? j["tracks"] : J::array();
    std::vector<bool> pluginLanes(size_t(trackCount), false);  // the track has the plugin's own lane list
    for (int i = 0; i < trackCount; ++i) {
        s.addTrack();
        auto& tr = s.tracks.back();
        const J tj = i < int(tracksJ.size()) && tracksJ[size_t(i)].is_object() ? tracksJ[size_t(i)] : J::object();
        tr.extra = tj;
        tr.name = str(tj, "name", tr.name);
        tr.colour = parseColour(str(tj, "nameColor"), tr.colour);
        tr.volume = float(std::max(0.0, std::min(1.5, numd(tj, "volume", 0.8))));
        tr.pan = float(std::max(-1.0, std::min(1.0, numd(tj, "pan", 0))));
        tr.mute = flag(tj, "mute");
        tr.solo = flag(tj, "solo");
        const int ch = num(tj, "midiChannel", 0);
        tr.midiChannel = ch >= 1 && ch <= 16 ? ch : i + 1;
        const int di = num(tj, "defaultInst", -1);
        tr.defaultInst = di >= 1 && di <= kBankSlots ? di : -1;
        if (auto pl = tj.find("plugin"); pl != tj.end() && pl->is_object()) {
            tr.hold = flag(*pl, "hold");
            tr.ownOutput = flag(*pl, "ownOutput");
            const int pc = num(*pl, "midiChannel", 0);
            if (pc >= 1 && pc <= 16) tr.midiChannel = pc;
            if (auto ex = pl->find("external"); ex != pl->end() && ex->is_object()) tr.ext = extFromJson(*ex);
            if (auto al = pl->find("autoLanes"); al != pl->end() && al->is_array()) {
                pluginLanes[size_t(i)] = true;
                for (const auto& a : *al)
                    if (int(tr.autoParams.size()) < kAutoLanes) tr.autoParams.push_back(a.is_string() ? a.get<std::string>() : std::string());
            }
        }
        // own sound
        Sound own;
        own.engine = str(tj, "engine", "maxsynth");
        if (own.engine == "mc303drums") own.engine = "mc303";
        if (own.engine == "sample") {
            if (auto sj = tj.find("sample"); sj != tj.end() && sj->is_object()) {
                own.name = str(*sj, "name", own.name);
                readSampleFields(*sj, own, warn, "Track " + std::to_string(i + 1));
            }
            if (!own.sample) own.engine.clear();
        } else {
            if (auto p = tj.find("synth"); p != tj.end() && p->is_object()) own.patch = *p;
            if (auto pl = tj.find("plugin"); pl != tj.end() && pl->is_object())
                if (auto pp = pl->find("patch"); pp != pl->end() && pp->is_object()) own.patch = *pp;
            if (!own.isSynthEngine() && !own.isBasic()) {
                if (warn) warn->push_back("Track " + std::to_string(i + 1) + ": engine \"" + own.engine + "\" is not in the plugin; it plays MAX SYNTH");
                own.engine = "maxsynth";
                own.patch = J::object();
            }
        }
        if (auto pl = tj.find("plugin"); pl != tj.end() && pl->is_object()) own.preset = num(*pl, "preset", -1);
        tr.own = std::move(own);
        for (const char* k : {"name", "nameColor", "volume", "pan", "mute", "solo", "midiChannel", "defaultInst", "engine", "synth", "sample", "plugin"})
            tr.extra.erase(k);
    }

    // patterns
    s.patterns.clear();
    for (const auto& pj : *pats) {
        if (int(s.patterns.size()) >= kMaxPatterns) {
            if (warn) warn->push_back("Only the first 128 patterns are kept");
            break;
        }
        Pattern p;
        int len = 1;
        const J tl = pj.is_object() && pj.contains("tracks") && pj["tracks"].is_array() ? pj["tracks"] : J::array();
        for (const auto& t : tl)
            if (t.is_array()) len = std::max(len, int(t.size()));
        if (len > kMaxSteps && warn) warn->push_back("Patterns longer than 256 steps are cut to 256");
        p.resize(trackCount, len);
        if (pj.is_object()) p.name = str(pj, "name");
        for (int t = 0; t < trackCount && t < int(tl.size()); ++t) {
            if (!tl[size_t(t)].is_array()) continue;
            const auto& steps = tl[size_t(t)];
            for (int k = 0; k < p.length && k < int(steps.size()); ++k) p.at(t, k) = stepFromJson(steps[size_t(k)]);
        }
        if (pj.is_object())
            if (auto pl = pj.find("plugin"); pl != pj.end() && pl->is_object())
                if (auto cj = pl->find("curves"); cj != pl->end() && cj->is_array())
                    for (const auto& c : *cj) {
                        const int t = num(c, "track", -1), k = num(c, "lane", -1);
                        if (t < 0 || t >= trackCount || k < 0 || k >= kAutoLanes) continue;
                        p.curves[size_t(t)][size_t(k)] = envelopeFromJson(c.value("points", J::array()), float(p.length));
                    }
        s.patterns.push_back(std::move(p));
    }

    // song order
    s.order.clear();
    if (auto so = j.find("song"); so != j.end() && so->is_array())
        for (const auto& o : *so) {
            if (o.is_number()) s.order.push_back(int(o.get<double>()));
            else if (o.is_object() && o.contains("pattern") && o["pattern"].is_number()) s.order.push_back(int(o["pattern"].get<double>()));
        }
    s.clampOrder();

    // bank
    if (auto b = j.find("bank"); b != j.end() && b->is_array())
        for (int i = 0; i < kBankSlots && i < int(b->size()); ++i) s.bank[size_t(i)] = slotFromJson((*b)[size_t(i)], warn, i + 1);
    if (auto pl = j.find("plugin"); pl != j.end() && pl->is_object())
        if (auto bp = pl->find("bankPresets"); bp != pl->end() && bp->is_array())
            for (int i = 0; i < kBankSlots && i < int(bp->size()); ++i)
                if ((*bp)[size_t(i)].is_number()) s.bank[size_t(i)].preset = (*bp)[size_t(i)].get<int>();

    // the app's macro lanes (macro1..macro32) → automation lanes on the parameters they drive in the app
    for (int t = 0; t < trackCount; ++t) {
        if (pluginLanes[size_t(t)]) continue;
        const auto& engine = s.trackSound(t).engine;
        const auto* spec = maxdesk::synth::engine(engine);
        bool dropped = false;
        for (size_t pi = 0; pi < s.patterns.size(); ++pi) {
            const auto& pj = (*pats)[pi];
            if (!pj.is_object() || !pj.contains("tracks") || !pj["tracks"].is_array() || t >= int(pj["tracks"].size())) continue;
            const auto& steps = pj["tracks"][size_t(t)];
            if (!steps.is_array()) continue;
            for (int k = 0; k < s.patterns[pi].length && k < int(steps.size()); ++k) {
                const auto& sj = steps[size_t(k)];
                if (!sj.is_object()) continue;
                for (int m = 0; m < kAppMacroLanes; ++m) {
                    const int v = num(sj, ("macro" + std::to_string(m + 1)).c_str());
                    if (v < 0) continue;
                    const auto& param = appMacroParam(engine, m);
                    const int lane = spec && !param.empty() && spec->index(param) >= 0 ? s.addAutoLane(t, param) : -1;
                    if (lane < 0) { dropped = true; continue; }
                    s.patterns[pi].at(t, k).au[size_t(lane)] = int16_t(clampi(v, 0, 127));
                }
            }
        }
        if (dropped && warn)
            warn->push_back("Track " + std::to_string(t + 1) + ": some macro lane automation has no parameter here (or more than 32 lanes) and was left out");
    }

    for (const char* k : {"format", "version", "savedAt", "bpm", "playMode", "masterVolume", "patterns", "song", "bank", "tracks", "plugin"})
        s.extra.erase(k);
    return s;
}

J songToJson(const Song& s) {
    J j;
    j["format"] = "maxtracker-project";
    j["version"] = 2;
    j["bpm"] = s.bpm;
    j["playMode"] = s.songMode ? "song" : "pattern";
    j["masterVolume"] = s.masterVolume;
    if (s.extra.is_object())
        for (auto it = s.extra.begin(); it != s.extra.end(); ++it) j[it.key()] = it.value();

    J pats = J::array();
    for (const auto& p : s.patterns) {
        J pj;
        if (!p.name.empty()) pj["name"] = p.name;
        J tl = J::array();
        for (size_t ti = 0; ti < p.tracks.size(); ++ti) {
            J steps = J::array();
            const int t = int(ti);
            const auto* tr = t < s.trackCount() ? &s.tracks[ti] : nullptr;
            const auto& engine = s.trackSound(t).engine;
            for (const auto& st : p.tracks[ti]) {
                steps.push_back(stepToJson(st));
                // the same values on the app's macro lanes, where the app has a lane for the parameter
                if (tr)
                    for (size_t k = 0; k < tr->autoParams.size() && k < size_t(kAutoLanes); ++k)
                        if (st.au[k] >= 0)
                            if (const int m = appMacroLane(engine, tr->autoParams[k]); m >= 0)
                                steps.back()["macro" + std::to_string(m + 1)] = int(st.au[k]);
            }
            tl.push_back(steps);
        }
        pj["tracks"] = tl;
        J curves = J::array();
        for (size_t ti = 0; ti < p.curves.size(); ++ti)
            for (int k = 0; k < kAutoLanes; ++k)
                if (!p.curves[ti][size_t(k)].empty())
                    curves.push_back({{"track", int(ti)}, {"lane", k}, {"points", envelopeToJson(p.curves[ti][size_t(k)])}});
        if (!curves.empty()) pj["plugin"] = {{"curves", curves}};
        pats.push_back(pj);
    }
    j["patterns"] = pats;
    j["song"] = s.order;

    J bank = J::array(), bankPresets = J::array();
    for (const auto& b : s.bank) {
        bank.push_back(slotToJson(b));
        bankPresets.push_back(b.preset);
    }
    j["bank"] = bank;

    J tracks = J::array();
    for (const auto& t : s.tracks) {
        J tj = t.extra.is_object() ? t.extra : J::object();
        tj["name"] = t.name;
        tj["nameColor"] = colourText(t.colour);
        tj["volume"] = t.volume;
        tj["pan"] = t.pan;
        tj["mute"] = t.mute;
        tj["solo"] = t.solo;
        if (t.defaultInst >= 1) tj["defaultInst"] = t.defaultInst; else tj["defaultInst"] = nullptr;
        if (t.own.isSample()) {
            tj["engine"] = "sample";
            J sj{{"name", t.own.name}, {"rootFreq", t.own.rootFreq}};
            if (!t.own.b64.empty()) sj["b64"] = t.own.b64;
            else if (t.own.sample) sj["b64"] = encodeWav16(*t.own.sample);
            tj["sample"] = sj;
        } else {
            tj["engine"] = t.own.engine.empty() ? std::string("maxsynth") : t.own.engine;
            if (t.own.isBasic()) tj["synth"] = t.own.patch.is_object() ? t.own.patch : J{{"modRatio", 2}, {"modIndex", 100}};
            else tj["synth"] = t.own.patch.is_object() ? t.own.patch : J::object();
        }
        if (!tj.contains("instMode")) tj["instMode"] = "inst";
        if (!tj.contains("midiChannel")) tj["midiChannel"] = 0;
        tj["plugin"] = {{"midiChannel", t.midiChannel}, {"hold", t.hold}, {"ownOutput", t.ownOutput}, {"preset", t.own.preset},
                        {"autoLanes", t.autoParams}};
        if (t.ext.enabled || !t.ext.params.empty() || !t.ext.fxName.empty()) tj["plugin"]["external"] = extToJson(t.ext);
        tracks.push_back(tj);
    }
    j["tracks"] = tracks;
    j["plugin"] = {{"currentPattern", s.currentPattern}, {"bankPresets", bankPresets}};
    if (!s.layout.empty()) j["plugin"]["layout"] = s.layout;
    j["plugin"]["controller"] = controllerToJson(s.controller);
    return j;
}

// ---- base64 / WAV --------------------------------------------------------------------------------------------------
std::vector<uint8_t> base64Decode(const std::string& in) {
    static int8_t T[256];
    static bool init = false;
    if (!init) {
        std::memset(T, -1, sizeof T);
        const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) T[uint8_t(a[i])] = int8_t(i);
        T[uint8_t('-')] = 62;
        T[uint8_t('_')] = 63;
        init = true;
    }
    // skip a data: URL prefix
    size_t start = 0;
    if (in.compare(0, 5, "data:") == 0) {
        const auto c = in.find(',');
        start = c == std::string::npos ? 0 : c + 1;
    }
    std::vector<uint8_t> out;
    out.reserve((in.size() - start) * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = start; i < in.size(); ++i) {
        const int8_t v = T[uint8_t(in[i])];
        if (v < 0) continue;
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(uint8_t((acc >> bits) & 0xff));
        }
    }
    return out;
}

std::string base64Encode(const uint8_t* d, size_t n) {
    const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((n + 2) / 3 * 4);
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = uint32_t(d[i]) << 16 | (i + 1 < n ? uint32_t(d[i + 1]) << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        out += a[(v >> 18) & 63];
        out += a[(v >> 12) & 63];
        out += i + 1 < n ? a[(v >> 6) & 63] : '=';
        out += i + 2 < n ? a[v & 63] : '=';
    }
    return out;
}

std::shared_ptr<SampleData> decodeWav(const uint8_t* d, size_t n) {
    auto rd16 = [&](size_t o) { return uint32_t(d[o]) | uint32_t(d[o + 1]) << 8; };
    auto rd32 = [&](size_t o) { return rd16(o) | rd16(o + 2) << 16; };
    if (n < 44 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) return nullptr;
    size_t p = 12;
    int fmt = 0, chans = 0, bits = 0;
    double rate = 0;
    const uint8_t* data = nullptr;
    size_t dataLen = 0;
    while (p + 8 <= n) {
        const uint32_t len = rd32(p + 4);
        const size_t body = p + 8;
        if (std::memcmp(d + p, "fmt ", 4) == 0 && body + 16 <= n) {
            fmt = int(rd16(body));
            chans = int(rd16(body + 2));
            rate = rd32(body + 4);
            bits = int(rd16(body + 14));
            if (fmt == 0xFFFE && len >= 26 && body + 26 <= n) fmt = int(rd16(body + 24));  // WAVE_FORMAT_EXTENSIBLE
        } else if (std::memcmp(d + p, "data", 4) == 0) {
            data = d + body;
            dataLen = std::min<size_t>(len, n - body);
            break;
        }
        p = body + len + (len & 1);
    }
    if (!data || chans < 1 || chans > 8 || rate < 1000 || (fmt != 1 && fmt != 3)) return nullptr;
    const int bps = bits / 8;
    if (bps < 1 || bps > 4 || (fmt == 3 && bits != 32)) return nullptr;
    const size_t frames = dataLen / size_t(bps * chans);
    auto out = std::make_shared<SampleData>();
    out->rate = rate;
    const int keep = std::min(chans, 2);
    out->ch.assign(size_t(keep), std::vector<float>(frames));
    for (size_t f = 0; f < frames; ++f)
        for (int c = 0; c < keep; ++c) {
            const uint8_t* s = data + (f * size_t(chans) + size_t(c)) * size_t(bps);
            float v = 0;
            if (fmt == 3) { uint32_t u = uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24; std::memcpy(&v, &u, 4); }
            else if (bps == 1) v = (float(s[0]) - 128.f) / 128.f;
            else if (bps == 2) v = float(int16_t(uint16_t(s[0] | s[1] << 8))) / 32768.f;
            else if (bps == 3) v = float(int32_t(uint32_t(s[0]) << 8 | uint32_t(s[1]) << 16 | uint32_t(s[2]) << 24) >> 8) / 8388608.f;
            else v = float(int32_t(uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24)) / 2147483648.f;
            out->ch[size_t(c)][f] = std::isfinite(v) ? v : 0.f;
        }
    return out;
}

std::string encodeWav16(const SampleData& s) {
    const int ch = int(s.ch.size());
    const size_t frames = s.frames();
    const uint32_t dataLen = uint32_t(frames * size_t(ch) * 2);
    std::vector<uint8_t> b(44 + dataLen);
    auto w16 = [&](size_t o, uint32_t v) { b[o] = uint8_t(v); b[o + 1] = uint8_t(v >> 8); };
    auto w32 = [&](size_t o, uint32_t v) { w16(o, v & 0xffff); w16(o + 2, v >> 16); };
    std::memcpy(&b[0], "RIFF", 4); w32(4, 36 + dataLen); std::memcpy(&b[8], "WAVEfmt ", 8);
    w32(16, 16); w16(20, 1); w16(22, uint32_t(ch)); w32(24, uint32_t(s.rate)); w32(28, uint32_t(s.rate) * uint32_t(ch) * 2);
    w16(32, uint32_t(ch * 2)); w16(34, 16); std::memcpy(&b[36], "data", 4); w32(40, dataLen);
    size_t o = 44;
    for (size_t f = 0; f < frames; ++f)
        for (int c = 0; c < ch; ++c) {
            const float v = std::max(-1.f, std::min(1.f, s.ch[size_t(c)][f]));
            w16(o, uint32_t(uint16_t(int16_t(std::lround(v * 32767.f)))));
            o += 2;
        }
    return base64Encode(b.data(), b.size());
}

}  // namespace mt
