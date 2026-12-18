#include "PluginProcessor.h"

#include <cmath>
#include <set>

#include "PluginEditor.h"
#include "presets.hpp"

namespace {

}  // namespace

juce::AudioProcessor::BusesProperties MaxTrackerProcessor::makeBuses() {
    auto b = BusesProperties().withOutput("Main", juce::AudioChannelSet::stereo(), true);
    for (int t = 0; t < mt::kMaxTracks; ++t) b = b.withOutput("Track " + juce::String(t + 1), juce::AudioChannelSet::stereo(), false);
    return b;
}

namespace {

// Web Audio's StereoPannerNode (equal power), which the app's channel strips use.
inline void panGains(float pan, float& ll, float& rl, float& lr, float& rr) {
    // out L = in L * ll + in R * rl ; out R = in L * lr + in R * rr
    pan = juce::jlimit(-1.f, 1.f, pan);
    const float half = juce::MathConstants<float>::halfPi;
    if (pan <= 0) {
        const float x = pan + 1.f;
        ll = 1.f; rl = std::cos(x * half); lr = 0.f; rr = std::sin(x * half);
    } else {
        const float x = pan;
        ll = std::cos(x * half); rl = 0.f; lr = std::sin(x * half); rr = 1.f;
    }
}

}  // namespace

// A host parameter for one automation lane; its name follows the parameter the lane drives.
class MaxTrackerProcessor::AutoParam : public juce::AudioParameterFloat {
public:
    AutoParam(MaxTrackerProcessor& p, int index)
        : juce::AudioParameterFloat(juce::ParameterID{"auto_t" + juce::String(index / mt::kAutoLanes + 1).paddedLeft('0', 2) + "_a" +
                                                          juce::String(index % mt::kAutoLanes + 1), 2},
                                    "T" + juce::String(index / mt::kAutoLanes + 1).paddedLeft('0', 2) + " A" + juce::String(index % mt::kAutoLanes + 1),
                                    juce::NormalisableRange<float>(0.f, 1.f), 0.5f),
          proc_(p), index_(index) {}
    juce::String getName(int maxLen) const override { return proc_.autoParamName(index_).substring(0, maxLen); }

private:
    MaxTrackerProcessor& proc_;
    int index_;
};

// BRIDGE ID: a number that names this instance's bridge files; shown as "MT-123456". Not automatable.
class MaxTrackerProcessor::BridgeParam : public juce::AudioParameterInt {
public:
    explicit BridgeParam(int initial)
        : juce::AudioParameterInt(juce::ParameterID{"bridgeId", 1}, "BRIDGE ID", 1, 999999, initial,
                                  juce::AudioParameterIntAttributes()
                                      .withStringFromValueFunction([](int v, int) { return "MT-" + juce::String(v).paddedLeft('0', 6); })
                                      .withValueFromStringFunction([](const juce::String& t) { return t.retainCharacters("0123456789").getIntValue(); })
                                      .withAutomatable(false)) {}
};

class MaxTrackerProcessor::BridgeTimer : public juce::Timer {
public:
    explicit BridgeTimer(MaxTrackerProcessor& p) : p_(p) { startTimer(200); }
    void timerCallback() override { p_.pollBridge(); }
private:
    MaxTrackerProcessor& p_;
};

namespace {
// bridge ids in use in this process (two instances never share one, even after a copy / paste of the FX)
juce::CriticalSection& idLock() { static juce::CriticalSection c; return c; }
std::set<int>& idsInUse() { static std::set<int> s; return s; }
int freshBridgeId() {
    juce::Random r;
    const juce::ScopedLock l(idLock());
    for (;;) {
        const int id = 1 + r.nextInt(999999);
        if (!idsInUse().count(id)) return id;
    }
}
}  // namespace

MaxTrackerProcessor::MaxTrackerProcessor() : AudioProcessor(makeBuses()) {
    maxdesk::synth::warmTables();
    addParameter(modeParam_ = new juce::AudioParameterChoice(juce::ParameterID{"mode", 1}, "MODE",
                                                             juce::StringArray{"SYNTHS", "MIDI OUT", "SYNTHS + MIDI"}, 0));
    addParameter(followParam_ = new juce::AudioParameterBool(juce::ParameterID{"followHost", 1}, "FOLLOW HOST", true));
    addParameter(songModeParam_ = new juce::AudioParameterBool(juce::ParameterID{"songMode", 1}, "SONG MODE", false));
    addParameter(patternParam_ = new juce::AudioParameterInt(juce::ParameterID{"pattern", 1}, "PATTERN", 1, mt::kMaxPatterns, 1));
    addParameter(masterParam_ = new juce::AudioParameterFloat(juce::ParameterID{"master", 1}, "MASTER",
                                                              juce::NormalisableRange<float>(-48.f, 12.f, 0.1f), 0.f,
                                                              juce::AudioParameterFloatAttributes().withLabel("dB")));
    addParameter(thruParam_ = new juce::AudioParameterBool(juce::ParameterID{"midiThru", 1}, "MIDI THRU", true));
    for (int i = 0; i < kHostAutoParams; ++i) {
        autoNames_.add("T" + juce::String(i / mt::kAutoLanes + 1).paddedLeft('0', 2) + " A" + juce::String(i % mt::kAutoLanes + 1) + " -");
        addParameter(autoParams_[size_t(i)] = new AutoParam(*this, i));
        autoLast_[size_t(i)] = autoParams_[size_t(i)]->get();
    }

    // after the lanes, so the lanes keep their parameter indices from 1.1
    addParameter(bridgeParam_ = new BridgeParam(freshBridgeId()));
    claimBridgeId(bridgeParam_->get());

    song_ = std::make_unique<mt::Song>(mt::Song::blank(8, 16));
    rack_ = mt::Rack::build(*song_, sr_, block_, nullptr);
    updateAutoNames();
#ifdef JucePlugin_VersionString
    bridgeInfo_.version = JucePlugin_VersionString;
#endif
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) bridgeTimer_ = std::make_unique<BridgeTimer>(*this);
    events_.reserve(4096);
    previewOffs_.reserve(64);
}

MaxTrackerProcessor::~MaxTrackerProcessor() {
    cancelPendingUpdate();
    bridgeTimer_.reset();
    if (bridgeIdClaimed_ > 0) {
        bridgeFolder().getChildFile(bridgeId() + ".json").deleteFile();
        const juce::ScopedLock l(idLock());
        idsInUse().erase(bridgeIdClaimed_);
    }
}

// ---- the bridge to Reaper scripts --------------------------------------------------------------------------------------
juce::File MaxTrackerProcessor::bridgeFolder() {
    // Mac: ~/Library/Application Support/MAX Tracker/Bridge, Windows: %APPDATA%/MAX Tracker/Bridge,
    // Linux: ~/.config/MAX Tracker/Bridge (MAXTracker_lib.lua looks in the same places)
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/MAX Tracker/Bridge");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MAX Tracker").getChildFile("Bridge");
#endif
}

juce::String MaxTrackerProcessor::bridgeId() const { return "MT-" + juce::String(bridgeParam_->get()).paddedLeft('0', 6); }

void MaxTrackerProcessor::claimBridgeId(int id) {
    int use = id;
    {
        const juce::ScopedLock l(idLock());
        if (bridgeIdClaimed_ > 0) idsInUse().erase(bridgeIdClaimed_);
        if (use < 1 || idsInUse().count(use)) use = 0;
    }
    if (use == 0) use = freshBridgeId();
    {
        const juce::ScopedLock l(idLock());
        idsInUse().insert(use);
    }
    // the old id's state file goes (a copied instance gets its own)
    if (bridgeIdClaimed_ > 0 && bridgeIdClaimed_ != use)
        bridgeFolder().getChildFile("MT-" + juce::String(bridgeIdClaimed_).paddedLeft('0', 6) + ".json").deleteFile();
    bridgeIdClaimed_ = use;
    if (bridgeParam_->get() != use) bridgeParam_->setValueNotifyingHost(bridgeParam_->convertTo0to1(float(use)));
    bridgeWrittenVersion_ = -1;
}

mt::BridgeResult MaxTrackerProcessor::runBridgeCommand(const nlohmann::ordered_json& cmd) {
    std::unique_ptr<mt::Song> copy;
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        copy = std::make_unique<mt::Song>(*song_);
    }
    auto r = mt::applyBridgeCommand(*copy, cmd);
    if (r.replaced) {
        replaceSong(std::move(*copy));
    } else {
        edit([&](mt::Song& s) { s = std::move(*copy); }, true);
        if (r.soundsChanged) panic();
    }
    if (r.mode >= 0) modeParam_->setValueNotifyingHost(modeParam_->convertTo0to1(float(r.mode)));
    bridgeInfo_.lastSeq = r.seq;
    bridgeInfo_.lastOk = r.ok;
    bridgeInfo_.lastMessage = r.message;
    writeBridgeState();
    return r;
}

void MaxTrackerProcessor::writeBridgeState() {
    bridgeInfo_.id = bridgeId().toStdString();
    bridgeInfo_.mode = modeParam_->getIndex();
    bridgeInfo_.followHost = followParam_->get();
    std::string text;
    read([&](const mt::Song& s) { text = mt::bridgeState(s, bridgeInfo_).dump(1); });
    auto dir = bridgeFolder();
    if (!dir.isDirectory() && !dir.createDirectory()) return;
    const auto f = dir.getChildFile(bridgeId() + ".json");
    const auto tmp = dir.getChildFile(bridgeId() + ".json.tmp");
    if (tmp.replaceWithText(juce::String(juce::CharPointer_UTF8(text.c_str())), false, false, "\n")) tmp.moveFileTo(f);
    bridgeWrittenVersion_ = songVersion_.load();
    bridgeWrittenMode_ = bridgeInfo_.mode;
}

void MaxTrackerProcessor::pollBridge() {
    if (bridgeParam_->get() != bridgeIdClaimed_) claimBridgeId(bridgeParam_->get());  // the host restored another id
    const auto dir = bridgeFolder();
    const auto cmdFile = dir.getChildFile(bridgeId() + ".cmd.json");
    if (cmdFile.existsAsFile()) {
        const auto text = cmdFile.loadFileAsString();
        cmdFile.deleteFile();
        try {
            runBridgeCommand(nlohmann::ordered_json::parse(text.toStdString()));
        } catch (const std::exception& e) {
            bridgeInfo_.lastOk = false;
            bridgeInfo_.lastMessage = std::string("The command file isn't JSON: ") + e.what();
            writeBridgeState();
        }
        return;
    }
    if (songVersion_.load() != bridgeWrittenVersion_ || modeParam_->getIndex() != bridgeWrittenMode_) writeBridgeState();
}

void MaxTrackerProcessor::sendExternalParam(int track, int extIndex, double norm) {
    int s1, n1, s2, n2;
    extFifo_.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) {
        extSends_[size_t(s1)] = {track, extIndex, float(norm)};
        extFifo_.finishedWrite(1);
    }
    touchAutoParam(track, mt::extParamId(extIndex), norm, 1);
}

std::vector<uint8_t> MaxTrackerProcessor::exportMidi(const mt::MidiExportOptions& o) const {
    std::unique_ptr<mt::Song> copy;
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        copy = std::make_unique<mt::Song>(*song_);
    }
    copy->bpm = hasHostTempo() ? currentBpm() : copy->bpm;
    return mt::exportMidi(*copy, o);
}

// ---- song access -------------------------------------------------------------------------------------------------
void MaxTrackerProcessor::read(const std::function<void(const mt::Song&)>& fn) const {
    const juce::SpinLock::ScopedLockType l(lock_);
    fn(*song_);
}

void MaxTrackerProcessor::edit(const std::function<void(mt::Song&)>& fn, bool soundsChanged) {
    bool rebuild = false;
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        fn(*song_);
        if (soundsChanged) {
            rebuild = rack_->needsRebuild(*song_);
            if (!rebuild) rack_->updateSounds(*song_);
        }
    }
    ++songVersion_;
    if (rebuild) rebuildRack();
    updateAutoNames();
}

void MaxTrackerProcessor::replaceSong(mt::Song s) {
    s.clampOrder();
    const int pat = s.currentPattern;
    const bool songMode = s.songMode;
    auto fresh = std::make_unique<mt::Song>(std::move(s));
    std::unique_ptr<mt::Rack> rack;
    {
        const juce::ScopedLock bl(buildLock_);
        rack = mt::Rack::build(*fresh, sr_, block_, nullptr);
        const juce::SpinLock::ScopedLockType l(lock_);
        std::swap(song_, fresh);
        std::swap(rack_, rack);
    }
    panic();
    // the parameters follow the project
    patternParam_->setValueNotifyingHost(patternParam_->convertTo0to1(float(pat + 1)));
    songModeParam_->setValueNotifyingHost(songMode ? 1.f : 0.f);
    ++songVersion_;
    updateAutoNames();
}

// ---- automation lanes as host parameters -----------------------------------------------------------------------------
juce::String MaxTrackerProcessor::autoParamName(int index) const {
    const juce::ScopedLock l(namesLock_);
    return autoNames_[index];
}

void MaxTrackerProcessor::updateAutoNames() {
    juce::StringArray names;
    read([&](const mt::Song& s) {
        for (int i = 0; i < kHostAutoParams; ++i) {
            const int t = i / mt::kAutoLanes, k = i % mt::kAutoLanes;
            juce::String n = "T" + juce::String(t + 1).paddedLeft('0', 2) + " A" + juce::String(k + 1) + " ";
            juce::String what = "-";
            if (t < s.trackCount() && k < int(s.tracks[size_t(t)].autoParams.size())) {
                what = juce::String(juce::CharPointer_UTF8(s.laneLabel(t, k).c_str())).toUpperCase();
                if (what.isEmpty()) what = "-";
            }
            names.add(n + what);
        }
    });
    {
        const juce::ScopedLock l(namesLock_);
        if (names == autoNames_) return;
        autoNames_ = names;
    }
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr && juce::MessageManager::getInstance()->isThisTheMessageThread())
        updateHostDisplay(ChangeDetails().withParameterInfoChanged(true));
}

void MaxTrackerProcessor::touchAutoParam(int track, const std::string& paramId, double norm, int phase) {
    int lane = -1;
    read([&](const mt::Song& s) {
        if (track < 0 || track >= s.trackCount()) return;
        const auto& ap = s.tracks[size_t(track)].autoParams;
        for (size_t k = 0; k < ap.size(); ++k)
            if (ap[k] == paramId) { lane = int(k); break; }
    });
    if (lane < 0) return;
    auto* p = autoParams_[size_t(track * mt::kAutoLanes + lane)];
    if (phase == 0) p->beginChangeGesture();
    p->setValueNotifyingHost(float(juce::jlimit(0.0, 1.0, norm)));
    if (phase == 2) p->endChangeGesture();
}

int MaxTrackerProcessor::addAutoLane(int track, const std::string& paramId) {
    int lane = -1;
    double norm = 0.5;
    edit([&](mt::Song& s) {
        lane = s.addAutoLane(track, paramId);
        if (lane < 0) return;
        const auto& snd = s.trackSound(track);
        if (const auto* spec = maxdesk::synth::engine(snd.engine))
            if (const int i = spec->index(paramId); i >= 0) norm = maxdesk::synth::toNorm(spec->params[size_t(i)], mt::patchOf(*spec, snd)[size_t(i)]);
    });
    if (lane >= 0) syncAutoParam(track, lane, norm);
    return lane;
}

void MaxTrackerProcessor::syncAutoParam(int track, int lane, double norm) {
    if (track < 0 || track >= mt::kMaxTracks || lane < 0 || lane >= mt::kAutoLanes) return;
    autoParams_[size_t(track * mt::kAutoLanes + lane)]->setValueNotifyingHost(float(juce::jlimit(0.0, 1.0, norm)));
}

void MaxTrackerProcessor::rebuildRack() {
    const juce::ScopedLock bl(buildLock_);
    std::unique_ptr<mt::Song> copy;
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        copy = std::make_unique<mt::Song>(*song_);
    }
    auto fresh = mt::Rack::build(*copy, sr_, block_, rack_.get());
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        fresh->adopt(*rack_, *song_);
        std::swap(rack_, fresh);
    }
    fresh.reset();  // the old rack goes here, off the audio thread
    bool again = false;
    {
        const juce::SpinLock::ScopedLockType l(lock_);
        again = rack_->needsRebuild(*song_);
    }
    if (again) triggerAsyncUpdate();
}

void MaxTrackerProcessor::handleAsyncUpdate() { rebuildRack(); }

juce::String MaxTrackerProcessor::openProject(const juce::File& f, juce::StringArray& notes) {
    if (!f.existsAsFile()) return "Can't find " + f.getFullPathName();
    if (f.getSize() > 512LL * 1024 * 1024) return "That file is too big for a project";
    try {
        const auto text = f.loadFileAsString().toStdString();
        std::vector<std::string> warn;
        auto s = mt::songFromJson(nlohmann::ordered_json::parse(text), &warn);
        for (auto& w : warn) notes.add(juce::String(juce::CharPointer_UTF8(w.c_str())));
        replaceSong(std::move(s));
        return {};
    } catch (const std::exception& e) {
        return "Couldn't open " + f.getFileName() + ": " + juce::String(e.what());
    }
}

juce::String MaxTrackerProcessor::saveProject(const juce::File& f) {
    std::string text;
    read([&](const mt::Song& s) { text = mt::songToJson(s).dump(1); });
    if (!f.replaceWithText(juce::String(juce::CharPointer_UTF8(text.c_str())), false, false, "\n")) return "Couldn't write " + f.getFullPathName();
    return {};
}

// ---- transport / live ----------------------------------------------------------------------------------------------
void MaxTrackerProcessor::setInternalPlaying(bool on, double fromStep) {
    if (on) internalStart_.store(fromStep < 0 ? 0.0 : fromStep);
    internalPlay_.store(on);
}

void MaxTrackerProcessor::previewNote(int track, int note, int slot, int vol) {
    int s1, n1, s2, n2;
    previewFifo_.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0) {
        previews_[size_t(s1)] = {track, note, slot, vol};
        previewFifo_.finishedWrite(1);
    }
}

bool MaxTrackerProcessor::popRecordedNote(int& note, int& velocity) {
    int s1, n1, s2, n2;
    recFifo_.prepareToRead(1, s1, n1, s2, n2);
    if (n1 <= 0) return false;
    note = recNotes_[size_t(s1)].first;
    velocity = recNotes_[size_t(s1)].second;
    recFifo_.finishedRead(1);
    return true;
}

// ---- audio ---------------------------------------------------------------------------------------------------------
bool MaxTrackerProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto main = l.getMainOutputChannelSet();
    if (main != juce::AudioChannelSet::stereo() && main != juce::AudioChannelSet::mono()) return false;
    for (int i = 1; i < l.outputBuses.size(); ++i) {
        const auto& b = l.outputBuses.getReference(i);
        if (!b.isDisabled() && b != juce::AudioChannelSet::stereo()) return false;
    }
    for (const auto& b : l.inputBuses)
        if (!b.isDisabled()) return false;
    return true;
}

void MaxTrackerProcessor::prepareToPlay(double sr, int block) {
    const bool changed = std::abs(sr - sr_) > 0.5 || block > block_;
    sr_ = sr;
    block_ = juce::jmax(block_, block, 512);
    if (changed) {
        const juce::ScopedLock bl(buildLock_);
        std::unique_ptr<mt::Song> copy;
        {
            const juce::SpinLock::ScopedLockType l(lock_);
            copy = std::make_unique<mt::Song>(*song_);
        }
        auto fresh = mt::Rack::build(*copy, sr_, block_, nullptr);
        const juce::SpinLock::ScopedLockType l(lock_);
        std::swap(rack_, fresh);
    }
    masterNow_ = juce::Decibels::decibelsToGain(masterParam_->get());
    for (auto& ch : live_) ch.fill({});
    previewOffs_.clear();
}

namespace {
const std::string kCutoffIds[] = {"cutoff", "fltCut", "filterCutoff", "vcfCutoff"};
const std::string kResoIds[] = {"reso", "fltRes", "resonance", "res"};
}  // namespace

// One sound parameter moves (an automation lane or curve, a host parameter, FL / RS): the instrument takes it, and in
// MIDI OUT mode (or always, on an external track) it goes out as MIDI: the engine's own CC for that parameter, or the
// external parameter's message.
void MaxTrackerProcessor::applyParam(int track, int slot, const std::string& id, double norm, bool sound, bool midi, int offset,
                                     juce::MidiBuffer& out, bool fromCurve) {
    const auto& s = *song_;
    if (track < 0 || track >= s.trackCount() || id.empty()) return;
    const bool ext = s.tracks[size_t(track)].ext.enabled;
    if (sound && !ext)
        if (auto* ins = rack_->get(track, slot)) ins->setParamNorm(id, norm);
    if (midi || ext) {
        mt::MidiBytes m[4];
        const int n = mt::paramMidi(s, track, slot, id, norm, m);
        if (fromCurve && !curveDedupe_.pass(track, m, n)) return;
        for (int i = 0; i < n; ++i) out.addEvent(m[i].b, m[i].len, offset);
    }
}

void MaxTrackerProcessor::applyEvent(const mt::SeqEvent& e, bool sound, bool midi, juce::MidiBuffer& out) {
    const auto& s = *song_;
    if (e.track < 0 || e.track >= s.trackCount()) return;
    if (s.tracks[size_t(e.track)].ext.enabled) {  // an external instrument: MIDI in every mode, no MAX sound
        sound = false;
        midi = true;
    }
    if (e.type == mt::SeqEvent::Param) {
        const auto& tr = s.tracks[size_t(e.track)];
        const double x = e.norm >= 0 ? double(e.norm) : e.velocity / 127.0;
        if (e.note >= 0 && e.note < int(tr.autoParams.size())) {
            applyParam(e.track, e.slot, tr.autoParams[size_t(e.note)], x, sound, midi, e.offset, out, e.curve);
        } else if (e.note == mt::SeqEvent::kParamCutoff || e.note == mt::SeqEvent::kParamReso) {
            const auto& snd = e.slot >= 0 && e.slot < mt::kBankSlots ? s.bank[size_t(e.slot)] : tr.own;
            const auto* spec = maxdesk::synth::engine(snd.engine);
            if (!spec) return;
            for (const auto& id : e.note == mt::SeqEvent::kParamCutoff ? kCutoffIds : kResoIds)
                if (spec->index(id) >= 0) { applyParam(e.track, e.slot, id, x, sound, midi, e.offset, out); break; }
        }
        return;
    }
    if (sound) {
        if (e.type == mt::SeqEvent::Controller) {
            auto& st = rack_->strips[size_t(e.track)];
            if (st.own) st.own->controller(e.note, e.velocity);
            for (auto& ins : st.slots)
                if (ins) ins->controller(e.note, e.velocity);
        } else if (auto* ins = rack_->get(e.track, e.slot)) {
            if (e.type == mt::SeqEvent::NoteOn) ins->noteOn(e.note, e.level);
            else ins->noteOff(e.note);
        }
    }
    if (midi) {
        const int ch = juce::jlimit(1, 16, s.tracks[size_t(e.track)].midiChannel);
        if (e.type == mt::SeqEvent::NoteOn) out.addEvent(juce::MidiMessage::noteOn(ch, e.note, juce::uint8(e.velocity)), e.offset);
        else if (e.type == mt::SeqEvent::NoteOff) out.addEvent(juce::MidiMessage::noteOff(ch, e.note), e.offset);
        else out.addEvent(juce::MidiMessage::controllerEvent(ch, e.note, e.velocity), e.offset);
    }
}

void MaxTrackerProcessor::liveMidi(const juce::MidiMessage& m, bool sound, juce::MidiBuffer& out, int offset) {
    const auto& s = *song_;
    const int sel = juce::jlimit(0, juce::jmax(0, s.trackCount() - 1), selectedTrack.load());
    const int ch = juce::jlimit(1, 16, m.getChannel()) - 1;
    if (m.isNoteOn() && recordArmed.load()) {
        int s1, n1, s2, n2;
        recFifo_.prepareToWrite(1, s1, n1, s2, n2);
        if (n1 > 0) { recNotes_[size_t(s1)] = {m.getNoteNumber(), m.getVelocity()}; recFifo_.finishedWrite(1); }
    }
    // the cursor's track plays an external instrument: what you play goes to it, on the track's channel
    if (s.trackCount() > 0 && s.tracks[size_t(sel)].ext.enabled && m.getChannel() > 0) {
        auto fwd = m;
        fwd.setChannel(juce::jlimit(1, 16, s.tracks[size_t(sel)].midiChannel));
        out.addEvent(fwd, offset);
        return;
    }
    if (m.isNoteOn()) {
        if (!sound || s.trackCount() == 0) return;
        const int di = s.tracks[size_t(sel)].defaultInst;
        const int slot = di >= 1 && di <= mt::kBankSlots ? di - 1 : -1;
        auto& ln = live_[size_t(ch)][size_t(m.getNoteNumber())];
        if (ln.track >= 0)
            if (auto* old = rack_->get(ln.track, ln.slot)) old->noteOff(m.getNoteNumber());
        if (auto* ins = rack_->get(sel, slot)) {
            ins->noteOn(m.getNoteNumber(), float(m.getVelocity()) / 255.f);  // the app plays live notes at velocity / 255
            ln = {sel, slot};
        }
    } else if (m.isNoteOff()) {
        auto& ln = live_[size_t(ch)][size_t(m.getNoteNumber())];
        if (ln.track >= 0)
            if (auto* ins = rack_->get(ln.track, ln.slot)) ins->noteOff(m.getNoteNumber());
        ln = {};
    } else if (!sound) {
        return;
    } else if (m.isPitchWheel()) {
        const double semis = (m.getPitchWheelValue() - 8192) / 8192.0 * 2.0;
        auto& st = rack_->strips[size_t(sel)];
        if (st.own) st.own->setPitchBend(semis);
        for (auto& ins : st.slots)
            if (ins) ins->setPitchBend(semis);
    } else if (m.isAllNotesOff() || m.isAllSoundOff()) {
        for (auto& st : rack_->strips) {
            if (st.own) st.own->allNotesOff();
            for (auto& ins : st.slots)
                if (ins) ins->allNotesOff();
        }
        for (auto& c : live_) c.fill({});
    } else if (m.isController()) {
        auto& st = rack_->strips[size_t(sel)];
        if (st.own) st.own->controller(m.getControllerNumber(), m.getControllerValue());
        for (auto& ins : st.slots)
            if (ins) ins->controller(m.getControllerNumber(), m.getControllerValue());
    }
}

void MaxTrackerProcessor::render(int from, int to, juce::AudioBuffer<float>& buffer) {
    if (to <= from) return;
    const auto& s = *song_;
    float* mainL = buffer.getNumChannels() > 0 ? buffer.getWritePointer(0) : nullptr;
    float* mainR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    if (!mainL) return;
    for (int t = 0; t < s.trackCount() && t < mt::kMaxTracks; ++t) {
        if (s.tracks[size_t(t)].ext.enabled) continue;  // an external instrument makes the sound
        auto& st = rack_->strips[size_t(t)];
        if (!st.own) {
            bool any = false;
            for (auto& ins : st.slots) any = any || ins != nullptr;
            if (!any) continue;
        }
        const auto& tr = s.tracks[size_t(t)];
        float ll, rl, lr, rr;
        panGains(tr.pan, ll, rl, lr, rr);
        const float vol = tr.volume;
        // the track's own output pair, when it asks for one and the host turned that bus on
        float* dstL = mainL;
        float* dstR = mainR;
        if (tr.ownOutput) {
            if (auto* bus = getBus(false, t + 1); bus && bus->isEnabled() && bus->getNumberOfChannels() >= 2) {
                const int c0 = bus->getChannelIndexInProcessBlockBuffer(0);
                if (c0 + 1 < buffer.getNumChannels()) {
                    dstL = buffer.getWritePointer(c0);
                    dstR = buffer.getWritePointer(c0 + 1);
                }
            }
        }
        for (int pos = from; pos < to;) {
            const int c = juce::jmin(to - pos, int(st.l.size()));
            std::fill(st.l.begin(), st.l.begin() + c, 0.f);
            std::fill(st.r.begin(), st.r.begin() + c, 0.f);
            if (st.own) st.own->process(st.l.data(), st.r.data(), c);
            for (auto& ins : st.slots)
                if (ins) ins->process(st.l.data(), st.r.data(), c);
            for (int k = 0; k < c; ++k) {
                const float l = st.l[size_t(k)] * vol, r = st.r[size_t(k)] * vol;
                const float ol = l * ll + r * rl, orr = l * lr + r * rr;
                if (dstR) { dstL[pos + k] += ol; dstR[pos + k] += orr; }
                else dstL[pos + k] += 0.5f * (ol + orr);
            }
            pos += c;
        }
    }
}

void MaxTrackerProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    juce::MidiBuffer in;
    in.swapWith(midi);  // `midi` now collects the output

    // the host's transport and tempo
    bool hostPlay = false;
    std::optional<double> hostPpq, hostBpm;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            hostPlay = pos->getIsPlaying() || pos->getIsRecording();
            if (auto x = pos->getPpqPosition()) hostPpq = *x;
            if (auto x = pos->getBpm()) hostBpm = *x;
        }
    hostPlaying_.store(hostPlay);
    hostHasTempo_.store(hostBpm.has_value());

    const juce::SpinLock::ScopedLockType l(lock_);
    auto& s = *song_;
    s.songMode = songModeParam_->get();
    s.currentPattern = juce::jlimit(0, juce::jmax(0, int(s.patterns.size()) - 1), patternParam_->get() - 1);
    const int mode = modeParam_->getIndex();
    const bool sound = mode != MidiOut, sendMidi = mode != Synths;

    const double bpm = juce::jlimit(20.0, 999.0, hostBpm ? *hostBpm : s.bpm);
    if (std::abs(bpm - bpmNow_.load()) > 1e-6 || lastMode_ < 0 || rackBpm_ != rack_.get()) {
        rackBpm_ = rack_.get();
        for (auto& st : rack_->strips) {
            if (st.own) st.own->setBpm(bpm);
            for (auto& ins : st.slots)
                if (ins) ins->setBpm(bpm);
        }
    }
    bpmNow_.store(bpm);
    const double sps = bpm / 60.0 * double(s.stepsPerBeat) / sr_;

    bool playing = false;
    double stepPos = 0;
    if (followParam_->get() && hostPlay && hostPpq) {
        playing = true;
        stepPos = *hostPpq * double(s.stepsPerBeat);
        internalPlay_.store(false);
    } else if (internalPlay_.load()) {
        const double start = internalStart_.exchange(-1);
        if (start >= 0) internalPos_ = start;
        playing = true;
        stepPos = internalPos_;
        internalPos_ += sps * n;
    }

    events_.clear();
    if (panic_.exchange(false) || (lastMode_ >= 0 && mode != lastMode_)) {
        // release everything on both sides (the mode may just have changed)
        seq_.allNotesOff(events_, 0);
        const bool midiToo = (lastMode_ >= 0 && lastMode_ != Synths) || sendMidi;
        for (auto& e : events_) applyEvent(e, true, midiToo, midi);
        events_.clear();
        for (auto& st : rack_->strips) {
            if (st.own) st.own->allNotesOff();
            for (auto& ins : st.slots)
                if (ins) ins->allNotesOff();
        }
        for (const auto& tr : s.tracks)
            if (midiToo || tr.ext.enabled) midi.addEvent(juce::MidiMessage::allNotesOff(juce::jlimit(1, 16, tr.midiChannel)), 0);
        for (auto& c : live_) c.fill({});
    }
    lastMode_ = mode;

    // playback starts: external instruments get their bank / program, curves send their first value again
    if (playing && !wasPlaying_) {
        curveDedupe_.reset();
        for (const auto& tr : s.tracks) {
            mt::MidiBytes m[2];
            const int k = mt::startMidi(tr, m);
            for (int i = 0; i < k; ++i) midi.addEvent(m[i].b, m[i].len, 0);
        }
    }
    wasPlaying_ = playing;

    seq_.process(s, playing, stepPos, sps, n, events_);

    // host automation of the lanes (applied at the block start, when a value changed)
    for (int i = 0; i < kHostAutoParams; ++i) {
        const float v = autoParams_[size_t(i)]->get();
        if (v == autoLast_[size_t(i)]) continue;
        autoLast_[size_t(i)] = v;
        const int t = i / mt::kAutoLanes, k = i % mt::kAutoLanes;
        if (t >= s.trackCount() || k >= int(s.tracks[size_t(t)].autoParams.size())) continue;
        applyParam(t, s.trackSlot(t), s.tracks[size_t(t)].autoParams[size_t(k)], double(v), sound, sendMidi, 0, midi);
    }

    // external parameters moved in the editor
    {
        int s1, n1, s2, n2;
        extFifo_.prepareToRead(extFifo_.getNumReady(), s1, n1, s2, n2);
        auto send = [&](const ExtSend& x) { applyParam(x.track, -1, mt::extParamId(x.index), double(x.norm), false, true, 0, midi); };
        for (int i = 0; i < n1; ++i) send(extSends_[size_t(s1 + i)]);
        for (int i = 0; i < n2; ++i) send(extSends_[size_t(s2 + i)]);
        extFifo_.finishedRead(n1 + n2);
    }

    // editor auditions (block start) and their note-offs
    for (size_t i = 0; i < previewOffs_.size();) {
        auto& p = previewOffs_[i];
        p.samplesLeft -= n;
        if (p.samplesLeft <= 0) {
            mt::SeqEvent off;
            off.type = mt::SeqEvent::NoteOff;
            off.track = p.track; off.slot = p.slot; off.note = p.note; off.offset = 0;
            applyEvent(off, sound, sendMidi, midi);
            previewOffs_[i] = previewOffs_.back();
            previewOffs_.pop_back();
        } else {
            ++i;
        }
    }
    {
        int s1, n1, s2, n2;
        previewFifo_.prepareToRead(previewFifo_.getNumReady(), s1, n1, s2, n2);
        auto fire = [&](const Preview& p) {
            if (p.track < 0 || p.track >= s.trackCount()) return;
            mt::SeqEvent on;
            on.type = mt::SeqEvent::NoteOn;
            on.track = p.track; on.slot = p.slot; on.note = p.note;
            on.velocity = p.vol >= 0 ? juce::jmax(1, p.vol) : 96;
            on.level = float(p.vol >= 0 ? p.vol : 0x40) / 255.f;
            applyEvent(on, sound, sendMidi, midi);
            if (previewOffs_.size() < 64) previewOffs_.push_back({p.track, p.slot, p.note, int(sr_ * 0.25)});
        };
        for (int i = 0; i < n1; ++i) fire(previews_[size_t(s1 + i)]);
        for (int i = 0; i < n2; ++i) fire(previews_[size_t(s2 + i)]);
        previewFifo_.finishedRead(n1 + n2);
    }

    // walk the block: render up to each event, then apply it (sequencer events and the MIDI input, in time order)
    const bool thru = sendMidi && thruParam_->get();
    size_t ei = 0;
    auto mi = in.begin();
    int cur = 0;
    while (true) {
        const int te = ei < events_.size() ? events_[ei].offset : n;
        const int tm = mi != in.end() ? juce::jlimit(0, n, (*mi).samplePosition) : n;
        const int next = juce::jmin(te, tm, n);
        if (sound) render(cur, next, buffer);
        cur = next;
        if (ei >= events_.size() && mi == in.end()) break;
        if (te <= tm && ei < events_.size()) {
            applyEvent(events_[ei], sound, sendMidi, midi);
            ++ei;
        } else if (mi != in.end()) {
            const auto msg = (*mi).getMessage();
            const int at = juce::jlimit(0, n - 1, (*mi).samplePosition);
            const int selT = juce::jlimit(0, juce::jmax(0, s.trackCount() - 1), selectedTrack.load());
            const bool toExt = s.trackCount() > 0 && s.tracks[size_t(selT)].ext.enabled && msg.getChannel() > 0;
            liveMidi(msg, sound, midi, at);
            if (thru && !toExt) midi.addEvent(msg, at);
            ++mi;
        }
    }
    if (sound && cur < n) render(cur, n, buffer);

    // master
    const float target = juce::Decibels::decibelsToGain(masterParam_->get(), -48.f) * s.masterVolume;
    for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.applyGainRamp(c, 0, n, masterNow_, target);
    masterNow_ = target;
    for (int c = 0; c < buffer.getNumChannels(); ++c) {
        float* d = buffer.getWritePointer(c);
        for (int k = 0; k < n; ++k)
            if (!std::isfinite(d[k])) d[k] = 0.f;
    }
}

// ---- state ---------------------------------------------------------------------------------------------------------
void MaxTrackerProcessor::getStateInformation(juce::MemoryBlock& dest) {
    std::string json;
    read([&](const mt::Song& s) { json = mt::songToJson(s).dump(); });
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream gz(packed, 6);
        gz.write(json.data(), json.size());
    }
    juce::XmlElement x("MAXTRACKER");
    x.setAttribute("version", 1);
    x.setAttribute("mode", modeParam_->getIndex());
    x.setAttribute("followHost", followParam_->get() ? 1 : 0);
    x.setAttribute("songMode", songModeParam_->get() ? 1 : 0);
    x.setAttribute("pattern", patternParam_->get());
    x.setAttribute("master", double(masterParam_->get()));
    x.setAttribute("midiThru", thruParam_->get() ? 1 : 0);
    x.setAttribute("selectedTrack", selectedTrack.load());
    x.setAttribute("bridgeId", bridgeParam_->get());
    x.createNewChildElement("SONG")->addTextElement(packed.getMemoryBlock().toBase64Encoding());
    copyXmlToBinary(x, dest);
}

void MaxTrackerProcessor::setStateInformation(const void* data, int size) {
    auto x = getXmlFromBinary(data, size);
    if (!x || !x->hasTagName("MAXTRACKER")) return;
    if (auto* sj = x->getChildByName("SONG")) {
        juce::MemoryBlock packed;
        if (packed.fromBase64Encoding(sj->getAllSubText().trim())) {
            juce::MemoryInputStream mis(packed, false);
            juce::GZIPDecompressorInputStream gz(mis);
            const auto text = gz.readEntireStreamAsString();
            try {
                auto s = mt::songFromJson(nlohmann::ordered_json::parse(text.toStdString()));
                replaceSong(std::move(s));
                lastStateError = {};
            } catch (const std::exception& e) {
                lastStateError = "Couldn't restore the song: " + juce::String(e.what());
            }
        }
    }
    auto setParam = [](juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost(p->convertTo0to1(v)); };
    setParam(modeParam_, float(x->getIntAttribute("mode", 0)));
    setParam(followParam_, float(x->getIntAttribute("followHost", 1)));
    setParam(songModeParam_, float(x->getIntAttribute("songMode", 0)));
    setParam(patternParam_, float(x->getIntAttribute("pattern", 1)));
    setParam(masterParam_, float(x->getDoubleAttribute("master", 0.0)));
    setParam(thruParam_, float(x->getIntAttribute("midiThru", 1)));
    selectedTrack.store(x->getIntAttribute("selectedTrack", 0));
    if (const int id = x->getIntAttribute("bridgeId", 0); id > 0 && id != bridgeIdClaimed_) claimBridgeId(id);
}

juce::AudioProcessorEditor* MaxTrackerProcessor::createEditor() { return new MaxTrackerEditor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MaxTrackerProcessor(); }
