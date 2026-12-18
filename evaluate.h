/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-5392598d7e9555a8.nnue"

// The search uses the network's output times NetworkScale / 1000. The network
// is used unscaled, as it was tested, although its evaluations are 1.133
// times the size of nn-151b5fa3ffc108d6's, which the search was tuned with.
constexpr int NetworkScale = 1000;

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of. Like Stockfish's NormalizeToPawnValue, it has to be
// measured again for each new network: 90, the pawn of the previous network,
// times this network's mean |eval| over that network's (1.133).
constexpr int NormalizeToPawnValue = 102;

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
