/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-3dc4947bd06de3f7.nnue"

// The search uses the network's output times NetworkScale / 1000. The network
// was trained on the scores of nn-ca67400731c5f559, whose evaluations the
// search was tuned with, so it isn't scaled.
constexpr int NetworkScale = 1000;

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of. Like Stockfish's NormalizeToPawnValue, it has to be
// measured again for each new network: 83, the pawn of the previous
// network's scaled evaluations, times this network's mean |eval| over those
// (1.067).
constexpr int NormalizeToPawnValue = 89;

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
