#
# Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
# Makefile
#

CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra
LDFLAGS  = -O3 -march=native -flto=auto

# Git/build info for versioning
GIT_SHA       := $(shell git rev-parse HEAD 2>/dev/null | cut -c 1-8 || true)
GIT_DATE      := $(shell git show -s --date=format:%Y%m%d --format=%cd HEAD 2>/dev/null || true)
GIT_DIFFINDEX := $(shell git update-index --refresh >/dev/null 2>&1; git -c core.filemode=false -c core.autocrlf=false diff-index --quiet HEAD -- 2>/dev/null; [ $$? -eq 1 ] && echo 1 || true)

CXXFLAGS += $(if $(GIT_SHA),-DGIT_SHA=$(GIT_SHA)) $(if $(GIT_DATE),-DGIT_DATE=$(GIT_DATE)) $(if $(GIT_DIFFINDEX),-DGIT_DIFFINDEX=$(GIT_DIFFINDEX))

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
    LDFLAGS += -Wl,--stack,8388608
    EXE ?= stockfish_4pc.exe
endif

SRCS = benchmark.cpp bitboard.cpp engine.cpp evaluate.cpp main.cpp misc.cpp movegen.cpp movepick.cpp nnue/nnue_accumulator.cpp nnue/nnue_network.cpp position.cpp psqt.cpp search.cpp thread.cpp timeman.cpp tt.cpp tune.cpp uci.cpp ucioption.cpp

.PHONY: all clean

all:
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) -o $(EXE)

clean:
	rm -f $(EXE)
