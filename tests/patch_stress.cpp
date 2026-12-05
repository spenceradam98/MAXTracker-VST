// Switches every preset of every engine while notes sound (as a player clicking through patches does), plus random
// parameter moves and engine rebuilds, and checks the output stays finite. Run it under a memory checker to find
// out-of-range reads:  max_patch_stress [stride]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "instruments.hpp"
#include "presets.hpp"

using namespace mt;
namespace syn = maxdesk::synth;

int main(int argc, char** argv) {
    const int stride = argc > 1 ? std::max(1, std::atoi(argv[1])) : 1;
    std::mt19937 rng(7);
    std::vector<float> L(1024), R(1024);
    int switched = 0, bad = 0;
    for (const auto& b : presetBanks()) {
        const auto* spec = syn::engine(b.kind);
        if (!spec) { std::printf("no engine %s\n", b.kind); ++bad; continue; }
        Sound snd;
        snd.engine = b.kind;
        auto ins = makeInstrument(snd);
        ins->prepare(44100);
        ins->setBpm(128);
        int note = 0;
        for (int i = 0; i < b.count; i += stride) {
            auto patch = syn::defaults(*spec);
            for (int k = 0; k < b.params && k < int(patch.size()); ++k) patch[size_t(k)] = b.values[size_t(i) * size_t(b.params) + size_t(k)];
            snd.patch = syn::patchToJson(*spec, patch);
            ins->setSound(snd);  // mid-note, like clicking > in the panel while the pattern plays
            ins->noteOn(36 + (note++ * 7) % 48, 0.4f);
            for (int blk = 0; blk < 3; ++blk) {
                std::fill(L.begin(), L.end(), 0.f);
                std::fill(R.begin(), R.end(), 0.f);
                const int n = 64 + int(rng() % 960);
                ins->process(L.data(), R.data(), n);
                for (int k = 0; k < n; ++k)
                    if (!std::isfinite(L[size_t(k)]) || !std::isfinite(R[size_t(k)]) || std::abs(L[size_t(k)]) > 64.f) {
                        std::printf("bad output: %s preset %d %s\n", b.kind, i, b.names[i]);
                        ++bad;
                        break;
                    }
            }
            // a random knob anywhere in its range, and a selector at every option
            const auto& p = spec->params[rng() % spec->params.size()];
            ins->setParamNorm(p.id, double(rng() % 1001) / 1000.0);
            if (note % 5 == 0) ins->noteOff(36 + ((note - 3) * 7) % 48);
            if (note % 17 == 0) ins->allNotesOff();
            ++switched;
        }
        // every parameter at both ends, held note
        for (const auto& p : spec->params)
            for (double x : {0.0, 1.0}) {
                ins->setParamNorm(p.id, x);
                ins->noteOn(60, 0.5f);
                std::fill(L.begin(), L.end(), 0.f);
                std::fill(R.begin(), R.end(), 0.f);
                ins->process(L.data(), R.data(), 512);
                for (int k = 0; k < 512; ++k)
                    if (!std::isfinite(L[size_t(k)]) || !std::isfinite(R[size_t(k)])) {
                        std::printf("bad output: %s %s=%g\n", b.kind, p.id.c_str(), x);
                        ++bad;
                        break;
                    }
                ins->noteOff(60);
            }
        // and a fresh instrument for the last preset (an engine change rebuilds it)
        auto again = makeInstrument(snd);
        again->prepare(48000);
        again->noteOn(60, 0.5f);
        again->process(L.data(), R.data(), 512);
    }
    std::printf("patch stress: %d preset switches, %d problems\n", switched, bad);
    return bad ? 1 : 0;
}
