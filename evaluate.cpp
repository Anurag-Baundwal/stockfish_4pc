/*
  Stockfish 4PC - Evaluation Implementation
*/

#include "evaluate.h"
#include "position.h"
#include "types.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace Stockfish {

namespace Trace {

  enum Tracing { NO_TRACE, TRACE };
  enum Term { MATERIAL, TOTAL, TERM_NB };

  // Note: Trace scores are usually stored from Red's (or White's) perspective 
  // in normal chess, but for 4PC we will store the raw material per color.
  Value scores[TERM_NB][COLOR_NB];

  static void add(int idx, Color c, Value s) {
      scores[idx][c] = s;
  }

  static double to_cp(Value v) { 
      return static_cast<double>(v) / PawnValueMg; 
  }

} // namespace Trace

using namespace Trace;

namespace {

  template<Tracing T>
  class Evaluation {

  public:
    Evaluation() = delete;
    explicit Evaluation(const Position& p) : pos(p) {}
    Evaluation& operator=(const Evaluation&) = delete;
    
    Value value();

  private:
    const Position& pos;
  };

  template<Tracing T>
  Value Evaluation<T>::value() {

    Value score = VALUE_ZERO;
    Color stm = pos.side_to_move();
    Team usTeam = team_of(stm);

    // 1. Calculate Material for all 4 players
    // This is O(1) because non_pawn_material and count<PAWN> 
    // are updated incrementally in position.cpp
    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);
        Value mat = pos.non_pawn_material(col);
        mat += pos.count<PAWN>(col) * PawnValueMg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, mat);
        }

        // Add to the score if it belongs to our team, subtract if enemy team
        if (team_of(col) == usTeam) score += mat;
        else                        score -= mat;
    }

    // 2. Add tempo bonus for the side to move
    score += Eval::Tempo;

    if constexpr (T) {
        Trace::add(TOTAL, stm, score);
    }

    // 3. Guarantee evaluation stays within the non-mate bounds.
    // This ensures static evaluation never "accidentally" returns a Mate score.
    score = std::clamp(score, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);

    return score;
  }

} // namespace


namespace Eval {

Value evaluate(const Position& pos) {
    // In Stockfish, static evaluation is generally not called when in check.
    assert(!pos.checkers());

    return Evaluation<NO_TRACE>(pos).value();
}

std::string trace(const Position& pos) {
    // If we are in check, Stockfish's trace traditionally returns "none"
    if (pos.checkers())
        return "Final evaluation: none (in check)";

    std::memset(scores, 0, sizeof(scores));

    // Side to move point of view
    Value v = Evaluation<TRACE>(pos).value();

    std::stringstream ss;
    ss << std::showpoint << std::noshowpos << std::fixed << std::setprecision(2);

    ss << " Contributing terms for the simple material eval:\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|    Term    |   Red  |  Blue  | Yellow |  Green |\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|   Material | " 
       << std::setw(6) << to_cp(scores[MATERIAL][RED]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][GREEN]) << " |\n"
       << "+------------+--------+--------+--------+--------+\n";

    ss << "\nFinal evaluation       " << to_cp(v) << " (from side to move: ";
    
    switch (pos.side_to_move()) {
        case RED:    ss << "Red"; break;
        case BLUE:   ss << "Blue"; break;
        case YELLOW: ss << "Yellow"; break;
        case GREEN:  ss << "Green"; break;
        default:     ss << "Unknown"; break;
    }
    ss << ")\n";

    return ss.str();
}

} // namespace Eval
} // namespace Stockfish