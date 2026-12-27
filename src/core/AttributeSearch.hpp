#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace levibatone::core {

// The hash the game keeps beside a name (FNV-1, 64 bits).
constexpr std::uint64_t nameHash(std::string_view name) {
    std::uint64_t hash = 0xcbf29ce484222325ull;
    for (const char c : name) hash = (hash * 0x100000001b3ull) ^ static_cast<unsigned char>(c);
    return hash;
}

// A way to an attribute whatever the player's list looks like: every
// attribute is one fixed object in the writable memory of the game library.
// One that is known shows where such an object keeps its name; the wanted one
// is then searched for by name, a piece of memory at a time. What is found are
// candidates: `belongs` decides once the game has looked one of them up.
class AttributeSearch {
public:
    struct Range { std::uintptr_t from = 0, to = 0; };

    // True when all of the memory has been looked through.
    template <class Peek>
    bool step(const Peek& peek, std::uintptr_t known, std::string_view name, std::string_view wanted, const std::vector<Range>& memory, std::size_t piece = 0x20000) {
        if (mDone) return true;
        if (!mStarted) { mStarted = true; if (!learn(peek, known, name, wanted)) return mDone = true; }
        while (mRange < memory.size() && memory[mRange].from + mAt + 8 > memory[mRange].to) { ++mRange; mAt = 0; }
        if (mRange >= memory.size()) return mDone = true;
        const std::uintptr_t from = memory[mRange].from + mAt;
        const std::size_t bytes = std::min<std::size_t>(piece, memory[mRange].to - from) / 8 * 8;
        mBuffer.resize(bytes / 8);
        if (peek(from, mBuffer.data(), bytes))
            for (std::size_t i = 0; i < mBuffer.size(); ++i)
                if (mBuffer[i] == mKey && mFound.size() < 16) consider(peek, from + i * 8 - mKeyAt, known, wanted);
        mAt += bytes;
        return false;
    }

    // Whether what the game answered for `attribute` is an instance of it. `image`: the whole library.
    // An instance that is missing on the player is answered with a fixed one inside the library.
    template <class Peek>
    static bool belongs(const Peek& peek, std::uintptr_t instance, std::uintptr_t attribute, std::uintptr_t knownInstance, std::uintptr_t known, Range image) {
        if (!instance || instance == knownInstance || (instance >= image.from && instance < image.to)) return false;
        for (std::uintptr_t at = 0; at < 0x100; at += 8) {
            std::uintptr_t value = 0;
            if (!peek(knownInstance + at, &value, sizeof value) || value != known) continue;
            return peek(instance + at, &value, sizeof value) && value == attribute;
        }
        return true; // Instances of this build do not point to their attribute.
    }

    const std::vector<std::uintptr_t>& found() const { return mFound; }
    bool done() const { return mDone; }
    // For the player to pass on when it does not work.
    std::string state() const {
        const auto offset = [](std::uintptr_t at) { return at == kNone ? std::string("-") : std::to_string(at); };
        return std::string(mDone ? "searched" : "searching") + ", hash " + offset(mHashAt) + ", name " + offset(mNameAt) + ", found " + std::to_string(mFound.size());
    }

private:
    static constexpr std::uintptr_t kNone = ~std::uintptr_t(0);
    static constexpr std::size_t kHead = 0x60;

    // The first eight bytes of a short string of the library: twice its length, then the text.
    static std::uint64_t inPlace(std::string_view text) {
        unsigned char raw[8]{static_cast<unsigned char>(text.size() << 1)};
        std::memcpy(raw + 1, text.data(), std::min<std::size_t>(7, text.size()));
        std::uint64_t word = 0; std::memcpy(&word, raw, 8);
        return word;
    }
    template <class Peek>
    static std::string text(const Peek& peek, std::uintptr_t at) {
        unsigned char raw[24];
        if (!peek(at, raw, sizeof raw)) return {};
        if (!(raw[0] & 1)) return raw[0] >> 1 <= 22 ? std::string(reinterpret_cast<const char*>(raw + 1), raw[0] >> 1) : std::string();
        std::uint64_t size = 0, data = 0;
        std::memcpy(&size, raw + 8, 8); std::memcpy(&data, raw + 16, 8);
        std::string result(size < 64 ? size : 0, '\0');
        return !result.empty() && peek(std::uintptr_t(data), result.data(), result.size()) ? result : std::string();
    }
    template <class Peek>
    bool learn(const Peek& peek, std::uintptr_t known, std::string_view name, std::string_view wanted) {
        for (std::uintptr_t at = 0; at < kHead; at += 8) {
            std::uint64_t word = 0;
            if (mHashAt == kNone && peek(known + at, &word, 8) && word == nameHash(name)) mHashAt = at;
            if (mNameAt == kNone && text(peek, known + at) == name) mNameAt = at;
        }
        if (mHashAt != kNone) { mKeyAt = mHashAt; mKey = nameHash(wanted); return true; }
        if (mNameAt == kNone || wanted.size() > 22) return false;
        mKeyAt = mNameAt; mKey = inPlace(wanted); return true;
    }
    template <class Peek>
    void consider(const Peek& peek, std::uintptr_t attribute, std::uintptr_t known, std::string_view wanted) {
        if (attribute % 8 || (mNameAt != kNone && text(peek, attribute + mNameAt) != wanted)) return;
        // Names alone lie about as well. In front of an attribute's there are a few small numbers, as with the known one.
        for (std::uintptr_t at = 0; at + 4 <= mKeyAt; at += 4) {
            std::uint32_t here = 0, there = 0;
            if (!peek(known + at, &there, 4) || !peek(attribute + at, &here, 4) || (there < 0x10000 && here >= 0x10000)) return;
        }
        mFound.push_back(attribute);
    }

    bool mStarted = false, mDone = false;
    std::uintptr_t mHashAt = kNone, mNameAt = kNone, mKeyAt = 0, mAt = 0;
    std::uint64_t mKey = 0;
    std::size_t mRange = 0;
    std::vector<std::uint64_t> mBuffer;
    std::vector<std::uintptr_t> mFound;
};

}
