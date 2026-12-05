#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

// Minimal little-endian NBT reader, sufficient for .mcstructure files
// (uncompressed BED NBT: root compound, no name on the root payload).
namespace levibatone::bot::nbt {

struct Value;
using List = std::vector<Value>;
using Compound = std::unordered_map<std::string, Value>;

struct Value {
    std::variant<std::monostate, std::int8_t, std::int16_t, std::int32_t, std::int64_t, float,
                 double, std::string, List, Compound>
        data;

    const Value* child(const std::string& name) const {
        const auto* object=asCompound();
        if (!object) return nullptr;
        auto found=object->find(name);
        return found==object->end() ? nullptr : &found->second;
    }

    bool isCompound() const { return std::holds_alternative<Compound>(data); }
    bool isList() const { return std::holds_alternative<List>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isInt() const { return std::holds_alternative<std::int32_t>(data); }

    const Compound *asCompound() const {
        const auto *v = std::get_if<Compound>(&data);
        return v ? v : nullptr;
    }
    const List *asList() const {
        const auto *v = std::get_if<List>(&data);
        return v ? v : nullptr;
    }
    const std::string *asString() const {
        const auto *v = std::get_if<std::string>(&data);
        return v ? v : nullptr;
    }
    std::int32_t asInt(std::int32_t fallback = 0) const {
        if (const auto *v = std::get_if<std::int32_t>(&data)) return *v;
        if (const auto *v = std::get_if<std::int8_t>(&data)) return *v;
        if (const auto *v = std::get_if<std::int16_t>(&data)) return *v;
        return fallback;
    }
};

class Reader {
public:
    static constexpr std::size_t kDefaultValueBudget=1'000'000;
    Reader(const std::uint8_t *data, std::size_t size, std::size_t valueBudget=kDefaultValueBudget)
        : mData(data), mSize(data ? size : 0), mRemainingValues(valueBudget) {}

    // .mcstructure BED NBT is little-endian; .litematic Java NBT is big-endian.
    void setBigEndian(bool bigEndian) { mBigEndian = bigEndian; }

    bool readTag(std::uint8_t type, Value &out);
    // Reads the named root compound: 1 byte type + name, then payload.
    bool readRoot(Value &out);

private:
    const std::uint8_t *mData;
    std::size_t mSize;
    std::size_t mPos = 0;
    std::size_t mRemainingValues;
    bool mBigEndian = false;

    bool u8(std::uint8_t &out);
    bool i16(std::int16_t &out);
    bool i32(std::int32_t &out);
    bool i64(std::int64_t &out);
    bool f32(float &out);
    bool f64(double &out);
    bool consumeValues(std::size_t count);
    bool string(std::string &out);
    bool readPayload(std::uint8_t type, Value &out, unsigned depth = 0);
};

// Parses one .mcstructure (uncompressed little-endian); returns the root compound.
bool parseMcstructure(const std::uint8_t *data, std::size_t size, Value &root);

// Parses an arbitrary NBT stream with an explicit endianness.
bool parseNbt(const std::uint8_t *data, std::size_t size, bool bigEndian, Value &root);

}
