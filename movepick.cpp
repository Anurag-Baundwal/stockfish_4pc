/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Move Picker Implementation
*/

#include "movepick.h"

#include <algorithm>
#include <cassert>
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

    // generate probcut moves
    PROBCUT_TT,
    PROBCUT_INIT,
    PROBCUT,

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
                       const CapturePieceToHistory* cph,
                       const PieceToHistory** ch) :
    pos(p),
    mainHistory(mh),
    captureHistory(cph),
    continuationHistory(ch),
    ttMove(ttm),
    threshold(0),
    depth(d) {

    if (pos.checkers())
        stage = EVASION_TT + !(ttm && pos.pseudo_legal(ttm));
    else
        stage = (depth > 0 ? MAIN_TT : QSEARCH_TT) + !(ttm && pos.pseudo_legal(ttm));
}

// MovePicker constructor for ProbCut: we generate captures with Static Exchange
// Evaluation (SEE) greater than or equal to the given threshold.
MovePicker::MovePicker(const Position& p, Move ttm, int th,
                       const CapturePieceToHistory* cph) :
    pos(p),
    mainHistory(nullptr),
    captureHistory(cph),
    continuationHistory(nullptr),
    ttMove(ttm),
    threshold(th),
    depth(0) {

    assert(!pos.checkers());

    stage = PROBCUT_TT
          + !(ttm && pos.capture_stage(ttm) && pos.pseudo_legal(ttm) && pos.see_ge(ttm, threshold));
}

// Assigns a numerical value to each move in a list, used for sorting.
// Captures are ordered by Most Valuable Victim (MVV), preferring captures
// with a good history. Quiet moves are ordered using the history tables.
// The moves are generated straight into the moves array, as a separate list
// of 4PC's many moves would make next_move()'s stack frame large.
template<GenType Type>
void MovePicker::score() {

    Color us = pos.side_to_move();

    for (ExtMove* it = cur; it != endCur; ++it)
    {
        ExtMove& m = *it;

        const Square    to            = m.to_sq();
        const Piece     pc            = pos.moved_piece(m);
        const int       dp            = dense_piece(pc);
        const Piece     capturedPiece = pos.piece_on(to);

        if constexpr (Type == CAPTURES)
        {
            // 4PC: Kings can actually be captured, but PieceValue[KING] == 0, so we must override it.
            // For En Passant, capturedPiece == NO_PIECE, which safely evaluates to 0.
            Value capValue = (type_of(capturedPiece) == KING) ? Value(100000) : PieceValue[capturedPiece];

            m.value = (*captureHistory)[pc][to][type_of(capturedPiece)]
                    + 7 * int(capValue);

            if (m.is_promotion())
                m.value += 7 * PieceValue[make_piece(us, m.promotion_type())];
        }
        else if constexpr (Type == QUIETS)
        {
            // histories
            m.value = 2 * (*mainHistory)[us][m.raw() & 0xFFFF]; 
            m.value += (*continuationHistory[0])[dp][to];
            m.value += (*continuationHistory[1])[dp][to];
            m.value += (*continuationHistory[2])[dp][to];
            m.value += (*continuationHistory[3])[dp][to];
            m.value += (*continuationHistory[5])[dp][to];

            // Ensure quiet promotions are still evaluated favorably.
            if (m.is_promotion())
                m.value += PieceValue[make_piece(us, m.promotion_type())];

            // Bonus for safe checks
            if (pos.gives_check(m) && pos.see_ge(m, -75))
                m.value += 16384;
        }
        else  // Type == EVASIONS
        {
            if (pos.capture_stage(m))
            {
                Value capValue = (type_of(capturedPiece) == KING) ? Value(100000) : PieceValue[capturedPiece];
                
                m.value = capValue + (1 << 28);

                if (m.is_promotion())
                    m.value += PieceValue[make_piece(us, m.promotion_type())];
            }
            else
            {
                m.value = (*mainHistory)[us][m.raw() & 0xFFFF] + (*continuationHistory[0])[dp][to];
            }
        }
    }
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

    constexpr int goodQuietThreshold = -14000;
top:
    switch (stage)
    {

    case MAIN_TT :
    case EVASION_TT :
    case QSEARCH_TT :
    case PROBCUT_TT :
        ++stage;
        return ttMove;

    case CAPTURE_INIT :
    case PROBCUT_INIT :
    case QCAPTURE_INIT : {
        cur = endBadCaptures = moves;
        endCur = endCaptures = generate<CAPTURES>(pos, cur);
        score<CAPTURES>();

        partial_insertion_sort(cur, endCur, std::numeric_limits<int>::min());
        ++stage;
        goto top;
    }

    case GOOD_CAPTURE :
        if (select([&]() {
                // Filter out bad captures using Static Exchange Evaluation (SEE). 
                // We keep bad captures for the BAD_CAPTURE stage.
                if (pos.see_ge(*cur, -cur->value / 18))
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
            endCur = endGenerated = generate<QUIETS>(pos, cur);
            score<QUIETS>();

            partial_insertion_sort(cur, endCur, -3560 * depth);
        }

        ++stage;
        [[fallthrough]];

    case GOOD_QUIET :
        if (!skipQuiets && select([&]() { return cur->value > goodQuietThreshold; }))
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
            return select([&]() { return cur->value <= goodQuietThreshold; });

        return Move::none();

    case EVASION_INIT : {
        cur    = moves;
        endCur = endGenerated = generate<EVASIONS>(pos, cur);
        score<EVASIONS>();

        partial_insertion_sort(cur, endCur, std::numeric_limits<int>::min());
        ++stage;
        [[fallthrough]];
    }

    case EVASION :
    case QCAPTURE :
        return select([]() { return true; });

    case PROBCUT :
        return select([&]() { return pos.see_ge(*cur, threshold); });
    }

    assert(false);
    return Move::none();
}

void MovePicker::skip_quiet_moves() { skipQuiets = true; }

}  // namespace Stockfish
