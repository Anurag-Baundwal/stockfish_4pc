CXX      = g++
CXXFLAGS = -std=c++17 -O3 -march=native -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra
LDFLAGS  = -O3 -march=native -flto=auto

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
LDFLAGS += -pthread
else
LDFLAGS += -static -static-libgcc -static-libstdc++ -lpthread
LDFLAGS += -Wl,--stack,4194304
endif

SRCS = bitboard.cpp engine.cpp evaluate.cpp main.cpp misc.cpp movegen.cpp movepick.cpp position.cpp psqt.cpp search.cpp thread.cpp timeman.cpp tt.cpp uci.cpp ucioption.cpp
TARGET = stockfish_4pc.exe

all:
	$(CXX) $(CXXFLAGS) $(SRCS) $(LDFLAGS) -o $(TARGET)

clean:
	rm -f $(TARGET)
