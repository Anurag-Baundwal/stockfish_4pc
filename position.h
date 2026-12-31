/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  Position Header
*/

#ifndef POSITION_H_INCLUDED
#define POSITION_H_INCLUDED

#include <deque>
#include <memory>
#include <string>
#include <array>
#include <iosfwd>

#include "types.h"
#include "bitboard.h"

namespace Stockfish {

class TranspositionTable;

// A compact, net-effect description of one piece change. SQ_NONE denotes an
// insertion (from) or removal (to). Four entries are sufficient for the most
// involved 4PC move: an occupied-destination en-passant promotion.
struct DirtyPiece {
    Piece  piece = NO_PIECE;
    Square from  = SQ_NONE;
    Square to    = SQ_NONE;
};

// StateInfo struct stores information needed to restore a Position object to
// its previous state when we retract a move.
struct alignas(64) StateInfo {
    // --- Copied when making a move ---
    Key key;
    Key pawnKey;
    Key materialKey;
    Key minorPieceKey;
    Key nonPawnKey[COLOR_NB];
    Value nonPawnMaterial[COLOR_NB];
    
    int castlingRights;
    int rule50;
    int pliesFromNull;

    // 4PC: Track EP target squares for ALL players.
    // epSquares[c] is the target square set by color 'c'.
    Square epSquares[COLOR_NB];

    // --- Not copied when making a move (recomputed) ---
    StateInfo* previous;

    std::array<DirtyPiece, 4> dirtyPieces;
    int                       dirtyPieceCount;
    
    // Keep the per-move fields together before the aligned bitboards.
    int repetition;
    Piece capturedPiece;
    bool blockersCalculated[COLOR_NB];
    bool checkSquaresCalculated;

    // Checkers attacking the *current* side to move
    Bitboard checkersBB;

    // Pin info for the current side to move
    Bitboard blockersForKing[COLOR_NB];
    Bitboard pinners[COLOR_NB];
    
    Bitboard checkSquares[PIECE_TYPE_NB];
    Bitboard checkBlockers;  // Pieces blocking a slider from either enemy king, set with checkSquares
};

static_assert(sizeof(StateInfo) == 12 * 64);

// A list to keep track of the position states along the setup moves (from the
// start position to the position just before the search starts). Needed by
// 'draw by repetition' detection. Use a std::deque because pointers to
// elements are not invalidated upon list resizing.
using StateListPtr = std::unique_ptr<std::deque<StateInfo>>;

class Position {
   public:
    static void init();

    Position() = default;
    Position(const Position&) = delete;
    Position& operator=(const Position&) = delete;

    // FEN string input/output
    Position& set(const std::string& fenStr, StateInfo* si);
    std::string fen() const;

    // Position representation
    Bitboard pieces() const;
    Bitboard pieces(PieceType pt) const;
    Bitboard pieces(Color c) const;
    Bitboard pieces(Color c, PieceType pt) const;
    Bitboard pieces(Team t) const; 
    
    Piece piece_on(Square s) const;
    bool empty(Square s) const;
    
    template<PieceType Pt> int count(Color c) const;
    template<PieceType Pt> int count() const;
    template<PieceType Pt> Square square(Color c) const;

    // Castling
    bool can_castle(CastlingRights cr) const;
    bool castling_impeded(CastlingRights cr) const;
    Square castling_rook_square(CastlingRights cr) const;

    // Checking
    const Bitboard& checkers() const;
    const Bitboard& blockers_for_king(Color c) const;
    const Bitboard& pinners(Color c) const;
    const Bitboard& check_squares(PieceType pt) const;

    // Attacks to/from a given square
    Bitboard attackers_to(Square s) const;
    Bitboard attackers_to(Square s, const Bitboard& occupied) const;
    bool     attackers_to_exist(Square s, const Bitboard& occupied, Team t) const;
    Bitboard team_attackers_to(Square s, const Bitboard& occupied, Team t) const;
    void     update_slider_blockers(Color c) const;
    template<PieceType Pt> 
    Bitboard attacks_by(Color c) const;

    // Properties of moves
    bool legal(Move m) const;
    bool pseudo_legal(const Move m) const;
    bool gives_check(Move m) const;
    bool  capture(Move m) const;
    bool  capture_stage(Move m) const;
    Piece moved_piece(Move m) const;
    Piece captured_piece() const;

    // Doing and undoing moves
    void do_move(Move m, StateInfo& newSt, const TranspositionTable* tt = nullptr);
    void undo_move(Move m);
    void do_null_move(StateInfo& newSt);
    void undo_null_move();

    // Static Exchange Evaluation
    bool see_ge(Move m, int threshold = 0) const;

    // Accessing hash keys
    Key key() const;
    Key prefetch_key(Move m) const;
    Key key_after(Move m, StateInfo& next) {
        // 4PC can have several en passant targets. A capture can remove
        // another player's target even when the move is a normal capture.
        if (m.type_of() == NORMAL
            && !(st->castlingRights & (castlingRightsMask[m.from_sq()] | castlingRightsMask[m.to_sq()]))
            && st->epSquares[RED] == SQ_NONE && st->epSquares[BLUE] == SQ_NONE
            && st->epSquares[YELLOW] == SQ_NONE && st->epSquares[GREEN] == SQ_NONE)
            return prefetch_key(m);

        do_move(m, next);
        const Key k = key();
        undo_move(m);
        return k;
    }
    Key material_key() const;
    Key pawn_key() const;
    Key minor_piece_key() const;
    Key non_pawn_key(Color c) const;

    // Other properties
    Color side_to_move() const;
    int game_ply() const;
    void set_game_ply(int ply);  // The 4PC FEN has no move counter, so set() can't restore it
    int rule50_count() const;
    bool is_draw(int ply) const;
    bool is_fifty_move_draw() const;
    bool is_three_fold_repetition() const;
    bool is_immediate_game_end(Value& result, int ply = 0) const;
    bool is_game_end(Value& result, int ply = 0) const;
    bool has_repeated() const;
    bool upcoming_repetition(int ply) const;
    Value non_pawn_material(Color c) const;
    Value non_pawn_material() const;

    // En Passant helpers
    Square ep_square(Color c) const;

    // Position consistency check, for debugging
    bool pos_is_ok() const;
    bool material_key_is_ok() const;
    bool check_hash() const;

    StateInfo* state() const;

    // Helper to print board
    friend std::ostream& operator<<(std::ostream& os, const Position& pos);

   private:
    // Initialization helpers
    void set_castling_right(Color c, Square rfrom, bool is_kingside);
    Key  compute_material_key() const;
    void set_state() const;
    void set_check_info() const;
    bool gives_check_full(Move m) const;
    void compute_keys();

    // Move application helpers
    void put_piece(Piece pc, Square s);
    void remove_piece(Square s);
    void move_piece(Square from, Square to);
    
    // Data members
    std::array<Piece, SQUARE_NB> board;
    Bitboard byTypeBB[PIECE_TYPE_NB];
    Bitboard byColorBB[COLOR_NB];
    
    int pieceCount[PIECE_NB]; // Indexed by Piece enum
    
    // Castling data
    // Mask of castling rights affected by moving/capturing on a square
    int castlingRightsMask[SQUARE_NB]; 
    Square castlingRookSquare[CASTLING_RIGHT_NB];
    Bitboard castlingPath[CASTLING_RIGHT_NB];

    StateInfo* st;
    Color sideToMove;
    int gamePly;
};

// Inline implementations for speed

inline Color Position::side_to_move() const { return sideToMove; }
inline Piece Position::piece_on(Square s) const { return board[s]; }
inline bool Position::empty(Square s) const { return board[s] == NO_PIECE; }

inline Bitboard Position::pieces() const { return byTypeBB[ALL_PIECES]; }
inline Bitboard Position::pieces(PieceType pt) const { return byTypeBB[pt]; }
inline Bitboard Position::pieces(Color c) const { return byColorBB[c]; }
inline Bitboard Position::pieces(Color c, PieceType pt) const { return byColorBB[c] & byTypeBB[pt]; }
inline Bitboard Position::pieces(Team t) const {
    if (t == TEAM_RED_YELLOW) return pieces(RED) | pieces(YELLOW);
    return pieces(BLUE) | pieces(GREEN);
}

template<PieceType Pt> inline int Position::count(Color c) const { return pieceCount[make_piece(c, Pt)]; }
template<PieceType Pt> inline int Position::count() const { 
    return count<Pt>(RED) + count<Pt>(BLUE) + count<Pt>(YELLOW) + count<Pt>(GREEN); 
}

template<PieceType Pt> inline Square Position::square(Color c) const {
    // Only valid if count is 1 (e.g. King)
    assert(count<Pt>(c) == 1);
    return lsb(pieces(c, Pt));
}

inline Square Position::ep_square(Color c) const { return st->epSquares[c]; }

inline bool Position::can_castle(CastlingRights cr) const { return st->castlingRights & cr; }
inline bool Position::castling_impeded(CastlingRights cr) const {
    assert(cr > NO_CASTLING && cr < CASTLING_RIGHT_NB);
    return (pieces() & castlingPath[cr]).operator bool();
}
inline Square Position::castling_rook_square(CastlingRights cr) const { return castlingRookSquare[cr]; }

inline const Bitboard& Position::checkers() const { return st->checkersBB; }

inline const Bitboard& Position::blockers_for_king(Color c) const { 
    if (!st->blockersCalculated[c]) {
        update_slider_blockers(c);
        st->blockersCalculated[c] = true;
    }
    return st->blockersForKing[c]; 
}

inline const Bitboard& Position::pinners(Color c) const { 
    if (!st->blockersCalculated[c]) {
        update_slider_blockers(c);
        st->blockersCalculated[c] = true;
    }
    return st->pinners[c]; 
}

inline const Bitboard& Position::check_squares(PieceType pt) const { 
    if (!st->checkSquaresCalculated) {
        set_check_info();
        st->checkSquaresCalculated = true;
    }
    return st->checkSquares[pt]; 
}

inline Key Position::key() const { return st->key; }
inline Key Position::material_key() const { return st->materialKey; }
inline Key Position::pawn_key() const { return st->pawnKey; }
inline int Position::game_ply() const { return gamePly; }
inline void Position::set_game_ply(int ply) { gamePly = ply; }
inline int Position::rule50_count() const { return st->rule50; }
inline Key Position::minor_piece_key() const { return st->minorPieceKey; }
inline Key Position::non_pawn_key(Color c) const { return st->nonPawnKey[c]; }
inline Value Position::non_pawn_material(Color c) const { return st->nonPawnMaterial[c]; }
inline Value Position::non_pawn_material() const {
    return st->nonPawnMaterial[RED] + st->nonPawnMaterial[BLUE] + 
           st->nonPawnMaterial[YELLOW] + st->nonPawnMaterial[GREEN];
}

// ----------------------------------------------------------------------------
//  Attacks & Checks
// ----------------------------------------------------------------------------

inline Bitboard Position::attackers_to(Square s) const { return attackers_to(s, pieces()); }

inline Bitboard Position::attackers_to(Square s, const Bitboard& occupied) const {
    return (attacks_bb<ROOK>(s, occupied) & (pieces(ROOK) | pieces(QUEEN)))
         | (attacks_bb<BISHOP>(s, occupied) & (pieces(BISHOP) | pieces(QUEEN)))
         | (PawnAttacks[YELLOW][s] & pieces(RED, PAWN))
         | (PawnAttacks[GREEN][s]  & pieces(BLUE, PAWN))
         | (PawnAttacks[RED][s]    & pieces(YELLOW, PAWN))
         | (PawnAttacks[BLUE][s]   & pieces(GREEN, PAWN))
         | (attacks_bb<KNIGHT>(s, occupied) & pieces(KNIGHT))
         | (attacks_bb<KING>(s, occupied) & pieces(KING));
}

inline bool Position::attackers_to_exist(Square s, const Bitboard& occupied, Team t) const {
    Bitboard teamPieces = pieces(t);

    // Cheap tests first. Slider attacks are only computed when a slider of
    // the team is on one of the lines through s.
    if ((PawnAttacks[YELLOW][s] & teamPieces & pieces(RED, PAWN))
        || (PawnAttacks[GREEN][s]  & teamPieces & pieces(BLUE, PAWN))
        || (PawnAttacks[RED][s]    & teamPieces & pieces(YELLOW, PAWN))
        || (PawnAttacks[BLUE][s]   & teamPieces & pieces(GREEN, PAWN))
        || (attacks_bb<KNIGHT>(s, occupied) & teamPieces & pieces(KNIGHT))
        || (attacks_bb<KING>(s, occupied) & teamPieces & pieces(KING)))
        return true;

    const Bitboard rooksQueens = teamPieces & (pieces(ROOK) | pieces(QUEEN));
    if ((PseudoAttacks[ROOK][s] & rooksQueens) && (attacks_bb<ROOK>(s, occupied) & rooksQueens))
        return true;

    const Bitboard bishopsQueens = teamPieces & (pieces(BISHOP) | pieces(QUEEN));
    return (PseudoAttacks[BISHOP][s] & bishopsQueens) && (attacks_bb<BISHOP>(s, occupied) & bishopsQueens);
}

// Same as attackers_to(s, occupied) & pieces(t), but only looks at team t and
// skips the slider lookups when none of its sliders is on a line through s.
inline Bitboard Position::team_attackers_to(Square s, const Bitboard& occupied, Team t) const {
    const Bitboard teamPieces = pieces(t);
    const Bitboard pawns = t == TEAM_RED_YELLOW
        ? (PawnAttacks[YELLOW][s] & pieces(RED, PAWN)) | (PawnAttacks[RED][s] & pieces(YELLOW, PAWN))
        : (PawnAttacks[GREEN][s] & pieces(BLUE, PAWN)) | (PawnAttacks[BLUE][s] & pieces(GREEN, PAWN));
    Bitboard b = pawns | (((PseudoAttacks[KNIGHT][s] & pieces(KNIGHT)) | (PseudoAttacks[KING][s] & pieces(KING))) & teamPieces);

    const Bitboard rooksQueens = teamPieces & (pieces(ROOK) | pieces(QUEEN));
    if (PseudoAttacks[ROOK][s] & rooksQueens)
        b |= attacks_bb<ROOK>(s, occupied) & rooksQueens;

    const Bitboard bishopsQueens = teamPieces & (pieces(BISHOP) | pieces(QUEEN));
    if (PseudoAttacks[BISHOP][s] & bishopsQueens)
        b |= attacks_bb<BISHOP>(s, occupied) & bishopsQueens;

    return b;
}

template<PieceType Pt>
inline Bitboard Position::attacks_by(Color c) const {
    if constexpr (Pt == PAWN) {
        if (c == RED) return pawn_attacks_bb<RED>(pieces(RED, PAWN));
        if (c == BLUE) return pawn_attacks_bb<BLUE>(pieces(BLUE, PAWN));
        if (c == YELLOW) return pawn_attacks_bb<YELLOW>(pieces(YELLOW, PAWN));
        return pawn_attacks_bb<GREEN>(pieces(GREEN, PAWN));
    } else {
        Bitboard threats = Bitboard::zero();
        Bitboard attackers = pieces(c, Pt);
        while (attackers) {
            threats |= attacks_bb<Pt>(pop_lsb(attackers), pieces());
        }
        return threats;
    }
}

// ----------------------------------------------------------------------------
//  Piece Management (Low Level)
// ----------------------------------------------------------------------------

inline void Position::put_piece(Piece pc, Square s) {
    board[s] = pc;
    byTypeBB[ALL_PIECES] |= s;
    byTypeBB[type_of(pc)] |= s;
    byColorBB[color_of(pc)] |= s;
    
    pieceCount[pc]++;
    pieceCount[make_piece(color_of(pc), ALL_PIECES)]++;
}

inline void Position::remove_piece(Square s) {
    Piece pc = board[s];
    board[s] = NO_PIECE;
    byTypeBB[ALL_PIECES] ^= s;
    byTypeBB[type_of(pc)] ^= s;
    byColorBB[color_of(pc)] ^= s;
    
    pieceCount[pc]--;
    pieceCount[make_piece(color_of(pc), ALL_PIECES)]--;
}

inline void Position::move_piece(Square from, Square to) {
    Piece pc = board[from];
    // Optimized update: XORing this mask simultaneously toggles the piece off 'from' and onto 'to'
    Bitboard mask = square_bb(from) | square_bb(to);
    
    byTypeBB[ALL_PIECES] ^= mask;
    byTypeBB[type_of(pc)] ^= mask;
    byColorBB[color_of(pc)] ^= mask;
    
    board[from] = NO_PIECE;
    board[to] = pc;
}

// Most moves are normal moves by pieces that block no line to an enemy king,
// and those can only give a direct check.
inline bool Position::gives_check(Move m) const {
    if (m.type_of() == NORMAL)
    {
        const Square    from         = m.from_sq();
        const Bitboard& checkSquares = check_squares(type_of(piece_on(from)));
        if (!st->checkBlockers.test(from))
            return checkSquares.test(m.to_sq());
    }
    return gives_check_full(m);
}

inline StateInfo* Position::state() const { return st; }

}  // namespace Stockfish

#endif  // POSITION_H_INCLUDED
