#
# Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
# Makefile
#

UNAME_S := $(shell uname -s)
ARCH    := $(shell uname -m)

# 1. Select Compiler per platform
ifeq ($(UNAME_S),Darwin)
    # macOS defaults to clang++
    CXX ?= clang++
else ifneq ($(TERMUX_VERSION),)
    # Android (Termux) defaults to clang++
    CXX ?= clang++
else
    # Windows (MSYS2 / MinGW) and regular Linux default to g++
    CXX ?= g++
endif

# 2. Select Architecture flags
ifeq ($(ARCH),aarch64)
    ARCH_FLAGS = -march=armv8-a
else ifeq ($(ARCH),arm64)
    # Apple Silicon (M1/M2/M3/M4) or ARM64 Linux
    ifeq ($(UNAME_S),Darwin)
        ARCH_FLAGS = -march=native
    else
        ARCH_FLAGS = -march=armv8-a
    endif
else
    # x86_64 (Windows / Intel Linux)
    ARCH_FLAGS = -march=native
endif

CXXFLAGS = -std=c++17 -O3 $(ARCH_FLAGS) -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra -MMD -MP
LDFLAGS  = -O3 $(ARCH_FLAGS) -flto=auto

# Git/build info for versioning
BUILD_SHA_FILE       := .build_sha.txt
BUILD_DATE_FILE      := .build_date.txt
BUILD_DIFFINDEX_FILE := .build_diffindex.txt

GIT_SHA       := $(shell git rev-parse HEAD 2>/dev/null | cut -c 1-8 || true)
GIT_DATE      := $(shell git show -s --date=format:%Y%m%d --format=%cd HEAD 2>/dev/null || true)
COMPILER_DATE := $(shell date +%Y%m%d 2>/dev/null || echo "unknown")
BUILD_DATE    := $(if $(GIT_DATE),$(GIT_DATE),$(COMPILER_DATE))
GIT_DIFFINDEX := $(shell git update-index --refresh >/dev/null 2>&1; git -c core.filemode=false -c core.autocrlf=false diff-index --quiet HEAD -- 2>/dev/null; [ $$? -eq 1 ] && echo 1 || true)

define cache_file_contents
$(shell \
	if [ ! -f "$(1)" ] || [ "$$(cat "$(1)" 2>/dev/null)" != "$(2)" ]; then \
		printf '%s\n' "$(2)" > "$(1)"; \
	fi)
endef

ifeq ($(filter clean,$(MAKECMDGOALS)),)
_ := $(call cache_file_contents,$(BUILD_SHA_FILE),$(GIT_SHA))
_ := $(call cache_file_contents,$(BUILD_DATE_FILE),$(BUILD_DATE))
_ := $(call cache_file_contents,$(BUILD_DIFFINDEX_FILE),$(GIT_DIFFINDEX))
endif

ifeq ($(UNAME_S),Darwin)
    # macOS
    # Use the SDK selected by Xcode; the compiler's implicit SDK may differ.
    SDKROOT ?= $(shell xcrun --sdk macosx --show-sdk-path 2>/dev/null)
    export SDKROOT
    LDFLAGS += -pthread
    EXE ?= stockfish_4pc
else ifeq ($(UNAME_S),Linux)
    # Linux / WSL / Android (Termux)
    LDFLAGS += -pthread
    EXE ?= stockfish_4pc
else
    # Windows / MSYS2 / MinGW
    LDFLAGS += -static -static-libgcc -static-libstdc++ -lpthread
    LDFLAGS += -Wl,--stack,8388608
    EXE ?= stockfish_4pc.exe
endif

SRCS = benchmark.cpp bitboard.cpp engine.cpp evaluate.cpp main.cpp misc.cpp movegen.cpp movepick.cpp position.cpp psqt.cpp search.cpp thread.cpp timeman.cpp tt.cpp tune.cpp uci.cpp ucioption.cpp
OBJS = $(SRCS:.cpp=.o)
DEPS = $(OBJS:.o=.d)

.PHONY: all clean

all: $(EXE)

$(EXE): $(OBJS)
	+$(CXX) -o $@ $(OBJS) $(LDFLAGS)

misc.o: misc.cpp $(BUILD_SHA_FILE) $(BUILD_DATE_FILE) $(BUILD_DIFFINDEX_FILE)
	$(CXX) $(CXXFLAGS) $(if $(GIT_SHA),-DGIT_SHA=$(GIT_SHA)) $(if $(BUILD_DATE),-DBUILD_DATE=$(BUILD_DATE)) $(if $(GIT_DATE),-DGIT_DATE=$(GIT_DATE)) $(if $(GIT_DIFFINDEX),-DGIT_DIFFINDEX=$(GIT_DIFFINDEX)) -c $< -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(DEPS)

clean:
	rm -f $(EXE) $(OBJS) $(DEPS) $(BUILD_SHA_FILE) $(BUILD_DATE_FILE) $(BUILD_DIFFINDEX_FILE)