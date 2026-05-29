/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Movegen Implementation
*/

#include "movegen.h"
#include "position.h"
#include "bitboard.h"

namespace Stockfish {

namespace {

    // 4PC Promotion Ranks (Masks)
    Bitboard PromotionMasks[COLOR_NB];
    // 4PC Pawn Start Ranks (for double push)
    Bitboard PawnStartMasks[COLOR_NB];

    bool movegen_initialized = false;

    void init_movegen_masks() {
        if (movegen_initialized) return;
        
        // Clear
        for(int c = 0; c < COLOR_NB; ++c) { 
            PromotionMasks[c] = Bitboard::zero(); 
            PawnStartMasks[c] = Bitboard::zero();
        }

        // Iterate board to fill masks based on coordinates
        for(int r = 1; r <= 14; ++r) {
            for(int c = 1; c <= 14; ++c) {
                Square s = make_square(File(c), Rank(r));
                if (!is_ok(s)) continue;

                // RED (Starts South, moves North)
                if (rank_of(s) == RANK_2) PawnStartMasks[RED].set_bit(s);
                if (rank_of(s) == RANK_11) PromotionMasks[RED].set_bit(s); // 11th Rank Promotion

                // YELLOW (Starts North, moves South)
                if (rank_of(s) == RANK_13) PawnStartMasks[YELLOW].set_bit(s);
                if (rank_of(s) == RANK_4) PromotionMasks[YELLOW].set_bit(s);

                // BLUE (Starts West, moves East)
                if (file_of(s) == FILE_B) PawnStartMasks[BLUE].set_bit(s);
                if (file_of(s) == FILE_K) PromotionMasks[BLUE].set_bit(s);

                // GREEN (Starts East, moves West)
                if (file_of(s) == FILE_M) PawnStartMasks[GREEN].set_bit(s);
                if (file_of(s) == FILE_D) PromotionMasks[GREEN].set_bit(s);
            }
        }
        movegen_initialized = true;
    }

    // Generates promotion moves landing on square 'to'.
    //
    // MType controls the move type stored in the move word:
    //   - PROMOTION   : standard promotion (quiet or capture)
    //   - EN_PASSANT  : en passant capture that also promotes
    //
    // The template parameter lets us reuse the same helper for both cases
    // without duplicating code. From the caller's perspective, the only
    // difference is which MoveType gets stamped into the move.
    template<GenType Type, Direction D, bool Enemy, MoveType MType = PROMOTION>
    ExtMove* make_promotions(ExtMove* moveList, Square to) {
        
        constexpr bool all = Type == EVASIONS || Type == NON_EVASIONS;

        // Queen promotions are always generated in CAPTURES (even if quiet)
        if constexpr (Type == CAPTURES || all) {
            *moveList++ = Move::make<MType>(to - D, to, QUEEN);
        }

        // Underpromotions split between CAPTURES and QUIETS
        if constexpr ((Type == CAPTURES && Enemy) || (Type == QUIETS && !Enemy) || all) {
            *moveList++ = Move::make<MType>(to - D, to, ROOK);
            *moveList++ = Move::make<MType>(to - D, to, BISHOP);
            *moveList++ = Move::make<MType>(to - D, to, KNIGHT);
        }

        return moveList;
    }

    template<Color Us, GenType Type>
    ExtMove* generate_pawn_moves(const Position& pos, ExtMove* moveList, Bitboard target) {
        if (!movegen_initialized) init_movegen_masks();

        constexpr Direction Up = pawn_push(Us);
        constexpr Direction Left  = (Us == RED) ? NORTH_WEST : (Us == BLUE) ? NORTH_EAST : (Us == YELLOW) ? SOUTH_EAST : SOUTH_WEST;
        constexpr Direction Right = (Us == RED) ? NORTH_EAST : (Us == BLUE) ? SOUTH_EAST : (Us == YELLOW) ? SOUTH_WEST : NORTH_WEST;

        Bitboard usPawns = pos.pieces(Us, PAWN);
        Bitboard empty = ~pos.pieces();
        Bitboard enemies = (Type == EVASIONS) ? pos.checkers() : pos.pieces(~team_of(Us));
        
        Bitboard singlePush = shift<Up>(usPawns) & empty;
        Bitboard doublePush = Bitboard::zero();

        if constexpr (Type != CAPTURES) {
            Bitboard pawnsOnStart = usPawns & PawnStartMasks[Us];
            Bitboard firstStep = shift<Up>(pawnsOnStart) & empty;
            doublePush = shift<Up>(firstStep) & empty;
        }

        if constexpr (Type == EVASIONS) {
            singlePush &= target;
            doublePush &= target;
        }

        Bitboard promos = singlePush & PromotionMasks[Us];
        Bitboard nonPromos = singlePush & ~PromotionMasks[Us];

        // 1. Quiet Promotions
        while (promos) {
            // Passed with Enemy=false and compile-time Direction 'Up'
            moveList = make_promotions<Type, Up, false>(moveList, pop_lsb(promos));
        }

        if constexpr (Type != CAPTURES) {
            while (nonPromos) {
                Square to = pop_lsb(nonPromos);
                *moveList++ = Move::make<NORMAL>(Square(to - Up), to);
            }
            while (doublePush) {
                Square to = pop_lsb(doublePush);
                *moveList++ = Move::make<NORMAL>(Square(to - Up - Up), to);
            }
        }

        // 2. Captures
        if constexpr (Type != QUIETS) {
            // Build a mask of all active EP target squares belonging to enemies.
            // We exclude them from normal capture generation so that pawns on
            // the EP target square are handled exclusively by the EP loop below,
            // which correctly generates EP (possibly with promotion) rather than
            // a plain NORMAL capture.
            Bitboard epSquaresBB = Bitboard::zero();
            for (int c = 0; c < COLOR_NB; ++c) {
                if (team_of(Color(c)) != team_of(Us)) {
                    Square epSq = pos.ep_square(Color(c));
                    if (epSq != SQ_NONE) epSquaresBB.set_bit(epSq);
                }
            }

            Bitboard capLeft = shift<Left>(usPawns) & enemies & ~epSquaresBB;
            Bitboard capRight = shift<Right>(usPawns) & enemies & ~epSquaresBB;

            if constexpr (Type == EVASIONS) {
                capLeft &= target;
                capRight &= target;
            }

            Bitboard promosCapLeft = capLeft & PromotionMasks[Us];
            Bitboard promosCapRight = capRight & PromotionMasks[Us];
            Bitboard normCapLeft = capLeft & ~PromotionMasks[Us];
            Bitboard normCapRight = capRight & ~PromotionMasks[Us];

            // Capture Promotions (explicit loops so Direction can be a template argument)
            while (promosCapLeft) {
                moveList = make_promotions<Type, Left, true>(moveList, pop_lsb(promosCapLeft));
            }
            while (promosCapRight) {
                moveList = make_promotions<Type, Right, true>(moveList, pop_lsb(promosCapRight));
            }

            // Normal Captures
            while (normCapLeft) {
                Square to = pop_lsb(normCapLeft);
                *moveList++ = Move::make<NORMAL>(Square(to - Left), to);
            }
            while (normCapRight) {
                Square to = pop_lsb(normCapRight);
                *moveList++ = Move::make<NORMAL>(Square(to - Right), to);
            }

            // En Passant
            // Each enemy color may have set an EP target square. We iterate them
            // and look for our pawns that can reach that square diagonally.
            //
            // If the EP target square also falls on our promotion rank, the pawn
            // promotes upon landing there. We generate these as EN_PASSANT moves
            // that carry a promotion piece type (handled by make_promotions with
            // MType=EN_PASSANT). do_move detects m.is_promotion() and runs the
            // promotion logic on top of the EP removal.
            for (int c = 0; c < COLOR_NB; ++c) {
                if (team_of(Color(c)) == team_of(Us)) continue; 
                
                Square epSq = pos.ep_square(Color(c));
                if (epSq == SQ_NONE) continue;
                
                if (pos.pieces(team_of(Us)).test(epSq)) continue; 
                
                if constexpr (Type == EVASIONS) {
                    Square victimSq = Square(epSq + pawn_push(Color(c)));
                    
                    if (!target.test(victimSq) && !target.test(epSq)) {
                        // In 4PC, an en passant move uniquely affects two squares at once:
                        // the destination square (epSq) and the victim's square (victimSq).
                        // Therefore, it is the only pawn move that can resolve a double check 
                        // (e.g., by capturing two checkers at once, or capturing one and blocking another). 
                        // Since 'target' is strictly restricted to enemy Kings during a double check, 
                        // we bypass 'target' and manually verify if this EP move resolves all active checks.
                        
                        Bitboard remainingCheckers = pos.checkers() & ~(square_bb(victimSq) | square_bb(epSq));
                        bool resolvesAllChecks = true;
                        
                        while (remainingCheckers) {
                            Square checkerSq = pop_lsb(remainingCheckers);
                            
                            // If a remaining checking piece is not blocked by our pawn 
                            // landing on epSq, then this EP move does not save the King.
                            if (!between_bb(pos.square<KING>(Us), checkerSq).test(epSq)) {
                                resolvesAllChecks = false;
                                break;
                            }
                        }
                        
                        if (!resolvesAllChecks) continue;
                    }
                }

                bool epIsPromo = PromotionMasks[Us].test(epSq);
                
                Square from1 = Square(epSq - Left);
                Square from2 = Square(epSq - Right);
                
                if (is_ok(from1) && (usPawns & square_bb(from1))) {
                    if (epIsPromo)
                        // EP capture that lands on a promotion square: stamp as
                        // EN_PASSANT but carry the promotion piece type so that
                        // do_move promotes the pawn after executing the EP.
                        moveList = make_promotions<Type, Left, true, EN_PASSANT>(moveList, epSq);
                    else
                        *moveList++ = Move::make<EN_PASSANT>(from1, epSq);
                }
                if (is_ok(from2) && (usPawns & square_bb(from2))) {
                    if (epIsPromo)
                        moveList = make_promotions<Type, Right, true, EN_PASSANT>(moveList, epSq);
                    else
                        *moveList++ = Move::make<EN_PASSANT>(from2, epSq);
                }
            }
        }

        return moveList;
    }

    template<Color Us, PieceType Pt>
    ExtMove* generate_moves(const Position& pos, ExtMove* moveList, Bitboard target) {
        Bitboard pieces = pos.pieces(Us, Pt);
        
        while (pieces) {
            Square from = pop_lsb(pieces);
            Bitboard attacks = attacks_bb<Pt>(from, pos.pieces()) & target;
            
            while (attacks) {
                Square to = pop_lsb(attacks);
                *moveList++ = Move::make<NORMAL>(from, to);
            }
        }
        return moveList;
    }

    template<Color Us>
    ExtMove* generate_castling(const Position& pos, ExtMove* moveList) {
        // Correctly map Color to specific CastlingRights
        constexpr CastlingRights MyKingSide = (Us == RED) ? RED_OO : (Us == BLUE) ? BLUE_OO : (Us == YELLOW) ? YELLOW_OO : GREEN_OO;
        constexpr CastlingRights MyQueenSide = (Us == RED) ? RED_OOO : (Us == BLUE) ? BLUE_OOO : (Us == YELLOW) ? YELLOW_OOO : GREEN_OOO;
        
        // Check if we have any rights at all to save time
        if (!pos.can_castle(static_cast<CastlingRights>(MyKingSide | MyQueenSide))) return moveList;

        Square ksq = pos.square<KING>(Us);
        
        auto try_castle = [&](CastlingRights cr) {
            if (!pos.can_castle(cr)) return;
            if (pos.castling_impeded(cr)) return;
            
            // Checks are handled in legal(), so we only check path obstruction here.
            
            Square rsq = pos.castling_rook_square(cr);
            int r_idx = rsq;
            int k_idx = ksq;
            
            // Direction from K to R
            int step = 0;
            if (file_of(ksq) == file_of(rsq)) {
                // Vertical Castling (Blue/Green)
                step = (r_idx > k_idx) ? 16 : -16;
            } else {
                // Horizontal Castling (Red/Yellow)
                step = (r_idx > k_idx) ? 1 : -1;
            }
            
            // King target is 2 steps towards rook
            Square dest = Square(ksq + step + step);
            
            // Ensure the destination square is strictly empty
            if (!pos.empty(dest)) return;
            
            *moveList++ = Move::make<CASTLING>(ksq, dest);
        };

        try_castle(MyKingSide);
        try_castle(MyQueenSide);
        
        return moveList;
    }

    template<Color Us, GenType Type>
    ExtMove* generate_all(const Position& pos, ExtMove* moveList) {
        
        Bitboard target;
        Bitboard enemyKings = pos.pieces(KING) & ~pos.pieces(team_of(Us));

        if (Type == CAPTURES) target = pos.pieces(~team_of(Us));
        else if (Type == QUIETS) target = ~pos.pieces();
        else if (Type == EVASIONS) {
            // Evasions: Target is Blocking squares | Capturing Checker | Enemy Kings
            Bitboard checkers = pos.checkers();
            if (more_than_one(checkers)) {
                // Double check: Non-king pieces can ONLY move if they capture an enemy king
                // By setting 'target' (destination square) to 'enemyKings', we restrict all subsequent 
                // non-king move generation (Knights, Sliders, Pawns) to ONLY 
                // those moves that result in an immediate game-ending King capture.
                target = enemyKings;
            } else {
                // Checked by only 1 piece:
                // To escape a check that's not a double check, a piece can:
                // 1. Capture the piece giving check (checker).
                // 2. Move between the king and the checker (blocking/interposing).
                // 3. Capture ANY enemy king.
                Square checker = lsb(checkers);
                // Target = Checker | Between(King, Checker) | Enemy Kings
                target = square_bb(checker) | between_bb(pos.square<KING>(Us), checker) | enemyKings;
            }
        }
        else target = ~pos.pieces(team_of(Us)); // NON_EVASIONS / LEGAL initial set: Exclude all teammates

        // Pawns
        moveList = generate_pawn_moves<Us, Type>(pos, moveList, target);

        // Pieces
        moveList = generate_moves<Us, KNIGHT>(pos, moveList, target);
        moveList = generate_moves<Us, BISHOP>(pos, moveList, target);
        moveList = generate_moves<Us, ROOK>(pos, moveList, target);
        moveList = generate_moves<Us, QUEEN>(pos, moveList, target);
        
        // King
        if (Type == EVASIONS) {
            // King can move to any square not occupied by friend (or teammate)
            moveList = generate_moves<Us, KING>(pos, moveList, ~pos.pieces(team_of(Us)));
        } else {
            moveList = generate_moves<Us, KING>(pos, moveList, target);
            if (Type != CAPTURES)
                moveList = generate_castling<Us>(pos, moveList);
        }

        return moveList;
    }

} // anon namespace

template<GenType Type>
ExtMove* generate(const Position& pos, ExtMove* moveList) {
    if constexpr (Type == LEGAL) return generate<LEGAL>(pos, moveList);

    Color us = pos.side_to_move();
    
    #define GEN_CASE(C) \
        if (pos.checkers()) return generate_all<C, EVASIONS>(pos, moveList); \
        return generate_all<C, Type>(pos, moveList);

    switch(us) {
        case RED: GEN_CASE(RED);
        case BLUE: GEN_CASE(BLUE);
        case YELLOW: GEN_CASE(YELLOW);
        case GREEN: GEN_CASE(GREEN);
        case COLOR_NB: break;
        default: break;
    }
    return moveList;
}

// Specialization for LEGAL.
// This function generates pseudo-legal moves and filters out those that are not legal.
// It uses an Assumed Legality approach: most pseudo-legal moves are legal,
// so we only perform the expensive legality check when necessary.
template<>
ExtMove* generate<LEGAL>(const Position& pos, ExtMove* moveList) {
    // 4PC: If ANY king is missing, the game has ended for this team.
    // It is a terminal state, so return an empty move list.
    if (pos.count<KING>(RED) == 0 || pos.count<KING>(BLUE) == 0 || 
        pos.count<KING>(YELLOW) == 0 || pos.count<KING>(GREEN) == 0) {
        return moveList; // Returns empty move list (size 0)
    }
    
    Color us = pos.side_to_move();
    Bitboard pinned = pos.blockers_for_king(us) & pos.pieces(us);
    Square ksq = pos.square<KING>(us);
    
    // 1. Generate Pseudo-Legal Moves
    // If in check, we must generate EVASIONS. Otherwise NON_EVASIONS.
    ExtMove* end = pos.checkers() ? 
                ((us == RED) ? generate_all<RED, EVASIONS>(pos, moveList) :
                 (us == BLUE) ? generate_all<BLUE, EVASIONS>(pos, moveList) :
                 (us == YELLOW) ? generate_all<YELLOW, EVASIONS>(pos, moveList) :
                                  generate_all<GREEN, EVASIONS>(pos, moveList))
                :
                ((us == RED) ? generate_all<RED, NON_EVASIONS>(pos, moveList) :
                 (us == BLUE) ? generate_all<BLUE, NON_EVASIONS>(pos, moveList) :
                 (us == YELLOW) ? generate_all<YELLOW, NON_EVASIONS>(pos, moveList) :
                                  generate_all<GREEN, NON_EVASIONS>(pos, moveList));

    // 2. Filter Illegal Moves
    ExtMove* cur = moveList;
    while (cur != end) {
        // We only check legality if there is a risk of illegality:
        // 1. Pinned piece moving (might expose the king to a new slider)
        // 2. King moving (destination square might be under attack)
        // 3. En Passant (complex geometry can expose the king on a rank/file),
        //    including EP-promotion moves which share type_of() == EN_PASSANT.
        if (pinned.test(cur->from_sq()) 
            || cur->from_sq() == ksq 
            || cur->type_of() == EN_PASSANT) 
        {
            if (!pos.legal(*cur)) {
                *cur = *(--end); // Overwrite current with last, decrement count
                continue;        // Check the moved-in entry
            }
        }
        cur++;
    }
    return end;
}

// Explicit Instantiations
template ExtMove* generate<CAPTURES>(const Position&, ExtMove*);
template ExtMove* generate<QUIETS>(const Position&, ExtMove*);
template ExtMove* generate<EVASIONS>(const Position&, ExtMove*);
template ExtMove* generate<NON_EVASIONS>(const Position&, ExtMove*);

} // namespace Stockfish