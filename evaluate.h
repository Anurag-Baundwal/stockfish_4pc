/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Header
*/

#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include <algorithm>
#include <cstdint>

#include "position.h"
#include "types.h"

namespace Stockfish {

namespace Eval {

// The default net name is also used by the build to embed the network.
#define EvalFileDefaultName "nn-151b5fa3ffc108d6.nnue"

// The search uses the network's output times NetworkScale / 1000, then scales
// it by material (scale_evaluation). The network was trained on the scores of
// nn-ca67400731c5f559, whose evaluations the search was tuned with, so
// NetworkScale only offsets the material scaling: that makes the mean |eval|
// over the bench's evaluations 1.1232 times larger, and 1000 / 1.1232 = 890.
constexpr int NetworkScale = 890;

// The value of a pawn in the search's evaluations, which UCI scores are
// given in hundredths of. Like Stockfish's NormalizeToPawnValue, it has to be
// measured again for each new network: 83, the pawn of the previous
// network's scaled evaluations, times this network's mean |eval| over those
// (1.088).
constexpr int NormalizeToPawnValue = 90;

// Stockfish scales its evaluation by the material on the board:
// v += material * v / 90649, with material = 521 * pawns + non-pawn material.
// Here the pawn weight is 521 in this engine's pawns (521 * 127 / 208), and the
// divisor keeps Stockfish's ratio of starting material to divisor
// (24940 / 90649), so a full board scales evaluations up by 27.5% against bare
// kings, as in Stockfish.
constexpr int MaterialPawnWeight   = 318;
constexpr int MaterialScaleDivisor = 133596;

inline Value scale_evaluation(Value nnue, const Position& pos) {
    Value v = nnue * NetworkScale / 1000;

    // Scale the evaluation by total material
    const int material = MaterialPawnWeight * pos.count<PAWN>() + pos.non_pawn_material();
    v += Value(std::int64_t(material) * v / MaterialScaleDivisor);

    return std::clamp(v, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);
}

} // namespace Eval
} // namespace Stockfish

#endif // EVALUATE_H_INCLUDED
