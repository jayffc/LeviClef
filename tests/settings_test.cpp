#include "bot/Settings.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using levibatone::bot::Settings;
#define CHECK(expr) do { if (!(expr)) { std::cerr << #expr << " at line " << __LINE__ << '\n'; return 1; } } while (false)

int main() {
    auto& cfg = Settings::get();
    cfg.set("allowBreak", "false");
    CHECK(cfg.set("allowBreak", "2").front().starts_with("invalid value"));
    CHECK(!cfg.getBool("allowBreak"));
    CHECK(cfg.set("maxNodes", "true").front().starts_with("invalid value"));
    CHECK(cfg.set("maxNodes", "12.5").front().starts_with("invalid value"));
    CHECK(cfg.getInt("maxNodes") == 15000);
    cfg.set("v4ForwardSign", "-0.5");
    CHECK(cfg.getDouble("v4ForwardSign") == -0.5);

    const auto name = "leviclef-settings-" + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto path = std::filesystem::temp_directory_path() / name;
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove(path,ec); } } cleanup{path};
    {
        std::ofstream file(path,std::ios::binary);
        CHECK(file);
        file << "  allowBreak = on  \r\n"
                "allowPlace = junk\r\n"
                "maxNodes = 400  \r\n"
                "maxNodes = 3.5\r\n"
                "jumpPenalty = nan\r\n"
                "blockBreakAdditionalPenalty = 1.25\r\n";
    }
    cfg.loadStore(path);
    CHECK(cfg.getBool("allowBreak"));
    CHECK(cfg.getBool("allowPlace"));
    CHECK(cfg.getInt("maxNodes") == 400);
    CHECK(cfg.getDouble("jumpPenalty") == 2.0);
    CHECK(cfg.getDouble("blockBreakAdditionalPenalty") == 1.25);
    cfg.set("allowBreak","off");
    cfg.loadStore(path);
    CHECK(!cfg.getBool("allowBreak"));
    CHECK(cfg.getInt("maxNodes") == 400);
    // Rename onto a directory must fail without changing live or on-disk settings.
    CHECK(std::filesystem::remove(path));
    CHECK(std::filesystem::create_directory(path));
    cfg.loadStore(path);
    CHECK(cfg.getBool("allowBreak"));
    CHECK(cfg.set("allowBreak","off").front().starts_with("could not save setting"));
    CHECK(cfg.getBool("allowBreak"));
    CHECK(std::filesystem::is_directory(path));
    CHECK(!std::filesystem::exists(path.string()+".tmp"));
    std::cout << "settings type, CRLF and failure handling: passed\n";
}
