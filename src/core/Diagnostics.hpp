#pragma once
#include <cstdint>
#include <filesystem>
#include <string_view>
namespace levibatone::core {
// Bounded JSONL file plus Android logcat. Diagnostics never throw into the game.
bool setDiagnosticFile(const std::filesystem::path& path) noexcept;
void diagnosticEvent(std::string_view category,std::string_view message,
                     std::uint64_t request=0,std::uint64_t generation=0) noexcept;
}
