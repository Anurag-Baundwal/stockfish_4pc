/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Evaluation Implementation (Material + Tempo Only)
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
  enum Term {
      // Indices 0-7 are reserved for PieceType values (such as KING = 6)
      MATERIAL = 8,
      PSQT_TERM,
      MOBILITY,
      THREAT,
      TOTAL,
      TERM_NB
  };

  // Trace scores are stored as raw values per color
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

  // Game phase limits
  constexpr int MidgameLimit = 24966;
  constexpr int EndgameLimit =  1693;

  // Evaluation class handles pure material calculation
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

  // Evaluation::value() computes material balance and applies game phase tapering + tempo
  template<Tracing T>
  Value Evaluation<T>::value() {

    Value teamMg = VALUE_ZERO;
    Value teamEg = VALUE_ZERO;
    Value enemyMg = VALUE_ZERO;
    Value enemyEg = VALUE_ZERO;

    Color stm = pos.side_to_move();
    Team usTeam = team_of(stm);

    // Calculate material for all colors
    for (int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);
        
        // Calculate MG/EG material explicitly to support tapered evaluation
        Value matMg = pos.non_pawn_material(col) + pos.count<PAWN>(col) * PawnValueMg;
        Value matEg = pos.count<KNIGHT>(col) * KnightValueEg
                    + pos.count<BISHOP>(col) * BishopValueEg
                    + pos.count<ROOK>(col)   * RookValueEg
                    + pos.count<QUEEN>(col)  * QueenValueEg
                    + pos.count<PAWN>(col)   * PawnValueEg;

        if constexpr (T) {
            Trace::add(MATERIAL, col, matMg);
            Trace::add(PSQT_TERM, col, 0);
            Trace::add(MOBILITY, col, 0);
            Trace::add(KING, col, 0);
            Trace::add(THREAT, col, 0);
        }

        // Add to score if it belongs to our team, otherwise subtract
        if (team_of(col) == usTeam) {
            teamMg += matMg;
            teamEg += matEg;
        } else {
            enemyMg += matMg;
            enemyEg += matEg;
        }
    }

    // Game Phase Interpolation
    const Value totalNonPawnMat = pos.non_pawn_material();

    int phase = totalNonPawnMat >= MidgameLimit ? 128
              : totalNonPawnMat <= EndgameLimit ? 0
              : ((totalNonPawnMat - EndgameLimit) * 128) / std::max(1, MidgameLimit - EndgameLimit);

    Value totalMg = teamMg - enemyMg;
    Value totalEg = teamEg - enemyEg;
    Value v = (totalMg * phase + totalEg * (128 - phase)) / 128;

    // Add tempo bonus for the side to move
    v += Eval::Tempo;

    if constexpr (T) {
        Trace::add(TOTAL, stm, v);
    }

    // Guarantee evaluation stays within non-mate bounds
    v = std::clamp(v, VALUE_MATED_IN_MAX_PLY + 1, VALUE_MATE_IN_MAX_PLY - 1);

    return v;
  }

} // namespace


namespace Eval {

/// evaluate() is the evaluator for the outer world. It returns a static
/// evaluation of the position from the point of view of the side to move.

Value evaluate(const Position& pos) {
    // static evaluation is generally not called when in check.
    assert(!pos.checkers());

    return Evaluation<NO_TRACE>(pos).value();
}


/// trace() is like evaluate(), but instead of returning a value, it returns
/// a string (suitable for outputting to stdout) that contains the detailed
/// descriptions and values of each evaluation term. Useful for debugging.

std::string trace(const Position& pos) {

    if (pos.checkers())
        return "Final evaluation: none (in check)";

    std::memset(scores, 0, sizeof(scores));

    // Side to move point of view
    Value v = Evaluation<TRACE>(pos).value();

    std::stringstream ss;
    ss << std::showpoint << std::noshowpos << std::fixed << std::setprecision(2);

    ss << " Contributing terms for the evaluation:\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|    Term    |   Red  |  Blue  | Yellow |  Green |\n"
       << "+------------+--------+--------+--------+--------+\n"
       << "|   Material | " 
       << std::setw(6) << to_cp(scores[MATERIAL][RED]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[MATERIAL][GREEN]) << " |\n"
       << "|       PSQT | " 
       << std::setw(6) << to_cp(scores[PSQT_TERM][RED]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[PSQT_TERM][GREEN]) << " |\n"
       << "|   Mobility | " 
       << std::setw(6) << to_cp(scores[MOBILITY][RED]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[MOBILITY][GREEN]) << " |\n"
       << "| King Safety| " 
       << std::setw(6) << to_cp(scores[KING][RED]) << " | "
       << std::setw(6) << to_cp(scores[KING][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[KING][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[KING][GREEN]) << " |\n"
       << "|    Threats | " 
       << std::setw(6) << to_cp(scores[THREAT][RED]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][BLUE]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][YELLOW]) << " | "
       << std::setw(6) << to_cp(scores[THREAT][GREEN]) << " |\n"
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

    ss << "Search evaluation      " << to_cp(Value(v * SearchScale / 1000)) << '\n';

    return ss.str();
}

} // namespace Eval
} // namespace Stockfish