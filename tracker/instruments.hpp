// MAX Tracker plugin: the sounds a track plays.
//   EngineInstrument  one of the 36 MAX engines (the C++ port of the tracker's engines, from MaxSample / MAX Engines)
//   BasicInstrument   the app's plain voices: square, sawtooth, triangle, sine, fm, noise, kick (lib/voiceVoices.js)
//   SampleInstrument  a sample slot or a sample track (pitched from its root, region, Slice → Key Map)
// Levels follow the app: an engine note gets VOL / 255 (a step with no VOL plays at 0x40 / 255).
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "maxdesk/synth.hpp"
#include "song.hpp"

namespace mt {

class Instrument {
public:
    virtual ~Instrument() = default;
    virtual void prepare(double sampleRate) = 0;
    virtual void noteOn(int note, float level) = 0;
    virtual void noteOff(int note) = 0;
    virtual void allNotesOff() = 0;
    /// Adds n frames to L / R.
    virtual void process(float* L, float* R, int n) = 0;
    virtual void setBpm(double) {}
    virtual void setPitchBend(double) {}
    virtual void setModWheel(double) {}
    /// A MIDI CC (the engine's reserved automation CCs move their parameter). Audio thread.
    virtual void controller(int, int) {}
    /// Moves one parameter of the sound (automation lanes, host automation, FL / RS), x = 0..1. Any thread.
    virtual bool setParamNorm(const std::string&, double) { return false; }
    /// Apply a sound's settings without rebuilding (same engine / sample). Any thread.
    virtual void setSound(const Sound&) {}
    /// What this instrument plays (engine kind, or the sample's identity): a rebuild is needed when it changes.
    virtual std::string identity() const = 0;
    static std::string identityOf(const Sound& s);
};

/// Builds the instrument for a sound (nullptr for an empty sound). Message thread.
std::unique_ptr<Instrument> makeInstrument(const Sound& s);

/// The engine patch of a sound, as the engine's value vector.
maxdesk::synth::Patch patchOf(const maxdesk::synth::EngineSpec& spec, const Sound& s);

class EngineInstrument : public Instrument {
public:
    explicit EngineInstrument(const Sound& s);
    void prepare(double sr) override;
    void noteOn(int note, float level) override { engine_->noteOn(note, level); }
    void noteOff(int note) override { engine_->noteOff(note); }
    void allNotesOff() override { engine_->allNotesOff(); }
    void process(float* L, float* R, int n) override;
    void setBpm(double b) override { engine_->setBpm(b); }
    void setPitchBend(double s) override { engine_->setPitchBend(s); }
    void setModWheel(double x) override { engine_->setModWheel(x); }
    void controller(int cc, int v) override;
    void setSound(const Sound& s) override;
    bool setParamNorm(const std::string& id, double x) override;
    std::string identity() const override { return "engine:" + engine_->spec().kind; }
    maxdesk::synth::Engine& engine() { return *engine_; }

private:
    std::unique_ptr<maxdesk::synth::Engine> engine_;
    std::vector<int> ccParam_;  // cc → parameter index (-1 = none)
    bool broken_ = false;
};

class BasicInstrument : public Instrument {
public:
    explicit BasicInstrument(const Sound& s);
    void prepare(double sr) override;
    void noteOn(int note, float level) override;
    void noteOff(int) override {}  // one-shot voices, as the app
    void allNotesOff() override;
    void process(float* L, float* R, int n) override;
    void setPitchBend(double s) override { bend_.store(s); }
    void setSound(const Sound& s) override;
    std::string identity() const override { return "basic:" + kind_; }

private:
    struct Voice { bool on = false; double phase = 0, mphase = 0, t = 0, freq = 0; float peak = 0; double dur = 0; double z1 = 0, z2 = 0; };
    std::string kind_;
    std::atomic<double> modRatio_{2}, modIndex_{100}, bend_{0};
    std::array<Voice, 24> voices_{};
    double sr_ = 48000;
    double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;  // noise high-pass
    std::minstd_rand rng_{12345};
};

class SampleInstrument : public Instrument {
public:
    explicit SampleInstrument(const Sound& s);
    void prepare(double sr) override { sr_ = sr; }
    void noteOn(int note, float level) override;
    void noteOff(int) override {}  // the app plays a sample slot to the end of its region
    void allNotesOff() override;
    void process(float* L, float* R, int n) override;
    void setPitchBend(double s) override { bend_.store(s); }
    std::string identity() const override;

private:
    struct Voice { bool on = false; double pos = 0, end = 0, rate = 1, t = 0, dur = 0; float peak = 0; };
    std::shared_ptr<const SampleData> data_;
    double rootFreq_, start_, end_;
    std::vector<std::pair<double, double>> keys_;
    std::array<Voice, 24> voices_{};
    std::atomic<double> bend_{0};
    double sr_ = 48000;
};

}  // namespace mt
