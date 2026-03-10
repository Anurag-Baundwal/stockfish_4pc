all:
	g++ -std=c++17 -O3 -mavx2 -mbmi2 -DUSE_PEXT main.cpp bitboard.cpp misc.cpp position.cpp movegen.cpp uci.cpp -o stockfish_4pc.exe