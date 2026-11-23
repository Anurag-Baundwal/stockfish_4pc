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

namespace {

// Time management parameters exposed for an SPSA tune, as integers scaled by
// the divisor next to each use. Divisors get a narrower range, so that the
// tune can never move them anywhere close to zero.
Range half_range(int v) { return v > 0 ? Range(v / 2, v * 3 / 2) : Range(v * 3 / 2, v / 2); }

int TmCentiMtg = 4000;
int TmOptConstBase = 29869, TmOptConstLog = 33554;
int TmMaxConstBase = 33744, TmMaxConstLog = 30608;
int TmOptScaleBase = 12112, TmOptScalePly = 322713, TmOptScalePow = 46866, TmOptScaleCap = 19404;
int TmMaxScaleCap  = 6873;
int TmMaxScalePlyDiv = 12352;

TUNE(TmCentiMtg, TmOptConstBase, TmOptConstLog, TmMaxConstBase, TmMaxConstLog,
     TmOptScaleBase, TmOptScalePly, TmOptScalePow, TmOptScaleCap, TmMaxScaleCap);
TUNE(SetRange(half_range), TmMaxScalePlyDiv);

}  // namespace

TimePoint TimeManagement::optimum() const { return optimumTime; }
TimePoint TimeManagement::maximum() const { return maximumTime; }

void TimeManagement::clear() {
    availableNodes = -1;  // When in 'nodes as time' mode
}

void TimeManagement::advance_nodes_time(std::int64_t nodes) {
    assert(useNodesTime);
    availableNodes = std::max(int64_t(0), availableNodes - nodes);
}

// Called at the beginning of the search and calculates
// the bounds of time allowed for the current game ply. We currently support:
//      1) x basetime (+ z increment)
//      2) x moves in y seconds (+ z increment)
void TimeManagement::init(Search::LimitsType& limits,
                          Color               us,
                          int                 ply,
                          const OptionsMap&   options,
                          double&             originalTimeAdjust) {
    TimePoint npmsec = TimePoint(options["nodestime"]);

    // If we have no time, we don't need to fully initialize TM.
    // startTime is used by movetime and useNodesTime is used in elapsed calls.
    startTime    = limits.startTime;
    useNodesTime = npmsec != 0;

    if (limits.time[us] == 0)
        return;

    // The formulas below come from Stockfish, where 'ply' counts the moves of
    // both players. In 4PC each player moves once every 4 plies, so halve the
    // game ply to keep the same number of own moves per ply as in chess.
    ply /= 2;

    TimePoint moveOverhead = TimePoint(options["Move Overhead"]);
    
    // optScale is a percentage of available time to use for the current move.
    // maxScale is a multiplier applied to optimumTime.
    double optScale, maxScale;

    // If we have to play in 'nodes as time' mode, then convert from time
    // to nodes, and use resulting values in time management formulas.
    // WARNING: to avoid time losses, the given npmsec (nodes per millisecond)
    // must be much lower than the real engine speed.
    if (useNodesTime)
    {
        if (availableNodes == -1)                       // Only once at game start
            availableNodes = npmsec * limits.time[us];  // Time is in msec
            
        // Convert from milliseconds to nodes
        limits.time[us] = TimePoint(availableNodes);
        limits.inc[us] *= npmsec;
        limits.npmsec = npmsec;
        moveOverhead *= npmsec;
    }

    // These numbers are used where multiplications, divisions,
    // or comparisons with constants are involved.
    const int64_t   scaleFactor = useNodesTime ? npmsec : 1;
    const TimePoint scaledTime  = limits.time[us] / scaleFactor;

    // Maximum move horizon
    int centiMTG = limits.movestogo ? std::min(limits.movestogo * 100, 5000) : TmCentiMtg;

    // If less than one second, gradually reduce centiMTG
    if (scaledTime < 1000)
        centiMTG = int(scaledTime * 5.051);

    // Make sure timeLeft is > 0 since we may use it as a divisor
    TimePoint timeLeft = std::max(TimePoint(1),
                 limits.time[us] + (limits.inc[us] * (centiMTG - 100) - moveOverhead * (200 + centiMTG)) / 100);

    // x basetime (+ z increment)
    // If there is a healthy increment, timeLeft can exceed the actual available
    // game time for the current move, so also cap to a percentage of available game time.
    if (limits.movestogo == 0)
    {
        // Extra time according to timeLeft
        if (originalTimeAdjust < 0)
            originalTimeAdjust = 0.3272 * std::log10(double(timeLeft)) - 0.4141;

        // Calculate time constants based on current time left.
        double logTimeInSec = std::log10(scaledTime / 1000.0);
        double optConstant  = std::min(TmOptConstBase / 1e7 + TmOptConstLog / 1e8 * logTimeInSec, 0.004905);
        double maxConstant  = std::max(TmMaxConstBase / 1e4 + TmMaxConstLog / 1e4 * logTimeInSec, 3.1441);

        optScale = std::min(TmOptScaleBase / 1e6 + std::pow(ply + TmOptScalePly / 1e5, TmOptScalePow / 1e5) * optConstant,
                            TmOptScaleCap / 1e5 * limits.time[us] / timeLeft) * originalTimeAdjust;

        maxScale = std::min(TmMaxScaleCap / 1e3, maxConstant + ply / (TmMaxScalePlyDiv / 1e3));
    }
    // x moves in y seconds (+ z increment)
    else
    {
        optScale = std::min((0.88 + ply / 116.4) / (centiMTG / 100.0), 0.88 * limits.time[us] / timeLeft);
        maxScale = 1.3 + 0.11 * (centiMTG / 100.0);
    }

    // Limit the maximum possible time for this move
    optimumTime = TimePoint(std::max(1.0, optScale * timeLeft));
    maximumTime = TimePoint(std::max(double(optimumTime), 
                            std::min(0.8097 * limits.time[us] - moveOverhead, maxScale * optimumTime)));

    if (options["Ponder"])
        optimumTime += optimumTime / 4;
}

}  // namespace Stockfish