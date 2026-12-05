#include "instruments.hpp"

#include <algorithm>
#include <cmath>

namespace mt {

namespace syn = maxdesk::synth;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeClick = 0.005;  // the app's DE_CLICK
constexpr int kChunk = 2048;        // the engines' scratch holds 8192 frames

double noteFreq(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }

// The app's ampEnv: 0.0001 → peak over DE_CLICK (exponential), then exponential fall to 0.0001 at `tail`.
inline float ampEnv(double t, float peak, double tail) {
    const double p = std::max(0.0002, double(peak));
    if (t < kDeClick) return float(0.0001 * std::pow(p / 0.0001, t / kDeClick));
    const double t1 = std::max(kDeClick + 0.005, tail);
    if (t >= t1) return 0.f;
    return float(p * std::pow(0.0001 / p, (t - kDeClick) / (t1 - kDeClick)));
}

inline double polyBlep(double t, double dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}
}  // namespace

std::string Instrument::identityOf(const Sound& s) {
    if (s.isSample()) {
        char b[64];
        std::snprintf(b, sizeof b, "sample:%p", static_cast<const void*>(s.sample.get()));
        return std::string(b) + ":" + std::to_string(s.rootFreq) + ":" + std::to_string(s.start) + ":" + std::to_string(s.end) + ":" +
               std::to_string(s.keys.size());
    }
    if (s.isSynthEngine()) return "engine:" + s.engine;
    if (s.isBasic()) return "basic:" + s.engine;
    return {};
}

std::unique_ptr<Instrument> makeInstrument(const Sound& s) {
    if (s.isSample()) return s.sample ? std::make_unique<SampleInstrument>(s) : nullptr;
    if (s.isSynthEngine()) return std::make_unique<EngineInstrument>(s);
    if (s.isBasic()) return std::make_unique<BasicInstrument>(s);
    return nullptr;
}

syn::Patch patchOf(const syn::EngineSpec& spec, const Sound& s) {
    if (s.patch.is_object() && !s.patch.empty()) {
        try { return syn::patchFromJson(spec, s.patch); } catch (...) {}
    }
    return syn::defaults(spec);
}

// ---- engines ---------------------------------------------------------------------------------------------------
EngineInstrument::EngineInstrument(const Sound& s) {
    engine_ = syn::make(s.engine);
    ccParam_.assign(128, -1);
    const auto& sp = engine_->spec();
    for (size_t i = 0; i < sp.params.size(); ++i)
        if (sp.params[i].cc >= 0 && sp.params[i].cc < 128 && ccParam_[size_t(sp.params[i].cc)] < 0) ccParam_[size_t(sp.params[i].cc)] = int(i);
    setSound(s);
}

void EngineInstrument::setSound(const Sound& s) {
    engine_->setPatch(patchOf(engine_->spec(), s));
    if (engine_->spec().kind == "specdrive") {
        if (auto it = s.extra.find("specData"); it != s.extra.end() && it->is_object()) engine_->setSpecData(*it);
        else if (auto p = s.patch.find("specData"); s.patch.is_object() && p != s.patch.end() && p->is_object()) engine_->setSpecData(*p);
    }
}

void EngineInstrument::prepare(double sr) {
    engine_->prepare(sr);
    broken_ = false;
}

bool EngineInstrument::setParamNorm(const std::string& id, double x) {
    const auto& sp = engine_->spec();
    const int i = sp.index(id);
    if (i < 0 || !(x >= 0.0 && x <= 1.0)) return false;
    engine_->setParam(i, syn::fromNorm(sp.params[size_t(i)], x));
    return true;
}

void EngineInstrument::controller(int cc, int v) {
    if (cc == 1) { engine_->setModWheel(v / 127.0); return; }
    if (cc < 0 || cc > 127) return;
    const int i = ccParam_[size_t(cc)];
    if (i < 0) return;
    const auto& p = engine_->spec().params[size_t(i)];
    engine_->setParam(i, syn::fromNorm(p, v / 127.0));
}

void EngineInstrument::process(float* L, float* R, int n) {
    if (broken_) return;
    // the engines add into their output; render into scratch so a broken patch can be caught
    static thread_local std::vector<float> l(kChunk), r(kChunk);
    for (int pos = 0; pos < n;) {
        const int c = std::min(kChunk, n - pos);
        std::fill(l.begin(), l.begin() + c, 0.f);
        std::fill(r.begin(), r.begin() + c, 0.f);
        engine_->process(l.data(), r.data(), c);
        for (int k = 0; k < c; ++k) {
            if (!std::isfinite(l[size_t(k)]) || !std::isfinite(r[size_t(k)])) {  // a broken patch must never blow up a mix
                engine_->panic();
                broken_ = true;
                return;
            }
            L[pos + k] += l[size_t(k)];
            R[pos + k] += r[size_t(k)];
        }
        pos += c;
    }
}

// ---- the app's plain voices ------------------------------------------------------------------------------------
BasicInstrument::BasicInstrument(const Sound& s) : kind_(s.engine) { setSound(s); }

void BasicInstrument::setSound(const Sound& s) {
    if (s.patch.is_object()) {
        if (auto it = s.patch.find("modRatio"); it != s.patch.end() && it->is_number()) modRatio_.store(it->get<double>());
        if (auto it = s.patch.find("modIndex"); it != s.patch.end() && it->is_number()) modIndex_.store(it->get<double>());
    }
}

void BasicInstrument::prepare(double sr) {
    sr_ = sr;
    // RBJ high-pass, 5 kHz, Q 1 (the noise voice)
    const double w = 2 * kPi * std::min(5000.0, sr * 0.45) / sr, alpha = std::sin(w) / 2.0, c = std::cos(w);
    const double a0 = 1 + alpha;
    b0_ = (1 + c) / 2 / a0; b1_ = -(1 + c) / a0; b2_ = (1 + c) / 2 / a0; a1_ = -2 * c / a0; a2_ = (1 - alpha) / a0;
}

void BasicInstrument::noteOn(int note, float level) {
    Voice* v = nullptr;
    for (auto& x : voices_) if (!x.on) { v = &x; break; }
    if (!v) {  // steal the oldest
        v = &voices_[0];
        for (auto& x : voices_) if (x.t > v->t) v = &x;
    }
    *v = Voice{};
    v->on = true;
    v->freq = noteFreq(note);
    v->peak = level;
    v->dur = kind_ == "noise" ? 0.12 : kind_ == "kick" ? 0.25 : 0.28;
}

void BasicInstrument::allNotesOff() { for (auto& v : voices_) v.on = false; }

void BasicInstrument::process(float* L, float* R, int n) {
    const double dt = 1.0 / sr_;
    const double bendMul = std::pow(2.0, bend_.load() / 12.0);
    const double ratio = modRatio_.load(), index = modIndex_.load();
    std::uniform_real_distribution<float> noise(-1.f, 1.f);
    for (auto& v : voices_) {
        if (!v.on) continue;
        const double tail = std::max(kDeClick + 0.005, v.dur);
        for (int k = 0; k < n; ++k) {
            if (v.t >= tail) { v.on = false; break; }
            const float g = ampEnv(v.t, v.peak, v.dur);
            double s = 0;
            if (kind_ == "noise") {
                const double x = noise(rng_);
                const double y = b0_ * x + v.z1;
                v.z1 = b1_ * x - a1_ * y + v.z2;
                v.z2 = b2_ * x - a2_ * y;
                s = y;
            } else if (kind_ == "kick") {
                const double f = v.t < 0.1 ? 160.0 * std::pow(45.0 / 160.0, v.t / 0.1) : 45.0;
                s = std::sin(2 * kPi * v.phase);
                v.phase += f * dt;
            } else if (kind_ == "fm") {
                const double f = v.freq * bendMul;
                const double m = std::sin(2 * kPi * v.mphase) * f * index;
                s = std::sin(2 * kPi * v.phase);
                v.phase += (f + m) * dt;
                v.mphase += f * ratio * dt;
                v.mphase -= std::floor(v.mphase);
            } else {
                const double f = v.freq * bendMul, inc = f * dt, ph = v.phase;
                if (kind_ == "sine") s = std::sin(2 * kPi * ph);
                else if (kind_ == "square") s = (ph < 0.5 ? 1.0 : -1.0) + polyBlep(ph, inc) - polyBlep(std::fmod(ph + 0.5, 1.0), inc);
                else if (kind_ == "triangle") s = 1.0 - 4.0 * std::abs(ph - 0.5);
                else s = (2.0 * ph - 1.0) - polyBlep(ph, inc);  // sawtooth (and anything unknown, as the app)
                v.phase += inc;
            }
            v.phase -= std::floor(v.phase);
            const float o = float(s) * g;
            L[k] += o;
            R[k] += o;
            v.t += dt;
        }
    }
}

// ---- samples ---------------------------------------------------------------------------------------------------
SampleInstrument::SampleInstrument(const Sound& s)
    : data_(s.sample), rootFreq_(s.rootFreq > 1 ? s.rootFreq : 261.6255653005986), start_(s.start), end_(s.end), keys_(s.keys) {}

std::string SampleInstrument::identity() const {
    char b[64];
    std::snprintf(b, sizeof b, "sample:%p", static_cast<const void*>(data_.get()));
    return std::string(b) + ":" + std::to_string(rootFreq_) + ":" + std::to_string(start_) + ":" + std::to_string(end_) + ":" +
           std::to_string(keys_.size());
}

void SampleInstrument::noteOn(int note, float level) {
    if (!data_ || data_->frames() < 2) return;
    const double len = double(data_->frames()) / data_->rate;
    double a = start_, b = end_ > start_ ? std::min(end_, len) : len;
    bool pitched = true;
    if (!keys_.empty()) {  // Slice → Key Map: the note picks the slice, which plays unpitched
        const auto& k = keys_[size_t(((note % int(keys_.size())) + int(keys_.size())) % int(keys_.size()))];
        a = k.first;
        b = k.second > k.first ? std::min(k.second, len) : len;
        pitched = false;
    }
    a = std::max(0.0, std::min(a, len));
    if (b <= a) return;
    Voice* v = nullptr;
    for (auto& x : voices_) if (!x.on) { v = &x; break; }
    if (!v) { v = &voices_[0]; for (auto& x : voices_) if (x.t > v->t) v = &x; }
    *v = Voice{};
    v->on = true;
    v->pos = a * data_->rate;
    v->end = b * data_->rate;
    v->rate = pitched ? noteFreq(note) / rootFreq_ : 1.0;
    if (!std::isfinite(v->rate) || v->rate <= 0) v->rate = 1;
    v->peak = level;
    v->dur = std::min((b - a) / v->rate, 8.0);
}

void SampleInstrument::allNotesOff() { for (auto& v : voices_) v.on = false; }

void SampleInstrument::process(float* L, float* R, int n) {
    if (!data_) return;
    const auto& ch = data_->ch;
    const bool stereo = ch.size() > 1;
    const double dt = 1.0 / sr_;
    const double srcStep = data_->rate / sr_;
    const double bendMul = std::pow(2.0, bend_.load() / 12.0);
    const size_t frames = data_->frames();
    for (auto& v : voices_) {
        if (!v.on) continue;
        const double tail = std::max(v.dur, 0.05);
        for (int k = 0; k < n; ++k) {
            if (v.pos >= v.end - 1 || v.t >= tail + 0.05 || size_t(v.pos) + 1 >= frames) { v.on = false; break; }
            const size_t i = size_t(v.pos);
            const float fr = float(v.pos - double(i));
            const float g = ampEnv(v.t, v.peak, tail);
            const float l = ch[0][i] + (ch[0][i + 1] - ch[0][i]) * fr;
            const float r = stereo ? ch[1][i] + (ch[1][i + 1] - ch[1][i]) * fr : l;
            L[k] += l * g;
            R[k] += r * g;
            v.pos += v.rate * bendMul * srcStep;
            v.t += dt;
        }
    }
}

}  // namespace mt
