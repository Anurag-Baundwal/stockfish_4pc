# Bin

Bin is the binary training data format written by `generate_training_data`. It is the `NNUEDAT3` format read by nnue-pytorch-4pc: a header followed by entries of a fixed size, so any entry can be read without reading the ones before it.

`NNUEDAT3` is `NNUEDAT2` with the castling rights, en passant squares and rule 50 added at the end of each entry, so that a position can be set up exactly, for example to rescore it. The network does not use them. `NNUEDAT2` entries are the first 188 bytes of `NNUEDAT3` entries.

It is implemented in `tools/sfen_stream.h` and `tools/sfen_packer.cpp`, the entry being `PackedSfenValue` of `tools/packed_sfen.h`.

Below follows a description of the format in a BNF-like notation. All numbers are little endian.

```
file := <header><entry>*
header := <magic><count><schema><checksum> (32 bytes)
magic := "NNUEDAT3" (8 bytes)
count := number of entries (8 bytes)
schema := 0x4650434654303031, the feature schema of the trainer (8 bytes)
checksum := 64 bit FNV-1a hash of all entries (8 bytes)
    offset basis 14695981039346656037, prime 1099511628211

entry := <board><side><result><flags><score><ply><game><move><state> (196 bytes)
board := one byte for each of the 160 squares (160 bytes)
    The squares are ordered rank by rank from Red's side, a to n on each rank,
    skipping the cut out corners:
    d1-k1 = 0-7, d2-k2 = 8-15, d3-k3 = 16-23, a4-n4 = 24-37, ..., a11-n11 = 122-135,
    d12-k12 = 136-143, d13-k13 = 144-151, d14-k14 = 152-159.
    0 for an empty square,
    1-6 for a red pawn, knight, bishop, rook, queen, king,
    7-12 for blue, 13-18 for yellow and 19-24 for green pieces.
side := side to move, 0-3 for red, blue, yellow, green (1 byte)
result := result of the game for the team of the side to move,
    1 for a win, -1 for a loss, 0 for a draw (1 byte, signed)
flags := bit 0 set if the move is a capture, bit 1 set if the side to move is in check (2 bytes)
score := search score in internal units (PawnValueEg = 219) from the point of view
    of the side to move, never a mate score (4 bytes, signed)
ply := number of plies played since the start of the game (4 bytes)
game := identifier of the game, shared by all positions of a game (8 bytes)
move := <from><to><promotion> (8 bytes)
    the best move found by the search
from, to := squares, in the order of board (2 bytes each)
    for castling the squares of the king
promotion := 2-5 for a promotion to a knight, bishop, rook, queen, 0 otherwise (4 bytes)
state := <castling><en passant><rule50><padding> (8 bytes)
castling := castling rights, one bit each (1 byte)
    bit 0 red kingside, bit 1 red queenside, bit 2 blue kingside, bit 3 blue queenside,
    bit 4 yellow kingside, bit 5 yellow queenside, bit 6 green kingside, bit 7 green queenside
en passant := the en passant square of red, blue, yellow and green, the square
    a pawn of that color skipped with a double push, in the order of board,
    255 if there is none (1 byte each, 4 bytes)
rule50 := plies since the last capture or pawn move (2 bytes)
padding := 0 (1 byte)
```

When entries are added to a file, its header is rewritten after them. Data after the entries counted in the header was not completely written and is discarded when entries are added again.
