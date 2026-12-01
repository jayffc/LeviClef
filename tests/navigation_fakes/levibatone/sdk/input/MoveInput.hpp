#pragma once
#include <bitset>
#include "levibatone/sdk/Types.hpp"

namespace levibatone::sdk {
enum class MoveInputFlag { SneakDown, JumpDown, SprintDown, Up, Down, Left, Right };
struct MoveInputState {
    std::bitset<7> flags;
    Vec2 mAnalogMoveVector{};
};
struct MoveInputComponent {
    MoveInputState mInputState, mRawInputState;
    Vec2 mMove{};
};
inline MoveInputComponent testInput;
inline MoveInputComponent* getMoveInputComponent(void* player) { return player ? &testInput : nullptr; }
inline void setFlag(MoveInputState& state, MoveInputFlag flag, bool enabled) {
    state.flags.set(static_cast<std::size_t>(flag), enabled);
}
inline bool testFlag(const MoveInputState& state, MoveInputFlag flag) {
    return state.flags.test(static_cast<std::size_t>(flag));
}
}
