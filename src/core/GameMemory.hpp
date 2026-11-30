#pragma once
#include <cstddef>
#include <cstdint>
namespace levibatone::core {
// Validate an address against the loaded Minecraft ELF segments.
bool v8GameSegment(std::uintptr_t address, std::size_t bytes, unsigned flags);
}
