/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Copyright (C) 2004-2026 The Stockfish developers (see AUTHORS file)

  Stockfish is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  Stockfish is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "movepick.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "position.h"
#include "types.h"

namespace Stockfish {

namespace {

enum Stages {
    // generate main search moves
    MAIN_TT,
    CAPTURE_INIT,
    GOOD_CAPTURE,
    QUIET_INIT,
    GOOD_QUIET,
    BAD_CAPTURE,
    BAD_QUIET,

    // generate evasion moves
    EVASION_TT,
    EVASION_INIT,
    EVASION,

    // generate qsearch moves
    QSEARCH_TT,
    QCAPTURE_INIT,
    QCAPTURE
};

// Sort moves in descending order up to and including a given limit.
// The order of moves smaller than the limit is left unspecified.
void partial_insertion_sort(ExtMove* begin, ExtMove* end, int limit) {

    for (ExtMove *sortedEnd = begin, *p = begin + 1; p < end; ++p)
        if (p->value >= limit)
        {
            ExtMove tmp = *p, *q;
            *p          = *++sortedEnd;
            for (q = sortedEnd; q != begin && *(q - 1) < tmp; --q)
                *q = *(q - 1);
            *q = tmp;
        }
}

}  // namespace

// Constructors of the MovePicker class. As arguments, we pass information
// to decide which class of moves to emit, to help sorting the (presumably)
// good moves first, and how important move ordering is at the current node.

// MovePicker constructor for the main search and for the quiescence search
MovePicker::MovePicker(const Position& p, Move ttm, Depth d,
                       const ButterflyHistory* mh,
                       const LowPlyHistory* lph,
                       const CapturePieceToHistory* cph,
                       const PieceToHistory** ch,
                       const SharedHistories* sh,
                       int pl) :
    pos(p),
    mainHistory(mh),
    lowPlyHistory(lph),
    captureHistory(cph),
    continuationHistory(ch),
    sharedHistory(sh),
    ttMove(ttm),
    depth(d),
    ply(pl) {

    if (pos.checkers())
        stage = EVASION_TT + !(ttm && pos.pseudo_legal(ttm));
    else
        stage = (depth > 0 ? MAIN_TT : QSEARCH_TT) + !(ttm && pos.pseudo_legal(ttm));
}

// Assigns a numerical value to each move in a list, used for sorting.
// Captures are ordered by Most Valuable Victim (MVV), preferring captures
// with a good history. Quiets moves are ordered using the history tables.
template<GenType Type>
ExtMove* MovePicker::score(const MoveList<Type>& ml) {

    static_assert(Type == CAPTURES || Type == QUIETS || Type == EVASIONS, "Wrong type");

    Color us = pos.side_to_move();

    Bitboard threatByLesser[PIECE_TYPE_NB] = {Bitboard::zero()};
    if constexpr (Type == QUIETS)
    {
        Team enemyTeam = ~team_of(us);
        Color e1 = (enemyTeam == TEAM_RED_YELLOW) ? RED : BLUE;
        Color e2 = (enemyTeam == TEAM_RED_YELLOW) ? YELLOW : GREEN;

        Bitboard enemyPawns   = pos.attacks_by<PAWN>(e1)   | pos.attacks_by<PAWN>(e2);
        Bitboard enemyKnights = pos.attacks_by<KNIGHT>(e1) | pos.attacks_by<KNIGHT>(e2);
        Bitboard enemyBishops = pos.attacks_by<BISHOP>(e1) | pos.attacks_by<BISHOP>(e2);
        Bitboard enemyRooks   = pos.attacks_by<ROOK>(e1)   | pos.attacks_by<ROOK>(e2);

        threatByLesser[PAWN]   = Bitboard::zero();
        threatByLesser[KNIGHT] = threatByLesser[BISHOP] = enemyPawns;
        threatByLesser[ROOK]   = enemyKnights | enemyBishops | threatByLesser[KNIGHT];
        threatByLesser[QUEEN]  = enemyRooks | threatByLesser[ROOK];
        threatByLesser[KING]   = Bitboard::zero();
    }

    ExtMove* it = cur;
    for (auto move : ml)
    {
        ExtMove& m = *it++;
        m          = move;

        const Square    from          = m.from_sq();
        const Square    to            = m.to_sq();
        const Piece     pc            = pos.moved_piece(m);
        const PieceType pt            = type_of(pc);
        Piece           capturedPiece = pos.piece_on(to);
        
        int historyIndex = (static_cast<int>(from) << 8) | static_cast<int>(to);

        if constexpr (Type == CAPTURES)
        {
            Value capValue = (capturedPiece == NO_PIECE) ? Value(0) : 
                             (type_of(capturedPiece) == KING) ? Value(100000) : PieceValue[capturedPiece];

            if (m.type_of() == EN_PASSANT)
            {
                // An en passant move always removes the victim pawn.
                capValue += PawnValueMg;

                // Ensure a valid piece type for history indexing if the destination square is empty.
                if (capturedPiece == NO_PIECE)
                    capturedPiece = make_piece(RED, PAWN);
            }

            if (m.is_promotion())
                capValue += PieceValue[make_piece(us, m.promotion_type())];

            m.value = (*captureHistory)[pc][to][type_of(capturedPiece)]
                    + 7 * int(capValue);
        }

        else if constexpr (Type == QUIETS)
        {
            // Histories
            m.value = 2 * (*mainHistory)[us][historyIndex];
            m.value += 2 * sharedHistory->pawn_entry(pos)[pc][to];
            m.value += (*continuationHistory[0])[pt][to];
            m.value += (*continuationHistory[1])[pt][to];
            m.value += (*continuationHistory[2])[pt][to];
            m.value += (*continuationHistory[3])[pt][to];
            m.value += (*continuationHistory[5])[pt][to];

            // Bonus for checks
            if (pos.gives_check(m) && pos.see_ge(m, -75))
                m.value += 16384; 

            // Penalty for moving to a square threatened by a lesser piece,
            // or bonus for escaping an attack by a lesser piece.
            int v = 20 * (int(!(threatByLesser[pt] & from).is_zero()) - int(!(threatByLesser[pt] & to).is_zero()));
            m.value += int(PieceValue[pt]) * v;

            // Bonus for quiet promotions
            if (m.is_promotion())
                m.value += int(PieceValue[make_piece(us, m.promotion_type())] * 100);

            if (ply < LOW_PLY_HISTORY_SIZE)
                m.value += 8 * (*lowPlyHistory)[ply][historyIndex] / (1 + ply);
        }

        else  // Type == EVASIONS
        {
            if (pos.capture_stage(m))
            {
                Value capValue = (capturedPiece == NO_PIECE) ? Value(0) : 
                                 (type_of(capturedPiece) == KING) ? Value(100000) : PieceValue[capturedPiece];

                if (m.type_of() == EN_PASSANT)
                    capValue += PawnValueMg;

                m.value = int(capValue) + (1 << 28);
            }
            else
            {
                m.value = (*mainHistory)[us][historyIndex] + (*continuationHistory[0])[pt][to];
            }
        }
    }
    return it;
}

// Returns the next move satisfying a predicate function.
// This never returns the TT move, as it was emitted before.
template<typename Pred>
Move MovePicker::select(Pred filter) {

    for (; cur < endCur; ++cur)
        if (*cur != ttMove && filter())
            return *cur++;

    return Move::none();
}

// This is the most important method of the MovePicker class. We emit one
// new pseudo-legal move on every call until there are no more moves left,
// picking the move with the highest score from a list of generated moves.
Move MovePicker::next_move() {

top:
    switch (stage)
    {

    case MAIN_TT :
    case EVASION_TT :
    case QSEARCH_TT :
        ++stage;
        return ttMove;

    case CAPTURE_INIT :
    case QCAPTURE_INIT : {
        MoveList<CAPTURES> ml(pos);

        cur = endBadCaptures = moves;
        endCur = endCaptures = score<CAPTURES>(ml);

        partial_insertion_sort(cur, endCur, std::numeric_limits<int>::min());
        ++stage;
        goto top;
    }

    case GOOD_CAPTURE :
        if (select([&]() {
                // Filter out bad captures using Static Exchange Evaluation (SEE). 
                // We keep bad captures for the BAD_CAPTURE stage.
                if (pos.see_ge(*cur, 0))
                    return true;

                std::swap(*endBadCaptures++, *cur);
                return false;
            }))
            return *(cur - 1);

        ++stage;
        [[fallthrough]];

    case QUIET_INIT :
        if (!skipQuiets)
        {
            MoveList<QUIETS> ml(pos);

            cur    = endCaptures;
            endCur = endGenerated = score<QUIETS>(ml);

            partial_insertion_sort(cur, endCur, std::numeric_limits<int>::min());
        }

        ++stage;
        [[fallthrough]];

    case GOOD_QUIET :
        // Emit quiets scoring > 0 (typically Promotions)
        if (!skipQuiets && select([&]() { return cur->value > 0; }))
            return *(cur - 1);

        // Prepare the pointers to loop over the bad captures
        cur    = moves;
        endCur = endBadCaptures;

        ++stage;
        [[fallthrough]];

    case BAD_CAPTURE :
        if (select([]() { return true; }))
            return *(cur - 1);

        // Prepare the pointers to loop over quiets again
        cur    = endCaptures;
        endCur = endGenerated;

        ++stage;
        [[fallthrough]];

    case BAD_QUIET :
        if (!skipQuiets)
            return select([&]() { return cur->value <= 0; });

        return Move::none();

    case EVASION_INIT : {
        MoveList<EVASIONS> ml(pos);

        cur    = moves;
        endCur = endGenerated = score<EVASIONS>(ml);

        partial_insertion_sort(cur, endCur, std::numeric_limits<int>::min());
        ++stage;
        [[fallthrough]];
    }

    case EVASION :
    case QCAPTURE :
        return select([]() { return true; });
    }

    return Move::none();
}

void MovePicker::skip_quiet_moves() { skipQuiets = true; }

}  // namespace Stockfish