/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Pawn Structure Evaluation Implementation
*/

#include "pawns.h"

#include <algorithm>
#include <cassert>

#include "bitboard.h"
#include "position.h"

namespace Stockfish {

namespace {

#define S(mg, eg) make_score(mg, eg)

  // Pawn penalties
  constexpr Score Backward = S( 9, 24);
  constexpr Score Doubled  = S(11, 56);
  constexpr Score Isolated = S( 5, 15);

  // Connected pawn bonus by relative rank. Pawns start on relative rank 1 and
  // promote on relative rank 10, so the values from relative rank 4 on are
  // Stockfish's at the same distance from promotion.
  constexpr int Connected[11] = { 0, 4, 5, 6, 7, 8, 12, 29, 48, 86, 0 };

#undef S

  Bitboard pawn_attacks(Color c, const Bitboard& b) {
      switch (c) {
          case RED:    return pawn_attacks_bb<RED>(b);
          case BLUE:   return pawn_attacks_bb<BLUE>(b);
          case YELLOW: return pawn_attacks_bb<YELLOW>(b);
          default:     return pawn_attacks_bb<GREEN>(b);
      }
  }

  // Scores the pawns of one color. Enemy pawns block or control the squares
  // in front of ours (stopSquares); the partner's pawns don't interact with
  // ours here.
  Score evaluate(const Position& pos, Color us, const Bitboard& stopSquares) {

    const Color     partner = Color((us + 2) % COLOR_NB);
    const Direction Up      = pawn_push(us);
    const Bitboard  ourPawns = pos.pieces(us, PAWN);

    Score score = SCORE_ZERO;
    Bitboard b = ourPawns;

    while (b) {
        Square s = pop_lsb(b);
        int    r = relative_rank(us, s);

        assert(r >= 1 && r <= 9);

        // The partner's pawns move the other way, so their attack masks give
        // the squares behind our pawn (support) and beside it (phalanx).
        Bitboard neighbours = ourPawns & AdjacentLanesBB[us][s];
        Bitboard phalanx    = ourPawns & PawnAttacks[partner][s + Up];
        Bitboard support    = ourPawns & PawnAttacks[partner][s];
        bool     doubled    = ourPawns.test(s - Up);

        // A pawn is backward when it is behind all pawns of the same color on
        // the adjacent lanes and cannot be safely advanced.
        bool backward = !(neighbours & AdjacentLanesBehindBB[us][s])
                     && stopSquares.test(s + Up);

        if (support | phalanx)
        {
            int v = Connected[r] * (2 + bool(phalanx)) + 21 * popcount(support);

            score += make_score(v, v * std::max(r - 5, -1) / 4);
        }

        else if (!neighbours)
            score -= Isolated;

        else if (backward)
            score -= Backward;

        if (!support)
            score -= Doubled * doubled;
    }

    return score;
  }

} // namespace

namespace Pawns {

// Pawns::probe() looks up the current position's pawn configuration in the
// pawn hash table. If it is not found, it is computed and stored in the table.
Entry* probe(const Position& pos, Table& table) {

    Key    key = pos.pawn_key();
    Entry* e   = table[key];

    if (e->key == key)
        return e;

    e->key = key;

    Bitboard pawns[COLOR_NB], attacks[COLOR_NB];
    for (int c = 0; c < COLOR_NB; ++c) {
        pawns[c]   = pos.pieces(Color(c), PAWN);
        attacks[c] = pawn_attacks(Color(c), pawns[c]);
    }

    // Red and Yellow's enemies are Blue and Green, and the other way around
    for (int c = 0; c < COLOR_NB; ++c) {
        Color e1 = Color((c + 1) % COLOR_NB), e2 = Color((c + 3) % COLOR_NB);
        Bitboard stopSquares = pawns[e1] | pawns[e2] | attacks[e1] | attacks[e2];
        e->scores[c] = evaluate(pos, Color(c), stopSquares);
    }

    return e;
}

} // namespace Pawns
} // namespace Stockfish
