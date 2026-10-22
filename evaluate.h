/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-55d3897dc5c3f8d7.nnue"

// The search uses the network's output times NetworkScale / 1000. The network
// was trained on scores the size of the HCE's, while the search was tuned
// with the smaller evaluations of nn-ca67400731c5f559.
constexpr int NetworkScale = 380;

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of: PawnValueEg (219) times NetworkScale / 1000. Like
// Stockfish's NormalizeToPawnValue, it has to be measured again for each new
// network.
constexpr int NormalizeToPawnValue = 83;

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
