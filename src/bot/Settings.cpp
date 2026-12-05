#include "Settings.hpp"

#include <cmath>

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <utility>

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
    {"v4ForwardSign", "1.0"},
    {"v4StrafeSign", "1.0"},
    {"allowPlace", "true"},
    {"allowSprint", "true"},
    {"allowDownward", "true"},
    {"v26VerticalDig", "true"},
    {"maxFallHeightNoWater", "3"},
    {"costHeuristic", "3.563"},
    {"blockPlacementPenalty", "20.0"},
    {"blockBreakAdditionalPenalty", "2.0"},
    {"jumpPenalty", "2.0"},
    {"walkOnWaterOnePenalty", "3.0"},
    {"mineGoalUpdateInterval", "5"},
    {"movementTimeoutTicks", "100"},
    {"maxNodes", "15000"},
    {"primaryTimeoutMs", "300"},
    {"failureTimeoutMs", "1500"},
    {"mineScanRadius", "32"},
    {"v20TorchSpacing", "14"},
    {"v23NativeSlots", "true"}, {"v23UiPulse", "true"},
    {"v21AutoCraft", "true"}, {"v21UiWidth", "1920"}, {"v21UiHeight", "1024"},
    {"discardExcessStone", "true"}, {"v22AutoSmelt", "true"}, {"v22InvX", "150"}, {"v22InvY", "115"},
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

std::optional<bool> parseBool(std::string_view value) {
    if (value == "true" || value == "1" || value == "on" || value == "yes") return true;
    if (value == "false" || value == "0" || value == "off" || value == "no") return false;
    return {};
}

std::optional<int> parseInt(std::string_view value) {
    if (value.empty()) return {};
    int parsed{};
    const auto end = value.data() + value.size();
    const auto [ptr, ec] = std::from_chars(value.data(), end, parsed);
    if (ec != std::errc{} || ptr != end) return {};
    return parsed;
}

std::optional<double> parseDouble(std::string_view value) {
    const std::string text(value);
    char *end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (end == text.data() || end != text.data() + text.size() || !std::isfinite(parsed)) return {};
    return parsed;
}

std::string_view trim(std::string_view value) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto first = value.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return {};
    return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

std::optional<std::string> normalize(std::string_view defaultValue, std::string_view input) {
    input = trim(input);
    if (defaultValue == "true" || defaultValue == "false") {
        if (const auto value = parseBool(input)) return *value ? "true" : "false";
        return {};
    }
    if (defaultValue.find('.') != std::string_view::npos) {
        if (!parseDouble(input)) return {};
    } else if (!parseInt(input)) {
        return {};
    }
    return std::string(input);
}

} // namespace

Settings &Settings::get() {
    static Settings instance;
    return instance;
}

Settings::Settings() : mValues(kDefaults) {}

bool Settings::getBool(std::string_view key, bool fallback) const {
    const auto it = mValues.find(std::string(key));
    return it == mValues.end() ? fallback : parseBool(it->second).value_or(fallback);
}

int Settings::getInt(std::string_view key, int fallback) const {
    const auto it = mValues.find(std::string(key));
    if (it == mValues.end()) return fallback;
    return parseInt(it->second).value_or(fallback);
}

double Settings::getDouble(std::string_view key, double fallback) const {
    const auto it = mValues.find(std::string(key));
    if (it == mValues.end()) return fallback;
    return parseDouble(it->second).value_or(fallback);
}

bool Settings::has(std::string_view key) const {
    return mValues.find(std::string(key)) != mValues.end();
}

std::vector<std::string> Settings::set(std::string_view key, std::string_view value) {
    std::string keyText(trim(key));
    const auto it = mValues.find(keyText);
    if (it == mValues.end()) {
        return {std::string("unknown setting: ") + keyText};
    }

    const auto normal = normalize(kDefaults.at(keyText), value);
    if (!normal) return {std::string("invalid value: ") + std::string(value)};

    auto previous = it->second;
    it->second = *normal;
    if (!persist()) {
        it->second = std::move(previous);
        return {"could not save setting: " + keyText};
    }
    return {keyText + " = " + it->second};
}

void Settings::loadStore(const std::filesystem::path &path) {
    mStorePath = path;
    mValues = kDefaults;
    std::ifstream file(path);
    if (!file) return;
    std::string line;
    while (std::getline(file, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key(trim(std::string_view(line).substr(0, eq)));
        const auto it = mValues.find(key);
        if (it == mValues.end()) continue;
        if (auto value = normalize(kDefaults.at(key), std::string_view(line).substr(eq + 1)))
            it->second = *value;
    }
}

bool Settings::persist() const {
    if (mStorePath.empty()) return true; // No persistent store configured.
    std::error_code ec;
    if (mStorePath.has_parent_path()) {
        std::filesystem::create_directories(mStorePath.parent_path(), ec);
        if (ec) return false;
    }
    auto temp = mStorePath;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::trunc);
        if (!file) return false;
        for (const auto &[key, value] : mValues) file << key << " = " << value << '\n';
        file.close();
        if (!file) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, mStorePath, ec);
    if (!ec) return true;
    std::filesystem::remove(temp, ec);
    return false;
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
