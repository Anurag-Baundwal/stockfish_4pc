/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Time Management Implementation
*/

#include "timeman.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>

#include "search.h"
#include "ucioption.h"

namespace Stockfish {

TimePoint TimeManagement::optimum() const { return optimumTime; }
TimePoint TimeManagement::maximum() const { return maximumTime; }

void TimeManagement::clear() {
    availableNodes = -1;  // When in 'nodes as time' mode
}

void TimeManagement::advance_nodes_time(std::int64_t nodes) {
    assert(useNodesTime);
    availableNodes = std::max(int64_t(0), availableNodes - nodes);
}

void TimeManagement::init(Search::LimitsType& limits,
                          Color               us,
                          int                 ply,
                          const OptionsMap&   options,
                          double&             originalTimeAdjust) {
    TimePoint npmsec = TimePoint(options["nodestime"]);

    startTime    = limits.startTime;
    useNodesTime = npmsec != 0;

    if (limits.time[us] == 0)
        return;

    TimePoint moveOverhead = TimePoint(options["Move Overhead"]);
    double optScale, maxScale;

    if (useNodesTime)
    {
        if (availableNodes == -1)
            availableNodes = npmsec * limits.time[us]; 
            
        limits.time[us] = TimePoint(availableNodes);
        limits.inc[us] *= npmsec;
        limits.npmsec = npmsec;
        moveOverhead *= npmsec;
    }

    const int64_t   scaleFactor = useNodesTime ? npmsec : 1;
    const TimePoint scaledTime  = limits.time[us] / scaleFactor;

    // 4PC Games last longer. Default to 40 moves to go if unsupplied.
    int centiMTG = limits.movestogo ? std::min(limits.movestogo * 100, 5000) : 4000;

    if (scaledTime < 1000)
        centiMTG = int(scaledTime * 5.051);

    TimePoint timeLeft = std::max(TimePoint(1),
                 limits.time[us] + (limits.inc[us] * (centiMTG - 100) - moveOverhead * (200 + centiMTG)) / 100);

    // 4PC: scale ply to match standard chess progression rate
    double scaledPly = ply / 2.0;

    if (limits.movestogo == 0)
    {
        if (originalTimeAdjust < 0)
            originalTimeAdjust = 0.3272 * std::log10(double(timeLeft)) - 0.4141;

        double logTimeInSec = std::log10(scaledTime / 1000.0);
        double optConstant  = std::min(0.0029869 + 0.00033554 * logTimeInSec, 0.004905);
        double maxConstant  = std::max(3.3744 + 3.0608 * logTimeInSec, 3.1441);

        optScale = std::min(0.012112 + std::pow(scaledPly + 3.22713, 0.46866) * optConstant,
                            0.19404 * limits.time[us] / timeLeft) * originalTimeAdjust;

        // 4PC: Cap maxScale aggressively to 3.5 to avoid over-allocating time on a low clock
        maxScale = std::min(3.5, maxConstant + scaledPly / 12.352);
    }
    else
    {
        optScale = std::min((0.88 + scaledPly / 116.4) / (centiMTG / 100.0), 0.88 * limits.time[us] / timeLeft);
        // 4PC: Cap maxScale aggressively to 3.5 to avoid over-allocating time on a low clock
        maxScale = std::min(3.5, 1.3 + 0.11 * (centiMTG / 100.0));
    }

    optimumTime = TimePoint(std::max(1.0, optScale * timeLeft));
    maximumTime = TimePoint(std::max(double(optimumTime), 
                            std::min(0.8097 * limits.time[us] - moveOverhead, maxScale * optimumTime)));

    if (options["Ponder"])
        optimumTime += optimumTime / 4;
}

}  // namespace Stockfish