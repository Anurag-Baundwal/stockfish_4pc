#include "sfen_packer.h"

#include "packed_sfen.h"

#include "../misc.h"
#include "../position.h"
#include "../nnue/nnue_features.h"

#include <cstring> // std::memset()

using namespace std;

namespace Stockfish::Tools {

    // Class for packing sfen
    // The trainer reads the board uncompressed, one byte for each of the 160 squares,
    // so unlike the Huffman coding of chess no bit stream is needed.
    //
    // Internal format = 160 squares + side to move (1 byte)
    // The squares are in the rank-major order seen from Red, which is the order of
    // the squares of the NNUE features. (see compact_square())
    // Empty  0
    // Piece  1 + 6 * color + piece type - 1 (Red pawn = 1, Red king = 6, ..., Green king = 24)
    // Side to move (Red = 0, Blue = 1, Yellow = 2, Green = 3)
    //
    // Castling availability, en passant squares and rule 50 are stored separately,
    // by state_pack().
    //
    struct SfenPacker
    {
        void pack(const Position& pos);

        // sfen packed by pack() (161 bytes)
        uint8_t *data; // uint8_t[161];

        // Output the board piece on the square to data.
        void write_board_piece(Square sq, Piece pc);
    };

    // Pack sfen and store in data[161].
    void SfenPacker::pack(const Position& pos)
    {
        memset(data, 0, 161);

        // Write the pieces on the board, the kings included.
        for (Rank r = RANK_1; r <= RANK_14; ++r)
        {
            for (File f = FILE_A; f <= FILE_N; ++f)
            {
                Square sq = make_square(f, r);
                if (!is_ok(sq))
                    continue;
                write_board_piece(sq, pos.piece_on(sq));
            }
        }

        // turn
        // Side to move.
        data[160] = uint8_t(pos.side_to_move());
    }

    // Output the board piece on the square to data.
    void SfenPacker::write_board_piece(Square sq, Piece pc)
    {
        int i = Eval::NNUE::Features::compact_square(RED, sq);
        assert(0 <= i && i < 160);

        data[i] = pc == NO_PIECE ? 0 : uint8_t(6 * color_of(pc) + type_of(pc));
    }

    PackedSfen sfen_pack(const Position& pos)
    {
        PackedSfen sfen;

        SfenPacker sp;
        sp.data = (uint8_t*)&sfen;
        sp.pack(pos);

        return sfen;
    }

    PackedMove move_pack(Move move)
    {
        // Castling is stored as the move of the king.
        PackedMove m;
        m.from = uint16_t(Eval::NNUE::Features::compact_square(RED, move.from_sq()));
        m.to = uint16_t(Eval::NNUE::Features::compact_square(RED, move.to_sq()));
        m.promotion = uint32_t(move.promotion_type());

        return m;
    }

    PackedState state_pack(const Position& pos)
    {
        PackedState s{};

        for (int i = 0; i < 8; ++i)
            if (pos.can_castle(CastlingRights(1 << i)))
                s.castling |= uint8_t(1 << i);

        // compact_square() is -1 for SQ_NONE, stored as 255.
        for (Color c : { RED, BLUE, YELLOW, GREEN })
            s.enPassant[c] = uint8_t(Eval::NNUE::Features::compact_square(RED, pos.ep_square(c)));

        s.rule50 = uint16_t(pos.rule50_count());

        return s;
    }
}
