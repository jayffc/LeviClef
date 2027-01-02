#include "bot/Night.hpp"
#include "core/SkyDarken.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

using namespace levibatone;
#define CHECK(x) do { if (!(x)) { std::printf("night_test.cpp:%d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
    using Bytes = std::array<unsigned char, core::sky::kBytes>;
    // Overworld, with and without the two bytes in front.
    CHECK(core::sky::darken(Bytes{0,0,0,0,1,7,9,9}) == 7);
    CHECK(core::sky::darken(Bytes{0,0,1,11,200,3,0,0}) == 11);
    CHECK(core::sky::darken(Bytes{0,0,0,0,1,0,0,0}) == 0);
    // Nether, End, nonsense, and what could be either.
    CHECK(!core::sky::darken(Bytes{1,0,1,1,0,0,0,0}));
    CHECK(!core::sky::darken(Bytes{2,0,0,0,0,0,0,0}));
    CHECK(!core::sky::darken(Bytes{0,0,0,0,1,12,0,0}));
    CHECK(!core::sky::darken(Bytes{0x40,0x12,0xff,0x7f,1,3,0,0}));

    bot::Night night;
    CHECK(!night.look(0, false, 100) && !night.dark() && !night.read()); // Nothing yet that shows it is alive.
    CHECK(!night.look(3, false, 120) && night.read());
    CHECK(night.look(8, false, 140) && night.dark());
    CHECK(!night.look(6, false, 160) && night.dark());
    CHECK(night.look(5, false, 180) && !night.dark());
    CHECK(!night.look(5, true, 200) && !night.dark());                   // One in the shade does not count against that.
    night.look(11, false, 220); CHECK(night.dark());
    night.doubt(); CHECK(!night.dark() && !night.read());
    CHECK(!night.look(11, false, 240) && !night.dark());                 // Never again by that.

    bot::Night guess; // Nothing to read.
    CHECK(!guess.look({}, false, 1000));
    for (int i = 0; i < 7; ++i) CHECK(!guess.look({}, true, 2000 + i * 20) && !guess.dark()); // A glimpse is not enough.
    CHECK(guess.look({}, true, 2140) && guess.dark() && !guess.read() && !guess.day(2140));
    CHECK(!guess.look({}, true, 7000) && guess.dark());
    CHECK(!guess.look({}, false, 11700) && guess.dark());
    CHECK(guess.look({}, false, 11900) && !guess.dark());
    CHECK(guess.day(12000) && !guess.day(26000));                        // Until the next one, at the latest.
    for (int i = 0; i < 7; ++i) CHECK(!guess.look({}, true, 26000 + i * 20));
    CHECK(guess.look({}, true, 26140) && guess.dark());
    CHECK(!guess.look({}, true, 27000) && guess.dark());
    std::puts("night ok");
}
