/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include "types.h"

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-8b5802530c075aac.nnue"

// Use 105% of the v7 output in search. At full scale its evaluations are
// 1.133 times the size of nn-151b5fa3ffc108d6's, which the search was tuned with.
constexpr int NetworkScale = 1050;

// Keep UCI scores in hundredths of a pawn. The unscaled v7 pawn is 102
// (90 for the previous network times the mean |eval| ratio of 1.133).
constexpr int NormalizeToPawnValue = (102 * NetworkScale + 500) / 1000;

// Scaling up must not turn an evaluation into a mate score.
constexpr Value scale_eval(Value v) {
    return std::clamp(v * NetworkScale / 1000, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);
}

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
