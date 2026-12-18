// MAX Tracker as a plugin: the tracker's song, its sequencer and its sound engines inside one VST3 / AU.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "bridge.hpp"
#include "midimap.hpp"
#include "rack.hpp"
#include "sequencer.hpp"
#include "song.hpp"

class MaxTrackerProcessor : public juce::AudioProcessor, private juce::AsyncUpdater {
public:
    enum Mode { Synths = 0, MidiOut = 1, Both = 2 };

    MaxTrackerProcessor();
    ~MaxTrackerProcessor() override;

    // ---- the song (message thread) ----
    /// Read the song. The callback runs under the lock: keep it short.
    void read(const std::function<void(const mt::Song&)>& fn) const;
    /// Change the song. `soundsChanged`: a sound or an INS value changed (the instruments are checked and rebuilt).
    void edit(const std::function<void(mt::Song&)>& fn, bool soundsChanged = false);
    /// Replace the whole song (open a project, new project).
    void replaceSong(mt::Song s);
    /// Open a MAX Tracker project file. Returns "" or an error; `notes` gets import warnings.
    juce::String openProject(const juce::File& f, juce::StringArray& notes);
    juce::String saveProject(const juce::File& f);
    int songVersion() const { return songVersion_.load(); }  // bumped on every change (the editor repaints)

    // ---- transport ----
    Mode mode() const { return Mode(modeParam_->getIndex()); }
    bool followHost() const { return followParam_->get(); }
    bool internalPlaying() const { return internalPlay_.load(); }
    void setInternalPlaying(bool on, double fromStep = -1);
    bool hostPlaying() const { return hostPlaying_.load(); }
    double currentBpm() const { return bpmNow_.load(); }
    bool hasHostTempo() const { return hostHasTempo_.load(); }
    const mt::Sequencer& sequencer() const { return seq_; }
    void panic() { panic_.store(true); }

    // ---- live play / record ----
    std::atomic<int> selectedTrack{0};
    std::atomic<bool> recordArmed{false};
    /// Audition a note on a track (editor keyboard): a short note through the track's sound.
    void previewNote(int track, int note, int slot, int vol);
    /// Notes played in on the MIDI input while recording is armed (the editor writes them at the cursor).
    bool popRecordedNote(int& note, int& velocity);

    // ---- automation lanes as host parameters: "T01 A1 CUTOFF" ... (16 tracks x 8 lanes) ----
    static constexpr int kHostAutoParams = mt::kMaxTracks * mt::kAutoLanes;
    /// A knob of track t's sound moved in the editor: if a lane of t drives `paramId`, its host parameter follows
    /// (phase 0 = grab, 1 = move, 2 = release), so the host can record automation.
    void touchAutoParam(int track, const std::string& paramId, double norm, int phase);
    /// Adds (or finds) track t's lane for `paramId`; its host parameter starts at the sound's value. -1 when full.
    int addAutoLane(int track, const std::string& paramId);
    /// Sets lane (t, k)'s host parameter quietly to `norm` (a lane was just bound).
    void syncAutoParam(int track, int lane, double norm);
    juce::String autoParamName(int index) const;

    // ---- the bridge to Reaper scripts (Control Hub) ----
    /// "MT-123456": the BRIDGE ID host parameter's text; scripts find this instance's files by it.
    juce::String bridgeId() const;
    static juce::File bridgeFolder();
    /// Applies a bridge command now (what the script's command file does). Returns the result.
    mt::BridgeResult runBridgeCommand(const nlohmann::ordered_json& cmd);
    void writeBridgeState();

    /// The editor moved an external parameter's slider: its MIDI goes out now (every mode), and its lane's host
    /// parameter follows if a lane drives it.
    void sendExternalParam(int track, int extIndex, double norm);

    // ---- MIDI export (drag a pattern / the song into the host) ----
    std::vector<uint8_t> exportMidi(const mt::MidiExportOptions& o) const;

    juce::AudioParameterChoice* modeParam() const { return modeParam_; }
    juce::AudioParameterBool* followParam() const { return followParam_; }
    juce::AudioParameterBool* songModeParam() const { return songModeParam_; }
    juce::AudioParameterInt* patternParam() const { return patternParam_; }
    juce::AudioParameterFloat* masterParam() const { return masterParam_; }
    juce::AudioParameterBool* thruParam() const { return thruParam_; }

    // AudioProcessor
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "MAX Tracker"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::String lastStateError;

private:
    static BusesProperties makeBuses();
    void handleAsyncUpdate() override;  // rebuild instruments off the audio thread
    void rebuildRack();
    void render(int from, int to, juce::AudioBuffer<float>& buffer);
    void applyEvent(const mt::SeqEvent& e, bool sound, bool midi, juce::MidiBuffer& out);
    void liveMidi(const juce::MidiMessage& m, bool sound, juce::MidiBuffer& out, int offset);
    void applyParam(int track, int slot, const std::string& id, double norm, bool sound, bool midi, int offset, juce::MidiBuffer& out,
                    bool fromCurve = false);
    void updateAutoNames();  // message thread: the host parameters take their lanes' names
    class AutoParam;
    class BridgeParam;
    class BridgeTimer;
    void pollBridge();
    void claimBridgeId(int id);
    mutable juce::SpinLock lock_;
    juce::CriticalSection buildLock_;  // one rack build at a time (editor edits, host prepareToPlay, state restore)
    std::unique_ptr<mt::Song> song_;
    std::unique_ptr<mt::Rack> rack_;
    mt::Sequencer seq_;
    std::vector<mt::SeqEvent> events_;
    std::atomic<int> songVersion_{0};

    juce::AudioParameterChoice* modeParam_ = nullptr;
    juce::AudioParameterBool* followParam_ = nullptr;
    juce::AudioParameterBool* songModeParam_ = nullptr;
    juce::AudioParameterInt* patternParam_ = nullptr;
    juce::AudioParameterFloat* masterParam_ = nullptr;
    juce::AudioParameterBool* thruParam_ = nullptr;
    juce::AudioParameterInt* bridgeParam_ = nullptr;
    std::unique_ptr<BridgeTimer> bridgeTimer_;
    int bridgeIdClaimed_ = 0;
    int bridgeWrittenVersion_ = -1, bridgeWrittenMode_ = -1;
    mt::BridgeInfo bridgeInfo_;
    mt::CurveDedupe curveDedupe_;
    bool wasPlaying_ = false;
    std::array<juce::AudioParameterFloat*, kHostAutoParams> autoParams_{};
    std::array<float, kHostAutoParams> autoLast_{};
    juce::StringArray autoNames_;
    mutable juce::CriticalSection namesLock_;

    double sr_ = 48000;
    int block_ = 512;
    std::atomic<bool> internalPlay_{false}, hostPlaying_{false}, hostHasTempo_{false}, panic_{false};
    std::atomic<double> internalStart_{-1};
    double internalPos_ = 0;
    std::atomic<double> bpmNow_{120};
    float masterNow_ = 1.f;
    int lastMode_ = -1;
    const mt::Rack* rackBpm_ = nullptr;  // the rack the tempo was last pushed to
    std::vector<float> smoothVol_, smoothPanL_, smoothPanR_;

    // live notes from the MIDI input: which instrument each held note went to (so its note-off finds it)
    struct LiveNote { int track = -1, slot = -1; };
    std::array<std::array<LiveNote, 128>, 16> live_{};
    // editor audition
    struct Preview { int track, note, slot, vol; };
    juce::AbstractFifo previewFifo_{64};
    std::array<Preview, 64> previews_{};
    struct PreviewOff { int track, slot, note; int samplesLeft; };
    std::vector<PreviewOff> previewOffs_;
    struct ExtSend { int track, index; float norm; };
    juce::AbstractFifo extFifo_{256};
    std::array<ExtSend, 256> extSends_{};
    // recorded notes (audio → editor)
    juce::AbstractFifo recFifo_{256};
    std::array<std::pair<int, int>, 256> recNotes_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MaxTrackerProcessor)
};
