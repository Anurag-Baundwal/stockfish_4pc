/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include <algorithm>

#include "types.h"

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-8b5802530c075aac.nnue"

// The search uses the network's output times NetworkScale / 1000. The network
// is used unscaled, as it was tested, although its evaluations are 1.133
// times the size of nn-151b5fa3ffc108d6's, which the search was tuned with.
inline int NetworkScale = 1000;

inline Value search_value(Value raw) {
    // Scale before caching, keeping the TT sentinel and mate scores distinct.
    return raw == VALUE_NONE ? VALUE_NONE
                             : std::clamp(raw * NetworkScale / 1000, VALUE_MATED_IN_MAX_PLY + 1,
                                          VALUE_MATE_IN_MAX_PLY - 1);
}

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of. Like Stockfish's NormalizeToPawnValue, it has to be
// measured again for each new network: 90, the pawn of the previous network,
// times this network's mean |eval| over that network's (1.133).
constexpr int NormalizeToPawnValue = 102;

inline int pawn_value() { return (NormalizeToPawnValue * NetworkScale + 500) / 1000; }

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
