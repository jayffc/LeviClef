#pragma once
#include <charconv>
#include <string_view>
namespace levibatone::bot {
inline bool parseInteger(std::string_view value, int &result) noexcept {
    if (value.empty()) return false;
    if (value.front()=='+') {
        value.remove_prefix(1);
        if (value.empty() || value.front()=='-' || value.front()=='+') return false;
    }
    int parsed=0;
    const auto end=value.data()+value.size();
    const auto r=std::from_chars(value.data(),end,parsed);
    if (r.ec!=std::errc{} || r.ptr!=end) return false;
    result=parsed;
    return true;
}
}
