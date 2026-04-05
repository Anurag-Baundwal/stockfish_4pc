CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra
LDFLAGS  = -O3 -march=native -flto=auto -static -static-libgcc -static-libstdc++

SRCS = main.cpp bitboard.cpp misc.cpp position.cpp movegen.cpp evaluate.cpp engine.cpp uci.cpp
TARGET = stockfish_4pc.exe

all:
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) -o $(TARGET)

clean:
	rm -f $(TARGET)