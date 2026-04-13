/*
  Stockfish 4PC - Time Management
*/

#ifndef TIMEMAN_H_INCLUDED
#define TIMEMAN_H_INCLUDED

#include <cstdint>
#include "misc.h"
#include "types.h"

namespace Stockfish {

class OptionsMap;

namespace Search {
    struct LimitsType;
}

// Computes the optimal time to think depending on the maximum available time, 
// the game move number, and other parameters.
class TimeManagement {
   public:
    void init(Search::LimitsType& limits, Color us, int ply, const OptionsMap& options);

    TimePoint optimum() const;
    TimePoint maximum() const;
    
    template<typename FUNC>
    TimePoint elapsed(FUNC nodes) const {
        return useNodesTime ? TimePoint(nodes()) : elapsed_time();
    }
    
    TimePoint elapsed_time() const { return now() - startTime; }

    void clear();
    void advance_nodes_time(int64_t nodes);

   private:
    TimePoint startTime;
    TimePoint optimumTime;
    TimePoint maximumTime;

    int64_t availableNodes = -1;  
    bool    useNodesTime   = false; 
};

} // namespace Stockfish

#endif // TIMEMAN_H_INCLUDED