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
#include "tune.h"
#include "ucioption.h"

namespace Stockfish {

namespace {

// =========================================================================
// TUNABLE TIME MANAGEMENT PARAMETERS
// =========================================================================

int TM_CentiMTG_Max = 5000;
int TM_CentiMTG_Base = 4000;
int TM_Scale_Thresh = 1000;
int TM_Scale_Mult = 5051; // Divisor: 1000

int TM_TL_Sub = 100;
int TM_TL_Overhead = 200;

int TM_OrigAdj_Mult = 3272; // Divisor: 10000
int TM_OrigAdj_Sub = 4141; // Divisor: 10000

int TM_OptConst_Base = 29869; // Divisor: 10,000,000
int TM_OptConst_Mult = 33554; // Divisor: 100,000,000
int TM_OptConst_Max = 49050; // Divisor: 10,000,000

int TM_MaxConst_Base = 33744; // Divisor: 10000
int TM_MaxConst_Mult = 30608; // Divisor: 10000
int TM_MaxConst_Min = 31441; // Divisor: 10000

int TM_OptScale_Base = 12112; // Divisor: 1,000,000
int TM_OptScale_PlyAdd = 32271; // Divisor: 10000
int TM_OptScale_PlyPow = 4687; // Divisor: 10000
int TM_OptScale_MaxMult = 19404; // Divisor: 100,000

int TM_MaxScale_Max = 6873; // Divisor: 1000
int TM_MaxScale_PlyDiv = 12352; // Divisor: 1000

int TM_MoveOpt_Base = 880; // Divisor: 1000
int TM_MoveOpt_PlyDiv = 1164; // Divisor: 10
int TM_MoveMax_Base = 130; // Divisor: 100
int TM_MoveMax_Mult = 11; // Divisor: 100

int TM_Max_Limit = 8097; // Divisor: 10000
int TM_Ponder_Div = 4;

TUNE(TM_CentiMTG_Max, TM_CentiMTG_Base, TM_Scale_Thresh, TM_Scale_Mult, 
     TM_TL_Sub, TM_TL_Overhead, TM_OrigAdj_Mult, TM_OrigAdj_Sub, 
     TM_OptConst_Base, TM_OptConst_Mult, TM_OptConst_Max, 
     TM_MaxConst_Base, TM_MaxConst_Mult, TM_MaxConst_Min, 
     TM_OptScale_Base, TM_OptScale_PlyAdd, TM_OptScale_PlyPow, TM_OptScale_MaxMult, 
     TM_MaxScale_Max, TM_MaxScale_PlyDiv, TM_MoveOpt_Base, TM_MoveOpt_PlyDiv, 
     TM_MoveMax_Base, TM_MoveMax_Mult, TM_Max_Limit);

} // namespace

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
    int centiMTG = limits.movestogo ? std::min(limits.movestogo * 100, TM_CentiMTG_Max) : TM_CentiMTG_Base;

    // If less than one second, gradually reduce centiMTG
    if (scaledTime < TM_Scale_Thresh)
        centiMTG = int(scaledTime * (TM_Scale_Mult / 1000.0));

    // Make sure timeLeft is > 0 since we may use it as a divisor
    TimePoint timeLeft = std::max(TimePoint(1),
                 limits.time[us] + (limits.inc[us] * (centiMTG - TM_TL_Sub) - moveOverhead * (TM_TL_Overhead + centiMTG)) / 100);

    // x basetime (+ z increment)
    // If there is a healthy increment, timeLeft can exceed the actual available
    // game time for the current move, so also cap to a percentage of available game time.
    if (limits.movestogo == 0)
    {
        // Extra time according to timeLeft
        if (originalTimeAdjust < 0)
            originalTimeAdjust = (TM_OrigAdj_Mult / 10000.0) * std::log10(double(timeLeft)) - (TM_OrigAdj_Sub / 10000.0);

        // Calculate time constants based on current time left.
        double logTimeInSec = std::log10(scaledTime / 1000.0);
        double optConstant  = std::min((TM_OptConst_Base / 10000000.0) + (TM_OptConst_Mult / 100000000.0) * logTimeInSec, (TM_OptConst_Max / 10000000.0));
        double maxConstant  = std::max((TM_MaxConst_Base / 10000.0) + (TM_MaxConst_Mult / 10000.0) * logTimeInSec, (TM_MaxConst_Min / 10000.0));

        optScale = std::min((TM_OptScale_Base / 1000000.0) + std::pow(ply + (TM_OptScale_PlyAdd / 10000.0), (TM_OptScale_PlyPow / 10000.0)) * optConstant,
                            (TM_OptScale_MaxMult / 100000.0) * limits.time[us] / timeLeft) * originalTimeAdjust;

        maxScale = std::min((TM_MaxScale_Max / 1000.0), maxConstant + ply / (TM_MaxScale_PlyDiv / 1000.0));
    }
    // x moves in y seconds (+ z increment)
    else
    {
        optScale = std::min(((TM_MoveOpt_Base / 1000.0) + ply / (TM_MoveOpt_PlyDiv / 10.0)) / (centiMTG / 100.0), (TM_MoveOpt_Base / 1000.0) * limits.time[us] / timeLeft);
        maxScale = (TM_MoveMax_Base / 100.0) + (TM_MoveMax_Mult / 100.0) * (centiMTG / 100.0);
    }

    // Limit the maximum possible time for this move
    optimumTime = TimePoint(std::max(1.0, optScale * timeLeft));
    maximumTime = TimePoint(std::max(double(optimumTime), 
                            std::min((TM_Max_Limit / 10000.0) * limits.time[us] - moveOverhead, maxScale * optimumTime)));

    if (options["Ponder"])
        optimumTime += optimumTime / TM_Ponder_Div;
}

}  // namespace Stockfish