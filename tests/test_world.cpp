// The World itself (sim/world.h), without the rules: the ruin a new game
// starts with, the clock's day, dusk and frost boundaries, the tools' and
// firewood's names, the reveal's keyframes, and what the fingerprint sees.
#include <cstring>
#include <set>
#include <string>

#include "check.h"
#include "sim/layout.h"
#include "sim/progress.h"
#include "sim/world.h"

using namespace kindling;
namespace L = kindling::layout;

namespace {

// The tick at which `minutes` of game time have passed since the start (9:00).
int64_t ticksFor(double minutes) {
    return static_cast<int64_t>(minutes / kGameMinutesPerSecond * kTickRate + 0.5);
}

World atTick(int64_t tick) {
    World w = newWorld(7, GrimeNoise::OneOctave);
    w.tick = tick;
    return w;
}

}  // namespace

int main() {
    // ---- a new game: the ruin as the player finds it
    {
        const World w = newWorld(11);
        CHECK(w.tick == 0 && w.seed == 11);
        CHECK(w.player.x == L::kSpawn.x && w.player.z == L::kSpawn.z && w.player.yaw == L::kSpawnYaw);
        CHECK(w.tool == Tool::None && w.carry == Carry::Nothing && w.carryIndex == -1);

        // Nine broken boards, five shingles and the fallen rafter, numbered from 1.
        CHECK(w.debris.size() == 15u);
        int boards = 0, shingles = 0, rafters = 0;
        for (size_t k = 0; k < w.debris.size(); ++k) {
            const Debris& d = w.debris[k];
            CHECK(d.id == static_cast<int32_t>(k) + 1);
            CHECK(!d.hauled);
            CHECK(d.pos.x > L::kInnerX0 && d.pos.x < L::kInnerX1 && d.pos.z > L::kInnerZ0 && d.pos.z < L::kInnerZ1);
            CHECK(d.pos.y > L::kFloorY);
            boards += d.kind == DebrisKind::Board ? 1 : 0;
            shingles += d.kind == DebrisKind::Shingle ? 1 : 0;
            rafters += d.kind == DebrisKind::Rafter ? 1 : 0;
        }
        CHECK(boards == 9 && shingles == 5 && rafters == 1);
        CHECK(w.debris.back().kind == DebrisKind::Rafter);

        for (PlankState p : w.planks) CHECK(p == PlankState::Rotten);
        for (int32_t b : w.windowBoards) CHECK(b == 1);
        CHECK(w.roofPatched == 0 && w.snow == 1.0f && w.debrisHauled == 0);
        CHECK(w.chair == ChairState::Broken && w.table == TableState::Toppled);
        CHECK(!w.cleared && !w.repaired && !w.kindled && w.surveyed == 0);
        CHECK(!w.hearth.lit && w.hearth.ash == 1.0f && w.wood.rounds == 6 && w.wood.woodpile == 2);
        CHECK(w.items.size() == newItems().size());

        // The reveal starts from the ruin: one keyframe, at tick 0, on the Survey.
        CHECK(w.history.size() == 1);
        CHECK(w.history[0].tick == 0 && w.history[0].step == static_cast<int32_t>(Step::Survey));

        // The same seed lays the same ruin; another seed scatters the debris differently.
        const World again = newWorld(11);
        const World other = newWorld(12);
        bool same = true, moved = false;
        for (size_t k = 0; k < w.debris.size(); ++k) {
            same = same && w.debris[k].pos.x == again.debris[k].pos.x && w.debris[k].pos.z == again.debris[k].pos.z;
            moved = moved || w.debris[k].pos.x != other.debris[k].pos.x;
        }
        CHECK(same && moved);
    }

    // ---- the clock: a game hour every three real minutes, from 9:00 on day 0
    {
        CHECK(gameMinutes(atTick(0)) == kStartMinute);
        const double hourLater = gameMinutes(atTick(180 * kTickRate));  // three real minutes
        CHECK(hourLater > kStartMinute + 59.999 && hourLater < kStartMinute + 60.001);
        CHECK(dayNumber(atTick(0)) == 0);

        // Midnight, fifteen game hours in: the day number turns over and the time of day wraps.
        const int64_t midnight = ticksFor(15 * 60);
        CHECK(dayNumber(atTick(midnight - 1)) == 0);
        CHECK(timeOfDay(atTick(midnight - 1)) > 0.999);
        CHECK(dayNumber(atTick(midnight + 1)) == 1);
        CHECK(timeOfDay(atTick(midnight + 1)) < 0.001);
        // Noon of the second day.
        const World noon = atTick(ticksFor(27 * 60));
        CHECK(dayNumber(noon) == 1);
        CHECK(timeOfDay(noon) > 0.4999 && timeOfDay(noon) < 0.5001);

        // Dusk from 16:30 to 7:00 the next morning.
        const int64_t dusk1630 = ticksFor(7.5 * 60);
        const int64_t dawn0700 = ticksFor(22 * 60);
        CHECK(!dusk(atTick(0)));
        CHECK(!dusk(atTick(dusk1630 - 1)));
        CHECK(dusk(atTick(dusk1630 + 1)));
        CHECK(dusk(atTick(midnight + 1)));
        CHECK(dusk(atTick(dawn0700 - 1)));
        CHECK(!dusk(atTick(dawn0700 + 1)));

        // The first frost at 20:00, and it does not lift.
        const int64_t frost2000 = ticksFor(11 * 60);
        CHECK(!frosted(atTick(frost2000 - 1)));
        CHECK(frosted(atTick(frost2000 + 1)));
        CHECK(frosted(atTick(ticksFor(27 * 60))));  // noon the next day
    }

    // ---- names: every tool and every form of firewood has its own
    {
        const char* tools[] = {"Bare hands", "Broom", "Scrub brush", "Shovel", "Saw",
                               "Pry bar",    "Hammer", "Axe",        "Matches", "Curry comb"};
        static_assert(static_cast<int>(sizeof(tools) / sizeof(tools[0])) == kToolCount, "one name per tool");
        for (int t = 0; t < kToolCount; ++t) CHECK(std::strcmp(toolName(static_cast<Tool>(t)), tools[t]) == 0);
        CHECK(std::string(toolName(Tool::Count)).empty());
        CHECK(std::string(toolName(static_cast<Tool>(99))).empty());

        CHECK(std::strcmp(woodName(Wood::Round), "a log round") == 0);
        CHECK(std::strcmp(woodName(Wood::Split), "a split log") == 0);
        CHECK(std::strcmp(woodName(Wood::Kindling), "kindling") == 0);
        CHECK(std::string(woodName(static_cast<Wood>(99))).empty());
    }

    // ---- keyframes: what can be seen, and a world that looks like it
    {
        World w = newWorld(21, GrimeNoise::OneOctave);
        // Each surface gets a pattern no two neighbouring texels share.
        for (int s = 0; s < kSurfaceCount; ++s) {
            const SurfaceDef& d = surfaceDef(static_cast<Surface>(s));
            std::vector<uint8_t>& t = w.grime.texels[static_cast<size_t>(s)];
            for (int j = 0; j < d.height; ++j)
                for (int i = 0; i < d.width; ++i)
                    t[static_cast<size_t>(j * d.width + i)] = static_cast<uint8_t>((i * 7 + j * 13 + s) & 0xFF);
        }
        w.tick = 4321;
        w.player = {1.5f, -0.5f, 0.75f, 0.2f};
        w.debris[0].hauled = true;
        w.planks[1] = PlankState::New;
        w.windowBoards[2] = 0;
        w.roofPatched = 0x5;
        w.chair = ChairState::Mended;
        w.snow = 0.25f;
        w.hearth.lit = true;
        w.hearth.fire = 0.6f;
        w.wood.woodpile = 4;
        w.wood.rounds = 3;
        w.lantern = true;
        w.surveyed = kSurveyAll;
        w.cleared = true;
        w.horse.dirt = 0.1f;

        const Keyframe k = snapshot(w);
        CHECK(k.tick == 4321);
        CHECK(k.step == static_cast<int32_t>(progress(w).step));
        CHECK(k.playerX == 1.5f && k.playerZ == -0.5f && k.playerYaw == 0.75f);
        CHECK(k.lantern && k.woodpile == 4 && k.snow == 0.25f && k.roofPatched == 0x5);
        CHECK(k.hearth.lit && k.hearth.fire == 0.6f);
        // Grime at half resolution: every other texel, rounded up for an odd size.
        for (int s = 0; s < kSurfaceCount; ++s) {
            const SurfaceDef& d = surfaceDef(static_cast<Surface>(s));
            const int hw = (d.width + 1) / 2, hh = (d.height + 1) / 2;
            CHECK(k.grime[static_cast<size_t>(s)].size() == static_cast<size_t>(hw * hh));
            CHECK(k.grime[static_cast<size_t>(s)][0] == w.grime.at(static_cast<Surface>(s), 0, 0));
            CHECK(k.grime[static_cast<size_t>(s)][1] == w.grime.at(static_cast<Surface>(s), 2, 0));
        }

        World base = newWorld(21, GrimeNoise::OneOctave);
        base.horse.dirt = 0.9f;
        base.wood.rounds = 6;
        const World seen = fromKeyframe(base, k);
        CHECK(seen.tick == 4321);
        CHECK(seen.player.x == 1.5f && seen.player.z == -0.5f && seen.player.yaw == 0.75f);
        CHECK(seen.debris[0].hauled && seen.planks[1] == PlankState::New && seen.windowBoards[2] == 0);
        CHECK(seen.roofPatched == 0x5 && seen.chair == ChairState::Mended && seen.snow == 0.25f);
        CHECK(seen.hearth.lit && seen.wood.woodpile == 4 && seen.lantern);
        CHECK(seen.history.empty());
        // What a keyframe does not hold comes from the base.
        CHECK(seen.horse.dirt == 0.9f && seen.wood.rounds == 6 && seen.surveyed == 0);
        // Grime scaled back up: each texel takes its 2x2 block's top-left value.
        for (int s = 0; s < kSurfaceCount; ++s) {
            const SurfaceDef& d = surfaceDef(static_cast<Surface>(s));
            CHECK(seen.grime.texels[static_cast<size_t>(s)].size() == static_cast<size_t>(d.width * d.height));
            bool blocks = true;
            for (int j = 0; j < d.height; ++j)
                for (int i = 0; i < d.width; ++i)
                    blocks = blocks && seen.grime.at(static_cast<Surface>(s), i, j) ==
                                           w.grime.at(static_cast<Surface>(s), i - i % 2, j - j % 2);
            CHECK(blocks);
        }
    }

    // ---- a keyframe's step sets the step latches, so progress() reads as it did then
    {
        const World base = newWorld(3, GrimeNoise::OneOctave);
        Keyframe k = snapshot(base);
        const struct {
            Step step;
            bool cleared, repaired, kindled;
        } cases[] = {
            {Step::Survey, false, false, false}, {Step::Clear, false, false, false},
            {Step::Repair, true, false, false},  {Step::Furnish, true, true, false},
            {Step::Kindle, true, true, false},   {Step::Welcome, true, true, true},
            {Step::Done, true, true, true},
        };
        for (const auto& c : cases) {
            k.step = static_cast<int32_t>(c.step);
            const World seen = fromKeyframe(base, k);
            CHECK(seen.cleared == c.cleared && seen.repaired == c.repaired && seen.kindled == c.kindled);
        }
        // Whatever the player was holding is not in the picture.
        World carrying = base;
        carrying.carry = Carry::Firewood;
        carrying.carryIndex = static_cast<int32_t>(Wood::Split);
        const World seen = fromKeyframe(carrying, snapshot(carrying));
        CHECK(seen.carry == Carry::Nothing && seen.carryIndex == -1);
    }

    // ---- the fingerprint: equal worlds agree, and a change to saved state shows
    {
        const World w = newWorld(5, GrimeNoise::OneOctave);
        const uint64_t f = fingerprint(w);
        CHECK(fingerprint(World(w)) == f);
        CHECK(fingerprint(newWorld(5, GrimeNoise::OneOctave)) == f);

        std::set<uint64_t> seen{f};
        auto differs = [&](void (*change)(World&)) {
            World c = w;
            change(c);
            return seen.insert(fingerprint(c)).second;
        };
        CHECK(differs([](World& c) { c.tick += 1; }));
        CHECK(differs([](World& c) { c.player.pitch = 0.1f; }));
        CHECK(differs([](World& c) { c.tool = Tool::Axe; }));
        CHECK(differs([](World& c) { c.debris[3].hauled = true; }));
        CHECK(differs([](World& c) { c.planks[2] = PlankState::Removed; }));
        CHECK(differs([](World& c) { c.items[0].place = ItemPlace::Carried; }));
        CHECK(differs([](World& c) { c.hearth.matchesStruck = 1; }));
        CHECK(differs([](World& c) { c.wood.kindlingByBlock = 2; }));
        CHECK(differs([](World& c) { c.horse.greeted = true; }));
        CHECK(differs([](World& c) { c.settler.line = 0; }));
        CHECK(differs([](World& c) { c.history.push_back(snapshot(c)); }));
        CHECK(differs([](World& c) { c.grime.texels[0][0] = static_cast<uint8_t>(c.grime.texels[0][0] ^ 1u); }));
        CHECK(differs([](World& c) { c.surveyed = kSurveyGrime; }));
        CHECK(differs([](World& c) { c.kindled = true; }));
    }

    TEST_MAIN_END();
}
