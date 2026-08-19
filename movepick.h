/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Move Picker Header
*/

#ifndef MOVEPICK_H_INCLUDED
#define MOVEPICK_H_INCLUDED

#include "history.h"
#include "movegen.h"
#include "types.h"

namespace Stockfish {

class Position;

// The MovePicker class is used to pick one pseudo-legal move at a time from the
// current position. The most important method is next_move(), which emits one
// new pseudo-legal move on every call, until there are no moves left, when
// Move::none() is returned. In order to improve the efficiency of the alpha-beta
// algorithm, MovePicker attempts to return the moves which are most likely to get
// a cut-off first.
class MovePicker {

   public:
    MovePicker(const MovePicker&)            = delete;
    MovePicker& operator=(const MovePicker&) = delete;

    // Constructor for the main search and quiescence search
    MovePicker(const Position& p, 
               Move ttm, 
               Depth d,
               const ButterflyHistory* mh,
               const LowPlyHistory* lph,
               const CapturePieceToHistory* cph,
               const PieceToHistory** ch,
               int pl);

    Move next_move();
    void skip_quiet_moves();

   private:
    template<typename Pred>
    Move select(Pred filter);

    template<GenType T>
    ExtMove* score(const MoveList<T>& ml);

    ExtMove* begin() { return cur; }
    ExtMove* end() { return endCur; }

    const Position& pos;
    const ButterflyHistory* mainHistory;
    const LowPlyHistory* lowPlyHistory;
    const CapturePieceToHistory* captureHistory;
    const PieceToHistory** continuationHistory;
    
    Move            ttMove;
    ExtMove *       cur, *endCur, *endBadCaptures, *endCaptures, *endGenerated;
    int             stage;
    Depth           depth;
    int             ply;
    bool            skipQuiets = false;
    ExtMove         moves[MAX_MOVES];
};

}  // namespace Stockfish

#endif  // #ifndef MOVEPICK_H_INCLUDED