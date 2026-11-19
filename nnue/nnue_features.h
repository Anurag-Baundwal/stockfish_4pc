/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Relative Piece-Square Features
*/

#ifndef NNUE_FEATURES_H_INCLUDED
#define NNUE_FEATURES_H_INCLUDED

#include <array>
#include <cstdint>

#include "nnue_architecture.h"

namespace Stockfish::Eval::NNUE::Features {

enum RelativeOwner : std::uint8_t {
    SELF,
    CLOCKWISE_OPPONENT,
    PARTNER,
    COUNTERCLOCKWISE_OPPONENT,
    RELATIVE_OWNER_NB
};

constexpr FeatureIndex InvalidFeature = FeatureIndex(InputDimensions);

// Return the compact square of s after rotating viewpoint to Red's home edge.
// Legal squares are enumerated rank-major in the canonical Red orientation.
constexpr int compact_square(Color viewpoint, Square s) {
    if (!is_ok(s) || viewpoint < RED || viewpoint >= COLOR_NB)
        return -1;

    const int f = int(relative_file(viewpoint, s));
    const int r = int(relative_rank(viewpoint, s));

    if (f < 0 || f >= 14 || r < 0 || r >= 14)
        return -1;

    if (r < 3)
        return f >= 3 && f < 11 ? r * 8 + (f - 3) : -1;

    if (r < 11)
        return 24 + (r - 3) * 14 + f;

    return f >= 3 && f < 11 ? 136 + (r - 11) * 8 + (f - 3) : -1;
}

constexpr RelativeOwner relative_owner(Color owner, Color viewpoint) {
    return RelativeOwner((int(owner) - int(viewpoint) + COLOR_NB) % COLOR_NB);
}

constexpr FeatureIndex feature_index(Piece piece, Square square, Color viewpoint) {
    const PieceType pt = type_of(piece);
    const int       sq = compact_square(viewpoint, square);

    if (piece == NO_PIECE || pt < PAWN || pt > KING || sq < 0)
        return InvalidFeature;

    const int role = int(relative_owner(Color(int(piece) >> 3), viewpoint));
    return FeatureIndex(((role * PieceTypeDimensions + int(pt) - 1) * SquareDimensions) + sq);
}

// The king bucket of a view: where its own king stands, relative to its home
// square on file 7 of its back rank. On the back rank, the home square, the
// queen's square (file 6) and the king's bishop's square (file 8) have their
// own buckets, and the squares beyond them, where the king castles to, share
// one bucket on each side. Further up, the queen's side (files 0-6) is apart
// from the king's side. In test 80's data the king is at home in 52% of
// positions (92% with 57 or more pieces, 15% with 25 to 32), on the queen's
// square in 7.4% and on the king's bishop's square in 3.7%, and the smallest
// bucket holds 3.7%. A view without a king uses bucket 0.
constexpr int king_bucket(Color viewpoint, Square kingSquare) {
    if (!is_ok(kingSquare))
        return 0;

    const int f = int(relative_file(viewpoint, kingSquare));
    const int r = int(relative_rank(viewpoint, kingSquare));

    if (r == 0)
        return f == 7 ? 0 : f == 6 ? 1 : f < 6 ? 2 : f == 8 ? 3 : 4;
    if (r == 1)
        return f < 7 ? 5 : 6;
    if (r <= 3)
        return f < 7 ? 7 : 8;
    return 9;
}

// The features of a king bucket follow those of the buckets before it.
constexpr FeatureIndex bucket_offset(int bucket) {
    return FeatureIndex(bucket * PieceSquareDimensions);
}

// Lookup tables for the incremental update, which is too hot to redo the board
// rotation: feature_index(piece, square, v) == pieceOffset[piece][v]
// + compactSquare[square][v] for every piece and board square.
struct FeatureTables {
    std::array<std::array<std::uint8_t, COLOR_NB>, SQUARE_NB> compactSquare{};
    std::array<std::array<FeatureIndex, COLOR_NB>, PIECE_NB>  pieceOffset{};
};

constexpr FeatureTables make_feature_tables() {
    FeatureTables tables{};

    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        for (int square = 0; square < SQUARE_NB; ++square)
        {
            const int compact = compact_square(Color(viewpoint), Square(square));
            tables.compactSquare[square][viewpoint] = std::uint8_t(compact < 0 ? 0 : compact);
        }

        for (int piece = 0; piece < PIECE_NB; ++piece)
        {
            const PieceType pt = type_of(Piece(piece));
            if (pt < PAWN || pt > KING)
                continue;

            const int role = int(relative_owner(Color(piece >> 3), Color(viewpoint)));
            tables.pieceOffset[piece][viewpoint] =
              FeatureIndex((role * PieceTypeDimensions + int(pt) - 1) * SquareDimensions);
        }
    }

    return tables;
}

inline constexpr FeatureTables Tables = make_feature_tables();

// Valid only for a real piece on a board square, which DirtyFeatures checks.
inline FeatureIndex fast_feature_index(Piece piece, Square square, Color viewpoint) {
    return FeatureIndex(Tables.pieceOffset[piece][viewpoint]
                        + Tables.compactSquare[square][viewpoint]);
}

// feature_index() is a piece offset plus a compact square, so checking every
// square for two pieces and every piece on one square covers both tables.
// Checking all combinations exceeds clang's default constexpr step limit.
constexpr bool feature_tables_are_valid() {
    auto matches = [](Piece piece, Square square, Color viewpoint) {
        const FeatureIndex expected = feature_index(piece, square, viewpoint);
        return expected == InvalidFeature
            || FeatureIndex(Tables.pieceOffset[piece][viewpoint]
                            + Tables.compactSquare[square][viewpoint])
                 == expected;
    };

    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        for (int square = 0; square < SQUARE_NB; ++square)
            if (!matches(R_PAWN, Square(square), Color(viewpoint))
                || !matches(Y_KING, Square(square), Color(viewpoint)))
                return false;

        for (int piece = 0; piece < PIECE_NB; ++piece)
            if (!matches(Piece(piece), SQ_D1, Color(viewpoint)))
                return false;
    }

    return true;
}

constexpr std::array<Color, COLOR_NB> view_order(Color sideToMove) {
    return {{sideToMove,
             Color((int(sideToMove) + 2) % COLOR_NB),
             Color((int(sideToMove) + 1) % COLOR_NB),
             Color((int(sideToMove) + 3) % COLOR_NB)}};
}

constexpr bool compact_square_map_is_valid() {
    for (int viewpoint = RED; viewpoint < COLOR_NB; ++viewpoint)
    {
        bool seen[SquareDimensions] = {};
        int  count                  = 0;

        for (int rawSquare = 0; rawSquare < SQUARE_NB; ++rawSquare)
        {
            const Square square = Square(rawSquare);
            if (!is_ok(square))
                continue;

            const int compact = compact_square(Color(viewpoint), square);
            if (compact < 0 || compact >= int(SquareDimensions) || seen[compact])
                return false;

            seen[compact] = true;
            ++count;
        }

        if (count != int(SquareDimensions))
            return false;

        for (bool present : seen)
            if (!present)
                return false;
    }

    return true;
}

static_assert(int(RELATIVE_OWNER_NB) == int(COLOR_NB));
static_assert(compact_square_map_is_valid());
static_assert(feature_tables_are_valid());
static_assert(feature_index(R_PAWN, SQ_D1, RED) == 0);
static_assert(feature_index(B_PAWN, SQ_D1, RED) == 6 * 160);
static_assert(feature_index(Y_KING, SQ_K14, RED) < PieceSquareDimensions);
// The kings' home squares, and Red's other buckets
static_assert(king_bucket(RED, SQ_H1) == 0 && king_bucket(BLUE, SQ_A7) == 0
              && king_bucket(YELLOW, SQ_G14) == 0 && king_bucket(GREEN, SQ_N8) == 0);
static_assert(king_bucket(RED, SQ_G1) == 1 && king_bucket(BLUE, SQ_A8) == 1
              && king_bucket(YELLOW, SQ_H14) == 1 && king_bucket(GREEN, SQ_N7) == 1);
// The king's bishop's squares and the squares the kings castle to on that side
static_assert(king_bucket(RED, SQ_I1) == 3 && king_bucket(BLUE, SQ_A6) == 3
              && king_bucket(YELLOW, SQ_F14) == 3 && king_bucket(GREEN, SQ_N9) == 3);
static_assert(king_bucket(RED, SQ_J1) == 4 && king_bucket(BLUE, SQ_A5) == 4
              && king_bucket(YELLOW, SQ_E14) == 4 && king_bucket(GREEN, SQ_N10) == 4);
// Red's other buckets
static_assert(king_bucket(RED, SQ_D1) == 2 && king_bucket(RED, SQ_F1) == 2
              && king_bucket(RED, SQ_K1) == 4 && king_bucket(RED, SQ_G2) == 5
              && king_bucket(RED, SQ_H2) == 6 && king_bucket(RED, SQ_A4) == 7
              && king_bucket(RED, SQ_K3) == 8 && king_bucket(RED, SQ_H5) == 9);
static_assert(king_bucket(RED, SQ_NONE) == 0);
static_assert(bucket_offset(KingBuckets - 1) + PieceSquareDimensions == InputDimensions);

}  // namespace Stockfish::Eval::NNUE::Features

#endif  // NNUE_FEATURES_H_INCLUDED
