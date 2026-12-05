// MAX Tracker plugin: every engine's preset bank (MAX Tracker Mini firmware v10 patches, as in MAX Engines).
#pragma once
#include <string>
#include <vector>

namespace mt {

struct PresetBank {
    const char* kind = "";
    int count = 0, params = 0;
    const char* const* names = nullptr;
    const char* const* groups = nullptr;
    const float* values = nullptr;  // count x params (selector = option index)
};

/// The 36 engines in the app's menu order.
const std::vector<PresetBank>& presetBanks();
const PresetBank* presetBank(const std::string& kind);

}  // namespace mt
