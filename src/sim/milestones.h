// Play milestones: how far a player has got, in the order they are met. The
// rules know nothing about them; the browser game watches the world and tells
// the arcade's page about each one once (app/web_main.cpp).
#pragma once

#include "sim/world.h"

namespace kindling {

constexpr const char* kMilestoneIds[] = {
    "cabin-surveyed", "cabin-cleared", "cabin-repaired", "fire-lit", "settler-home"};

// The ones this world has reached: bit i for kMilestoneIds[i].
inline unsigned milestonesReached(const World& w) {
    const bool reached[] = {(w.surveyed & kSurveyAll) == kSurveyAll, w.cleared, w.repaired, w.kindled, w.settler.done};
    unsigned bits = 0, bit = 1;
    for (bool r : reached) {
        if (r) bits |= bit;
        bit <<= 1;
    }
    return bits;
}

class Milestones {
public:
    // What a loaded save had already reached was earned in an earlier sitting.
    void start(unsigned reached) { announced_ |= reached; }
    // Calls announce(id) for each milestone reached for the first time.
    template <class Announce>
    void watch(unsigned reached, Announce announce) {
        const unsigned fresh = reached & ~announced_;
        announced_ |= reached;
        unsigned bit = 1;
        for (const char* id : kMilestoneIds) {
            if (fresh & bit) announce(id);
            bit <<= 1;
        }
    }

private:
    unsigned announced_ = 0;
};

}  // namespace kindling
