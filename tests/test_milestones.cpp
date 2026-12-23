// The play milestones the browser game announces: each one once, at the moment
// the autopilot's game reaches it, and none for what a loaded save already had.
#include <string>
#include <vector>

#include "check.h"
#include "sim/autopilot.h"
#include "sim/milestones.h"
#include "sim/progress.h"

using namespace kindling;

int main() {
    World w = newWorld(1881);
    Autopilot pilot;
    Milestones milestones;
    milestones.start(milestonesReached(w));
    std::vector<std::string> said;
    World halfway;
    const auto announce = [&](const char* id) {
        said.push_back(id);
        // Each arrives on the tick its step is finished, and not before.
        const int step = static_cast<int>(progress(w).step);
        const Step next[] = {Step::Clear, Step::Repair, Step::Furnish, Step::Welcome, Step::Done};
        CHECK(step >= static_cast<int>(next[said.size() - 1]));
        if (said.size() == 2) halfway = w;
    };
    const int64_t limit = 60LL * 60 * kTickRate;
    while (progress(w).step != Step::Done && w.tick < limit) {
        const size_t before = said.size();
        const int stepBefore = static_cast<int>(progress(w).step);
        tick(w, pilot.next(w));
        milestones.watch(milestonesReached(w), announce);
        if (static_cast<int>(progress(w).step) == stepBefore) CHECK(said.size() == before);
    }
    const std::vector<std::string> all(std::begin(kMilestoneIds), std::end(kMilestoneIds));
    CHECK(said == all);
    // Never twice.
    milestones.watch(milestonesReached(w), announce);
    CHECK(said.size() == all.size());

    // A loaded save announces only what comes after it.
    Milestones resumed;
    resumed.start(milestonesReached(halfway));
    std::vector<std::string> later;
    resumed.watch(milestonesReached(halfway), [&](const char* id) { later.push_back(id); });
    CHECK(later.empty());
    resumed.watch(milestonesReached(w), [&](const char* id) { later.push_back(id); });
    CHECK(later == std::vector<std::string>(all.begin() + 2, all.end()));
    TEST_MAIN_END();
}
