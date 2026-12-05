#include "rack.hpp"

namespace mt {

std::array<std::array<bool, kBankSlots>, kMaxTracks> Rack::slotsInUse(const Song& s) {
    std::array<std::array<bool, kBankSlots>, kMaxTracks> used{};
    for (int t = 0; t < s.trackCount() && t < kMaxTracks; ++t) {
        const int d = s.tracks[size_t(t)].defaultInst;
        if (d >= 1 && d <= kBankSlots) used[size_t(t)][size_t(d - 1)] = true;
    }
    for (const auto& p : s.patterns)
        for (int t = 0; t < int(p.tracks.size()) && t < kMaxTracks; ++t)
            for (const auto& st : p.tracks[size_t(t)])
                if (st.inst >= 1 && st.inst <= kBankSlots) used[size_t(t)][size_t(st.inst - 1)] = true;
    return used;
}

std::unique_ptr<Rack> Rack::build(const Song& s, double sr, int maxBlock, const Rack* old) {
    auto r = std::make_unique<Rack>();
    r->sampleRate = sr;
    r->maxBlock = std::max(64, maxBlock);
    const auto used = slotsInUse(s);
    auto make = [&](const Sound& snd, const Instrument* had, bool& adopt) -> std::unique_ptr<Instrument> {
        adopt = false;
        if (!snd.valid()) return nullptr;
        const auto id = Instrument::identityOf(snd);
        if (id.empty()) return nullptr;
        if (had && had->identity() == id && old && old->sampleRate == sr) {
            adopt = true;
            return nullptr;
        }
        auto ins = makeInstrument(snd);
        if (ins) ins->prepare(sr);
        return ins;
    };
    for (int t = 0; t < s.trackCount() && t < kMaxTracks; ++t) {
        auto& st = r->strips[size_t(t)];
        const auto* os = old ? &old->strips[size_t(t)] : nullptr;
        bool a = false;
        st.own = make(s.tracks[size_t(t)].own, os ? os->own.get() : nullptr, a);
        st.adopt[0] = a;
        for (int k = 0; k < kBankSlots; ++k) {
            if (!used[size_t(t)][size_t(k)]) continue;
            st.slots[size_t(k)] = make(s.bank[size_t(k)], os ? os->slots[size_t(k)].get() : nullptr, a);
            st.adopt[size_t(k + 1)] = a;
        }
    }
    for (auto& st : r->strips) {
        st.l.assign(size_t(r->maxBlock), 0.f);
        st.r.assign(size_t(r->maxBlock), 0.f);
    }
    return r;
}

void Rack::adopt(Rack& old, const Song& s) {
    for (int t = 0; t < kMaxTracks; ++t) {
        auto& st = strips[size_t(t)];
        auto& os = old.strips[size_t(t)];
        if (st.adopt[0]) st.own = std::move(os.own);
        for (int k = 0; k < kBankSlots; ++k)
            if (st.adopt[size_t(k + 1)]) st.slots[size_t(k)] = std::move(os.slots[size_t(k)]);
        st.adopt.fill(false);
    }
    updateSounds(s);
}

bool Rack::needsRebuild(const Song& s) const {
    const auto used = slotsInUse(s);
    for (int t = 0; t < kMaxTracks; ++t) {
        const auto& st = strips[size_t(t)];
        if (t >= s.trackCount()) {
            if (st.own) return true;
            continue;
        }
        const auto id = Instrument::identityOf(s.tracks[size_t(t)].own);
        if ((st.own ? st.own->identity() : std::string()) != id) return true;
        for (int k = 0; k < kBankSlots; ++k) {
            if (!used[size_t(t)][size_t(k)]) continue;
            const auto sid = Instrument::identityOf(s.bank[size_t(k)]);
            if ((st.slots[size_t(k)] ? st.slots[size_t(k)]->identity() : std::string()) != sid) return true;
        }
    }
    return false;
}

void Rack::updateSounds(const Song& s) {
    for (int t = 0; t < s.trackCount() && t < kMaxTracks; ++t) {
        auto& st = strips[size_t(t)];
        if (st.own) st.own->setSound(s.tracks[size_t(t)].own);
        for (int k = 0; k < kBankSlots; ++k)
            if (st.slots[size_t(k)]) st.slots[size_t(k)]->setSound(s.bank[size_t(k)]);
    }
}

}  // namespace mt
