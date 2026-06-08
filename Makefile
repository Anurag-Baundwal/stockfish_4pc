#
# Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
# Makefile
#

CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra
LDFLAGS  = -O3 -march=native -flto=auto

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
    # macOS
    LDFLAGS += -pthread
    EXE ?= stockfish_4pc
else ifeq ($(UNAME_S),Linux)
    # Linux / WSL
    LDFLAGS += -lpthread
    EXE ?= stockfish_4pc
else
    # Windows / MSYS2 / MinGW
    LDFLAGS += -static -static-libgcc -static-libstdc++ -lpthread
    LDFLAGS += -Wl,--stack,4194304
    EXE ?= stockfish_4pc.exe
endif

SRCS = bitboard.cpp engine.cpp evaluate.cpp main.cpp misc.cpp movegen.cpp movepick.cpp position.cpp search.cpp thread.cpp timeman.cpp tt.cpp tune.cpp uci.cpp ucioption.cpp

all:
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) -o $(EXE)

clean:
	rm -f $(EXE)
