// The world-building generator (src/sim/rng.h): its sequence is pinned so a
// change to it shows here by name, before it moves the fingerprints in
// test_determinism and test_playthrough; and uniform() stays in [lo, hi) and
// exact. CI runs this on GCC, MSVC and wasm, so the pins also hold the
// sequence identical across compilers.
#include <cstdint>

#include "check.h"
#include "sim/rng.h"

using namespace kindling;

int main() {
    // ---- the first outputs for a few seeds (seed 5 is the tests' world, 1881 the room's)
    {
        struct Pin {
            uint64_t seed;
            uint32_t first[4];
        };
        const Pin pins[] = {
            {0, {3894649422u, 2055130073u, 2315086854u, 2925816488u}},
            {1, {1412771199u, 1791099446u, 124312908u, 1968572995u}},
            {5, {338748765u, 3035781544u, 893179696u, 506164766u}},
            {1881, {3275808323u, 3305319386u, 2882045005u, 2871480146u}},
        };
        for (const Pin& p : pins) {
            Rng r(p.seed);
            for (uint32_t want : p.first) CHECK(r.next() == want);
        }
    }

    // ---- the same seed gives the same stream; nearby seeds start apart
    {
        Rng a(5), b(5);
        bool same = true;
        for (int i = 0; i < 1000; ++i) same = same && a.next() == b.next();
        CHECK(same);

        uint32_t firsts[256];
        for (uint64_t s = 0; s < 256; ++s) firsts[s] = Rng(s).next();
        bool distinct = true;
        for (int i = 0; i < 256; ++i)
            for (int j = i + 1; j < 256; ++j) distinct = distinct && firsts[i] != firsts[j];
        CHECK(distinct);
    }

    // ---- uniform(0, 1) is the top 24 bits of next(), exactly
    {
        Rng u(5), raw(5);
        bool exact = true;
        double sum = 0;
        for (int i = 0; i < 10000; ++i) {
            const float f = u.uniform(0, 1);
            const uint32_t bits = raw.next() >> 8;
            exact = exact && f * 16777216.0f == static_cast<float>(bits);
            sum += f;
        }
        CHECK(exact);
        // Loose: a stuck or biased generator, not a statistics test.
        CHECK(sum / 10000 > 0.48 && sum / 10000 < 0.52);
    }

    // ---- uniform(lo, hi) stays in [lo, hi) for the ranges the game draws from
    {
        struct Range {
            float lo, hi;
        };
        const Range ranges[] = {
            // grime.cpp
            {0.0f, 1.0f}, {-12.0f, 12.0f}, {-10.0f, 10.0f},
            // world.cpp
            {-3.0f, 2.2f}, {-1.6f, 3.4f}, {0.0f, 3.14159265f}, {-0.6f, 0.9f}, {-1.6f, 0.6f},
            // bridge/room.cpp
            {0.17f, 0.27f}, {0.24f, 0.42f}, {0.30f, 0.50f}, {0.04f, 0.08f},
            {-30.0f, 30.0f}, {-30.0f, -9.0f}, {5.0f, 11.0f}, {-1.5f, 1.5f}, {21.0f, 25.0f}, {6.0f, 10.0f},
        };
        for (const Range& rg : ranges) {
            Rng r(1881);
            bool inside = true;
            for (int i = 0; i < 20000; ++i) {
                const float v = r.uniform(rg.lo, rg.hi);
                inside = inside && v >= rg.lo && v < rg.hi;
            }
            CHECK(inside);
        }
    }

    TEST_MAIN_END();
}
