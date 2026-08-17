/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Position Implementation
*/

#include "position.h"

#include <sstream>
#include <cstring>
#include <iostream>
#include <iomanip>
#include <vector>
#include <cctype>
#include <cmath>

#include "misc.h"
#include "movegen.h"
#include "tt.h"

namespace Stockfish {

namespace Zobrist {
    Key psq[PIECE_NB][SQUARE_NB];
    Key enpassant[SQUARE_NB];
    Key castling[CASTLING_RIGHT_NB];
    Key side[COLOR_NB];
    Key noPawns;
}

namespace {
    // Helper to map char to piece
    const std::string PieceToChar = " PNBRQK  pnbrqk"; // Standard chess mapping doesn't fit 4 colors nicely
    
    // First and second hash functions for indexing the cuckoo tables (Size: 262144 = 2^18)
    // 14x14 4PC has significantly more pseudo-legal sliding moves than 8x8 chess.
    inline int H1(Key h) { return h & 0x3ffff; }
    inline int H2(Key h) { return (h >> 19) & 0x3ffff; }

    std::array<Key, 262144> cuckoo;
    std::array<Move, 262144> cuckooMove;

    // We use a custom mapping for 4PC internal debugging/FEN if needed, 
    // though the set() function handles the explicit FEN format.

    // Console Formatting Constants
    const std::string ANSI_RESET_BB   = "\033[0m";
    const std::string ANSI_RED_BB     = "\033[31m";
    const std::string ANSI_GREEN_BB   = "\033[32m";
    const std::string ANSI_YELLOW_BB  = "\033[33m";
    const std::string ANSI_BLUE_BB    = "\033[34m";
    
    const std::string UNICODE_KING_BB   = "♔";
    const std::string UNICODE_QUEEN_BB  = "♕";
    const std::string UNICODE_ROOK_BB   = "♖";
    const std::string UNICODE_BISHOP_BB = "♗";
    const std::string UNICODE_KNIGHT_BB = "♘";
    const std::string UNICODE_PAWN_BB   = "♙";

    // Helper: Split string by delimiter (adapted from utils.cc)
    std::vector<std::string> split(const std::string& s, char delimiter) {
        std::vector<std::string> tokens;
        std::string token;
        std::istringstream tokenStream(s);
        while (std::getline(tokenStream, token, delimiter)) {
            tokens.push_back(token);
        }
        return tokens;
    }

    // Helper: Clean and Parse En Passant string
    // Format: 'c4:d4' or ''
    // Returns the TARGET square (first part)
    Square parse_en_passant_square(std::string s) {
        if (s.empty() || s == "''") return SQ_NONE;
        
        // Remove quotes
        if (s.front() == '\'') s = s.substr(1);
        if (!s.empty() && s.back() == '\'') s.pop_back();
        if (s.empty()) return SQ_NONE;

        // Take target part (before colon)
        std::size_t colon = s.find(':');
        if (colon != std::string::npos) s = s.substr(0, colon);

        if (s.length() < 2) return SQ_NONE;

        File f = File(s[0] - 'a' + 1); // 'a' -> File 1
        // Parse row number (1-14). In FEN, row numbers are printed as is.
        int r_val = 0;
        try {
            r_val = std::stoi(s.substr(1));
        } catch (...) { return SQ_NONE; }

        if (f < FILE_A || f > FILE_N || r_val < 1 || r_val > 14) return SQ_NONE;
        
        return make_square(File(f), Rank(r_val));
    }

    // Used for FEN generation (Standard ASCII)
    // Helper to convert a piece to its FEN character representation (e.g. "rP", "bK").
    std::string PieceToFENChar(Piece p) {
        if (p == NO_PIECE) return "";
        
        PieceType pt = type_of(p);
        Color col = color_of(p);
        
        std::string s;
        switch(col) {
            case RED:    s += 'r'; break;
            case BLUE:   s += 'b'; break;
            case YELLOW: s += 'y'; break;
            case GREEN:  s += 'g'; break;
            default: break;
        }

        char c = '?';
        switch(pt) {
            case PAWN:   c = 'P'; break;
            case KNIGHT: c = 'N'; break;
            case BISHOP: c = 'B'; break;
            case ROOK:   c = 'R'; break;
            case QUEEN:  c = 'Q'; break;
            case KING:   c = 'K'; break;
            default: break;
        }
        s += c;
        return s;
    }

    // Used for Console Output (Unicode + ANSI)
    std::string PieceToUnicode(Piece p) {
        PieceType pt = type_of(p);
        Color c = color_of(p);
        
        std::string color_code;
        switch(c) {
            case RED:    color_code = ANSI_RED_BB; break;
            case BLUE:   color_code = ANSI_BLUE_BB; break;
            case YELLOW: color_code = ANSI_YELLOW_BB; break;
            case GREEN:  color_code = ANSI_GREEN_BB; break;
            default:     color_code = ""; break;
        }
        
        std::string symbol;
        switch(pt) {
            case KING:   symbol = UNICODE_KING_BB; break;
            case QUEEN:  symbol = UNICODE_QUEEN_BB; break;
            case ROOK:   symbol = UNICODE_ROOK_BB; break;
            case BISHOP: symbol = UNICODE_BISHOP_BB; break;
            case KNIGHT: symbol = UNICODE_KNIGHT_BB; break;
            case PAWN:   symbol = UNICODE_PAWN_BB; break;
            default:     symbol = "?"; break;
        }
        
        return color_code + symbol + ANSI_RESET_BB;
    }

    // Helper to format an en passant location for the FEN string.
    // Format: 'target:victim' (e.g. 'c4:c3')
    std::string LocationToEnpStr(Square sq, Color c) {
        if (sq == SQ_NONE) return "''";
        
        // Victim is one step ahead of the target relative to the pawn's move direction
        Square victimSq = Square(sq + pawn_push(c));
        
        auto sq_to_str = [](Square s) {
            std::string res;
            res += char('a' + file_of(s) - 1);
            res += std::to_string(rank_of(s));
            return res;
        };
        
        return "'" + sq_to_str(sq) + ":" + sq_to_str(victimSq) + "'";
    }
}

void Position::init() {
    PRNG rng(1070372);

    for (int pc = 0; pc < PIECE_NB; ++pc)
        for (int s = 0; s < SQUARE_NB; ++s)
            Zobrist::psq[pc][s] = rng.rand<Key>();

    for (int s = 0; s < SQUARE_NB; ++s)
        Zobrist::enpassant[s] = rng.rand<Key>();

    for (int cr = 0; cr < CASTLING_RIGHT_NB; ++cr)
        Zobrist::castling[cr] = rng.rand<Key>();

    for (int c = 0; c < COLOR_NB; ++c)
        Zobrist::side[c] = rng.rand<Key>();

    Zobrist::noPawns = rng.rand<Key>();
    
    // Prepare the cuckoo tables
    cuckoo.fill(0);
    cuckooMove.fill(Move::none());

    for (int c = 0; c < COLOR_NB; ++c) {
        Color us = Color(c);
        Color next = Color((c + 1) % 4);

        // Turn flip hash for this specific player transition
        Key sideFlip = Zobrist::side[us] ^ Zobrist::side[next];

        for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN, KING}) {
            Piece pc = make_piece(us, pt);
            for (int s1 = 0; s1 < SQUARE_NB; ++s1) {
                if (!is_ok(Square(s1))) continue;

                // For every square s2 reachable by piece pt from s1
                Bitboard attacks = attacks_bb(pt, Square(s1), Bitboard::zero());
                while (attacks) {
                    Square s2 = pop_lsb(attacks);
                    if (s1 < s2) { // Add each pair once
                        Move move = Move::make<NORMAL>(Square(s1), s2);
                        Key  key  = Zobrist::psq[pc][s1] ^ Zobrist::psq[pc][s2] ^ sideFlip;
                        int  i    = H1(key);
                        
                        int attempts = 0; // Guard against Cuckoo graph cycles
                        while (attempts++ < 8192) {
                            std::swap(cuckoo[i], key);
                            std::swap(cuckooMove[i], move);
                            if (move == Move::none()) break;
                            i = (i == H1(key)) ? H2(key) : H1(key);
                        }
                    }
                }
            }
        }
    }
}

// ----------------------------------------------------------------------------
//  FEN Parsing
// ----------------------------------------------------------------------------

// 4PC FEN Example:
// R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('','','','')}
// Board pieces follow.

Position& Position::set(const std::string& fenStr, StateInfo* si) {
    // Reset position
    std::memset(static_cast<void*>(this), 0, sizeof(Position));
    std::memset(static_cast<void*>(si), 0, sizeof(StateInfo));
    st = si;
    
    for (int i = 0; i < CASTLING_RIGHT_NB; ++i) castlingRookSquare[i] = SQ_NONE;
    for (int i = 0; i < SQUARE_NB; ++i) board[i] = NO_PIECE;
    for (int i = 0; i < COLOR_NB; ++i) st->epSquares[i] = SQ_NONE;

    std::vector<std::string> parts = split(fenStr, '-');
    if (parts.empty()) return *this;

    // 1. Color (R, B, Y, G)
    std::string token = parts[0];
    if (token == "R") sideToMove = RED;
    else if (token == "B") sideToMove = BLUE;
    else if (token == "Y") sideToMove = YELLOW;
    else if (token == "G") sideToMove = GREEN;
    
    // 2. Dead players (Skip)

    // 3. Castling Rights (Kingside)
    if (parts.size() > 2) {
        std::stringstream css(parts[2]);
        std::string val;
        int c = 0;
        while(std::getline(css, val, ',') && c < 4) {
            if(val == "1") {
                if(c == RED) st->castlingRights |= RED_OO;
                if(c == BLUE) st->castlingRights |= BLUE_OO;
                if(c == YELLOW) st->castlingRights |= YELLOW_OO;
                if(c == GREEN) st->castlingRights |= GREEN_OO;
            }
            c++;
        }
    }

    // 4. Castling Rights (Queenside)
    if (parts.size() > 3) {
        std::stringstream css(parts[3]);
        std::string val;
        int c = 0;
        while(std::getline(css, val, ',') && c < 4) {
            if(val == "1") {
                if(c == RED) st->castlingRights |= RED_OOO;
                if(c == BLUE) st->castlingRights |= BLUE_OOO;
                if(c == YELLOW) st->castlingRights |= YELLOW_OOO;
                if(c == GREEN) st->castlingRights |= GREEN_OOO;
            }
            c++;
        }
    }

    // 5. Points (Skip)

    // 6. Halfmove / Rule50
    if (parts.size() > 5) {
        try { st->rule50 = std::stoi(parts[5]); } catch (...) { st->rule50 = 0; }
    }

    std::string boardStr;
    std::string epStr;
    
    if (parts.size() >= 7) {
        if (parts.size() == 8) {
            epStr = parts[6];
            boardStr = parts[7];
        } else if (parts.size() == 7) {
            if (parts[6].find('/') != std::string::npos) {
                boardStr = parts[6];
            } else {
                epStr = parts[6];
            }
        }
    }

    // 7. En Passant
    // Format: {'enPassant':('a3','','','')} or just -
    if (!epStr.empty() && epStr.find("enPassant") != std::string::npos) {
        size_t start = epStr.find('(');
        size_t end = epStr.find(')');
        if (start != std::string::npos && end != std::string::npos) {
            std::string content = epStr.substr(start + 1, end - start - 1);
            std::stringstream ess(content);
            std::string ep_token;
            int c = 0;
            while(std::getline(ess, ep_token, ',') && c < 4) {
                st->epSquares[c] = parse_en_passant_square(ep_token);
                c++;
            }
        }
    }
    
    // 8. Board Pieces
    // 14 rows separated by '/'
    // Each row contains comma-separated values
    // Row 0 in FEN = Rank 14 (Top). Row 13 = Rank 1 (Bottom).
    if (!boardStr.empty()) {
        size_t first = boardStr.find_first_not_of(' ');
        if (std::string::npos != first) boardStr = boardStr.substr(first);

        std::stringstream ss(boardStr);
        int rank = 14; 
        while(std::getline(ss, token, '/')) {
            if (rank < 1) break;
            
            std::stringstream rss(token);
            std::string cell;
            int file = 1;
            
            while(std::getline(rss, cell, ',')) {
                if (file > 14) break;
                
                // remove carriage return if any
                if (!cell.empty() && cell.back() == '\r') cell.pop_back();
                if (cell.empty()) continue;

                if (cell == "x") {
                    // Dead square, just skip file
                    file++;
                } else if (isdigit(cell[0])) {
                    // Empty squares
                    file += std::stoi(cell);
                } else if (cell.length() == 2) {
                    // Piece: Color char + Piece Type char
                    Color c;
                    switch(cell[0]) {
                        case 'r': c = RED; break;
                        case 'b': c = BLUE; break;
                        case 'y': c = YELLOW; break;
                        case 'g': c = GREEN; break;
                        default: c = COLOR_NB; break;
                    }
                    
                    PieceType pt = NO_PIECE_TYPE;
                    switch(cell[1]) {
                        case 'P': pt = PAWN; break;
                        case 'N': pt = KNIGHT; break;
                        case 'B': pt = BISHOP; break;
                        case 'R': pt = ROOK; break;
                        case 'Q': pt = QUEEN; break;
                        case 'K': pt = KING; break;
                    }
                    
                    if (c != COLOR_NB && pt != NO_PIECE_TYPE) {
                        put_piece(make_piece(c, pt), make_square(File(file), Rank(rank)));
                    }
                    file++;
                }
            }
            rank--;
        }
    }

    // Initialize Castling Rooks (HCE style: scan backrank)
    for(int c = 0; c < COLOR_NB; ++c) {
        Color col = Color(c);
        if (count<KING>(col) != 1) continue;
        
        Square ksq = square<KING>(col);
        Square start_r1, start_r2;

        if (col == RED) {
            start_r1 = make_square(FILE_D, RANK_1);
            start_r2 = make_square(FILE_K, RANK_1);
        } else if (col == BLUE) {
            start_r1 = make_square(FILE_A, RANK_4);
            start_r2 = make_square(FILE_A, RANK_11);
        } else if (col == YELLOW) {
            start_r1 = make_square(FILE_D, RANK_14);
            start_r2 = make_square(FILE_K, RANK_14);
        } else { // GREEN
            start_r1 = make_square(FILE_N, RANK_4);
            start_r2 = make_square(FILE_N, RANK_11);
        }

        auto assign_rook = [&](Square rsq) {
            if (piece_on(rsq) == make_piece(col, ROOK)) {
                int dist = (col == RED || col == YELLOW) 
                           ? std::abs(file_of(rsq) - file_of(ksq))
                           : std::abs(rank_of(rsq) - rank_of(ksq));
                           
                if (dist == 3) {
                    set_castling_right(col, rsq, true);  // Kingside
                } else if (dist == 4) {
                    set_castling_right(col, rsq, false); // Queenside
                }
            }
        };

        assign_rook(start_r1);
        assign_rook(start_r2);
    }

    // Clean up malformed FENs
    // If the FEN string claimed a castling right, but the corresponding rook 
    // (or king) is missing from the board, safely disable that right.
    int validRights = 0;
    int allRights[] = {RED_OO, RED_OOO, BLUE_OO, BLUE_OOO, YELLOW_OO, YELLOW_OOO, GREEN_OO, GREEN_OOO};
    
    for (int cr : allRights) {
        if ((st->castlingRights & cr) && castlingRookSquare[cr] != SQ_NONE) {
            validRights |= cr; // Keep the right only if the rook exists
        }
    }
    st->castlingRights = validRights;

    set_state();
    return *this;
}

void Position::set_castling_right(Color c, Square rfrom, bool is_kingside) {
    Square ksq = square<KING>(c);
    
    CastlingRights cr = c == RED ? (is_kingside ? RED_OO : RED_OOO) :
                        c == BLUE ? (is_kingside ? BLUE_OO : BLUE_OOO) :
                        c == YELLOW ? (is_kingside ? YELLOW_OO : YELLOW_OOO) :
                                      (is_kingside ? GREEN_OO : GREEN_OOO);
    
    // Only enable if FEN allowed it
    if (st->castlingRights & cr) {
        castlingRookSquare[cr] = rfrom;
        castlingPath[cr] = between_bb(ksq, rfrom) & ~square_bb(rfrom); 
        castlingRightsMask[ksq] |= cr;
        castlingRightsMask[rfrom] |= cr;
    } else {
        castlingRookSquare[cr] = SQ_NONE;
    }
}

void Position::set_check_info() const {
    Color us = sideToMove;
    Team enemies = ~team_of(us);
    Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
    Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;

    Square k1 = (count<KING>(e1) == 1) ? square<KING>(e1) : SQ_NONE;
    Square k2 = (count<KING>(e2) == 1) ? square<KING>(e2) : SQ_NONE;

    auto get_attacks = [&](PieceType pt) {
        Bitboard b = Bitboard::zero();
        if (k1 != SQ_NONE) {
            // Reversing the pawn direction perfectly maps to the enemy + 2 color index
            if (pt == PAWN) b |= PawnAttacks[Color((us + 2) % 4)][k1];
            else b |= attacks_bb(pt, k1, pieces());
        }
        if (k2 != SQ_NONE) {
            if (pt == PAWN) b |= PawnAttacks[Color((us + 2) % 4)][k2];
            else b |= attacks_bb(pt, k2, pieces());
        }
        return b;
    };

    st->checkSquares[PAWN]   = get_attacks(PAWN);
    st->checkSquares[KNIGHT] = get_attacks(KNIGHT);
    st->checkSquares[BISHOP] = get_attacks(BISHOP);
    st->checkSquares[ROOK]   = get_attacks(ROOK);
    st->checkSquares[QUEEN]  = st->checkSquares[BISHOP] | st->checkSquares[ROOK];
    st->checkSquares[KING]   = Bitboard::zero();
}

bool Position::pos_is_ok() const {
    // Basic King Sanity for 4PC
    for (int c = 0; c < COLOR_NB; ++c) {
        int kCount = count<KING>(Color(c));
        
        if (kCount > 1) {
            assert(0 && "pos_is_ok: More than one king of the same color!");
        }

        // If a king exists, verify its location matches the bitboard
        if (kCount == 1) {
            Square ksq = square<KING>(Color(c));
            if (piece_on(ksq) != make_piece(Color(c), KING)) {
                assert(0 && "pos_is_ok: King bitboard/array mismatch!");
            }
        }
    }

    // Side to move consistency
    if (sideToMove >= COLOR_NB) {
        assert(0 && "pos_is_ok: Invalid side to move!");
    }

    // Full check: Hash and Material consistency (Only if Fast = false)
    #ifdef NDEBUG
        constexpr bool Fast = true;
    #else
        constexpr bool Fast = false;
    #endif
 
    if (Fast) return true;

    StateInfo tempSt;
    std::memset(static_cast<void*>(&tempSt), 0, sizeof(StateInfo));

    // Copy the manual state fields set_state() expects
    tempSt.castlingRights = st->castlingRights;
    for (int i = 0; i < COLOR_NB; ++i) tempSt.epSquares[i] = st->epSquares[i];

    // Recalculate everything
    StateInfo* backup = st;
    const_cast<Position*>(this)->st = &tempSt;
    set_state();
    const_cast<Position*>(this)->st = backup;

    // Verify mismatches
    if (tempSt.key != backup->key) assert(0 && "pos_is_ok: Main Key Mismatch");
    if (tempSt.pawnKey != backup->pawnKey) assert(0 && "pos_is_ok: Pawn Key Mismatch");
    if (tempSt.materialKey != backup->materialKey) assert(0 && "pos_is_ok: Material Key Mismatch");

    for (int c = 0; c < COLOR_NB; ++c) {
        if (tempSt.nonPawnMaterial[c] != backup->nonPawnMaterial[c])
            assert(0 && "pos_is_ok: nonPawnMaterial Mismatch");
    }

    return true;
}

Key Position::compute_material_key() const {
    Key k = 0;
    for (int c = 0; c < COLOR_NB; ++c) {
        // Only iterate over valid piece types (PAWN=1 to KING=6)
        for (int pt = PAWN; pt <= KING; ++pt) {
            Piece pc = make_piece(Color(c), PieceType(pt));
            // Hash each instance of the piece based on the count
            for (int cnt = 0; cnt < pieceCount[pc]; ++cnt) {
                k ^= Zobrist::psq[pc][cnt]; 
            }
        }
    }
    return k;
}

// Computes the hash keys of the position, and other
// data that once computed is updated incrementally as moves are made.
// The function is only used when a new position is set up.
void Position::set_state() const {
    // 1. Reset all incremental state variables
    st->key = 0;
    st->minorPieceKey = 0;
    st->materialKey = 0;
    st->pawnKey = Zobrist::noPawns; 

    // Grouped resets for 4 colors
    for (int c = 0; c < COLOR_NB; ++c) {
        st->nonPawnKey[c] = 0;
        st->nonPawnMaterial[c] = VALUE_ZERO;
    }

    // Identify checkers
    if (count<KING>(sideToMove) == 1) {
        st->checkersBB = attackers_to(square<KING>(sideToMove)) & pieces(~team_of(sideToMove));
    } else {
        st->checkersBB = Bitboard::zero();
    }

    // Initialize flags for lazy evaluation of pins and checks
    st->checkSquaresCalculated = false;
    for (int c = 0; c < COLOR_NB; ++c)
        st->blockersCalculated[c] = false;

    // 2. Square-dependent Keys (Main, Pawn, Minor, and Non-Pawn keys)
    for (int s = 0; s < SQUARE_NB; ++s) {
        Piece pc = board[s];
        if (pc != NO_PIECE) {
            st->key ^= Zobrist::psq[pc][s];

            if (type_of(pc) == PAWN) {
                st->pawnKey ^= Zobrist::psq[pc][s];
            } else {
                st->nonPawnKey[color_of(pc)] ^= Zobrist::psq[pc][s];
                
                if (type_of(pc) != KING) {
                    st->nonPawnMaterial[color_of(pc)] += PieceValue[pc];
                    
                    if (type_of(pc) <= BISHOP)
                        st->minorPieceKey ^= Zobrist::psq[pc][s];
                }
            }
        }
    }
    // 3. Count-dependent Key (Material Hash)
    st->materialKey = compute_material_key();

    // 4. Game-state Keys (Castling, Side, En Passant)
    st->key ^= Zobrist::castling[st->castlingRights];
    st->key ^= Zobrist::side[sideToMove];

    for (int c = 0; c < COLOR_NB; ++c) {
        if (st->epSquares[c] != SQ_NONE) {
            st->key ^= Zobrist::enpassant[st->epSquares[c]];
        }
    }

    // 5. Update Checkers and Check Info
    if (count<KING>(sideToMove) == 1) {
        st->checkersBB = attackers_to(square<KING>(sideToMove)) & pieces(~team_of(sideToMove));
    } else {
        st->checkersBB = Bitboard::zero();
    }
}

// Helper to calculate pinners/blockers
void Position::update_slider_blockers(Color c) const {
    st->blockersForKing[c] = Bitboard::zero();
    st->pinners[c] = Bitboard::zero();

    if (count<KING>(c) != 1) return;

    Square ksq = square<KING>(c);
    
    Bitboard snipers = ((PseudoAttacks[ROOK][ksq]   & (pieces(ROOK)   | pieces(QUEEN))) |
                        (PseudoAttacks[BISHOP][ksq] & (pieces(BISHOP) | pieces(QUEEN))))
                       & pieces(~team_of(c));
    
    Bitboard occupancy = pieces() ^ snipers;

    while (snipers) {
        Square sniperSq = pop_lsb(snipers);
        Bitboard b = between_bb(ksq, sniperSq) & occupancy;
        
        if (b.popcount() == 1) {
            // Record ALL blocking pieces (regardless of color) so we can catch 
            // any piece causing a discovered check when moved.
            st->blockersForKing[c] |= b;
            
            // Only add to pinners if the blocked piece belongs to the king's color
            if (b & pieces(c))
                st->pinners[c].set_bit(sniperSq);
        }
    }
}

// ----------------------------------------------------------------------------
//  Move Execution
// ----------------------------------------------------------------------------

void Position::do_move(Move m, StateInfo& newSt, bool /*givesCheck*/, const TranspositionTable* tt) {    
    std::memcpy(static_cast<void*>(&newSt), static_cast<const void*>(st), offsetof(StateInfo, previous));
    newSt.previous = st;
    st = &newSt;

    st->dirtyPieceCount = 0;
    auto add_dirty = [this](Piece piece, Square from, Square to) {
        assert(piece != NO_PIECE);
        assert(st->dirtyPieceCount < int(st->dirtyPieces.size()));
        st->dirtyPieces[st->dirtyPieceCount++] = {piece, from, to};
    };

    // Reset lazy evaluation flags
    st->checkSquaresCalculated = false;
    for (int c = 0; c < COLOR_NB; ++c)
        st->blockersCalculated[c] = false;

    gamePly++;
    st->rule50++;
    st->pliesFromNull++;

    Color us = sideToMove;
    Color next_player = us; ++next_player;
    
    Square from = m.from_sq();
    Square to = m.to_sq();
    Piece pc = piece_on(from);
    MoveType type = m.type_of();
    
    // --- En Passant Reset for current player ---
    if (st->epSquares[us] != SQ_NONE) {
        st->key ^= Zobrist::enpassant[st->epSquares[us]];
        st->epSquares[us] = SQ_NONE;
    }

    // --- En Passant Victim Invalidation ---
    for (int c = 0; c < COLOR_NB; ++c) {
        if (st->epSquares[c] != SQ_NONE) {
            Square vSq = Square(st->epSquares[c] + pawn_push(Color(c)));
            if (to == vSq || from == vSq || (type == EN_PASSANT && to == st->epSquares[c])) {
                st->key ^= Zobrist::enpassant[st->epSquares[c]];
                st->epSquares[c] = SQ_NONE;
            }
        }
    }

    // --- 1. Determine Capture ---
    Piece captured = piece_on(to);
    
    st->capturedPiece = captured;

    // --- 2. Move Execution ---
    if (type == CASTLING) {
        move_piece(from, to);
        add_dirty(pc, from, to);
        st->key ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];

        // The King is a non-pawn piece, so its movement must 
        // update the nonPawnKey for the current player
        st->nonPawnKey[us] ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];
        
        bool is_ks = false;
        CastlingRights cr_ks = us == RED ? RED_OO : us == BLUE ? BLUE_OO : us == YELLOW ? YELLOW_OO : GREEN_OO;
        Square ks_rook = castlingRookSquare[cr_ks];
        
        if (ks_rook != SQ_NONE) {
            if (us == RED || us == YELLOW) {
                is_ks = ((file_of(to) > file_of(from)) == (file_of(ks_rook) > file_of(from)));
            } else {
                is_ks = ((rank_of(to) > rank_of(from)) == (rank_of(ks_rook) > rank_of(from)));
            }
        }
        
        CastlingRights cr = us == RED ? (is_ks ? RED_OO : RED_OOO) :
                            us == BLUE ? (is_ks ? BLUE_OO : BLUE_OOO) :
                            us == YELLOW ? (is_ks ? YELLOW_OO : YELLOW_OOO) :
                                           (is_ks ? GREEN_OO : GREEN_OOO);
                                           
        Square rfrom = castlingRookSquare[cr];
        Square rto = Square((from + to) / 2);
        
        Piece rook = piece_on(rfrom);
        move_piece(rfrom, rto);
        add_dirty(rook, rfrom, rto);
        st->key ^= Zobrist::psq[rook][rfrom] ^ Zobrist::psq[rook][rto];
        st->nonPawnKey[us] ^= Zobrist::psq[rook][rfrom] ^ Zobrist::psq[rook][rto];
    } else {
        // Handle removals first (Captures)
        if (captured != NO_PIECE) {
            remove_piece(to);
            add_dirty(captured, to, SQ_NONE);
            st->rule50 = 0;
            
            st->key ^= Zobrist::psq[captured][to];
            
            // If the captured piece is a pawn, update pawn hash key, otherwise
            // update non-pawn keys. Note: Kings are included in nonPawnKey for 
            // hash consistency, but ignored for material and minorPieceKey.
            if (type_of(captured) == PAWN) {
                st->pawnKey ^= Zobrist::psq[captured][to];
            } else {
                st->nonPawnKey[color_of(captured)] ^= Zobrist::psq[captured][to];

                if (type_of(captured) != KING) {
                    st->nonPawnMaterial[color_of(captured)] -= PieceValue[captured];

                    if (type_of(captured) <= BISHOP)
                        st->minorPieceKey ^= Zobrist::psq[captured][to];
                }
            }
            
            st->materialKey ^= Zobrist::psq[captured][pieceCount[captured]];
        }

        // EN_PASSANT must remove the victim pawn additionally.
        // En passant captures are a tricky special case because the captured
        // pawn is not on the destination square of the move.
        if (type == EN_PASSANT) {
            for (int c = 0; c < COLOR_NB; ++c) {
                if (Color(c) == us) continue;
                if (st->previous->epSquares[c] == to) {
                    Square victimSq = Square(to + pawn_push(Color(c)));
                    Piece victim = piece_on(victimSq);
                    
                    remove_piece(victimSq);
                    add_dirty(victim, victimSq, SQ_NONE);
                    
                    st->key ^= Zobrist::psq[victim][victimSq];
                    st->pawnKey ^= Zobrist::psq[victim][victimSq];
                    st->materialKey ^= Zobrist::psq[victim][pieceCount[victim]];
                    break;
                }
            }
        }
        
        // Handle standard movement. Castling is handled earlier.
        move_piece(from, to);
        if (!m.is_promotion())
            add_dirty(pc, from, to);
        st->key ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];
        
        // Update pawn hash key
        if (type_of(pc) == PAWN) {
            st->pawnKey ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];
        } else {
            // Update the Non-Pawn Key for any moving piece that isn't a pawn
            st->nonPawnKey[us] ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];

            if (type_of(pc) <= BISHOP) // Knights and Bishops
                st->minorPieceKey ^= Zobrist::psq[pc][from] ^ Zobrist::psq[pc][to];
        }
    }

    // --- 3. Pawn Specials ---
    // If the moving piece is a pawn do some special extra work
    if (type_of(pc) == PAWN) {
        Direction up = pawn_push(us);
        if (to == Square(from + up + up)) {
            // Set En Passant Target
            Square skipped = Square(from + up);
            st->epSquares[us] = skipped;
            st->key ^= Zobrist::enpassant[skipped];
        } else if (m.is_promotion()) {
            // Handle promotion. This branch is taken for both:
            //   - type == PROMOTION  (standard quiet or capture promotion)
            //   - type == EN_PASSANT with m.is_promotion() (EP-promotion combo)
            //
            // At this point the pawn has already been moved to 'to' by move_piece()
            // above, and the EP victim (if any) has been removed by the EN_PASSANT
            // block. We now replace the pawn on 'to' with the promoted piece.
            Piece promo = make_piece(us, m.promotion_type());

            // Describe a promotion by its net board effect rather than the
            // temporary pawn placement used by Position internally.
            add_dirty(pc, from, SQ_NONE);
            add_dirty(promo, SQ_NONE, to);
            
            remove_piece(to);     // Remove pawn from 'to'; unhashes psq[pc][to]
            st->key ^= Zobrist::psq[pc][to];
            st->pawnKey ^= Zobrist::psq[pc][to];
            st->materialKey ^= Zobrist::psq[pc][pieceCount[pc]];
            
            put_piece(promo, to); // Place promoted piece on 'to'
            
            // Update hash keys and material for the promoted piece
            st->key ^= Zobrist::psq[promo][to];
            st->materialKey ^= Zobrist::psq[promo][pieceCount[promo] - 1];
            st->nonPawnMaterial[us] += PieceValue[promo];
            st->nonPawnKey[us] ^= Zobrist::psq[promo][to];
            if (type_of(promo) <= BISHOP) { // If promoted to Knight or Bishop
                st->minorPieceKey ^= Zobrist::psq[promo][to];
            }
        }
        
        st->rule50 = 0;
    }

    // --- Castling Rights Update ---
    if (st->castlingRights && (castlingRightsMask[from] | castlingRightsMask[to])) {
        int cr = st->castlingRights;
        st->key ^= Zobrist::castling[cr];
        
        cr &= ~castlingRightsMask[from];
        cr &= ~castlingRightsMask[to];
        
        st->castlingRights = cr;
        st->key ^= Zobrist::castling[cr];
    }

    // --- Update Side to Move ---
    st->key ^= Zobrist::side[sideToMove];
    sideToMove = next_player;
    st->key ^= Zobrist::side[sideToMove];

    // --- Checkers Calculation ---
    if (count<KING>(sideToMove) == 1) {
        st->checkersBB = attackers_to(square<KING>(sideToMove)) & pieces(~team_of(sideToMove));
    } else {
        st->checkersBB = Bitboard::zero();
    }

    // Calculate the repetition info for 4-Player Chess
    st->repetition = 0;
    int end = std::min(st->rule50, st->pliesFromNull);
    
    // Minimum 8 plies (2 full rounds) required for a repetition
    if (end >= 8) {
        StateInfo* stp = st->previous->previous->previous->previous;
        for (int i = 8; i <= end; i += 4) {
            stp = stp->previous->previous->previous->previous;
            if (stp->key == st->key) {
                st->repetition = stp->repetition ? -i : i;
                break;
            }
        }
    }

    if (tt) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_prefetch(tt->first_entry(st->key));
#elif defined(_MSC_VER) && defined(_M_X64)
        _mm_prefetch((char*)tt->first_entry(st->key), _MM_HINT_T0);
#endif
    }

    assert(pos_is_ok());
}

void Position::undo_move(Move m) {
    --sideToMove;
    
    Square from = m.from_sq();
    Square to = m.to_sq();
    MoveType type = m.type_of();
    
    // 1. Revert Promotion
    // Use m.is_promotion() so that EN_PASSANT moves that also promote are
    // correctly handled here (their promoted piece on 'to' must be replaced
    // with a pawn before the subsequent move_piece call restores it to 'from').
    if (m.is_promotion()) {
        remove_piece(to); // Removes the promoted piece (Queen, Rook, etc.)
        put_piece(make_piece(sideToMove, PAWN), to); // Temporarily put pawn back on 'to'
    }

    // 2. Revert Castling Rook
    if (type == CASTLING) {
        bool is_ks = false;
        CastlingRights cr_ks = sideToMove == RED ? RED_OO : sideToMove == BLUE ? BLUE_OO : sideToMove == YELLOW ? YELLOW_OO : GREEN_OO;
        Square ks_rook = castlingRookSquare[cr_ks];
        
        if (ks_rook != SQ_NONE) {
            if (sideToMove == RED || sideToMove == YELLOW) {
                is_ks = ((file_of(to) > file_of(from)) == (file_of(ks_rook) > file_of(from)));
            } else {
                is_ks = ((rank_of(to) > rank_of(from)) == (rank_of(ks_rook) > rank_of(from)));
            }
        }
        
        CastlingRights cr = sideToMove == RED ? (is_ks ? RED_OO : RED_OOO) :
                            sideToMove == BLUE ? (is_ks ? BLUE_OO : BLUE_OOO) :
                            sideToMove == YELLOW ? (is_ks ? YELLOW_OO : YELLOW_OOO) :
                                           (is_ks ? GREEN_OO : GREEN_OOO);
                                           
        Square rfrom = castlingRookSquare[cr]; 
        Square rto = Square((from + to) / 2);
        
        move_piece(rto, rfrom); // Move rook back
    }

    // 3. Move the primary piece back
    // (If is_promotion(), this moves the restored pawn. If CASTLING, this moves the king).
    move_piece(to, from);

    // 4. Restore captured pieces
    if (type == EN_PASSANT) {
        for(int c = 0; c < COLOR_NB; ++c) {
            if (Color(c) == sideToMove) continue;
            if (st->previous->epSquares[c] == to) {
                Square victimSq = Square(to + pawn_push(Color(c)));
                put_piece(make_piece(Color(c), PAWN), victimSq); 
                break;
            }
        }
    }

    if (st->capturedPiece != NO_PIECE) {
        put_piece(st->capturedPiece, to);
    }

    st = st->previous;
    gamePly--;

    assert(pos_is_ok());
}

void Position::do_null_move(StateInfo& newSt) {
    assert(!checkers());
    assert(&newSt != st);

    std::memcpy(&newSt, st, sizeof(StateInfo));
    newSt.previous = st;
    st = &newSt;
    st->dirtyPieceCount = 0;

    // Reset lazy evaluation flags (blockers remain valid across null moves)
    st->checkSquaresCalculated = false;

    if (st->epSquares[sideToMove] != SQ_NONE) {
        st->key ^= Zobrist::enpassant[st->epSquares[sideToMove]];
        st->epSquares[sideToMove] = SQ_NONE;
    }

    st->rule50++;
    st->pliesFromNull = 0;
    gamePly++;

    st->key ^= Zobrist::side[sideToMove];
    ++sideToMove;
    st->key ^= Zobrist::side[sideToMove];
    
    if (count<KING>(sideToMove) == 1) {
        st->checkersBB = attackers_to(square<KING>(sideToMove)) & pieces(~team_of(sideToMove));
    } else {
        st->checkersBB = Bitboard::zero();
    }

    st->repetition = 0;

    assert(pos_is_ok());
}

void Position::undo_null_move() {
    st = st->previous;
    --sideToMove;
    gamePly--;
}

// ----------------------------------------------------------------------------
//  Static Exchange Evaluation
// ----------------------------------------------------------------------------

// Tests if the SEE (Static Exchange Evaluation)
// value of move is greater or equal to the given threshold. We'll use an
// algorithm similar to alpha-beta pruning with a null window.
bool Position::see_ge(Move m, int threshold) const {
    assert(m.is_ok());

    // Only deal with normal moves, assume others pass a simple SEE
    if (m.type_of() != NORMAL)
        return VALUE_ZERO >= threshold;

    Square from   = m.from_sq();
    Square to     = m.to_sq();
    Piece  pc     = piece_on(from);
    Piece  target = piece_on(to);

    // 4PC: Capturing an enemy king wins the game immediately, so it's always a winning exchange.
    if (target != NO_PIECE && type_of(target) == KING)
        return true;

    // Initial gain and early exit if the move is winning or safe.
    int swap = PieceValue[target] - threshold;
    if (swap < 0)
        return false;

    swap = PieceValue[pc] - swap;
    if (swap <= 0)
        return true;

    // Initialize occupied bitboard and attackers. 'to' is XORed to simulate 
    // the removal of the captured piece, which may lift pins.
    Bitboard occupied  = pieces() ^ from ^ to;
    Bitboard attackers = attackers_to(to, occupied);
    Color    stm       = color_of(pc);
    int      res       = 1;

    while (true) {
        attackers &= occupied;

        bool      found   = false;
        Color     nextStm = stm;
        PieceType nextPt = PieceType(KING + 1); // Use a value higher than KING to initialize
        Bitboard  nextBb  = 0;

        // 4PC: Evaluate all opponents and find the absolute Least Valuable Attacker (LVA)
        // for the defending team. Even if Blue is next to move, if Blue only has a Queen 
        // and Green has a Pawn, Blue will pass, Yellow will pass (because he can't capture
        // his teammate's piece), and Green will take.
        for (int i = 1; i <= 3; ++i) {
            Color next = Color((stm + i) % 4);

            // Teammates are not allowed to recapture each other's pieces.
            if (team_of(next) == team_of(stm))
                continue;

            Bitboard nextAttackers = attackers & pieces(next);
            if (!nextAttackers)
                continue;

            // Don't allow pinned pieces to attack as long as there are
            // pinners on their original square.
            if (pinners(next) & occupied) {
                nextAttackers &= ~blockers_for_king(next);
                if (!nextAttackers)
                    continue;
            }

            PieceType pt = NO_PIECE_TYPE;
            Bitboard bb = 0;

            // Find the least valuable attacker for this specific opponent
            if      ((bb = nextAttackers & pieces(PAWN)))   pt = PAWN;
            else if ((bb = nextAttackers & pieces(KNIGHT))) pt = KNIGHT;
            else if ((bb = nextAttackers & pieces(BISHOP))) pt = BISHOP;
            else if ((bb = nextAttackers & pieces(ROOK)))   pt = ROOK;
            else if ((bb = nextAttackers & pieces(QUEEN)))  pt = QUEEN;
            else    { bb = nextAttackers & pieces(KING);    pt = KING; }

            // If this piece is lower value than the best one we've found so far for the team
            if (pt < nextPt) {
                nextPt  = pt;
                nextBb  = bb;
                nextStm = next;
                found   = true;
            }
        }

        // If stm (or their team) has no more attackers then give up: stm loses
        if (!found)
            break;

        // Flip turn context for the minimax parity. In 4PC, because teammates don't capture 
        // each other's pieces, the capture sequence strictly alternates between Team 1 and Team 2.
        res ^= 1;

        // Locate and remove the next least valuable attacker, and add to
        // the bitboard 'attackers' any X-ray attackers behind it.
        if (nextPt == PAWN) {
            if ((swap = PawnValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(nextBb);
            
            attackers |= attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN));
        }
        else if (nextPt == KNIGHT) {
            if ((swap = KnightValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(nextBb);
        }
        else if (nextPt == BISHOP) {
            if ((swap = BishopValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(nextBb);
            attackers |= attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN));
        }
        else if (nextPt == ROOK) {
            if ((swap = RookValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(nextBb);
            attackers |= attacks_bb<ROOK>(to, occupied) & (pieces(ROOK) | pieces(QUEEN));
        }
        else if (nextPt == QUEEN) {
            swap = QueenValueMg - swap;
            // implies that the previous recapture was done by a higher rated piece than a Queen (King is excluded)
            assert(swap >= res);
            occupied ^= least_significant_square_bb(nextBb);
            attackers |= (attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN)))
                       | (attacks_bb<ROOK>(to, occupied) & (pieces(ROOK) | pieces(QUEEN)));
        }
        else { // KING
            // If we "capture" with the king but the opponent team still has attackers,
            // the king would be moving into check, which is illegal. Reverse the result.
            if (attackers & pieces(~team_of(nextStm)))
                return res ^ 1;
            return res;
        }

        // Advance to the side that just recaptured.
        stm = nextStm;
    }

    return bool(res);
}

// ----------------------------------------------------------------------------
//  Legality & Checks
// ----------------------------------------------------------------------------

bool Position::gives_check(Move m) const {
    Square from = m.from_sq();
    Square to = m.to_sq();
    Piece pc = piece_on(from);
    
    Team enemies = ~team_of(sideToMove);
    Color e1 = (enemies == TEAM_RED_YELLOW) ? RED : BLUE;
    Color e2 = (enemies == TEAM_RED_YELLOW) ? YELLOW : GREEN;
    
    Square k1 = (count<KING>(e1) == 1) ? square<KING>(e1) : SQ_NONE;
    Square k2 = (count<KING>(e2) == 1) ? square<KING>(e2) : SQ_NONE;
    
    if (k1 == SQ_NONE && k2 == SQ_NONE) return false;

    // 1. Direct Check
    // Skip for promotions: the landing piece type differs from pc (the pawn), so
    // checkSquares[PAWN] is irrelevant. The promoted piece's checks are handled
    // in the PROMOTION case of the switch below, or in the EN_PASSANT case for
    // EP-promotion combos.
    if (!m.is_promotion()) {
        if (check_squares(type_of(pc)).test(to)) return true;
    }

    // 2. Discovered Check
    if (blockers_for_king(e1).test(from)) {
        if (!line_bb(k1, to).test(from) || m.type_of() == CASTLING) return true;
    }
    if (blockers_for_king(e2).test(from)) {
        if (!line_bb(k2, to).test(from) || m.type_of() == CASTLING) return true;
    }

    switch (m.type_of()) {
        case NORMAL:
            return false;

        case PROMOTION: {
            Bitboard occ = pieces();
            occ.clear_bit(from);
            Bitboard att = attacks_bb(m.promotion_type(), to, occ);
            if (k1 != SQ_NONE && att.test(k1)) return true;
            if (k2 != SQ_NONE && att.test(k2)) return true;
            return false;
        }

        case EN_PASSANT: {
            // Find the EP victim square (the pawn being captured en passant).
            Square victimSq = SQ_NONE;
            for (int c = 0; c < COLOR_NB; ++c) {
                if (st->epSquares[c] == to) {
                   victimSq = Square(to + pawn_push(Color(c)));
                   break; 
                }
            }
            if (victimSq != SQ_NONE) {
                // Build occupancy after the EP move: pawn leaves 'from', victim
                // leaves 'victimSq', and the pawn (or promoted piece) lands on 'to'.
                Bitboard occ = pieces();
                occ.clear_bit(from);
                occ.clear_bit(victimSq);
                occ.set_bit(to);

                Bitboard teamPieces = pieces(team_of(sideToMove));
                Bitboard rookQueens = teamPieces & (pieces(ROOK) | pieces(QUEEN));
                Bitboard bishopQueens = teamPieces & (pieces(BISHOP) | pieces(QUEEN));

                // Helper: does the landing piece (pawn or promoted) check king k?
                // Also checks for slider discovered checks opened by removing the
                // pawn from 'from' and the victim from 'victimSq'.
                auto check_k = [&](Square k) -> bool {
                    if (k == SQ_NONE) return false;

                    // Sliding discovered checks from our rooks/queens/bishops
                    if ((attacks_bb<ROOK>  (k, occ) & rookQueens  ).operator bool()) return true;
                    if ((attacks_bb<BISHOP>(k, occ) & bishopQueens).operator bool()) return true;

                    // Direct check by the piece that lands on 'to'.
                    // For a plain EP this is a pawn; for an EP-promotion it is the
                    // promoted piece type. Use is_promotion() to distinguish.
                    if (m.is_promotion()) {
                        return attacks_bb(m.promotion_type(), to, occ).test(k);
                    } else {
                        return PawnAttacks[sideToMove][to].test(k);
                    }
                };

                if (check_k(k1) || check_k(k2)) return true;
            }
            return false;
        }

        case CASTLING: {
            Square rto = Square((from + to) / 2);
            if (check_squares(ROOK).test(rto)) return true;
            return false;
        }
    }
    return false;
}

bool Position::gives_check_to(Move m, Color them) const {
    assert(team_of(them) != team_of(sideToMove));
    
    Square k = (count<KING>(them) == 1) ? square<KING>(them) : SQ_NONE;
    if (k == SQ_NONE) return false;

    Square from = m.from_sq();
    Square to = m.to_sq();
    Piece pc = piece_on(from);
    
    // 1. Direct Check
    if (!m.is_promotion()) {
        if (type_of(pc) == PAWN) {
            if (PawnAttacks[sideToMove][to].test(k)) return true;
        } else {
            Bitboard occ = pieces();
            occ.clear_bit(from);
            if (attacks_bb(type_of(pc), to, occ).test(k)) return true;
        }
    }

    // 2. Discovered Check
    if (blockers_for_king(them).test(from)) {
        if (!line_bb(k, to).test(from) || m.type_of() == CASTLING) return true;
    }

    switch (m.type_of()) {
        case NORMAL:
            return false;

        case PROMOTION: {
            Bitboard occ = pieces();
            occ.clear_bit(from);
            if (attacks_bb(m.promotion_type(), to, occ).test(k)) return true;
            return false;
        }

        case EN_PASSANT: {
            Square victimSq = SQ_NONE;
            for (int c = 0; c < COLOR_NB; ++c) {
                if (st->epSquares[c] == to) {
                   victimSq = Square(to + pawn_push(Color(c)));
                   break; 
                }
            }
            if (victimSq != SQ_NONE) {
                Bitboard occ = pieces();
                occ.clear_bit(from);
                occ.clear_bit(victimSq);
                occ.set_bit(to);

                Bitboard teamPieces = pieces(team_of(sideToMove));
                Bitboard rookQueens = teamPieces & (pieces(ROOK) | pieces(QUEEN));
                Bitboard bishopQueens = teamPieces & (pieces(BISHOP) | pieces(QUEEN));

                if ((attacks_bb<ROOK>  (k, occ) & rookQueens  ).operator bool()) return true;
                if ((attacks_bb<BISHOP>(k, occ) & bishopQueens).operator bool()) return true;

                if (m.is_promotion()) {
                    return attacks_bb(m.promotion_type(), to, occ).test(k);
                } else {
                    return PawnAttacks[sideToMove][to].test(k);
                }
            }
            return false;
        }

        case CASTLING: {
            Square rto = Square((from + to) / 2);
            if (attacks_bb<ROOK>(rto, pieces()).test(k)) return true;
            return false;
        }
    }
    return false;
}

bool Position::legal(Move m) const {
    // Fast path: Capturing an enemy king is ALWAYS legal because it immediately wins us the game.
    if (type_of(piece_on(m.to_sq())) == KING) {
        return true;
    }

    Color us = sideToMove;
    if (count<KING>(us) != 1) return false;
    
    Square ksq = square<KING>(us);
    Square from = m.from_sq();
    Square to = m.to_sq();
    
    if (m.type_of() == EN_PASSANT) {
        Bitboard occ = pieces();
        occ.clear_bit(from);
        occ.set_bit(to);
        for(int c=0; c<COLOR_NB; ++c) {
            if (st->epSquares[c] == to) {
               occ.clear_bit(Square(to + pawn_push(Color(c))));
               break; 
            }
        }
        Bitboard enemyPieces = pieces(~team_of(us)) & ~square_bb(to);
        return !(attacks_bb<ROOK>(ksq, occ) & enemyPieces & ((pieces(ROOK) | pieces(QUEEN)) & ~square_bb(to)))
            && !(attacks_bb<BISHOP>(ksq, occ) & enemyPieces & ((pieces(BISHOP) | pieces(QUEEN)) & ~square_bb(to)));
    }

    if (type_of(piece_on(from)) == KING) {
        if (m.type_of() == CASTLING) {
            if (checkers().operator bool()) return false;
            Square mid = Square((from + to) / 2);
            if (attackers_to_exist(mid, pieces(), ~team_of(us))) return false;
            if (attackers_to_exist(to, pieces(), ~team_of(us))) return false;
            return true;
        }
        Bitboard occ = pieces();
        occ.clear_bit(from);
        return !attackers_to_exist(to, occ, ~team_of(us));
    }

    if (blockers_for_king(us).test(from)) {
        return line_bb(ksq, to).test(from);
    }
    
    if (checkers().operator bool()) {
        if (more_than_one(checkers())) return false;
        Square checkerSq = lsb(checkers());
        if (to == checkerSq) return true; 
        if (between_bb(ksq, checkerSq).test(to)) return true;
        return false;
    }
    
    return true;
}

// Takes a random move and tests whether the move is
// pseudo-legal. It is used to validate moves from TT that can be corrupted
// due to SMP concurrent access or hash position key aliasing.
bool Position::pseudo_legal(const Move m) const {
    // 1. Fast Bounds Check (TT can supply completely garbage squares)
    Square from = m.from_sq();
    Square to = m.to_sq();
    if (!is_ok(from) || !is_ok(to)) return false;

    // 2. Delegate Complex Moves (Promotions, En Passant, Castling)
    // Validating these by hand is messy. Since they are rare, it's safer and 
    // cleaner to just ask the move generator if it actually generated this move.
    if (m.type_of() != NORMAL) {
        if (checkers()) return MoveList<EVASIONS>(*this).contains(m);
        else            return MoveList<NON_EVASIONS>(*this).contains(m);
    }

    Piece pc = piece_on(from);
    Color us = sideToMove;

    // 3. Ownership and Capture Constraints
    if (pc == NO_PIECE || color_of(pc) != us) return false;
    
    Piece target = piece_on(to);
    // Cannot capture your own pieces or your teammate's pieces
    if (target != NO_PIECE && team_of(color_of(target)) == team_of(us)) return false;

    // 4. Piece Movement Kinematics
    // Verifies that the piece is mathematically allowed to reach the 'to' square.
    if (type_of(pc) == PAWN) {
        Direction up = pawn_push(us);
        Direction left = (us == RED) ? NORTH_WEST : (us == BLUE) ? NORTH_EAST : (us == YELLOW) ? SOUTH_EAST : SOUTH_WEST;
        Direction right = (us == RED) ? NORTH_EAST : (us == BLUE) ? SOUTH_EAST : (us == YELLOW) ? SOUTH_WEST : NORTH_WEST;

        bool isCaptureLeft = (from + left == to) && target != NO_PIECE;
        bool isCaptureRight = (from + right == to) && target != NO_PIECE;
        bool isSinglePush = (from + up == to) && target == NO_PIECE;
        
        bool isStartRank = (us == RED    && rank_of(from) == RANK_2) ||
                           (us == BLUE   && file_of(from) == FILE_B) ||
                           (us == YELLOW && rank_of(from) == RANK_13) ||
                           (us == GREEN  && file_of(from) == FILE_M);
                           
        bool isDoublePush = isStartRank && (from + up + up == to) 
                            && target == NO_PIECE 
                            && empty(Square(from + up));

        if (!(isCaptureLeft || isCaptureRight || isSinglePush || isDoublePush)) {
            return false;
        }

        // A NORMAL pawn move cannot land on a promotion rank.
        // It must be encoded with the PROMOTION MoveType.
        bool isPromotion = (us == RED    && rank_of(to) == RANK_11) ||
                           (us == YELLOW && rank_of(to) == RANK_4) ||
                           (us == BLUE   && file_of(to) == FILE_K) ||
                           (us == GREEN  && file_of(to) == FILE_D);
        
        if (isPromotion) {
            return false;
        }
        
    } else {
        // Verify sliding/jumping piece can actually attack the destination square
        if (!(attacks_bb(type_of(pc), from, pieces()).test(to))) {
            return false;
        }
    }

    // 5. Evasions Verification (If we are currently in check)
    // Evasions generator already takes care to avoid some kind of illegal moves
    // and legal() relies on this. We therefore have to take care that the same
    // kind of moves are filtered out here.
    if (checkers()) {
        if (type_of(pc) != KING) {
            if (more_than_one(checkers())) {
                // Double check: Non-king moves are strictly illegal UNLESS they capture an enemy king.
                // (In 4PC, capturing a king instantly ends the game/check)
                if (target == NO_PIECE || type_of(target) != KING) return false;
            } else {
                // Single check: Must block, capture the checker, OR capture an enemy king
                Square checker = lsb(checkers());
                if (to != checker 
                    && !between_bb(square<KING>(us), checker).test(to) 
                    && (target == NO_PIECE || type_of(target) != KING)) {
                    return false;
                }
            }
        } else {
            // King moving: Target square cannot be attacked by the enemy team.
            // We XOR the 'from' square out of occupancy to catch x-ray attacks behind the king.
            Bitboard occ = pieces() ^ square_bb(from); 
            if (attackers_to_exist(to, occ, ~team_of(us))) {
                return false;
            }
        }
    }

    return true;
}

// ----------------------------------------------------------------------------
//  Output
// ----------------------------------------------------------------------------

std::ostream& operator<<(std::ostream& os, const Position& pos) {
    os << "\n+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+\n";
    // Iterate from Rank 15 down to 0, and File 0 to 15 (Full 16x16 Grid)
    for (int r = 15; r >= 0; --r) { 
        for (int c = 0; c <= 15; ++c) { 
            Square s = make_square(File(c), Rank(r));
            
            if (!is_ok(s)) {
                os << "|   "; // Blank for dead zones
            } else {
                Piece p = pos.piece_on(s);
                if (p == NO_PIECE) {
                    os << "| . "; // Dot for empty legal square
                } else {
                    os << "| " << PieceToUnicode(p) << " ";
                }
            }
        }
        // Print Rank number at the end of the row
        os << "| " << std::setw(2) << r << "\n+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+\n";
    }
    os << "Fen: " << pos.fen() << "\n";
    os << "Key: " << std::hex << pos.key() << std::dec << "\n";
    return os;
}

std::string Position::fen() const {
    std::stringstream fen;

    // 1. Color
    switch (sideToMove) {
        case RED:    fen << 'R'; break;
        case BLUE:   fen << 'B'; break;
        case YELLOW: fen << 'Y'; break;
        case GREEN:  fen << 'G'; break;
        default:     break;
    }
    fen << '-';

    // 2. Dead
    fen << "0,0,0,0-";

    // 3. CK
    for (int i = 0; i < 4; ++i) {
        fen << (st->castlingRights & (1 << (i*2)) ? "1" : "0");
        if (i < 3) fen << ",";
    }
    fen << '-';

    // 4. CQ
    for (int i = 0; i < 4; ++i) {
        fen << (st->castlingRights & (1 << (i*2 + 1)) ? "1" : "0");
        if (i < 3) fen << ",";
    }
    fen << '-';

    // 5. Points
    fen << "0,0,0,0-";

    // 6. Halfmove
    fen << st->rule50 << "-";
    
    // 7. En Passant
    bool any_enp = false;
    for(int i = 0; i < 4; ++i) if (st->epSquares[i] != SQ_NONE) any_enp = true;
    
    if (any_enp) {
        fen << "{'enPassant':(";
        for (int i = 0; i < 4; ++i) {
            fen << LocationToEnpStr(st->epSquares[i], Color(i));
            if (i < 3) fen << ",";
        }
        fen << ")}-";
    }

    // 8. Board
    for (int r = 14; r >= 1; --r) {
        int empty = 0;
        for (int c = 1; c <= 14; ++c) {
            Square s = make_square(File(c), Rank(r));
            if (!is_ok(s)) {
                if (empty > 0) { fen << empty << ","; empty = 0; }
                fen << "x,";
                continue;
            }
            Piece p = piece_on(s);
            if (p == NO_PIECE) {
                empty++;
            } else {
                if (empty > 0) { fen << empty << ","; empty = 0; }
                fen << PieceToFENChar(p) << ",";
            }
        }
        if (empty > 0) fen << empty;
        else {
            // Clean trailing comma
            long pos = fen.tellp();
            fen.seekp(pos - 1);
        }
        
        if (r > 1) fen << "/";
    }

    // seekp() above lets a following rank separator overwrite the comma, but
    // moving the put pointer on the final rank does not truncate a
    // stringstream. Remove that historical final separator explicitly.
    std::string result = fen.str();
    if (!result.empty() && result.back() == ',')
        result.pop_back();
    return result;
}

// ----------------------------------------------------------------------------
//  Search/Eval Helpers
// ----------------------------------------------------------------------------

bool Position::capture(Move m) const {
    return (!empty(m.to_sq()) && m.type_of() != CASTLING) || m.type_of() == EN_PASSANT;
}

bool Position::capture_stage(Move m) const {
    return capture(m) || m.promotion_type() == QUEEN;
}

Piece Position::moved_piece(Move m) const {
    return piece_on(m.from_sq());
}

Piece Position::captured_piece() const {
    return st->capturedPiece;
}

// Tests whether the position is drawn by 50-move rule
// or by repetition. It does not detect stalemates.
bool Position::is_draw(int ply) const {
    if (st->rule50 > 199 && (!checkers() || MoveList<LEGAL>(*this).size()))
        return true;

    return st->repetition && st->repetition < ply;
}

bool Position::has_repeated() const {
    StateInfo* stc = st;
    int end = std::min(st->rule50, st->pliesFromNull);
    while (end-- >= 8) { // 4PC: 8 plies is 2 full rounds
        if (stc->repetition) return true;
        stc = stc->previous;
    }
    return false;
}

// Tests if the position has a move which draws by repetition.
// This function accurately matches the outcome of is_draw() over all legal moves.
bool Position::upcoming_repetition(int ply) const {

    int end = std::min(st->rule50, st->pliesFromNull);

    // In 4PC, a repetition requires at least 2 full rounds (8 plies).
    // Our move takes us 1 ply forward. So the earliest past position we can match
    // is 7 plies ago.
    if (end < 7)
        return false;

    Key sideFlip = Zobrist::side[sideToMove] ^ Zobrist::side[(sideToMove + 1) % 4];
    Key originalKey = st->key;
    
    // Setup state pointers for 2 rounds ago (7 plies ago relative to upcoming move)
    StateInfo* stp_minus_4 = st->previous->previous->previous->previous;
    StateInfo* stp = stp_minus_4->previous->previous->previous; // N-7

    // Initialize `other` as the net piece changes of the first 3 opponent moves
    Key other = originalKey ^ st->previous->previous->previous->key ^ sideFlip;

    for (int i = 7; i <= end; i += 4)
    {
        // Add the net piece changes of the next 3 opponent moves
        other ^= stp_minus_4->key ^ stp->key ^ sideFlip;

        // If the net piece changes by all opponents is exactly zero, 
        // they returned their pieces to their original spots.
        // We only do the Cuckoo memory lookup if this is true
        if (other == 0)
        {
            Key moveKey = originalKey ^ stp->key;
            int j;
            if ((j = H1(moveKey), cuckoo[j] == moveKey) || (j = H2(moveKey), cuckoo[j] == moveKey))
            {
                Move   move = cuckooMove[j];
                Square s1   = move.from_sq();
                Square s2   = move.to_sq();

                // Verification: sliding pieces require an empty path
                if (!((between_bb(s1, s2) & pieces())))
                {
                    if (ply > i)
                        return true;

                    // For nodes before or at the root, check that the move is a
                    // repetition rather than a move to the current position.
                    if (stp->repetition)
                        return true;
                }
            }
        }
        
        // Move back 4 plies to the next historical instance of "next player to move"
        if (i + 4 <= end) {
            stp_minus_4 = stp->previous;
            stp = stp_minus_4->previous->previous->previous;
        } else break;
    }
    return false;
}

// 4PC: Tests whether the position ends the game immediately due to a missing king.
bool Position::is_immediate_game_end(Value& result, int ply) const {
    Team us = team_of(sideToMove);
    Team them = ~us;
    
    bool us_missing = (us == TEAM_RED_YELLOW) ? (count<KING>(RED) == 0 || count<KING>(YELLOW) == 0) 
                                              : (count<KING>(BLUE) == 0 || count<KING>(GREEN) == 0);
                                              
    bool them_missing = (them == TEAM_RED_YELLOW) ? (count<KING>(RED) == 0 || count<KING>(YELLOW) == 0) 
                                                  : (count<KING>(BLUE) == 0 || count<KING>(GREEN) == 0);

    // If the current side to move's team is missing a king, they have lost.
    if (us_missing) {
        result = mated_in(ply);
        return true;
    }
    
    // If the opposing team is missing a king, the current side has won.
    if (them_missing) {
        result = mate_in(ply);
        return true;
    }
    
    return false;
}

// Combines immediate game ends (captured kings) and optional game ends (draws)
bool Position::is_game_end(Value& result, int ply) const {
    if (is_immediate_game_end(result, ply))
        return true;

    // 4PC: is_draw handles 50-move rule and repetition (our "optional" ends)
    if (is_draw(ply)) {
        result = VALUE_DRAW;
        return true;
    }

    return false;
}

bool Position::check_hash() const {
    Key k = 0;
    Key pk = Zobrist::noPawns;
    Key mk = compute_material_key();
    Key mk_minor = 0;
    Key npk[COLOR_NB] = {0};
    Value npMat[COLOR_NB] = {VALUE_ZERO};

    // 1. Piece locations
    for (int s = 0; s < SQUARE_NB; ++s) {
        Piece pc = board[s];
        if (pc != NO_PIECE) {
            k ^= Zobrist::psq[pc][s];

            if (type_of(pc) == PAWN) {
                pk ^= Zobrist::psq[pc][s];
            } else {
                npk[color_of(pc)] ^= Zobrist::psq[pc][s];
                if (type_of(pc) != KING) {
                    npMat[color_of(pc)] += PieceValue[pc];
                    if (type_of(pc) <= BISHOP) {
                        mk_minor ^= Zobrist::psq[pc][s];
                    }
                }
            }
        }
    }

    // 2. Game state variables
    k ^= Zobrist::side[sideToMove];
    k ^= Zobrist::castling[st->castlingRights];

    for (int c = 0; c < COLOR_NB; ++c) {
        if (st->epSquares[c] != SQ_NONE) {
            k ^= Zobrist::enpassant[st->epSquares[c]];
        }
    }

    // 3. Verification & Error Logging
    bool ok = true;
    if (k != st->key) { std::cerr << "Main Key mismatch! Current: " << std::hex << st->key << " Calculated: " << k << std::dec << "\n"; ok = false; }
    if (pk != st->pawnKey) { std::cerr << "Pawn Key mismatch!\n"; ok = false; }
    if (mk != st->materialKey) { std::cerr << "Material Key mismatch!\n"; ok = false; }
    if (mk_minor != st->minorPieceKey) { std::cerr << "Minor Piece Key mismatch!\n"; ok = false; }
    
    for (int c = 0; c < COLOR_NB; ++c) {
        if (npk[c] != st->nonPawnKey[c]) { 
            std::cerr << "Non-Pawn Key mismatch for color " << c << "!\n"; ok = false; 
        }
        if (npMat[c] != st->nonPawnMaterial[c]) { 
            std::cerr << "Non-Pawn Material mismatch for color " << c << "!\n"; ok = false; 
        }
    }

    return ok;
}

} // namespace Stockfish
