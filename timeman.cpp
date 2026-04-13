/*
  Stockfish 4PC - Time Management Implementation
*/

#include "timeman.h"
#include <algorithm>

#include "search.h"
#include "ucioption.h"

namespace Stockfish {

TimePoint TimeManagement::optimum() const { return optimumTime; }
TimePoint TimeManagement::maximum() const { return maximumTime; }

void TimeManagement::clear() {
    availableNodes = -1;
}

void TimeManagement::init(Search::LimitsType& limits, Color us, int /*ply*/, const OptionsMap& options) {
    TimePoint npmsec = TimePoint(options["nodestime"]);

    startTime = limits.startTime;
    useNodesTime = npmsec != 0;

    if (limits.time[us] == 0) {
        optimumTime = maximumTime = 0;
        return;
    }

    TimePoint time = limits.time[us];
    TimePoint inc = limits.inc[us];
    TimePoint moveOverhead = TimePoint(options["Move Overhead"]);

    if (useNodesTime) {
        if (availableNodes == -1) availableNodes = npmsec * time; 
        time = TimePoint(availableNodes);
        inc *= npmsec;
        moveOverhead *= npmsec;
    }

    // 4PC games can be long. Default to 40 moves to go if not provided by GUI.
    int mtg = limits.movestogo ? limits.movestogo : 40;

    // Calculate maximum safe time we can use without flagging
    TimePoint timeLeft = std::max(TimePoint(1), time + inc * (mtg - 1) - moveOverhead * mtg);

    // Basic allocation: use a fraction of the remaining time
    optimumTime = std::max(TimePoint(1), timeLeft / mtg);
    maximumTime = std::min(time - moveOverhead, optimumTime * 5);

    // Give a 25% bonus if pondering is enabled
    if (options["Ponder"]) {
        optimumTime += optimumTime / 4;
    }
}

} // namespace Stockfish