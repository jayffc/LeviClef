#include "Settings.hpp"

#include <cmath>

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace levibatone::bot {

namespace {

const std::unordered_map<std::string, std::string> kDefaults{
    {"allowBreak", "true"},
    {"positionEyeOffset", "1.62"},
    {"v3RouteBreak", "false"},
    {"v14Dig", "true"},
    {"v16Explore", "true"},
    {"v16ExploreLimit", "12"},
    {"v16AutoInventory", "true"},
    {"v14LookWalk", "true"},
    {"v4WriteMove", "true"},
    {"v5MoveEnabled", "true"},
    {"v4ForwardSign", "1"},
    {"v4StrafeSign", "1"},
    {"allowPlace", "true"},
    {"allowSprint", "true"},
    {"allowDownward", "true"},
    {"v26VerticalDig", "true"},
    {"maxFallHeightNoWater", "3"},
    {"costHeuristic", "3.563"},
    {"blockPlacementPenalty", "20"},
    {"blockBreakAdditionalPenalty", "2"},
    {"jumpPenalty", "2"},
    {"walkOnWaterOnePenalty", "3"},
    {"mineGoalUpdateInterval", "5"},
    {"movementTimeoutTicks", "100"},
    {"maxNodes", "15000"},
    {"primaryTimeoutMs", "300"},
    {"failureTimeoutMs", "1500"},
    {"mineScanRadius", "32"},
    {"v20TorchSpacing", "14"},
    {"v23NativeSlots", "true"}, {"v23UiPulse", "true"},
    {"v21AutoCraft", "true"}, {"v21UiWidth", "1920"}, {"v21UiHeight", "1024"},
    {"v22AutoSmelt", "true"}, {"v22InvX", "150"}, {"v22InvY", "115"},
    {"v22InvStep", "72"}, {"v22InvCols", "9"}, {"v22HotbarY", "860"},
    {"v22InputX", "1031"}, {"v22InputY", "256"}, {"v22FuelX", "1031"}, {"v22FuelY", "580"},
    {"v22OutputX", "1354"}, {"v22OutputY", "418"},
    {"v21Combat", "true"}, {"v21ShieldUse", "false"}, {"v21Bridge", "true"},
    {"followRadius", "3"},
    {"followRange", "30"},
    {"followUpdateInterval", "10"},
    {"exploreForBlocks", "true"},
    {"farmReplant", "true"},
    {"allowParkour", "false"},
    {"allowDiagonalAscend", "false"},
    {"allowDiagonalDescend", "false"},
};

std::string_view trim(std::string_view value) {
    const auto begin=value.find_first_not_of(" \t\r\n");
    if(begin==std::string_view::npos)return {};
    const auto end=value.find_last_not_of(" \t\r\n");
    return value.substr(begin,end-begin+1);
}

bool parseBool(std::string_view value) {
    value=trim(value);
    return value == "true" || value == "1" || value == "on" || value == "yes";
}

std::string boolToString(bool value) { return value ? "true" : "false"; }

} // namespace

Settings &Settings::get() {
    static Settings instance;
    return instance;
}

Settings::Settings() : mValues(kDefaults) {}

bool Settings::getBool(std::string_view key, bool fallback) const {
    const auto it = mValues.find(std::string(key));
    return it == mValues.end() ? fallback : parseBool(it->second);
}

int Settings::getInt(std::string_view key, int fallback) const {
    const auto it = mValues.find(std::string(key));
    if (it == mValues.end()) return fallback;
    int result = fallback;
    const auto [ptr, ec] = std::from_chars(it->second.data(), it->second.data() + it->second.size(), result);
    return ec == std::errc{} && ptr == it->second.data() + it->second.size() ? result : fallback;
}

double Settings::getDouble(std::string_view key, double fallback) const {
    const auto it = mValues.find(std::string(key));
    if (it == mValues.end()) return fallback;
    std::string text(it->second);
    char *end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    return (end == text.data() + text.size() && end != text.data() && std::isfinite(parsed)) ? parsed : fallback;
}

bool Settings::has(std::string_view key) const {
    return mValues.find(std::string(key)) != mValues.end();
}

std::vector<std::string> Settings::set(std::string_view key, std::string_view value) {
    std::string keyText(trim(key));
    value=trim(value);
    const auto it = mValues.find(keyText);
    if (it == mValues.end()) {
        return {std::string("unknown setting: ") + keyText};
    }

    const bool isBool = value == "true" || value == "false";
    const bool isNumber = [&] {
        double parsed = 0.0;
        std::string text(value);
        char *end = nullptr;
        parsed = std::strtod(text.c_str(), &end);
        return end == text.data() + text.size() && end != text.data() && std::isfinite(parsed);
    }();
    if (!isBool && !isNumber) {
        return {std::string("invalid value: ") + std::string(value)};
    }

    it->second = std::string(value);
    persist();
    return {keyText + " = " + it->second};
}

void Settings::loadStore(const std::filesystem::path &path) {
    mStorePath = path;
    std::ifstream file(path);
    if (!file) return;
    std::string line;
    while (std::getline(file, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key(trim(std::string_view(line).substr(0, eq)));
        std::string value(trim(std::string_view(line).substr(eq + 1)));
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.erase(value.begin());
        const auto it = mValues.find(key);
        if (it != mValues.end() && !value.empty()) it->second = value;
    }
}

void Settings::persist() const {
    if (mStorePath.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(mStorePath.parent_path(), ec);
    std::ofstream file(mStorePath, std::ios::trunc);
    if (!file) return;
    for (const auto &[key, value] : mValues) {
        file << key << " = " << value << '\n';
    }
}

std::vector<std::string> Settings::list() const {
    std::vector<std::string> lines;
    lines.reserve(mValues.size());
    for (const auto &[key, value] : mValues) {
        lines.push_back(key + " = " + value);
    }
    return lines;
}

}
