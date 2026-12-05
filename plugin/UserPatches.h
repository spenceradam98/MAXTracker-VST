// MAX Tracker plugin: user patches, one .json file per patch in a folder per engine, separate from the factory presets
// (those are built into the plugin and never change).
//   macOS:   ~/Library/Application Support/MAX Tracker/Patches/<engine>/<name>.json
//   Windows: %APPDATA%\MAX Tracker\Patches\<engine>\<name>.json
#pragma once
#include <juce_core/juce_core.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace userpatches {

inline juce::File root() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Application Support/MAX Tracker/Patches");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("MAX Tracker/Patches");
#endif
}

inline juce::File folder(const std::string& engine) { return root().getChildFile(juce::File::createLegalFileName(juce::String(engine))); }

struct Entry { juce::String name; juce::File file; };

/// The engine's user patches, sorted by name.
inline std::vector<Entry> list(const std::string& engine) {
    std::vector<Entry> out;
    for (const auto& f : folder(engine).findChildFiles(juce::File::findFiles, false, "*.json")) out.push_back({f.getFileNameWithoutExtension(), f});
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.name.compareNatural(b.name) < 0; });
    return out;
}

inline juce::File fileFor(const std::string& engine, const juce::String& name) {
    return folder(engine).getChildFile(juce::File::createLegalFileName(name.trim()) + ".json");
}

/// Writes a patch. Returns "" or an error.
inline juce::String save(const std::string& engine, const juce::String& name, const nlohmann::ordered_json& patch) {
    if (name.trim().isEmpty()) return "Give the patch a name";
    const auto f = fileFor(engine, name);
    if (!f.getParentDirectory().createDirectory()) return "Couldn't create " + f.getParentDirectory().getFullPathName();
    nlohmann::ordered_json j = {{"format", "maxtracker-patch"}, {"version", 1}, {"engine", engine}, {"name", name.trim().toStdString()},
                                {"patch", patch}};
    if (!f.replaceWithText(juce::String(juce::CharPointer_UTF8(j.dump(1).c_str())))) return "Couldn't write " + f.getFullPathName();
    return {};
}

/// Reads a patch file: the patch in the app's shape (for `engine`), or nothing.
inline std::optional<nlohmann::ordered_json> load(const juce::File& f, const std::string& engine) {
    try {
        auto j = nlohmann::ordered_json::parse(f.loadFileAsString().toStdString());
        if (!j.is_object() || !j.contains("patch") || !j["patch"].is_object()) return std::nullopt;
        if (j.contains("engine") && j["engine"].is_string() && j["engine"].get<std::string>() != engine) return std::nullopt;
        return j["patch"];
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace userpatches
