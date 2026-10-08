# Bin

Bin is the binary training data format written by `generate_training_data`. It is the `NNUEDAT2` format read by nnue-pytorch-4pc: a header followed by entries of a fixed size, so any entry can be read without reading the ones before it.

It is implemented in `tools/sfen_stream.h` and `tools/sfen_packer.cpp`, the entry being `PackedSfenValue` of `tools/packed_sfen.h`.

Below follows a description of the format in a BNF-like notation. All numbers are little endian.

```
file := <header><entry>*
header := <magic><count><schema><checksum> (32 bytes)
magic := "NNUEDAT2" (8 bytes)
count := number of entries (8 bytes)
schema := 0x4650434654303031, the feature schema of the trainer (8 bytes)
checksum := 64 bit FNV-1a hash of all entries (8 bytes)
    offset basis 14695981039346656037, prime 1099511628211

entry := <board><side><result><flags><score><ply><game><move> (188 bytes)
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
```

When entries are added to a file, its header is rewritten after them. Data after the entries counted in the header was not completely written and is discarded when entries are added again.
