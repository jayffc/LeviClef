#include "NativeUiClock.hpp"
#include <chrono>
namespace levibatone::core::v23::detail {
std::uint64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}
