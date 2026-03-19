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
        for(int c=0; c<COLOR_NB; ++c) { 
            PromotionMasks[c] = Bitboard::zero(); 
            PawnStartMasks[c] = Bitboard::zero();
        }

        // Iterate board to fill masks based on coordinates
        for(int r=1; r<=14; ++r) {
            for(int c=1; c<=14; ++c) {
                Square s = make_square(File(c), Rank(r));
                if (!is_ok(s)) continue;

                // RED
                if (rank_of(s) == RANK_2) PawnStartMasks[RED].set_bit(s);
                if (rank_of(s) == RANK_14) PromotionMasks[RED].set_bit(s);

                // YELLOW (South)
                if (rank_of(s) == RANK_13) PawnStartMasks[YELLOW].set_bit(s);
                if (rank_of(s) == RANK_1) PromotionMasks[YELLOW].set_bit(s);

                // BLUE (East)
                if (file_of(s) == FILE_B) PawnStartMasks[BLUE].set_bit(s);
                if (file_of(s) == FILE_N) PromotionMasks[BLUE].set_bit(s);

                // GREEN (West)
                if (file_of(s) == FILE_M) PawnStartMasks[GREEN].set_bit(s);
                if (file_of(s) == FILE_A) PromotionMasks[GREEN].set_bit(s);
            }
        }
        movegen_initialized = true;
    }

    template<GenType Type>
    Move* make_promotions(Move* moveList, Square from, Square to) {
        // In 4PC, usually only Queen promotion is relevant for HCE/QS, 
        // but for legality/perft we generate all.
        
        *moveList++ = Move::make<PROMOTION>(from, to, QUEEN);
        if constexpr (Type == LEGAL || Type == EVASIONS || Type == NON_EVASIONS) {
            *moveList++ = Move::make<PROMOTION>(from, to, ROOK);
            *moveList++ = Move::make<PROMOTION>(from, to, BISHOP);
            *moveList++ = Move::make<PROMOTION>(from, to, KNIGHT);
        }
        return moveList;
    }

template<Color Us, GenType Type>
    Move* generate_pawn_moves(const Position& pos, Move* moveList, Bitboard target) {
        
        // Initialize masks once
        if (!movegen_initialized) init_movegen_masks();

        constexpr Direction Up = pawn_push(Us);
        
        Bitboard usPawns = pos.pieces(Us, PAWN);
        Bitboard empty = ~pos.pieces();
        Bitboard enemies = pos.pieces(~team_of(Us));
        
        if (Type == EVASIONS) {
            // In evasion, we can only move to 'target' (blocking or capturing checker)
        }

        // 1. Single Push
        // Shift pawns UP, mask with empty.
        Bitboard singlePush = shift<Up>(usPawns) & empty;
        
        // 2. Double Push
        // Shift SinglePush UP, mask with empty, AND ensure origin was start rank.
        Bitboard pawnsOnStart = usPawns & PawnStartMasks[Us];
        Bitboard firstStep = shift<Up>(pawnsOnStart) & empty;
        Bitboard doublePush = shift<Up>(firstStep) & empty;

        // Apply Target Mask (for Evasions/Captures/Quiets)
        if (Type == CAPTURES) {
            singlePush = Bitboard::zero();
            doublePush = Bitboard::zero();
        } 
        else if (Type == QUIETS) {
            // Stockfish typically puts Queen promos in CAPTURES and Underpromos in QUIETS.
            // For this HCE port, we rely on PseudoLegal filtering or search sorting.
        }
        else if (Type == EVASIONS) {
            singlePush &= target;
            doublePush &= target;
        }

        // --- Serialize Pushes ---
        
        // Split into Promo/Non-Promo
        Bitboard promos = singlePush & PromotionMasks[Us];
        Bitboard nonPromos = singlePush & ~PromotionMasks[Us];

        while (promos) {
            Square to = pop_lsb(promos);
            moveList = make_promotions<Type>(moveList, Square(to - Up), to);
        }

        while (nonPromos) {
            Square to = pop_lsb(nonPromos);
            *moveList++ = Move::make<NORMAL>(Square(to - Up), to);
        }

        while (doublePush) {
            Square to = pop_lsb(doublePush);
            *moveList++ = Move::make<NORMAL>(Square(to - Up - Up), to);
        }

        // 3. Captures
        // Define Left/Right as constexpr for templates
        constexpr Direction Left  = (Us == RED) ? NORTH_WEST : (Us == BLUE) ? NORTH_EAST : (Us == YELLOW) ? SOUTH_EAST : SOUTH_WEST;
        constexpr Direction Right = (Us == RED) ? NORTH_EAST : (Us == BLUE) ? SOUTH_EAST : (Us == YELLOW) ? SOUTH_WEST : NORTH_WEST;

        // In 4PC, EP squares can be occupied. We must exclude enemy EP squares 
        // from normal captures to avoid generating duplicate moves.
        Bitboard epSquaresBB = Bitboard::zero();
        for (int c = 0; c < COLOR_NB; ++c) {
            if (team_of(Color(c)) != team_of(Us)) {
                Square epSq = pos.ep_square(Color(c));
                if (epSq != SQ_NONE) {
                    epSquaresBB.set_bit(epSq);
                }
            }
        }

        Bitboard capLeft = shift<Left>(usPawns) & enemies & ~epSquaresBB;
        Bitboard capRight = shift<Right>(usPawns) & enemies & ~epSquaresBB;

        if (Type == EVASIONS) {
            capLeft &= target;
            capRight &= target;
        }
        else if (Type == QUIETS) {
            capLeft = Bitboard::zero();
            capRight = Bitboard::zero();
        }

        // Serialize Captures
        auto serialize_caps = [&](Bitboard b, Direction d) {
            // d is the shift FROM pawn TO target. 
            // So From = To - d.
            
            Bitboard p_promos = b & PromotionMasks[Us];
            Bitboard p_norm   = b & ~PromotionMasks[Us];
            
            while(p_promos) {
                Square to = pop_lsb(p_promos);
                moveList = make_promotions<Type>(moveList, Square(to - d), to);
            }
            while(p_norm) {
                Square to = pop_lsb(p_norm);
                *moveList++ = Move::make<NORMAL>(Square(to - d), to);
            }
        };

        serialize_caps(capLeft, Left);
        serialize_caps(capRight, Right);

        // 4. En Passant
        if (Type != QUIETS) {
            for (int c = 0; c < COLOR_NB; ++c) {
                if (team_of(Color(c)) == team_of(Us)) continue; // Teammate EP not allowed
                
                Square epSq = pos.ep_square(Color(c));
                if (epSq == SQ_NONE) continue;
                
                if (pos.pieces(team_of(Us)).test(epSq)) continue; 
                
                Square from1 = Square(epSq - Left);
                Square from2 = Square(epSq - Right);
                
                if (is_ok(from1) && (usPawns & square_bb(from1))) {
                    *moveList++ = Move::make<EN_PASSANT>(from1, epSq);
                }
                if (is_ok(from2) && (usPawns & square_bb(from2))) {
                    *moveList++ = Move::make<EN_PASSANT>(from2, epSq);
                }
            }
        }

        return moveList;
    }

    template<Color Us, PieceType Pt>
    Move* generate_moves(const Position& pos, Move* moveList, Bitboard target) {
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
    Move* generate_castling(const Position& pos, Move* moveList) {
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
            *moveList++ = Move::make<CASTLING>(ksq, dest);
        };

        try_castle(MyKingSide);
        try_castle(MyQueenSide);
        
        return moveList;
    }

    template<Color Us, GenType Type>
    Move* generate_all(const Position& pos, Move* moveList) {
        
        Bitboard target;
        if (Type == CAPTURES) target = pos.pieces(~team_of(Us));
        else if (Type == QUIETS) target = ~pos.pieces();
        else if (Type == EVASIONS) {
            // Evasions: Target is Blocking squares | Capturing Checker
            Bitboard checkers = pos.checkers();
            if (more_than_one(checkers)) {
                // Double check: King must move.
                // We must filter out teammate squares for king moves as well
                return generate_moves<Us, KING>(pos, moveList, ~pos.pieces(team_of(Us)));
            }
            Square checker = lsb(checkers);
            // Target = Checker | Between(King, Checker)
            target = square_bb(checker) | between_bb(pos.square<KING>(Us), checker);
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
Move* generate(const Position& pos, Move* moveList) {
    if constexpr (Type == LEGAL) return generate<LEGAL>(pos, moveList);

    Color us = pos.side_to_move();
    
    // For specific generation types (CAPTURES, QUIETS, etc)
    #define GEN_CASE(C) \
        if (pos.checkers()) return generate_all<C, EVASIONS>(pos, moveList); \
        return generate_all<C, Type>(pos, moveList);

    switch(us) {
        case RED: GEN_CASE(RED);
        case BLUE: GEN_CASE(BLUE);
        case YELLOW: GEN_CASE(YELLOW);
        case GREEN: GEN_CASE(GREEN);
    }
    return moveList;
}

// Specialization for LEGAL.
// This function generates pseudo-legal moves and filters out those that are not legal.
// It uses an Assumed Legality approach: most pseudo-legal moves are legal,
// so we only perform the expensive legality check when necessary.
template<>
Move* generate<LEGAL>(const Position& pos, Move* moveList) {
    // 4PC: If ANY king is missing, the game has ended for this team/FFA.
    // It is a terminal state, so return an empty move list.
    if (pos.count<KING>(RED) == 0 || pos.count<KING>(BLUE) == 0 || 
        pos.count<KING>(YELLOW) == 0 || pos.count<KING>(GREEN) == 0) {
        return moveList; // Returns size 0
    }
    
    Color us = pos.side_to_move();
    Bitboard pinned = pos.blockers_for_king(us) & pos.pieces(us);
    Square ksq = pos.square<KING>(us);
    
    // 1. Generate Pseudo-Legal Moves
    // If in check, we must generate EVASIONS. Otherwise NON_EVASIONS.
    Move* end = pos.checkers() ? 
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
    Move* cur = moveList;
    while (cur != end) {
        // We only check legality if there is a risk of illegality:
        // 1. In Check (EVASIONS generator produces mostly legal moves, but not guaranteed for EP/King)
        // 2. Pinned piece moving
        // 3. King moving
        // 4. En Passant (tricky pin cases)
        if (pos.checkers() 
            || pinned.test(cur->from_sq()) 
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
template Move* generate<CAPTURES>(const Position&, Move*);
template Move* generate<QUIETS>(const Position&, Move*);
template Move* generate<EVASIONS>(const Position&, Move*);
template Move* generate<NON_EVASIONS>(const Position&, Move*);

template<GenType T>
MoveList<T>::MoveList(const Position& pos) : last(generate<T>(pos, moveList)) {}

// Instantiate MoveList for LEGAL
template struct MoveList<LEGAL>;

} // namespace Stockfish